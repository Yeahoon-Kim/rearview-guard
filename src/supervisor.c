/* supervisor: starts the stack and keeps it alive, priority 50 (above every other component).
 * Optional AI obstacle distance (RG_AI=auto|on|off, see check_ai()): ai_dist (priority 11, SCHED_SPORADIC budget, RLIMIT_AS, no core),
 * the virtual CAN device can_vloop and dist_tx are started last, only in the isolated configuration, and restarted when they exit.
 * Optional depth distance (RG_DEPTH=auto|on|off, see check_depth()): ai_depth (priority 11 SCHED_SPORADIC, RLIMIT_AS, no core; it applies
 * the budget to each of its compute threads itself), started after ai_dist; dist_tx / can_vloop are started if either AI runs.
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
 *   "builtin" = the supervisor restarts cam_drv itself (waitpid); this is how the bench, C4 and C7 tables were measured.
 * CPU pinning (test C10, RG_PIN=auto|off, see rg.h): with >= 4 CPUs the supervisor first pins itself (runmask and inherit mask) to cores 0-1,
 * so every process it starts (and PLMS / screen_view start) inherits them; ai_dist and ai_depth are pinned to cores 2-3 before exec. */
#include "rg.h"
#include <sys/resource.h>
static ctl_t *C;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static const char *mode = "iso";
static int plms;
static int pin;                             /* C10 CPU pinning active (RG_PIN, >= 4 CPUs, see rg.h) */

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
        /* C10 pinning: PLMS worker threads otherwise use all CPUs; "-w 2 -C rgsafe,rgsafe" puts its 2 workers in the safety cluster
         * (startup cluster from scripts/vm.sh). The runmask of the processes it spawns is not settable this way (cam_drv pins itself). */
        if (pin) execl(BASE "plms", "plms", "-i", PLMS_NAME, "-p", "50r", "-w", "2", "-C", "rgsafe,rgsafe", "-D", "repair=RESTART,restart_wait_time=0,max_tries=1000000",
              "-s", "cam_drv", BASE "rg_plms.cfg", (char *)NULL);
        else execl(BASE "plms", "plms", "-i", PLMS_NAME, "-p", "50r", "-D", "repair=RESTART,restart_wait_time=0,max_tries=1000000",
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
/* Optional AI distance (environment RG_AI, see rg.h): auto (default) = start ai_dist and dist_tx if ai_dist and the model files copied
 * by `make deploy` are on the target, otherwise say so and run without; on = missing files are an error; off = never. Only in the
 * isolated configuration. ai_dist gets, before exec: SCHED_SPORADIC priority AI_PRIO with a budget, RLIMIT_AS (RG_AI_MEM_MB) and
 * RLIMIT_CORE 0 (a crash must not fill the small /data partition with a core file). It is restarted when it exits (not when it exits
 * with status 3 = model cannot be loaded) and killed when its heartbeat stops for AI_WD_NS. dist_tx runs at priority TX_PRIO. */
/* RG_AI=inline (control configuration of test C9b only, never the default): no ai_dist; rear_view_inline (rear_view with the same
 * detector linked in, see rear_view.c RG_INLINE) is started and restarted instead of rear_view; dist_tx and the CAN device as usual.
 * Missing files are an error. C->ai_mode = 2 tells the test harness. */
static int ai_mode = 1;                     /* 0 off, 1 auto, 2 on, 3 inline */
static const char *view_bin = "rear_view";
static const ai_shm_t *AS;
static int64_t t_ai_spawn;
static int ai_ok(void) {
    return access(ai_mode == 3 ? BASE "rear_view_inline" : BASE "ai_dist", X_OK) == 0 && access(BASE "dist_tx", X_OK) == 0 &&
           access(BASE "ai/nanodet-plus-m_416.param", R_OK) == 0 && access(BASE "ai/nanodet-plus-m_416.bin", R_OK) == 0;
}
static void check_ai(void) {   /* before anything is started */
    const char *e = getenv("RG_AI");
    ai_mode = !e || !*e || !strcmp(e, "auto") ? 1 : !strcmp(e, "off") ? 0 : !strcmp(e, "on") ? 2 : !strcmp(e, "inline") ? 3 : 1;
    shm_unlink(AI_SHM);                                     /* no result from an earlier run may survive into this one */
    if (ai_mode == 3 && !strcmp(mode, "iso")) {
        if (ai_ok()) { view_bin = "rear_view_inline"; return; }
        fprintf(stderr, "supervisor: ERROR RG_AI=inline needs " BASE "rear_view_inline, dist_tx and the model files in " BASE "ai/ (make build deploy with the AI)\n");
        host_event(C, "supervisor: ERROR RG_AI=inline files missing on the target"); exit(3);
    }
    if (ai_mode == 3) ai_mode = 0;
    if (!ai_mode || ai_ok()) return;
    fprintf(stderr, "supervisor: %s AI distance not available: " BASE "ai_dist, dist_tx or the model files in " BASE "ai/ are missing. "
                    "Run `make deploy` (copies the model from ~/dl, see docs/install.md) or set RG_AI=off.%s\n",
            ai_mode == 2 ? "ERROR" : "NOTE", ai_mode == 2 ? "" : " Continuing without AI distance.");
    host_event(C, ai_mode == 2 ? "supervisor: ERROR AI distance files missing on the target (RG_AI=on)" : "supervisor: AI distance not available, continuing without it");
    if (ai_mode == 2) exit(3);
    ai_mode = 0;
}
static void start_ai(void) {
    pid_t p = fork();
    if (p == 0) {
        const char *mb = getenv("RG_AI_MEM_MB"); rlim_t lim = (rlim_t)(mb && atoi(mb) > 0 ? atoi(mb) : AI_MEM_MB) << 20;
        struct rlimit rl = {lim, lim}; setrlimit(RLIMIT_AS, &rl);
        struct rlimit rc = {0, 0}; setrlimit(RLIMIT_CORE, &rc);
        struct sched_param sp; memset(&sp, 0, sizeof(sp));
        const char *b = getenv("RG_AI_BUDGET_MS"), *T = getenv("RG_AI_PERIOD_MS");
        int64_t bn = (int64_t)(b ? atoi(b) : AI_BUDGET_MS) * 1000000LL, Tn = (int64_t)(T ? atoi(T) : AI_PERIOD_MS) * 1000000LL;
        sp.sched_priority = AI_PRIO; sp.sched_ss_low_priority = AI_LOW_PRIO; sp.sched_ss_max_repl = 5;
        sp.sched_ss_repl_period.tv_sec = Tn / 1000000000LL; sp.sched_ss_repl_period.tv_nsec = Tn % 1000000000LL;
        sp.sched_ss_init_budget.tv_sec = bn / 1000000000LL; sp.sched_ss_init_budget.tv_nsec = bn % 1000000000LL;
        sched_setscheduler(0, SCHED_SPORADIC, &sp);
        if (pin) rg_runmask(RG_AI_MASK, RG_AI_MASK, NULL, NULL);   /* C10: AI cores; inherited by every thread it creates */
        execl(BASE "ai_dist", "ai_dist", (char *)NULL); _exit(127);
    }
    C->pid_ai = p; t_ai_spawn = now_ns();
}
/* Optional depth distance (environment RG_DEPTH, see rg.h): auto (default) = start ai_depth if it and the model (DEPTH_DIR, copied by
 * `make deploy` into the RAM file system, so it is gone after a VM reboot until the next deploy) are on the target, otherwise say so and run
 * without; on = missing files are an error; off = never. Isolated configuration only. Before exec: SCHED_SPORADIC DEPTH_PRIO with a budget,
 * RLIMIT_AS (RG_DEPTH_MEM_MB), RLIMIT_CORE 0. Restarted when it exits (not on exit status 3 = model cannot be loaded), killed when its
 * heartbeat stops for AI_WD_NS. */
static int depth_mode = 1;                  /* 0 off, 1 auto, 2 on */
static const depth_shm_t *PS;
static int64_t t_depth_spawn;
static int depth_ok(void) {
    char pp[160], bp[160]; snprintf(pp, sizeof(pp), DEPTH_DIR "/" DEPTH_MODEL ".param"); snprintf(bp, sizeof(bp), DEPTH_DIR "/" DEPTH_MODEL ".bin");
    return access(BASE "ai_depth", X_OK) == 0 && access(BASE "dist_tx", X_OK) == 0 && access(pp, R_OK) == 0 && access(bp, R_OK) == 0;
}
static void check_depth(void) {   /* before anything is started */
    const char *e = getenv("RG_DEPTH");
    depth_mode = !e || !*e || !strcmp(e, "auto") ? 1 : !strcmp(e, "off") ? 0 : !strcmp(e, "on") ? 2 : 1;
    shm_unlink(DEPTH_SHM);                                  /* no result from an earlier run may survive into this one */
    if (!depth_mode || depth_ok()) return;
    fprintf(stderr, "supervisor: %s depth distance not available: " BASE "ai_depth, dist_tx or the model " DEPTH_DIR "/" DEPTH_MODEL ".param/.bin "
                    "are missing (the model lives in the RAM file system and is gone after a VM reboot). Run `make deploy` (copies it from ~/cnnqnx "
                    "or ~/dl, see docs/install.md) or set RG_DEPTH=off.%s\n",
            depth_mode == 2 ? "ERROR" : "NOTE", depth_mode == 2 ? "" : " Continuing without depth distance.");
    host_event(C, depth_mode == 2 ? "supervisor: ERROR depth distance files missing on the target (RG_DEPTH=on)" : "supervisor: depth distance not available, continuing without it");
    if (depth_mode == 2) exit(3);
    depth_mode = 0;
}
static void start_depth(void) {
    pid_t p = fork();
    if (p == 0) {
        const char *mb = getenv("RG_DEPTH_MEM_MB"); rlim_t lim = (rlim_t)(mb && atoi(mb) > 0 ? atoi(mb) : DEPTH_MEM_MB) << 20;
        struct rlimit rl = {lim, lim}; setrlimit(RLIMIT_AS, &rl);
        struct rlimit rc = {0, 0}; setrlimit(RLIMIT_CORE, &rc);
        struct sched_param sp; memset(&sp, 0, sizeof(sp));
        const char *b = getenv("RG_DEPTH_BUDGET_MS"), *T = getenv("RG_DEPTH_PERIOD_MS");
        int64_t bn = (int64_t)(b ? atoi(b) : DEPTH_BUDGET_MS) * 1000000LL, Tn = (int64_t)(T ? atoi(T) : DEPTH_PERIOD_MS) * 1000000LL;
        sp.sched_priority = DEPTH_PRIO; sp.sched_ss_low_priority = DEPTH_LOW_PRIO; sp.sched_ss_max_repl = 5;
        sp.sched_ss_repl_period.tv_sec = Tn / 1000000000LL; sp.sched_ss_repl_period.tv_nsec = Tn % 1000000000LL;
        sp.sched_ss_init_budget.tv_sec = bn / 1000000000LL; sp.sched_ss_init_budget.tv_nsec = bn % 1000000000LL;
        sched_setscheduler(0, SCHED_SPORADIC, &sp);
        if (pin) rg_runmask(RG_AI_MASK, RG_AI_MASK, NULL, NULL);   /* C10: AI cores; inherited by the OpenMP workers */
        execl(BASE "ai_depth", "ai_depth", (char *)NULL); _exit(127);
    }
    C->pid_depth = p; t_depth_spawn = now_ns();
}
static int can_mode = 1;                    /* RG_CAN: 1 auto (virtual CAN device can_vloop if present, else UDP), 0 udp */
static void start_can(void) {               /* virtual loopback CAN (libcan); dist_tx falls back to UDP if the device does not appear */
    const char *e = getenv("RG_CAN"); can_mode = !(e && !strcmp(e, "udp"));
    if (!can_mode || access(BASE "can_vloop", X_OK) < 0) return;
    pid_t p = fork();
    if (p == 0) { set_rr(TX_PRIO); int n = open("/dev/null", O_RDWR); if (n >= 0) { dup2(n, 1); dup2(n, 2); } execl(BASE "can_vloop", "can_vloop", "9", (char *)NULL); _exit(127); }
    for (int i = 0; i < 100 && access("/dev/can9/tx0", F_OK) < 0; i++) sleep_ns(10000000LL);   /* up to 1 s */
}
static void start_tx(void) {
    pid_t p = fork();
    if (p == 0) { set_rr(TX_PRIO); execl(BASE "dist_tx", "dist_tx", (char *)NULL); _exit(127); }
    C->pid_tx = p;
}
static void ai_watchdog(int64_t now) {   /* called from monitor() with the lock held */
    if (!ai_mode || C->pid_ai <= 0) return;
    if (!AS) { int fd = shm_open(AI_SHM, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(ai_shm_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) AS = p; } }
    int64_t beat = AS && AS->t_beat > t_ai_spawn ? AS->t_beat : t_ai_spawn;
    if (now - beat > AI_WD_NS && now - C->t_ai_kill > AI_WD_NS) {
        kill(C->pid_ai, SIGKILL); C->t_ai_kill = now; host_event(C, "supervisor: ai_dist silent for 5 s -> SIGKILL (restart)");
    }
}
static void depth_watchdog(int64_t now) {   /* called from monitor() with the lock held */
    if (!depth_mode || C->pid_depth <= 0) return;
    if (!PS) { int fd = shm_open(DEPTH_SHM, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(depth_shm_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) PS = p; } }
    int64_t beat = PS && PS->t_beat > t_depth_spawn ? PS->t_beat : t_depth_spawn;
    if (now - beat > AI_WD_NS && now - C->t_depth_kill > AI_WD_NS) {
        kill(C->pid_depth, SIGKILL); C->t_depth_kill = now; host_event(C, "supervisor: ai_depth silent for 5 s -> SIGKILL (restart)");
    }
}
static void *monitor(void *a) {
    (void)a; int last_gen = 0;
    for (;;) {
        sleep_ns(20000000LL);
        int64_t now = now_ns(), t = C->t_probe_start;
        pthread_mutex_lock(&m);
        ai_watchdog(now);
        depth_watchdog(now);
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
    pin = rg_pin_on();                                     /* before anything is started: every child inherits the safety cores */
    if (pin && rg_runmask(RG_SAFE_MASK, RG_SAFE_MASK, NULL, NULL) < 0) { 
        fprintf(stderr, "supervisor: ERROR CPU pinning: runmask 0x%x refused (%s). QNX accepts only CPU clusters defined at boot: start the VM with "
                        "`RG_VCPUS=4 make vm-start` (boot image with clusters 0x3 / 0xc), or set RG_PIN=off\n", RG_SAFE_MASK, strerror(errno));
        exit(3); }
    C = map_ctl(1); memset((void *)C, 0, sizeof(*C));
    C->mono = !strcmp(mode, "mono"); C->info_init_ms = argc > 2 ? atoi(argv[2]) : 0;
    snprintf(C->host_ip, sizeof(C->host_ip), "%s", argc > 3 ? argv[3] : DEFAULT_HOST_IP);
    C->pid_sup = getpid(); C->t_sup_start = now_ns();
    plms = !(argc > 4 && !strcmp(argv[4], "builtin")); C->sup_plms = plms;   /* default: PLMS restarts cam_drv */
    if (plms) check_plms();
    check_screen();
    check_ai();
    check_depth();
    C->pid_gear = spawn("gear_svc", NULL, NULL);
    if (plms) start_plms(); else start_cam();
    if (!C->mono) C->pid_view = spawn(view_bin, NULL, NULL);
    start_info();
    if (scr_mode && !C->mono) start_scr();                 /* last, and only in the isolated configuration */
    if (C->mono) ai_mode = depth_mode = 0;
    if (ai_mode == 3) depth_mode = 0;                      /* control test C9b: detection only */
    C->ai_mode = ai_mode == 3 ? 2 : ai_mode ? 1 : 0;
    C->depth_mode = depth_mode ? 1 : 0;
    if (ai_mode == 3) { start_can(); start_tx(); }          /* inline: the AI is inside rear_view_inline, no ai_dist */
    else {
        if (ai_mode) start_ai();
        if (depth_mode) start_depth();
        if (ai_mode || depth_mode) { start_can(); start_tx(); }
    }
    pthread_t th; pthread_create(&th, NULL, probe, NULL); pthread_create(&th, NULL, monitor, NULL);
    host_event(C, C->mono ? "supervisor: stack up (MONO baseline: rear view inside infotainment)" : "supervisor: stack up (isolated: gear_svc, cam_drv, rear_view, infotainment)");
    if (C->pid_scr > 0) host_event(C, "supervisor: QNX Screen output on (screen_view, priority 12, view via vncserv TCP 5900)");
    if (C->ai_mode == 2) host_event(C, "supervisor: CONTROL CONFIGURATION RG_AI=inline: AI inside rear_view (rear_view_inline, no separate process, no budget)");
    else if (C->ai_mode) host_event(C, "supervisor: AI distance on (ai_dist priority 11 SCHED_SPORADIC + RLIMIT_AS, dist_tx priority 12)");
    if (C->depth_mode) host_event(C, "supervisor: depth distance on (ai_depth priority 11 SCHED_SPORADIC on every compute thread + RLIMIT_AS)");
    { char e[200];
      if (pin) snprintf(e, sizeof(e), "supervisor: CPU pinning on (%d CPUs): safety path cores 0-1 (mask 0x%x), ai_dist / ai_depth cores 2-3 (mask 0x%x)", rg_ncpu(), RG_SAFE_MASK, RG_AI_MASK);
      else snprintf(e, sizeof(e), "supervisor: CPU pinning off (%d CPUs, RG_PIN=%s)", rg_ncpu(), getenv("RG_PIN") ? getenv("RG_PIN") : "auto");
      host_event(C, e); fprintf(stderr, "%s\n", e); }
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
        else if (p == C->pid_view) { C->pid_view = spawn(view_bin, NULL, NULL); C->restarts_view++; host_event(C, "supervisor: rear_view died -> restarted"); }
        else if (p == C->pid_info) { start_info(); C->restarts_info++; host_event(C, "supervisor: infotainment died -> restarted"); }
        else if (p == C->pid_scr) {                         /* best effort: screen_view waits 1 s before exiting on an error */
            if (++C->restarts_scr <= 30) start_scr(); else { C->pid_scr = 0; host_event(C, "supervisor: screen_view keeps failing, Screen output stopped"); }
        } else if (p == C->pid_ai) {                        /* AI: restart at once, except "model cannot be loaded" (exit 3) */
            C->restarts_ai++;
            if (WIFEXITED(st) && WEXITSTATUS(st) == 3) { C->pid_ai = 0; host_event(C, "supervisor: ai_dist cannot load the model, AI distance stopped"); }
            else start_ai();
        } else if (p == C->pid_depth) {                     /* depth: restart at once, except "model cannot be loaded" (exit 3) */
            C->restarts_depth++;
            if (WIFEXITED(st) && WEXITSTATUS(st) == 3) { C->pid_depth = 0; host_event(C, "supervisor: ai_depth cannot load the model, depth distance stopped"); }
            else start_depth();
        } else if (p == C->pid_tx) { C->restarts_tx++; if (C->restarts_tx <= 30) start_tx(); else C->pid_tx = 0; }
        pthread_mutex_unlock(&m);
    }
    return 0;
}
