/* rg_ctl: small control tool for the demo and for fault injection (run it on the QNX target).
 *   rg_ctl gear R|D            gear lever
 *   rg_ctl info stop|cont|hang|crash   head-unit simulator faults (SIGSTOP / SIGCONT / endless loop / SIGKILL)
 *   rg_ctl cam crash|spin|block|freeze|black|corrupt|clear   camera-driver faults (see cam_drv.c)
 *   rg_ctl latch on|off        keep a dead cam_drv dead / release
 *   rg_ctl status | stop       print state / stop the whole stack */
#include "rg.h"
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: rg_ctl gear R|D | info stop|cont|hang|crash | cam crash|spin|block|freeze|black|corrupt|clear | latch on|off | status | stop\n"); return 2; }
    ctl_t *c = map_ctl(0); const char *a = argv[1], *b = argc > 2 ? argv[2] : "";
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
    else if (!strcmp(a, "stop")) { if (c->sup_plms) { int r = system("slay -9 -f plms >/dev/null 2>&1"); (void)r; } c->quit = 1; kill(c->pid_sup, SIGKILL); int ps[4] = {c->pid_gear, c->pid_cam, c->pid_view, c->pid_info}; for (int i = 0; i < 4; i++) if (ps[i] > 0) kill(ps[i], SIGKILL); }
    else return 2;
    return 0;
}
