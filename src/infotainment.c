/* infotainment: head-unit simulator, priority 10. Does UI-like work (10 ms bursts, a 120 ms burst about once a second).
 *   infotainment iso|mono <init_ms>
 * iso : just the head unit (the rear view is a separate process, rear_view).
 * mono: baseline model = the rear-view function lives INSIDE this process's main loop (gear event -> read camera -> show), the
 *       way the recall descriptions read. Same freshness filter as rear_view, but no separate process, no warning path.
 * Fault modes (sent by rg_ctl): SIGSTOP = frozen, SIGUSR1 = hang (CPU-hogging infinite loop), SIGKILL = crash (restarted by
 * the supervisor; init_ms models a slow head-unit start-up of the kind seen in recalls). */
#include "rg.h"
static volatile int hang;
static void on_usr1(int s) { (void)s; hang = 1; }
static void burn(int64_t ns) { int64_t end = now_ns() + ns; volatile double x = 1.0; while (now_ns() < end) for (int i = 0; i < 2000; i++) x = x * 1.0000001 + 0.5; }

/* mono-mode rear view (baseline logic): show 6 fresh frames per R */
static ctl_t *C;
static int fd_cam = -1, so;
static uint8_t buf[FRAME_TOTAL], pkt[sizeof(pkt_hdr_t) + FRAME_BYTES];
static uint32_t last_id;
static void mono_service(uint32_t rid, int64_t t_rsent) {
    if (rid == last_id) return;
    last_id = rid;
    int64_t t_recv = now_ns(), give_up = t_recv + 10000000000LL; uint32_t sent = 0, last_seq = 0, rej = 0;
    while (sent < 6 && now_ns() < give_up) {
        if (fd_cam < 0) fd_cam = open(CAM_DEV, O_RDONLY);
        if (fd_cam < 0) { sleep_ns(2000000); continue; }
        if (read(fd_cam, buf, FRAME_TOTAL) != (ssize_t)FRAME_TOTAL) { close(fd_cam); fd_cam = -1; sleep_ns(2000000); continue; }
        frame_hdr_t *fh = (frame_hdr_t *)buf; int uni = 0;
        if (fh->magic != FMAGIC || fh->seq == 0 || now_ns() - fh->t_cap > FRESH_NS || pix_csum(buf + sizeof(*fh), &uni) != fh->csum || uni) { rej++; sleep_ns(3000000); continue; }
        if (fh->seq == last_seq) { sleep_ns(3000000); continue; }
        pkt_hdr_t *ph = (pkt_hdr_t *)pkt; memset(ph, 0, sizeof(*ph));
        ph->magic = PMAGIC; ph->kind = K_FRAME; ph->flags = sent == 0; ph->rid = rid; ph->seq = fh->seq; ph->t_cap = fh->t_cap; ph->t_rsent = t_rsent; ph->t_rrecv = t_recv; ph->aux = rej;
        memcpy(pkt + sizeof(*ph), buf + sizeof(*fh), FRAME_BYTES);
        ph->t_send = now_ns();
        host_send(C, so, pkt, sizeof(*ph) + FRAME_BYTES);
        last_seq = fh->seq; sent++; if (sent < 6) sleep_ns(30000000);
    }
}
int main(int argc, char **argv) {
    int mono = argc > 1 && !strcmp(argv[1], "mono");
    int init_ms = argc > 2 ? atoi(argv[2]) : 0;
    set_rr(10);
    signal(SIGUSR1, on_usr1);
    C = map_ctl(0);
    sleep_ns((int64_t)init_ms * 1000000LL);              /* start-up work (maps, apps loading, ...) */
    int s = -1;
    if (mono) { s = sock_udp_bind_local(PORT_VIEW); so = socket(AF_INET, SOCK_DGRAM, 0); int sb = 262144; setsockopt(so, SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb)); }
    C->t_info_ready = now_ns(); C->info_ready = 1;
    if (mono && C->gear && C->gear_id) mono_service(C->gear_id, C->gear_t_sent);
    unsigned it = 0;
    for (;;) {
        if (hang) for (;;) { }
        burn(10000000LL);
        if (++it % 64 == 0) burn(120000000LL);
        if (mono) { gmsg_t m; while (recvfrom(s, &m, sizeof(m), MSG_DONTWAIT, NULL, NULL) == (ssize_t)sizeof(m)) if (m.magic == GMAGIC && m.gear == 'R') mono_service(m.id, m.t_sent); }
        sleep_ns(6000000LL);
    }
}
