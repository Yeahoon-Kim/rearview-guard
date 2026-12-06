/* Does a thread with runmask 0x3 ever run on CPU 2/3? Self-check while running (rdtscp aux + own last_cpu via procfs)
 * vs. what an external sampler sees for the blocked thread. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/states.h>
static int pfd; static volatile int stop;
static unsigned long run_n, run_bad, artifact, self_bad, self_n, aux_bad, ext_bad, ext_n;
static int own_cpu(void) { procfs_status st; memset(&st, 0, sizeof st); st.tid = gettid(); if (devctl(pfd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL)) return -1; return st.last_cpu; }
static unsigned aux(void) { unsigned lo, hi, a; __asm__ volatile("rdtscp" : "=a"(lo), "=d"(hi), "=c"(a)); return a; }
static void pin(unsigned m) { struct { int s; unsigned r, i; } r = {1, m, m}; if (ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT, &r) == -1) perror("pin"); }
static void prio(int p) { struct sched_param sp = {0}; sp.sched_priority = p; pthread_setschedparam(pthread_self(), SCHED_RR, &sp); }
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER; static int tok;
static void *safe(void *a) {
    int id = (int)(long)a; pin(0x3); prio(30 + id);
    unsigned a0 = aux();
    while (!stop) {
        struct timespec ts = {0, 300000 + id * 70000}; nanosleep(&ts, NULL);
        unsigned c1 = SchedGetCpuNum();
        int c = own_cpu();
        unsigned c2 = SchedGetCpuNum();
        self_n++; if (c >= 2) self_bad++;
        if (c1 >= 2 || c2 >= 2) aux_bad++;
        if (c >= 2 && c1 < 2 && c2 < 2) artifact++;
        pthread_mutex_lock(&mu); tok++; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu);
        for (volatile int i = 0; i < 20000 * (id + 1); i++) { }
    }
    return NULL;
}
static void *busy(void *a) { unsigned m = (unsigned)(long)a; if (m) pin(m); prio(m == 0xc ? 11 : 10); while (!stop) { for (volatile int i = 0; i < 100000; i++) { } } return NULL; }
int main(int argc, char **argv) {
    int secs = argc > 1 ? atoi(argv[1]) : 10;
    char p[64]; snprintf(p, sizeof p, "/proc/%d/ctl", getpid()); pfd = open(p, O_RDONLY);
    int ext = open(p, O_RDONLY);
    printf("aux of main: 0x%x\n", aux());
    pthread_t t;
    for (long i = 0; i < 4; i++) pthread_create(&t, NULL, safe, (void *)i);
    for (int i = 0; i < 2; i++) pthread_create(&t, NULL, busy, (void *)0xcL);
    for (int i = 0; i < 2; i++) pthread_create(&t, NULL, busy, (void *)0x3L);
    for (int i = 0; i < 2; i++) pthread_create(&t, NULL, busy, (void *)0L);
    prio(60);
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n); if (n.tv_sec - t0.tv_sec >= secs) break;
        for (int tid = 2; tid <= 5; tid++) { procfs_status st; memset(&st, 0, sizeof st); st.tid = tid; if (devctl(ext, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL) == EOK && (int)st.tid == tid) { ext_n++; if (st.last_cpu >= 2) ext_bad++; if (st.state == STATE_RUNNING) { run_n++; if (st.last_cpu >= 2) run_bad++; } } }
        struct timespec ts = {0, 2000000}; nanosleep(&ts, NULL);
    }
    stop = 1; printf("external RUNNING samples %lu, on cpu 2/3: %lu\n", run_n, run_bad);
    printf("self samples %lu, on cpu 2/3: %lu; SchedGetCpuNum on cpu 2/3: %lu; external samples %lu, on cpu 2/3: %lu\n", self_n, self_bad, aux_bad, ext_n, ext_bad, artifact);
    return 0;
}
