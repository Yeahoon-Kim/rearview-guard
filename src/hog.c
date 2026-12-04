/* hog: infotainment CPU-load simulator for test C7 (CPU budget cap with SCHED_SPORADIC). One busy thread per CPU.
 *   hog <A|B|C> [ms <= 3000]
 *   A = SCHED_RR priority 10 (normal infotainment priority, control)
 *   B = SCHED_RR priority 45, no cap (negative control: above rear_view 40, equal to cam_drv 45)
 *   C = SCHED_SPORADIC priority 45, budget 30 ms per 100 ms period, then priority 10 until replenished
 * Safety (B can starve everything below 45, including the network stack and ssh):
 *   1. every busy thread checks the clock and calls _exit after <= 3 s;
 *   2. the main thread sleeps at priority 55 (above the hog threads) and calls _exit at the same deadline;
 *   3. alarm() delivers SIGALRM (default action: kill the process) one second later;
 *   4. the test harness (rg_test, priority 60) sends SIGKILL at 3.3 s if the process is still there;
 *   5. the host script restarts the VM if it stops answering (scripts/c7.sh). */
#include "rg.h"
#include <sys/syspage.h>
static int64_t t_end;
static void *busy(void *a) {
    (void)a; volatile double x = 1.0;
    for (;;) { for (int i = 0; i < 2000; i++) x = x * 1.0000001 + 0.5; if (now_ns() >= t_end) _exit(0); }
    return NULL;
}
int main(int argc, char **argv) {
    char v = argc > 1 ? argv[1][0] : 'A';
    int ms = argc > 2 ? atoi(argv[2]) : HOG_MAX_MS; if (ms <= 0 || ms > HOG_MAX_MS) ms = HOG_MAX_MS;
    set_rr(55);
    alarm((unsigned)(ms / 1000 + 2));
    t_end = now_ns() + (int64_t)ms * 1000000LL;
    int ncpu = _syspage_ptr->num_cpu; if (ncpu < 1) ncpu = 1; if (ncpu > 16) ncpu = 16;
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setinheritsched(&at, PTHREAD_EXPLICIT_SCHED);
    struct sched_param sp; memset(&sp, 0, sizeof(sp));
    const char *pol;
    if (v == 'C') {
        pthread_attr_setschedpolicy(&at, SCHED_SPORADIC);
        sp.sched_priority = 45; sp.sched_ss_low_priority = 10; sp.sched_ss_max_repl = 5;
        sp.sched_ss_repl_period.tv_sec = 0; sp.sched_ss_repl_period.tv_nsec = 100000000L;   /* T = 100 ms */
        sp.sched_ss_init_budget.tv_sec = 0; sp.sched_ss_init_budget.tv_nsec = 30000000L;    /* C = 30 ms */
        pol = "SCHED_SPORADIC prio 45 budget 30ms/100ms low 10";
    } else {
        pthread_attr_setschedpolicy(&at, SCHED_RR); sp.sched_priority = v == 'B' ? 45 : 10;
        pol = v == 'B' ? "SCHED_RR prio 45 uncapped" : "SCHED_RR prio 10";
    }
    pthread_attr_setschedparam(&at, &sp);
    int made = 0, err = 0;
    for (int i = 0; i < ncpu; i++) { pthread_t th; int e = pthread_create(&th, &at, busy, NULL); if (e) err = e; else made++; }
    ctl_t *c = NULL; { int fd = shm_open(SHM_NAME, O_RDWR, 0666); if (fd >= 0) { c = mmap(NULL, sizeof(ctl_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close(fd); if (c == MAP_FAILED) c = NULL; } }
    if (c) c->t_hog_start = now_ns();
    printf("HOG variant=%c policy=\"%s\" cpus=%d threads=%d err=%d ms=%d\n", v, pol, ncpu, made, err, ms); fflush(stdout);
    while (now_ns() < t_end) sleep_ns(t_end - now_ns());
    _exit(made ? 0 : 3);
}
