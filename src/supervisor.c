/* supervisor: starts the stack and keeps it alive, priority 50 (above every other component).
 *   supervisor [iso|mono] [info_init_ms] [host_ip] [plms|builtin]
 * - Starts gear_svc, cam_drv, rear_view (iso only) and infotainment at once (staged start: nothing waits for the head unit), then
 *   the optional QNX Screen output screen_view (iso only, priority 12, RG_SCREEN=auto|on|off, see check_screen()).
 * - A process that exits is restarted immediately (waitpid).
 * - A process that is alive but not working is found by an active probe: every 100 ms read one frame from /dev/rg_cam0 the way
 *   rear_view does; if a started probe has not finished after 300 ms (blocked) or the frame sequence has not advanced for 300 ms
 *   (hung, frozen), cam_drv gets SIGKILL and is restarted. Thresholds are design variables.
 * - Test hook: ctl->latch_cam = 1 keeps a dead cam_drv dead (models a fault code that blocks the camera until the next ignition).
 * Creates the shared control block. Events are also sent to the host viewer as text.
 * Restart of cam_drv, 4th argument:
 *   "plms" (default) = cam_drv is started and restarted by QNX PLMS (Process Launcher and Monitor Service, copied from the SDP by
 *   `make deploy`, instance /dev/rg_plms, config rg_plms.cfg, repair=RESTART). The supervisor then only probes, decides "stalled"
 *   (same 100 ms / 300 ms rule) and kills a stalled cam_drv; it never starts cam_drv itself. The latch test hook is then enforced
 *   by cam_drv itself (a restarted cam_drv waits before registering /dev/rg_cam0 while the latch is set).
 *   "builtin" = the supervisor restarts cam_drv itself (waitpid); this is how the bench, C4 and C7 tables were measured. */
#include "rg.h"
static ctl_t *C;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static const char *mode = "iso";
static int plms;

static pid_t spawn(const char *name, const char *a1, const char *a2) {
    pid_t p = fork();
    if (p == 0) { char path[128]; snprintf(path, sizeof(path), BASE "%s", name); execl(path, path, a1, a2, (char *)NULL); _exit(127); }
    return p;
}
static void start_cam(void) {
    C->t_progress = now_ns(); C->kill_pending = 0;
    C->pid_cam = spawn("cam_drv", NULL, NULL);
    C->t_respawn = now_ns(); C->t_probe_ok = 0;
}
static void start_info(void) { char init[16]; snprintf(init, sizeof(init), "%d", C->info_init_ms); C->info_ready = 0; C->pid_info = spawn("infotainment", mode, init); }
static void check_plms(void) {  /* called before anything is started, so a missing PLMS leaves no processes behind */
    if (access(BASE "plms", X_OK) < 0 || access(BASE "libplms.so.1", R_OK) < 0 || access(BASE "rg_plms.cfg", R_OK) < 0) {
        fprintf(stderr, "supervisor: QNX PLMS not found in " BASE " (plms, libplms.so.1, rg_plms.cfg). Run `make deploy` (copies it "
                        "from the QNX SDP) or use the own-supervisor restart: RG_SUP=builtin\n");
        host_event(C, "supervisor: ERROR QNX PLMS missing on the target (run make deploy, or use RG_SUP=builtin)");
        exit(3);
    }
}
static void start_plms(void) {   /* PLMS daemonizes itself; the forked child exits at once */
    pid_t p = fork();
    if (p == 0) {
        setenv("LD_LIBRARY_PATH", BASE, 1);
        execl(BASE "plms", "plms", "-i", PLMS_NAME, "-p", "50r", "-D", "repair=RESTART,restart_wait_time=0,max_tries=1000000",
              "-s", "cam_drv", BASE "rg_plms.cfg", (char *)NULL);
        perror("supervisor: exec plms"); _exit(127);
    }
}
/* Optional QNX Screen output (environment RG_SCREEN): auto (default) = start screen_view if it and the Screen files copied by
 * `make deploy` are on the target, otherwise say so and run without it; on = the same but missing files are an error; off = never.
 * screen_view runs at priority 12 (below every safety-path process) and only reads rear_view's display mailbox, so starting,
 * restarting or losing it does not affect the rear view. It is started after the safety-path processes. */
static int scr_mode = 1;                    /* 0 off, 1 auto, 2 on */
static int scr_ok(void) {
    return access(BASE "screen_view", X_OK) == 0 && access(BASE "screen/screen", X_OK) == 0 && access(BASE "screen/screen.conf", R_OK) == 0 &&
           access(BASE "screen/libscreen.so.1", R_OK) == 0;
}
static void check_screen(void) {   /* before anything is started */
    const char *e = getenv("RG_SCREEN");
    scr_mode = !e || !*e || !strcmp(e, "auto") ? 1 : !strcmp(e, "off") ? 0 : !strcmp(e, "on") ? 2 : 1;
    if (!scr_mode || scr_ok()) return;
    fprintf(stderr, "supervisor: %s QNX Screen output not available: " BASE "screen_view or the Screen files in " BASE "screen/ are missing. "
                    "Run `make deploy` (copies Screen from the QNX SDP) or set RG_SCREEN=off.%s\n",
            scr_mode == 2 ? "ERROR" : "NOTE", scr_mode == 2 ? "" : " Continuing without Screen output.");
    host_event(C, scr_mode == 2 ? "supervisor: ERROR QNX Screen output missing on the target (RG_SCREEN=on)" : "supervisor: QNX Screen output not available, continuing without it");
    if (scr_mode == 2) exit(3);
    scr_mode = 0;
}
static void start_scr(void) {
    pid_t p = fork();
    if (p == 0) { set_rr(12); setenv("LD_LIBRARY_PATH", BASE "screen", 1); execl(BASE "screen_view", "screen_view", (char *)NULL); _exit(127); }   /* low priority before exec; libscreen from BASE screen/ */
    C->pid_scr = p;
}
static void *monitor(void *a) {
    (void)a; int last_gen = 0;
    for (;;) {
        sleep_ns(20000000LL);
        int64_t now = now_ns(), t = C->t_probe_start;
        pthread_mutex_lock(&m);
        if (plms) {                                     /* PLMS started a (new) cam_drv: adopt it */
            int g = C->cam_gen;
            if (g != last_gen) {
                if (last_gen) C->restarts_cam++;
                last_gen = g; C->pid_cam = C->pid_cam_self; C->t_respawn = C->t_cam_ready; C->t_probe_ok = 0; C->t_progress = now; C->kill_pending = 0;
                t = 0; if (C->restarts_cam) host_event(C, "supervisor: PLMS restarted cam_drv");
            } else if (C->pid_cam > 0 && !C->t_death && kill(C->pid_cam, 0) < 0 && errno == ESRCH) C->t_death = now;   /* informative only */
        }
        if (C->pid_cam > 0) {
            int stall = (t && now - t > STALL_NS) || (now - C->t_progress > STALL_NS);
            if (stall && !C->kill_pending) {
                C->t_detect = now; C->kill_pending = 1; kill(C->pid_cam, SIGKILL); C->t_kill = now_ns();
                char e[200]; snprintf(e, sizeof(e), "supervisor: cam_drv unresponsive for %d ms -> SIGKILL", (int)((now - (t ? t : C->t_progress)) / 1000000)); host_event(C, e);
            }
        } else if (!plms && C->pid_cam <= 0 && !C->latch_cam) { start_cam(); host_event(C, "supervisor: latch released, cam_drv started"); }
        pthread_mutex_unlock(&m);
    }
    return NULL;
}
static void *probe(void *a) {
    (void)a;
    int fd = -1; uint32_t last_seq = 0; static uint8_t buf[FRAME_TOTAL];
    for (;;) {
        sleep_ns(PROBE_PERIOD_NS);
        C->t_probe_start = now_ns();
        if (fd < 0) fd = open(CAM_DEV, O_RDONLY);
        ssize_t r = -1;
        if (fd >= 0) r = read(fd, buf, FRAME_TOTAL);
        int64_t t = now_ns();
        C->t_probe_start = 0;
        if (r == (ssize_t)FRAME_TOTAL) {
            uint32_t seq = ((frame_hdr_t *)buf)->seq;
            if (seq != last_seq) { last_seq = seq; C->t_progress = t; if (C->t_respawn && !C->t_probe_ok && t > C->t_respawn) C->t_probe_ok = t; }
        } else if (fd >= 0) { close(fd); fd = -1; }
    }
    return NULL;
}
int main(int argc, char **argv) {
    if (argc > 1) mode = argv[1];
    set_rr(50);
    C = map_ctl(1); memset((void *)C, 0, sizeof(*C));
    C->mono = !strcmp(mode, "mono"); C->info_init_ms = argc > 2 ? atoi(argv[2]) : 0;
    snprintf(C->host_ip, sizeof(C->host_ip), "%s", argc > 3 ? argv[3] : DEFAULT_HOST_IP);
    C->pid_sup = getpid(); C->t_sup_start = now_ns();
    plms = !(argc > 4 && !strcmp(argv[4], "builtin")); C->sup_plms = plms;   /* default: PLMS restarts cam_drv */
    if (plms) check_plms();
    check_screen();
    C->pid_gear = spawn("gear_svc", NULL, NULL);
    if (plms) start_plms(); else start_cam();
    if (!C->mono) C->pid_view = spawn("rear_view", NULL, NULL);
    start_info();
    if (scr_mode && !C->mono) start_scr();                 /* last, and only in the isolated configuration */
    pthread_t th; pthread_create(&th, NULL, probe, NULL); pthread_create(&th, NULL, monitor, NULL);
    host_event(C, C->mono ? "supervisor: stack up (MONO baseline: rear view inside infotainment)" : "supervisor: stack up (isolated: gear_svc, cam_drv, rear_view, infotainment)");
    if (C->pid_scr > 0) host_event(C, "supervisor: QNX Screen output on (screen_view, priority 12, view via vncserv TCP 5900)");
    host_event(C, plms ? "supervisor: cam_drv restarts by QNX PLMS (supervisor detects stalls and kills)" : "supervisor: cam_drv restarts by the supervisor itself (RG_SUP=builtin)");
    for (;;) {
        int st; pid_t p = waitpid(-1, &st, 0);
        if (p < 0) { if (errno == EINTR) continue; sleep_ns(10000000); continue; }
        if (C->quit) break;
        pthread_mutex_lock(&m);
        char e[200];
        if (p == C->pid_cam) {
            C->t_death = now_ns(); C->restarts_cam++;
            if (C->latch_cam) { C->pid_cam = -1; snprintf(e, sizeof(e), "supervisor: cam_drv died, latched OFF (no restart)"); }
            else { start_cam(); snprintf(e, sizeof(e), "supervisor: cam_drv died -> restarted"); }
            host_event(C, e);
        } else if (p == C->pid_gear) { C->pid_gear = spawn("gear_svc", NULL, NULL); C->restarts_gear++; }
        else if (p == C->pid_view) { C->pid_view = spawn("rear_view", NULL, NULL); C->restarts_view++; host_event(C, "supervisor: rear_view died -> restarted"); }
        else if (p == C->pid_info) { start_info(); C->restarts_info++; host_event(C, "supervisor: infotainment died -> restarted"); }
        else if (p == C->pid_scr) {                         /* best effort: screen_view waits 1 s before exiting on an error */
            if (++C->restarts_scr <= 30) start_scr(); else { C->pid_scr = 0; host_event(C, "supervisor: screen_view keeps failing, Screen output stopped"); }
        }
        pthread_mutex_unlock(&m);
    }
    return 0;
}
