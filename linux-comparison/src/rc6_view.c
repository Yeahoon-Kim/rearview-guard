/* rc6_view(우선순위 40): v5linux/rc5_view.c와 같은 논리(R 수신 -> 신선한 프레임 -> 호스트 UDP). 로그 변형 없음.
 * 사용: rc6_view sock|dev   (sock = L-user 데몬 소켓, 50 ms 수신 제한 / dev = L-kernel /dev/rccam0 read(), 제한 없음)
 * 다른 점(v5): 기어 R 유지 12 s, 호스트가 재부팅 뒤 보내는 R(t_sent=0)도 받는다(그때 gear를 ctl에 기록). */
#include "rc6.h"
typedef struct { int fd_cam, devmode, sock_out; struct sockaddr_in host;
    uint8_t buf[sizeof(frame_hdr_t) + FRAME_BYTES]; uint8_t pkt[sizeof(pkt_hdr_t) + FRAME_BYTES]; } V;
static int cam_open_sock(void) {
    int s = socket(AF_UNIX, SOCK_DGRAM, 0); if (s < 0) return -1;
    struct sockaddr_un a; memset(&a, 0, sizeof(a)); a.sun_family = AF_UNIX; strcpy(a.sun_path, CAM_SOCK);
    struct timeval tv = {0, 50000}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    struct sockaddr_un me; memset(&me, 0, sizeof(me)); me.sun_family = AF_UNIX;
    if (bind(s, (struct sockaddr *)&me, sizeof(sa_family_t)) < 0 || connect(s, (struct sockaddr *)&a, sizeof(a)) < 0) { close(s); return -1; }
    return s;
}
static int read_fresh(V *v, frame_hdr_t *out, int64_t give_up, uint32_t *stale) {
    while (now_ns() < give_up) {
        ssize_t r;
        if (v->devmode) {
            if (v->fd_cam < 0) v->fd_cam = open(CAM_DEV, O_RDONLY);
            if (v->fd_cam < 0) { sleep_ns(2000000); continue; }
            r = read(v->fd_cam, v->buf, FRAME_TOTAL);                 /* 막히면 여기서 막힌다(D 상태 가능) */
        } else {
            if (v->fd_cam < 0) v->fd_cam = cam_open_sock();
            if (v->fd_cam < 0) { sleep_ns(2000000); continue; }
            char q = 'r'; r = send(v->fd_cam, &q, 1, 0);
            if (r == 1) r = recv(v->fd_cam, v->buf, FRAME_TOTAL, 0);
        }
        if (r != (ssize_t)FRAME_TOTAL) { close(v->fd_cam); v->fd_cam = -1; sleep_ns(2000000); continue; }
        frame_hdr_t *fh = (frame_hdr_t *)v->buf;
        if (fh->magic != FMAGIC || fh->seq == 0 || now_ns() - fh->t_cap > FRESH_NS) { (*stale)++; sleep_ns(3000000); continue; }
        *out = *fh; return 0;
    }
    return -1;
}
static void send_frame(V *v, uint32_t rid, int first, int64_t t_rsent, int64_t t_recv, uint32_t stale, frame_hdr_t *fh) {
    pkt_hdr_t *ph = (pkt_hdr_t *)v->pkt;
    ph->magic = PMAGIC; ph->flags = first; ph->rid = rid; ph->seq = fh->seq; ph->t_cap = fh->t_cap;
    ph->t_rsent = t_rsent; ph->t_rrecv = t_recv; ph->stale_skipped = stale; ph->pad = 0;
    memcpy(v->pkt + sizeof(pkt_hdr_t), v->buf + sizeof(frame_hdr_t), FRAME_BYTES);
    ph->t_send = now_ns();
    sendto(v->sock_out, v->pkt, sizeof(pkt_hdr_t) + FRAME_BYTES, 0, (struct sockaddr *)&v->host, sizeof(v->host));
}
int main(int argc, char **argv) {
    rt_init(40);
    ctl6_t *c = map_ctl(0);
    V *v = calloc(1, sizeof(*v));
    v->fd_cam = -1; v->devmode = argc > 1 && !strcmp(argv[1], "dev");
    v->sock_out = socket(AF_INET, SOCK_DGRAM, 0);
    int sb = 1 << 20; setsockopt(v->sock_out, SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
    host_addr(&v->host, host_frame_port());
    int s = open_r_socket(); uint32_t last_id = 0;
    int pending = (c->gear_id && now_ns() < c->gear_until);   /* 다시 뜬 view: 기어가 아직 R이면 그 R을 처리 */
    rmsg_t pm; pm.magic = RMAGIC; pm.id = c->gear_id; pm.t_sent = c->gear_t_sent;
    for (;;) {
        rmsg_t m;
        if (pending) { m = pm; pending = 0; }
        else if (recvfrom(s, &m, sizeof(m), 0, NULL, NULL) != (ssize_t)sizeof(m) || m.magic != RMAGIC) continue;
        if (m.id == last_id) continue;
        last_id = m.id; int64_t t_recv = now_ns();
        if (m.t_sent == 0) { c->gear_t_sent = 0; c->gear_id = m.id; c->gear_until = t_recv + HOLD_NS; }   /* 호스트가 보낸 R: 이 부팅에서 기어 상태로 기록 */
        int64_t t_start = now_ns(), give_up = t_start + 10000000000LL;
        uint32_t sent = 0, last_seq = 0, stale = 0;
        for (;;) {
            if (sent >= STREAM_N && !(now_ns() < c->gear_until && c->gear_id == m.id)) break;
            if (sent < STREAM_N && now_ns() >= give_up) break;
            frame_hdr_t fh;
            if (read_fresh(v, &fh, sent == 0 ? give_up : now_ns() + 1000000000LL, &stale) != 0) { if (sent == 0) break; continue; }
            if (fh.seq == last_seq) { sleep_ns(3000000); continue; }
            send_frame(v, m.id, sent == 0, m.t_sent, t_recv, sent == 0 ? stale : 0, &fh);
            last_seq = fh.seq; sent++;
            sleep_ns(sent < STREAM_N ? 30000000LL : 25000000LL);
        }
    }
}
