/* gear_svc: gear signal service, priority 48. Receives the gear lever input (UDP 127.0.0.1:7835), keeps the gear state in shared
 * memory (so a late or restarted rear_view can still see "gear is R"), and forwards an event to rear_view (UDP 127.0.0.1:7836). */
#include "rg.h"
int main(void) {
    set_rr(48);
    ctl_t *c = map_ctl(0);
    int s = sock_udp_bind_local(PORT_GEAR);
    int o = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in v; memset(&v, 0, sizeof(v)); v.sin_family = AF_INET; v.sin_port = htons(PORT_VIEW); v.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int hs = socket(AF_INET, SOCK_DGRAM, 0);
    for (;;) {
        gmsg_t m;
        if (recvfrom(s, &m, sizeof(m), 0, NULL, NULL) != (ssize_t)sizeof(m) || m.magic != GMAGIC) continue;
        c->gear_t_sent = m.t_sent; c->gear_id = m.id; c->gear = (m.gear == 'R');
        sendto(o, &m, sizeof(m), 0, (struct sockaddr *)&v, sizeof(v));
        pkt_hdr_t h; memset(&h, 0, sizeof(h)); h.magic = PMAGIC; h.kind = K_STATE; h.rid = m.id; h.t_rsent = m.t_sent; h.t_rrecv = now_ns(); h.aux = (m.gear == 'R'); h.t_send = h.t_rrecv;
        host_send(c, hs, &h, sizeof(h));   /* the display knows the gear state even if rear_view / infotainment are dead */
    }
}
