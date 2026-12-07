/* Second check (after C10 run 3): can a RUNNING-state kernel sample name a CPU outside the thread's runmask?
 * Cross-core wake-ups as in the stack: threads pinned to cores 0-1 are woken by messages / pulses from threads pinned to cores 2-3 and
 * vice versa. Every pinned thread checks SchedGetCpuNum() right after waking and repeatedly while it works (its own view of where it
 * executes); a priority-60 sampler reads state + last_cpu of all of them via procfs DCMD_PROC_TIDSTATUS every 0.5 ms (as rg_ctl cpus).
 * Usage: lastcpu_check2 [seconds]. Built with qcc -Vgcc_ntox86_64 -O1. */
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
#define NT 16
static volatile int stop;
static int tidv[NT]; static unsigned maskv[NT]; static int nt;
static unsigned long self_n[NT], self_bad[NT];
static pthread_mutex_t reg = PTHREAD_MUTEX_INITIALIZER;
static void pin(unsigned m) { struct { int s; unsigned r, i; } r = {1, m, m}; if (ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT, &r) == -1) perror("pin"); }
static void prio(int p) { struct sched_param sp = {0}; sp.sched_priority = p; pthread_setschedparam(pthread_self(), SCHED_RR, &sp); }
static int enroll(unsigned m, int p) { pin(m); prio(p); pthread_mutex_lock(&reg); int i = nt++; tidv[i] = gettid(); maskv[i] = m; pthread_mutex_unlock(&reg); return i; }
static inline void chk(int i) { unsigned c = SchedGetCpuNum(); self_n[i]++; if (!((1u << c) & maskv[i])) self_bad[i]++; }
static void work(int i, int n) { for (int k = 0; k < n; k++) { for (volatile int j = 0; j < 2000; j++) { } chk(i); } }
static int chid_s, chid_a;   /* receiving channels of a safety-core server and an AI-core server */
struct arg { unsigned m; int p, ch, peer; };
static void *server(void *a) {   /* MsgReceive (pulses and messages), work, reply */
    struct arg *g = a; int i = enroll(g->m, g->p); char b[64];
    while (!stop) { struct _pulse *pu = (void *)b; int rc = MsgReceive(g->ch, b, sizeof b, NULL); chk(i); work(i, 20); if (rc > 0) MsgReply(rc, 0, NULL, 0); (void)pu; }
    return NULL;
}
static void *client(void *a) {   /* sends to the server on the other cores: messages (blocking) and pulses */
    struct arg *g = a; int i = enroll(g->m, g->p);
    int coid = ConnectAttach(0, 0, g->peer, _NTO_SIDE_CHANNEL, 0); char b[16] = "x";
    for (unsigned long k = 0; !stop; k++) {
        if (k & 1) MsgSend(coid, b, sizeof b, NULL, 0); else MsgSendPulse(coid, g->p, 1, 0);
        chk(i); work(i, 10);
        struct timespec ts = {0, 100000 + (k % 7) * 50000}; nanosleep(&ts, NULL); chk(i);
    }
    return NULL;
}
static void *busy(void *a) { struct arg *g = a; int i = enroll(g->m, g->p); while (!stop) work(i, 200); return NULL; }
int main(int argc, char **argv) {
    int secs = argc > 1 ? atoi(argv[1]) : 60;
    char p[64]; snprintf(p, sizeof p, "/proc/%d/ctl", getpid()); int ext = open(p, O_RDONLY);
    chid_s = ChannelCreate(0); chid_a = ChannelCreate(0);
    static struct arg A[] = {
        {0x3, 30, 0, 0}, {0xc, 30, 0, 0},           /* servers: safety (chid_s), AI (chid_a) */
        {0xc, 29, 0, 0}, {0xc, 28, 0, 0},           /* AI-core clients -> safety server */
        {0x3, 29, 0, 0}, {0x3, 28, 0, 0},           /* safety-core clients -> AI server */
        {0x3, 10, 0, 0}, {0xc, 10, 0, 0}, {0xc, 11, 0, 0} };  /* background load */
    A[0].ch = chid_s; A[1].ch = chid_a; A[2].peer = A[3].peer = chid_s; A[4].peer = A[5].peer = chid_a;
    pthread_t t;
    pthread_create(&t, NULL, server, &A[0]); pthread_create(&t, NULL, server, &A[1]);
    for (int k = 2; k < 6; k++) pthread_create(&t, NULL, client, &A[k]);
    for (int k = 6; k < 9; k++) pthread_create(&t, NULL, busy, &A[k]);
    prio(60); sleep(1);
    unsigned long run_n = 0, run_bad = 0, all_n = 0, all_bad = 0, rb[NT] = {0};
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n); if (n.tv_sec - t0.tv_sec >= secs) break;
        for (int i = 0; i < nt; i++) {
            procfs_status st; memset(&st, 0, sizeof st); st.tid = tidv[i];
            if (devctl(ext, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL) != EOK || (int)st.tid != tidv[i]) continue;
            int bad = !((1u << st.last_cpu) & maskv[i]); all_n++; all_bad += bad;
            if (st.state == STATE_RUNNING) { run_n++; run_bad += bad; rb[i] += bad; }
        }
        struct timespec ts = {0, 500000}; nanosleep(&ts, NULL);
    }
    stop = 1;
    unsigned long sn = 0, sb = 0; for (int i = 0; i < nt; i++) { sn += self_n[i]; sb += self_bad[i]; }
    printf("seconds %d threads %d\n", secs, nt);
    printf("self checks (SchedGetCpuNum) %lu, outside own runmask: %lu\n", sn, sb);
    printf("kernel samples all states %lu, last_cpu outside runmask: %lu\n", all_n, all_bad);
    printf("kernel samples RUNNING %lu, last_cpu outside runmask: %lu\n", run_n, run_bad);
    for (int i = 0; i < nt; i++) printf("  thread %d tid %d mask 0x%x self %lu/%lu running-sample-outside %lu\n", i, tidv[i], maskv[i], self_bad[i], self_n[i], rb[i]);
    return 0;
}
