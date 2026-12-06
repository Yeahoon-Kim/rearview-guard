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
 *   rg_ctl canrx [seconds=3] [dev=/dev/can9/rx0]   print the CAN-format distance messages read back from the virtual CAN device */
#include "rg.h"
#include <devctl.h>
#include <sys/can_dcmd.h>
#include <sys/procfs.h>
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: rg_ctl gear R|D | info stop|cont|hang|crash | cam crash|spin|block|freeze|black|corrupt|clear | latch on|off | status | stop | ai|depth crash|spin|block|mem | threads depth|ai|<pid> [n] [ms] | canrx [s]\n"); return 2; }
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
