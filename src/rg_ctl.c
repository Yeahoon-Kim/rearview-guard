/* rg_ctl: small control tool for the demo and for fault injection (run it on the QNX target).
 *   rg_ctl gear R|D            gear lever
 *   rg_ctl info stop|cont|hang|crash   head-unit simulator faults (SIGSTOP / SIGCONT / endless loop / SIGKILL)
 *   rg_ctl cam crash|spin|block|freeze|black|corrupt|clear   camera-driver faults (see cam_drv.c)
 *   rg_ctl latch on|off        keep a dead cam_drv dead / release
 *   rg_ctl status | stop       print state / stop the whole stack
 *   rg_ctl ai crash|spin|block|mem   AI distance faults (test C9, see ai_dist.cpp)
 *   rg_ctl depth crash|spin|block|mem   depth distance faults (test C9c, see ai_depth.cpp)
 *   rg_ctl threads depth|ai|<pid> [samples=100] [interval_ms=10]   sample every thread's scheduling policy and priority from the kernel
 *                              (procfs DCMD_PROC_TIDSTATUS) at priority 60 with /proc/<pid>/ctl opened once, so the sampler is not delayed by
 *                              the threads it watches (pidin started per sample is: its exec needs lower-priority file-system servers);
 *                              prints per thread how often each (policy, priority) was seen. policy 4 = SCHED_SPORADIC, 2 = SCHED_RR.
 *   rg_ctl cpus [seconds=10] [interval_ms=20]   which CPU every thread of the stack ran on (C10-3 pinning check, see cpus() below)
 *   rg_ctl canrx [seconds=3] [dev=/dev/can9/rx0]   print the CAN-format distance messages read back from the virtual CAN device */
#include "rg.h"
#include <devctl.h>
#include <sys/can_dcmd.h>
#include <sys/procfs.h>
#include <dirent.h>
#include <sys/states.h>
/* rg_ctl cpus: which CPU each thread of the stack ran on (test C10-3). Every interval_ms, at priority 60, read every thread's last_cpu from the
 * kernel (procfs DCMD_PROC_TIDSTATUS) for every process whose program name is in AI_N (group "ai") or SAFE_N (group "safety"); /proc is
 * re-scanned every 200 ms so restarted processes are followed. Stops after <seconds> or on SIGTERM / SIGINT and then prints:
 *   CPUS ncpu= samples= interval_ms= seconds= safe_mask= ai_mask=
 *   CPURUN <group> threads_seen= samples= cpu0= cpu1= ... outside=   samples where the thread was RUNNING (executing at that instant), by CPU;
 *                                 outside = on a CPU outside the group's mask. This is the execution sample used for C10-3.
 *   CPUGRP <group> ...            the same over every sample whatever the thread state (informative). For a thread that is not running, the
 *                                 kernel's last_cpu can name a CPU the thread did not execute on: a test program pinned to cores 0-1 that asked
 *                                 the kernel for its CPU (SchedGetCpuNum) right before and after reading its own last_cpu never saw core 2-3,
 *                                 while last_cpu said core 2-3 about once per thousand reads (results/c10/lastcpu_check/).
 *   CPUTHR <name> pid= tid= group= cpu0= ... run0= ...   per thread (all samples / running samples)
 *   CPUVIOL ai_on_safety_cores= safety_on_ai_cores=  (running samples)   CPUVIOL_ALLSTATES ... (informative) */
static const char *AI_N[] = {"ai_dist", "ai_depth", NULL};
static const char *SAFE_N[] = {"supervisor", "gear_svc", "cam_drv", "rear_view", "rear_view_inline", "infotainment", "screen_view", "screen", "vncserv",
                               "plms", "dist_tx", "can_vloop", "hog", NULL};
static volatile sig_atomic_t stop_flag;
static void on_stop(int s) { (void)s; stop_flag = 1; }
static int in_list(const char *n, const char **l) { for (; *l; l++) if (!strcmp(n, *l)) return 1; return 0; }
static int exe_base(int pid, char *out, size_t n) {   /* program name of pid (basename of /proc/<pid>/exefile); 0 or -1 */
    char path[64], exe[256]; snprintf(path, sizeof(path), "/proc/%d/exefile", pid);
    int f = open(path, O_RDONLY); if (f < 0) return -1;
    ssize_t k = read(f, exe, sizeof(exe) - 1); close(f); if (k <= 0) return -1; exe[k] = 0;
    while (k > 0 && (exe[k - 1] == '\n' || exe[k - 1] == 0)) exe[--k] = 0;
    const char *bn = strrchr(exe, '/'); snprintf(out, n, "%.63s", bn ? bn + 1 : exe); return 0;
}
/* A forked child has its parent's program name until it calls exec (e.g. the supervisor's child that becomes ai_depth), so the name of a
 * process that starts others (LAUNCH_N) is read again before every sample and the samples go to the name it has at that moment. */
static const char *LAUNCH_N[] = {"supervisor", "plms", "screen_view", NULL};
static int cpus(double secs, int iv) {
    enum { MP = 64, MT = 512, MC = 8 };
    struct { int pid, fd, grp; char name[24]; } P[MP]; int np = 0;
    struct { int pid, tid, grp; char name[24]; unsigned c[MC], r[MC]; } T[MT]; int nt = 0;
    unsigned G[2][MC], GR[2][MC]; memset(G, 0, sizeof(G)); memset(GR, 0, sizeof(GR)); int ncpu = rg_ncpu(), me = getpid(); long ns = 0;
    if (iv < 1) iv = 1;
    signal(SIGTERM, on_stop); signal(SIGINT, on_stop);
    set_rr(60);
    int64_t t0 = now_ns(), until = t0 + (int64_t)(secs * 1e9), next_scan = 0;
    while (!stop_flag && now_ns() < until) {
        if (now_ns() >= next_scan) {
            next_scan = now_ns() + 200000000LL;
            DIR *d = opendir("/proc"); struct dirent *e;
            while (d && (e = readdir(d))) {
                int pid = atoi(e->d_name); if (pid <= 1 || pid == me) continue;
                int k; for (k = 0; k < np && P[k].pid != pid; k++) { }
                if (k < np || np >= MP) continue;
                char path[64], bn[64]; if (exe_base(pid, bn, sizeof(bn)) < 0) continue;
                int grp = in_list(bn, AI_N) ? 1 : in_list(bn, SAFE_N) ? 0 : -1; if (grp < 0) continue;
                snprintf(path, sizeof(path), "/proc/%d/ctl", pid); int fd = open(path, O_RDONLY);
                if (fd < 0) { snprintf(path, sizeof(path), "/proc/%d/as", pid); fd = open(path, O_RDONLY); }
                if (fd < 0) continue;
                P[np].pid = pid; P[np].fd = fd; P[np].grp = grp; snprintf(P[np].name, sizeof(P[np].name), "%.23s", bn); np++;
            }
            if (d) closedir(d);
        }
        for (int k = 0; k < np; k++) {
            int got = 0;
            if (in_list(P[k].name, LAUNCH_N)) {                   /* exec since the last look? then re-classify (other program: dropped) */
                char bn[64];
                if (exe_base(P[k].pid, bn, sizeof(bn)) == 0 && strncmp(bn, P[k].name, sizeof(P[k].name) - 1)) {
                    int grp = in_list(bn, AI_N) ? 1 : in_list(bn, SAFE_N) ? 0 : -1;
                    if (grp < 0) { close(P[k].fd); P[k] = P[--np]; k--; continue; }
                    P[k].grp = grp; snprintf(P[k].name, sizeof(P[k].name), "%.23s", bn);
                }
            }
            for (int tid = 1;;) {
                procfs_status st; memset(&st, 0, sizeof(st)); st.tid = tid;
                if (devctl(P[k].fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), NULL) != EOK) break;
                if ((int)st.pid != P[k].pid && st.pid) break;
                got = 1; int t = (int)st.tid, cpu = st.last_cpu < MC ? st.last_cpu : MC - 1, j;
                for (j = 0; j < nt && !(T[j].pid == P[k].pid && T[j].tid == t && !strcmp(T[j].name, P[k].name)); j++) { }
                if (j == nt && nt < MT) { T[nt].pid = P[k].pid; T[nt].tid = t; T[nt].grp = P[k].grp; memcpy(T[nt].name, P[k].name, sizeof(T[nt].name)); memset(T[nt].c, 0, sizeof(T[nt].c)); memset(T[nt].r, 0, sizeof(T[nt].r)); nt++; }
                int run = st.state == STATE_RUNNING;
                if (j < MT) { T[j].c[cpu]++; if (run) T[j].r[cpu]++; }
                G[P[k].grp][cpu]++; if (run) GR[P[k].grp][cpu]++;
                tid = t + 1;
            }
            if (!got) { close(P[k].fd); P[k] = P[--np]; k--; }    /* process gone (or pid reused): re-found by the next scan */
        }
        ns++;
        sleep_ns((int64_t)iv * 1000000LL);
    }
    unsigned mask[2] = {RG_SAFE_MASK, RG_AI_MASK}, out[2] = {0, 0}, outr[2] = {0, 0}; const char *gn[2] = {"safety", "ai"};
    printf("CPUS ncpu=%d samples=%ld interval_ms=%d seconds=%.1f pin=%s safe_mask=0x%x ai_mask=0x%x\n", ncpu, ns, iv, (now_ns() - t0) / 1e9,
           rg_pin_on() ? "on" : "off", RG_SAFE_MASK, RG_AI_MASK);
    for (int g = 0; g < 2; g++) {
        int th = 0; unsigned tot = 0, totr = 0; for (int j = 0; j < nt; j++) th += T[j].grp == g;
        for (int c = 0; c < MC; c++) { tot += G[g][c]; totr += GR[g][c]; if (!(mask[g] >> c & 1)) { out[g] += G[g][c]; outr[g] += GR[g][c]; } }
        printf("CPURUN %s threads_seen=%d samples=%u", gn[g], th, totr); for (int c = 0; c < ncpu && c < MC; c++) printf(" cpu%d=%u", c, GR[g][c]); printf(" outside=%u\n", outr[g]);
        printf("CPUGRP %s threads_seen=%d samples=%u", gn[g], th, tot); for (int c = 0; c < ncpu && c < MC; c++) printf(" cpu%d=%u", c, G[g][c]); printf(" outside=%u\n", out[g]);
    }
    for (int j = 0; j < nt; j++) {
        printf("CPUTHR %s pid=%d tid=%d group=%s", T[j].name, T[j].pid, T[j].tid, gn[T[j].grp]);
        for (int c = 0; c < ncpu && c < MC; c++) printf(" cpu%d=%u", c, T[j].c[c]);
        for (int c = 0; c < ncpu && c < MC; c++) printf(" run%d=%u", c, T[j].r[c]);
        printf("\n");
    }
    printf("CPUVIOL ai_on_safety_cores=%u safety_on_ai_cores=%u\n", outr[1], outr[0]);
    printf("CPUVIOL_ALLSTATES ai_on_safety_cores=%u safety_on_ai_cores=%u\n", out[1], out[0]);
    return 0;
}
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: rg_ctl gear R|D | info stop|cont|hang|crash | cam crash|spin|block|freeze|black|corrupt|clear | latch on|off | status | stop | ai|depth crash|spin|block|mem | threads depth|ai|<pid> [n] [ms] | cpus [s] [ms] | canrx [s]\n"); return 2; }
    if (!strcmp(argv[1], "cpus")) return cpus(argc > 2 ? atof(argv[2]) : 10.0, argc > 3 ? atoi(argv[3]) : 20);   /* needs no running stack */
    ctl_t *c = map_ctl(0); const char *a = argv[1], *b = argc > 2 ? argv[2] : ""; int r_ = 0; (void)r_;
    if (!strcmp(a, "gear")) { static uint32_t id; id = (uint32_t)(now_ns() / 1000000) | 1; gear_send(b[0] == 'R', b[0] == 'R' ? id : c->gear_id); }
    else if (!strcmp(a, "info")) {
        int sig = !strcmp(b, "stop") ? SIGSTOP : !strcmp(b, "cont") ? SIGCONT : !strcmp(b, "hang") ? SIGUSR1 : !strcmp(b, "crash") ? SIGKILL : 0;
        if (!sig || c->pid_info <= 0) { fprintf(stderr, "bad arg or infotainment not running\n"); return 1; }
        kill(c->pid_info, sig);
    } else if (!strcmp(a, "cam")) {
        static const struct { const char *n; char k; } t[] = {{"crash", 'c'}, {"spin", 's'}, {"block", 'b'}, {"freeze", 'f'}, {"black", 'k'}, {"corrupt", 'x'}, {"clear", '0'}};
        for (unsigned i = 0; i < sizeof(t) / sizeof(t[0]); i++) if (!strcmp(b, t[i].n)) { int r = cam_fault_write(t[i].k); if (r < 0) { fprintf(stderr, "cam device not available\n"); return 1; } return 0; }
        fprintf(stderr, "unknown cam fault\n"); return 2;
    } else if (!strcmp(a, "latch")) c->latch_cam = !strcmp(b, "on");
    else if (!strcmp(a, "status")) printf("mode=%s gear=%u pids sup=%d gear_svc=%d cam=%d view=%d info=%d restarts cam=%d view=%d info=%d latch=%d restart=%s host=%s\n", c->mono ? "mono" : "iso", c->gear, c->pid_sup, c->pid_gear, c->pid_cam, c->pid_view, c->pid_info, c->restarts_cam, c->restarts_view, c->restarts_info, c->latch_cam, c->sup_plms ? "plms" : "builtin", c->host_ip);
    else if (!strcmp(a, "stop")) { if (c->sup_plms) { int r = system("slay -9 -f plms >/dev/null 2>&1"); (void)r; } c->quit = 1; kill(c->pid_sup, SIGKILL); int ps[8] = {c->pid_gear, c->pid_cam, c->pid_view, c->pid_info, c->pid_ai, c->pid_tx, c->pid_scr, c->pid_depth}; for (int i = 0; i < 8; i++) if (ps[i] > 0) kill(ps[i], SIGKILL); r_ = system("slay -9 -f can_vloop >/dev/null 2>&1"); }
    else if (!strcmp(a, "threads")) {
        int pid = !strcmp(b, "depth") ? c->pid_depth : !strcmp(b, "ai") ? c->pid_ai : atoi(b);
        int ns = argc > 3 ? atoi(argv[3]) : 100, iv = argc > 4 ? atoi(argv[4]) : 10;
        if (pid <= 0) { fprintf(stderr, "no such process (%s)\n", b); return 1; }
        set_rr(60);
        char path[64]; snprintf(path, sizeof(path), "/proc/%d/ctl", pid); int fd = open(path, O_RDONLY);
        if (fd < 0) { snprintf(path, sizeof(path), "/proc/%d/as", pid); fd = open(path, O_RDONLY); }
        if (fd < 0) { fprintf(stderr, "cannot open /proc/%d: %s\n", pid, strerror(errno)); return 1; }
        enum { MT = 16, MK = 8 }; int tids[MT] = {0}, nt = 0, key[MT][MK], cnt[MT][MK], nk[MT] = {0};
        for (int i = 0; i < ns; i++) {
            for (int tid = 1;;) {
                procfs_status st; memset(&st, 0, sizeof(st)); st.tid = tid;
                if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), NULL) != EOK) break;
                int t = (int)st.tid, k = st.policy * 1000 + st.priority, j;
                for (j = 0; j < nt && tids[j] != t; j++) { }
                if (j == nt && nt < MT) tids[nt++] = t;
                if (j < MT) { int q; for (q = 0; q < nk[j] && key[j][q] != k; q++) { } if (q == nk[j] && q < MK) { key[j][q] = k; cnt[j][q] = 0; nk[j]++; } if (q < MK) cnt[j][q]++; }
                tid = t + 1;
            }
            sleep_ns((int64_t)iv * 1000000LL);
        }
        printf("threads of pid %d, %d samples every %d ms at priority 60 (policy 4 = SCHED_SPORADIC):", pid, ns, iv);
        for (int j = 0; j < nt; j++) { printf("\n  tid %d:", tids[j]); for (int q = 0; q < nk[j]; q++) printf(" policy %d prio %d x%d", key[j][q] / 1000, key[j][q] % 1000, cnt[j][q]); }
        printf("\n");
    }
    else if (!strcmp(a, "depth")) {
        char k = !strcmp(b, "crash") ? 'c' : !strcmp(b, "spin") ? 's' : !strcmp(b, "block") ? 'b' : !strcmp(b, "mem") ? 'm' : 0;
        if (!k) { fprintf(stderr, "unknown depth fault\n"); return 2; }
        c->depth_fault = k; __sync_synchronize(); c->depth_fault_seq++;
    }
    else if (!strcmp(a, "ai")) {
        char k = !strcmp(b, "crash") ? 'c' : !strcmp(b, "spin") ? 's' : !strcmp(b, "block") ? 'b' : !strcmp(b, "mem") ? 'm' : 0;
        if (!k) { fprintf(stderr, "unknown ai fault\n"); return 2; }
        c->ai_fault = k; __sync_synchronize(); c->ai_fault_seq++;
    } else if (!strcmp(a, "canrx")) {
        double secs = argc > 2 ? atof(argv[2]) : 3.0; const char *dev = argc > 3 ? argv[3] : "/dev/can9/rx0";
        int fd = open(dev, O_RDWR); if (fd < 0) { fprintf(stderr, "cannot open %s: %s\n", dev, strerror(errno)); return 1; }
        int64_t until = now_ns() + (int64_t)(secs * 1e9); int n = 0;
        while (now_ns() < until) {
            CAN_MSG m; memset(&m, 0, sizeof(m));
            if (devctl(fd, CAN_DEVCTL_RX_FRAME_RAW_NOBLOCK, &m, sizeof(m), NULL) == EOK) {
                n++; printf("%s id=0x%03X len=%u ts_ms=%u data", dev, m.mid, m.len, m.ext.timestamp);
                for (int i = 0; i < m.len && i < 8; i++) printf(" %02X", m.dat[i]);
                int st = m.dat[0] & 3; unsigned d = m.dat[2] | (m.dat[3] << 8);
                printf("  -> state=%s src=%s person_animal=%u cls=%u%s dist=%s%.2f m frame_lo=%u age=%u ms csum=%s\n", st == 0 ? "inactive" : st == 1 ? "NO_DISTANCE" : st == 2 ? "clear" : "obstacle",
                       (m.dat[0] & 4) ? "depth" : "detection", (m.dat[0] >> 3) & 1u, m.dat[1], m.dat[1] == DCLS_WALL ? "(WALL)" : m.dat[1] == DCLS_OBST ? "(OBSTACLE)" : "",
                       d == 0xFFFF ? "none " : "", d == 0xFFFF ? 0.0 : d / 100.0, m.dat[4] | (m.dat[5] << 8), m.dat[6] * 4u, can_csum(m.dat) == m.dat[7] ? "ok" : "BAD");
            } else sleep_ns(20000000LL);
        }
        printf("canrx: %d frames in %.1f s\n", n, secs);
    }
    else return 2;
    return 0;
}
