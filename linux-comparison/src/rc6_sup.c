/* rc6_sup (priority 50): supervisor. Usage: rc6_sup user|kernel <hard 0|1>
 * Common (same criteria as QNX): camera probe every 100 ms; stall decision 300 ms after the last "good" probe. Good probe = the read returned and frame age <= 200 ms.
 * A process (view, cam) that dies is restarted at once (waitpid).
 * user  : stall decision -> SIGKILL cam -> restart (handled by the main loop).
 * kernel: stall decision -> (recovery thread) SIGKILL view -> delete_module(rccam, O_NONBLOCK) -> finit_module -> restart view. Each step has a time limit; on failure retry after 1 s.
 *         (Linux's best counterpart to killing and restarting a driver process: reloading the module)
* hard=2: as hard=1, plus an immediate reboot (sysrq b) by the supervisor if module reload (recovery) fails. Extra variant (Lk_hard2).
 * hard=1: feed /dev/watchdog (QEMU i6300esb) every 100 ms but not while stalled (health-linked feeding). */
#include "rc6.h"
#include <sys/syscall.h>
static ctl6_t *c; static int kmode, hard, rule_seq; static uint32_t last_seq;   /* rule_seq=1: same rule as QNX (progress = seq changed; frame age ignored) */
static pid_t pid_cam, pid_view; static volatile pid_t helper_pid; static volatile int helper_done, helper_status;
static volatile int64_t probe_start, probe_done; static volatile int recovering;
static pid_t start_child(const char *path, const char *arg) {
    pid_t p = fork();
    if (p == 0) { if (arg) execl(path, path, arg, (char *)NULL); else execl(path, path, (char *)NULL); _exit(127); }
    return p;
}
static void start_cam(void) { if (!kmode) { pid_cam = start_child("/bin/rc6_cam", NULL); c->pid_cam = pid_cam; } }
static void start_view(void) { pid_view = start_child("/bin/rc6_view", kmode ? "dev" : "sock"); c->pid_view = pid_view; }
static void *probe_thr(void *arg) {
    (void)arg; static __thread uint8_t buf[sizeof(frame_hdr_t) + FRAME_BYTES]; int us = -1;
    for (;;) {
        int64_t t0 = now_ns(); probe_start = t0; int ok = 0; ssize_t r = -1;
        if (kmode) {
            int fd = open(CAM_DEV, O_RDONLY);
            if (fd >= 0) { r = read(fd, buf, FRAME_TOTAL); close(fd); }
        } else {
            if (us < 0) {
                us = socket(AF_UNIX, SOCK_DGRAM, 0); struct sockaddr_un a; memset(&a, 0, sizeof(a)); a.sun_family = AF_UNIX; strcpy(a.sun_path, CAM_SOCK);
                struct timeval tv = {0, 100000}; setsockopt(us, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                struct sockaddr_un me; memset(&me, 0, sizeof(me)); me.sun_family = AF_UNIX;
                if (bind(us, (struct sockaddr *)&me, sizeof(sa_family_t)) < 0 || connect(us, (struct sockaddr *)&a, sizeof(a)) < 0) { close(us); us = -1; }
            }
            if (us >= 0) { char q = 'r'; r = send(us, &q, 1, 0); if (r == 1) r = recv(us, buf, FRAME_TOTAL, 0); if (r != (ssize_t)FRAME_TOTAL) { close(us); us = -1; } }
        }
        if (r == (ssize_t)FRAME_TOTAL) { frame_hdr_t *fh = (frame_hdr_t *)buf; if (fh->magic == FMAGIC) { if (rule_seq) { if (fh->seq != last_seq) ok = 1; last_seq = fh->seq; } else if (now_ns() - fh->t_cap <= FRESH_NS) ok = 1; } }
        int64_t t1 = now_ns(); probe_done = t1;
        if (ok) { c->last_good = t1; if (!c->t_ready) c->t_ready = t1; }
        int64_t nx = t0 + PROBE_PERIOD_NS; if (nx > t1) sleep_ns(nx - t1);
    }
    return NULL;
}
static int wait_helper(int64_t timeout_ns) {   /* wait until the main loop records the exit of helper_pid. 0 = normal (status 0) */
    int64_t end = now_ns() + timeout_ns;
    while (now_ns() < end) { if (helper_done) return helper_status == 0 ? 0 : 1; sleep_ns(2000000); }
    return -1;
}
static int run_helper(int op) {   /* op 0=delete_module, 1=finit_module */
    helper_done = 0; pid_t p = fork();
    if (p == 0) {
        if (op == 0) { long r = syscall(SYS_delete_module, "rccam", O_NONBLOCK); _exit(r == 0 ? 0 : 2); }
        int fd = open("/lib/rccam.ko", O_RDONLY); if (fd < 0) _exit(3);
        long r = syscall(SYS_finit_module, fd, "", 0); _exit(r == 0 ? 0 : 4);
    }
    helper_pid = p; return wait_helper(op == 0 ? 400000000LL : 400000000LL);
}
static void *recover_thr(void *arg) {
    (void)arg; int64_t t0 = now_ns();
    ev_send("RECOVER_BEGIN", "stall_age_ms=%lld", (long long)((t0 - c->last_good) / 1000000));
    int ok = 0, step = 0;
    pid_t v = pid_view;
    if (v > 0) { kill(v, SIGKILL); for (int i = 0; i < 75 && kill(v, 0) == 0; i++) { char p[64], st[256]; snprintf(p, sizeof(p), "/proc/%d/stat", v); FILE *f = fopen(p, "r"); int dead = 1; if (f) { if (fgets(st, sizeof(st), f)) { char *q = strrchr(st, ')'); if (q && (q[2] == 'Z')) dead = 1; else dead = 0; } fclose(f); } if (dead) break; sleep_ns(2000000); } }
    if (v > 0 && kill(v, 0) == 0) { char p[64], st[256], s = '?'; snprintf(p, sizeof(p), "/proc/%d/stat", v); FILE *f = fopen(p, "r"); if (f) { if (fgets(st, sizeof(st), f)) { char *q = strrchr(st, ')'); if (q) s = q[2]; } fclose(f); } if (s != 'Z') { step = 1; goto done; } }
    { int r = run_helper(0); if (r != 0) { step = 2; ev_send("RECOVER_STEP", "unload=%d", r); goto done; } }
    { int r = run_helper(1); if (r != 0) { step = 3; ev_send("RECOVER_STEP", "load=%d", r); goto done; } }
    ok = 1;
done:
    if (ok) c->reload_ok++; else c->reload_fail++;
    ev_send("RECOVER_END", "ok=%d failstep=%d dur_ms=%lld", ok, step, (long long)((now_ns() - t0) / 1000000));
    if (!ok && hard >= 2) { ev_send("SUPREBOOT", "sysrq-b"); int fd = open("/proc/sysrq-trigger", O_WRONLY); if (fd >= 0) { if (write(fd, "b", 1) < 0) {} } }
    recovering = 0; return NULL;
}
int main(int argc, char **argv) {
    kmode = argc > 1 && !strcmp(argv[1], "kernel"); hard = argc > 2 ? atoi(argv[2]) : 0;
    rule_seq = cmdline_int("rc.rule", 0) == 1;
    rt_init(50);
    c = map_ctl(1); c->pid_sup = getpid(); c->last_good = now_ns();
    int wd = -1;
    if (hard >= 1) { wd = open("/dev/watchdog", O_WRONLY); c->wd_open = wd >= 0; if (wd < 0) perror("open watchdog"); }
    start_cam(); start_view();
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 262144);
    int nprobe = 1; pthread_create(&th, &at, probe_thr, NULL); pthread_detach(th);
    ev_send("SUPSTART", "mode=%s hard=%d wd=%d", kmode ? "kernel" : "user", hard, wd >= 0);
    int64_t next_attempt = 0, next_feed = 0, start = now_ns(); int stalled_prev = 0;
    for (;;) {
        int st; pid_t p;
        while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
            if (p == helper_pid) { helper_status = (WIFEXITED(st) ? WEXITSTATUS(st) : 99); helper_done = 1; }
            else if (!kmode && p == pid_cam) { c->restarts_cam++; ev_send("RESTART", "what=cam"); start_cam(); }
            else if (p == pid_view) { c->restarts_view++; ev_send("RESTART", "what=view"); if (!recovering) start_view(); else pid_view = 0; }
        }
        int64_t now = now_ns(); c->sup_tick++;
        int stall = (now - start > 600000000LL) && (now - c->last_good > STALL_NS);
        if (stall && !stalled_prev) { c->stall_detects++; if (!c->t_first_detect) c->t_first_detect = now; ev_send("STALL", "age_ms=%lld", (long long)((now - c->last_good) / 1000000)); }
        stalled_prev = stall;
        if (probe_start > probe_done && now - probe_start > 500000000LL && nprobe < 8) { pthread_t t2; pthread_create(&t2, &at, probe_thr, NULL); pthread_detach(t2); nprobe++; probe_done = probe_start; }
        if (stall && now >= next_attempt && !recovering) {
            next_attempt = now + (kmode ? 1000000000LL : 300000000LL);
            if (!kmode) { if (pid_cam > 0) kill(pid_cam, SIGKILL); }
            else { recovering = 1; pthread_t t3; pthread_create(&t3, &at, recover_thr, NULL); pthread_detach(t3); }
        }
        if (!recovering && kmode && pid_view == 0) start_view();
        if (hard >= 1 && wd >= 0 && now >= next_feed) { next_feed = now + 100000000LL; if (!stall) { if (write(wd, "w", 1) < 0) {} } }
        sleep_ns(5000000);
    }
}
