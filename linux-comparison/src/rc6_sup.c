/* rc6_sup(우선순위 50): 감시기. 사용: rc6_sup user|kernel <hard 0|1>
 * 공통(QNX/v5와 같은 기준): 카메라 프로브 100 ms 주기, 마지막 "좋은" 프로브 후 300 ms가 지나면 정지 판정(stall). 좋은 프로브 = 읽기가 돌아왔고 프레임 나이 <= 200 ms.
 * 프로세스(view, cam)가 죽으면 즉시 재시작(waitpid).
 * user  : 정지 판정 -> cam에 SIGKILL -> 재시작(주 루프가 처리).
 * kernel: 정지 판정 -> (복구 스레드) view SIGKILL -> delete_module(rccam, O_NONBLOCK) -> finit_module -> view 재시작. 단계마다 제한 시간이 있고 실패하면 1 s 뒤 재시도.
 *         (드라이버 프로세스를 죽였다 살리는 것에 대응하는 Linux의 최선 수단: 모듈 재적재)
* hard=2: hard=1에 더해, 모듈 재적재(복구)가 실패하면 감시기가 즉시 재부팅(sysrq b). 추가 변형(Lk_hard2).
 * hard=1: /dev/watchdog(QEMU i6300esb)를 100 ms마다 먹이되 stall일 때는 먹이지 않는다(건강 연동 먹이). */
#include "rc6.h"
#include <sys/syscall.h>
static ctl6_t *c; static int kmode, hard, rule_seq; static uint32_t last_seq;   /* rule_seq=1: QNX와 같은 규칙(seq가 바뀌면 진행; 프레임 나이는 안 봄) */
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
static int wait_helper(int64_t timeout_ns) {   /* helper_pid의 종료를 주 루프가 기록할 때까지 기다림. 0=정상(상태0) */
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
