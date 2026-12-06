/* dist_tx: sends the AI distance state as an 8-byte CAN-format message every 100 ms (optional, RG_AI / RG_DEPTH), priority 12.
 * It does not talk to ai_dist / ai_depth at all: it reads the display mailbox (DISP_SHM, read-only), where rear_view has put the two
 * overlays it decided for the last frame it sent (detection ai_ovl_t, depth ai_ovl_t), and combines them with rg_nearest() at send time,
 * which re-checks each source's age (detection <= AI_STALE_NS 500 ms, depth <= DEPTH_STALE_NS 800 ms; a stale source is dropped
 * independently). Nearest obstacle -> state 3; every configured source fresh and clear -> 2; otherwise NO DISTANCE (1); not in reverse: 0.
 * Layout: rg.h (CAN_ID_DIST); with RG_DEPTH=off the bytes are those of the earlier format.
 * Transport (RG_CAN):
 *   auto (default) = the virtual loopback CAN device RG_CAN_DEV (default /dev/can9/tx0, our libcan driver can_vloop) if it exists,
 *                    otherwise UDP: the same 8 bytes to 127.0.0.1:PORT_CAN (the stand-in "bus")
 *   udp            = always UDP
 * Every message is also copied to the host recorder (UDP 7830, kind K_CAN: 64-byte header + 8 bytes; flags 1 = sent on CAN, 2 = UDP). */
#include "rg.h"
#include <devctl.h>
#include <sys/can_dcmd.h>

int main(void) {
    set_rr(TX_PRIO);
    int n = open("/dev/null", O_RDWR); if (n >= 0) { dup2(n, 1); dup2(n, 2); }
    ctl_t *C = NULL;
    { int fd = shm_open(SHM_NAME, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(ctl_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) C = p; } }
    if (!C) { sleep_ns(1000000000LL); return 2; }
    const disp_t *D = NULL;
    for (int i = 0; i < 500 && !D; i++) { int fd = shm_open(DISP_SHM, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(disp_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) D = p; } if (!D) sleep_ns(10000000LL); }
    if (!D) { sleep_ns(1000000000LL); return 2; }
    const char *mode = getenv("RG_CAN") ? getenv("RG_CAN") : "auto";
    const char *dev = getenv("RG_CAN_DEV") ? getenv("RG_CAN_DEV") : "/dev/can9/tx0";
    int can = -1;
    if (strcmp(mode, "udp")) can = open(dev, O_RDWR);
    int su = socket(AF_INET, SOCK_DGRAM, 0), sh = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in bus; memset(&bus, 0, sizeof(bus)); bus.sin_family = AF_INET; bus.sin_port = htons(PORT_CAN); bus.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    { char e[200]; snprintf(e, sizeof(e), "dist_tx: distance message 0x%X every 100 ms on %s", CAN_ID_DIST, can >= 0 ? dev : "UDP 127.0.0.1:7837 (no CAN device)"); host_event(C, e); }
    uint8_t ctr = 0; int64_t next = now_ns();
    for (;;) {
        next += 100000000LL; struct timespec ts = {next / 1000000000LL, next % 1000000000LL};
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
        uint32_t kind = D_IDLE, rid = 0; ai_ovl_t ov, dv; memset(&ov, 0, sizeof(ov)); memset(&dv, 0, sizeof(dv)); int ok = 0;
        for (int k = 0; k < 3 && !ok; k++) {
            uint32_t g = __atomic_load_n(&D->gen, __ATOMIC_ACQUIRE); if (g & 1) { sleep_ns(200000); continue; }
            kind = D->kind; rid = D->rid; memcpy(&ov, (const void *)&D->ai, sizeof(ov)); memcpy(&dv, (const void *)&D->dep, sizeof(dv)); __atomic_thread_fence(__ATOMIC_ACQUIRE);
            ok = __atomic_load_n(&D->gen, __ATOMIC_RELAXED) == g;
        }
        int64_t now = now_ns();
        near_t nr; rg_nearest(ok ? &ov : NULL, ok ? &dv : NULL, now, &nr);
        uint8_t st;
        if (kind == D_IDLE) st = 0;
        else if (nr.state == AI_CLEAR || nr.state == AI_OBST) st = (uint8_t)nr.state;
        else st = AI_NODIST;                                       /* also: a torn read (ok = 0), or no AI configured at all */
        int64_t age = st >= AI_CLEAR ? now - nr.t_cap : -1;
        uint8_t b[8];
        uint16_t dcm = st == AI_OBST ? (uint16_t)(nr.dist_cm > 65534 ? 65534 : nr.dist_cm) : 0xFFFF;
        int srcd = st >= AI_CLEAR && nr.src == SRC_DEPTH, vru = st >= AI_CLEAR && nr.vru;
        b[0] = (uint8_t)((st & 3) | (srcd << 2) | (vru << 3) | ((ctr++ & 15) << 4)); b[1] = st == AI_OBST ? (uint8_t)nr.cls : 0xFF;
        b[2] = dcm & 0xFF; b[3] = dcm >> 8; b[4] = st >= AI_CLEAR ? nr.seq & 0xFF : 0; b[5] = st >= AI_CLEAR ? (nr.seq >> 8) & 0xFF : 0;
        b[6] = age < 0 ? 255 : (uint8_t)(age / 4000000 > 255 ? 255 : age / 4000000); b[7] = can_csum(b);
        int via = 2;
        if (can >= 0) {
            CAN_MSG m; memset(&m, 0, sizeof(m)); memcpy(m.dat, b, 8); m.len = 8; m.mid = CAN_ID_DIST;
            if (devctl(can, CAN_DEVCTL_TX_FRAME_RAW, &m, sizeof(m), NULL) == EOK) via = 1;
        }
        if (via == 2) sendto(su, b, 8, MSG_DONTWAIT, (struct sockaddr *)&bus, sizeof(bus));
        uint8_t pk[sizeof(pkt_hdr_t) + 8]; pkt_hdr_t *h = (pkt_hdr_t *)pk; memset(h, 0, sizeof(*h));
        /* host copy: t_cap = frame the sent distance is about; t_rsent / t_rrecv = capture time of the depth / detection result that this
         * message relied on (0 = not used), so the recorder can check each source's age on its own */
        h->magic = PMAGIC; h->kind = K_CAN; h->rid = rid; h->seq = st >= AI_CLEAR ? nr.seq : 0; h->t_cap = st >= AI_CLEAR ? nr.t_cap : 0; h->t_send = now;
        h->t_rsent = st == AI_OBST ? (nr.src == SRC_DEPTH ? nr.t_cap : 0) : st == AI_CLEAR ? nr.t_dep : 0;
        h->t_rrecv = st == AI_OBST ? (nr.src == SRC_DET ? nr.t_cap : 0) : st == AI_CLEAR ? nr.t_det : 0;
        h->flags = (uint32_t)via; h->reason = st; h->aux = st == AI_OBST ? nr.dist_cm : 0; h->pad = st == AI_OBST ? nr.cls : 0xFF;
        memcpy(pk + sizeof(*h), b, 8);
        host_send(C, sh, pk, sizeof(pk));
    }
}
