/* supervisor: starts the stack and keeps it alive, priority 50 (above every other component).
 *   supervisor [iso|mono] [info_init_ms] [host_ip]
 * - Starts gear_svc, cam_drv, rear_view (iso only) and infotainment at once (staged start: nothing waits for the head unit).
 * - A process that exits is restarted immediately (waitpid).
 * - A process that is alive but not working is found by an active probe: every 100 ms read one frame from /dev/rg_cam0 the way
 *   rear_view does; if a started probe has not finished after 300 ms (blocked) or the frame sequence has not advanced for 300 ms
 *   (hung, frozen), cam_drv gets SIGKILL and is restarted. Thresholds are design variables.
 * - Test hook: ctl->latch_cam = 1 keeps a dead cam_drv dead (models a fault code that blocks the camera until the next ignition).
 * Creates the shared control block. Events are also sent to the host viewer as text. */
#include "rg.h"
static ctl_t *C;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static const char *mode = "iso";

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
static void *monitor(void *a) {
    (void)a;
    for (;;) {
        sleep_ns(20000000LL);
        int64_t now = now_ns(), t = C->t_probe_start;
        pthread_mutex_lock(&m);
        if (C->pid_cam > 0) {
            int stall = (t && now - t > STALL_NS) || (now - C->t_progress > STALL_NS);
            if (stall && !C->kill_pending) {
                C->t_detect = now; C->kill_pending = 1; kill(C->pid_cam, SIGKILL); C->t_kill = now_ns();
                char e[200]; snprintf(e, sizeof(e), "supervisor: cam_drv unresponsive for %d ms -> SIGKILL", (int)((now - (t ? t : C->t_progress)) / 1000000)); host_event(C, e);
            }
        } else if (C->pid_cam <= 0 && !C->latch_cam) { start_cam(); host_event(C, "supervisor: latch released, cam_drv started"); }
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
    C->pid_gear = spawn("gear_svc", NULL, NULL);
    start_cam();
    if (!C->mono) C->pid_view = spawn("rear_view", NULL, NULL);
    start_info();
    pthread_t th; pthread_create(&th, NULL, probe, NULL); pthread_create(&th, NULL, monitor, NULL);
    host_event(C, C->mono ? "supervisor: stack up (MONO baseline: rear view inside infotainment)" : "supervisor: stack up (isolated: gear_svc, cam_drv, rear_view, infotainment)");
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
        pthread_mutex_unlock(&m);
    }
    return 0;
}
