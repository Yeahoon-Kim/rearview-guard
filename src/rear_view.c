/* rear_view: shows only FRESH frames, priority 40. While the gear is R it forwards each new camera frame to the host display path
 * (UDP) if and only if  (a) it was captured <= FRESH_NS (200 ms) ago, (b) the sequence number advanced, (c) its content is valid
 * (checksum matches, not a uniform black/green frame). If no such frame has been sent for WARN_AFTER_NS (250 ms) it sends a
 * "camera fault" warning every 100 ms instead (reason: no camera / stale / bad content) and never falls back to an old frame.
 * A reader thread does the (possibly blocking) reads of /dev/rg_cam0, so a hung driver cannot stop the warning.
 * Gear state comes from shared memory (survives restarts) plus an event from gear_svc (UDP 7836) that wakes the loop.
 * Optional QNX Screen output: AFTER each send, the same frame / warning / state is copied into the display mailbox (DISP_SHM,
 * seqlock, see rg.h) for screen_view. This is a memcpy into shared memory that never blocks and is never read back; T_img (t_send)
 * is stamped before it and no decision above depends on it. If the mailbox cannot be created, rear_view runs without it.
 * Optional AI distance overlay (RG_AI): for each frame sent, a 56-byte overlay record (ai_ovl_t) is appended to the frame packet and
 * copied into the mailbox: nearest obstacle or "NO DISTANCE" (see ai_overlay()). Reading the AI result never waits and nothing in the
 * picture / warning decisions depends on it. */
#include "rg.h"

static ctl_t *C;
static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;
static volatile int want;
static struct { frame_hdr_t h; uint8_t pix[FRAME_BYTES]; int64_t t_got; int content_ok; uint32_t n; } lf;

static void *reader(void *arg) {
    (void)arg;
    int fd = -1; static uint8_t buf[FRAME_TOTAL];
    for (;;) {
        if (!want) { sleep_ns(5000000); continue; }
        if (fd < 0) { fd = open(CAM_DEV, O_RDONLY); if (fd < 0) { sleep_ns(10000000); continue; } }
        ssize_t r = read(fd, buf, FRAME_TOTAL);
        if (r != (ssize_t)FRAME_TOTAL) { close(fd); fd = -1; sleep_ns(10000000); continue; }
        frame_hdr_t *h = (frame_hdr_t *)buf; int uni = 0;
        int ok = h->magic == FMAGIC && h->seq != 0 && pix_csum(buf + sizeof(*h), &uni) == h->csum && !uni;
        pthread_mutex_lock(&lk);
        lf.h = *h; memcpy(lf.pix, buf + sizeof(*h), FRAME_BYTES); lf.t_got = now_ns(); lf.content_ok = ok; lf.n++;
        pthread_mutex_unlock(&lk);
        sleep_ns(8000000);
    }
    return NULL;
}

static disp_t *D;
static disp_t *map_disp(void) {
    int fd = shm_open(DISP_SHM, O_RDWR | O_CREAT, 0666); if (fd < 0) return NULL;
    if (ftruncate(fd, sizeof(disp_t)) < 0) { close(fd); return NULL; }
    void *p = mmap(NULL, sizeof(disp_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close(fd);
    return p == MAP_FAILED ? NULL : (disp_t *)p;
}
static void disp_put(uint32_t kind, uint32_t rid, uint32_t seq, uint32_t reason, int64_t t_cap, int64_t t_send, const uint8_t *pix, const ai_ovl_t *ov) {
    if (!D) return;
    __atomic_fetch_add(&D->gen, 1, __ATOMIC_ACQ_REL);           /* odd: being written */
    D->kind = kind; D->rid = rid; D->seq = seq; D->reason = reason; D->t_cap = t_cap; D->t_send = t_send;
    if (pix) memcpy(D->pix, pix, FRAME_BYTES);
    if (ov) D->ai = *ov; else { memset(&D->ai, 0, sizeof(D->ai)); D->ai.state = AI_OFF; D->ai.cls = 0xFF; }
    __atomic_fetch_add(&D->gen, 1, __ATOMIC_RELEASE);           /* even: consistent */
}

/* Optional AI distance overlay (see rg.h). AI_SHM is mapped READ-ONLY (opened lazily, retried every 0.5 s); one snapshot read takes at
 * most 2 tries and never waits. The result is accepted only if it refers to a frame this process sent (sequence number and capture time
 * both match its own record of the last 64 sent frames) and that frame was captured <= AI_STALE_NS ago; the age is computed from
 * rear_view's own record, not from a time the AI reports. Otherwise the overlay says AI_NODIST. */
static const ai_shm_t *A;
static int64_t a_try;
static struct { uint32_t seq; int64_t t_cap; } sent[64];
static uint32_t sent_i;
static void ai_overlay(int64_t now, ai_ovl_t *o) {
    memset(o, 0, sizeof(*o)); o->magic = AIMAGIC; o->state = AI_OFF; o->cls = 0xFF;
    if (!A && now - a_try > 500000000LL) {
        a_try = now; int fd = shm_open(AI_SHM, O_RDONLY, 0);
        if (fd >= 0) { struct stat st; if (fstat(fd, &st) == 0 && st.st_size >= (off_t)sizeof(ai_shm_t)) { void *p = mmap(NULL, sizeof(ai_shm_t), PROT_READ, MAP_SHARED, fd, 0); if (p != MAP_FAILED) A = p; } close(fd); }
    }
    if (!A || A->magic != AIMAGIC) return;
    o->state = AI_NODIST;
    ai_ovl_t r; int ok = 0;
    for (int k = 0; k < 2 && !ok; k++) {
        uint32_t g = __atomic_load_n(&A->gen, __ATOMIC_ACQUIRE); if (g & 1) continue;
        memcpy(&r, (const void *)&A->r, sizeof(r)); __atomic_thread_fence(__ATOMIC_ACQUIRE);
        ok = __atomic_load_n(&A->gen, __ATOMIC_RELAXED) == g && g != 0;
    }
    if (!ok || (r.state != AI_CLEAR && r.state != AI_OBST)) return;
    int64_t tc = 0;
    for (int i = 0; i < 64; i++) if (sent[i].seq == r.ai_seq && sent[i].t_cap == r.ai_t_cap && r.ai_seq) { tc = sent[i].t_cap; break; }
    o->ai_seq = r.ai_seq; o->ai_t_cap = tc; o->ai_t_done = r.ai_t_done; o->n_det = r.n_det; o->infer_us = r.infer_us;
    if (!tc || now - tc > AI_STALE_NS || now < tc) return;     /* not a frame we sent recently, or too old: NO DISTANCE */
    o->state = r.state; o->cls = r.state == AI_OBST ? r.cls : 0xFF; o->dist_cm = r.state == AI_OBST ? r.dist_cm : 0; o->score_pm = r.score_pm;
    o->x1 = r.x1; o->y1 = r.y1; o->x2 = r.x2; o->y2 = r.y2;
}

static int so;
static uint8_t pkt[sizeof(pkt_hdr_t) + FRAME_BYTES + sizeof(ai_ovl_t)];
static void send_state(int engaged, uint32_t rid, int64_t t_rsent, int64_t t_rrecv) {
    pkt_hdr_t h; memset(&h, 0, sizeof(h)); h.magic = PMAGIC; h.kind = K_STATE; h.rid = rid; h.t_rsent = t_rsent; h.t_rrecv = t_rrecv; h.aux = engaged; h.t_send = now_ns();
    host_send(C, so, &h, sizeof(h));
    disp_put(engaged ? D_ENGAGED : D_IDLE, rid, 0, 0, 0, h.t_send, NULL, NULL);
}

int main(void) {
    set_rr(40);
    C = map_ctl(0);
    so = socket(AF_INET, SOCK_DGRAM, 0);
    int sb = 262144; setsockopt(so, SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
    int se = sock_udp_bind_local(PORT_VIEW);
    D = map_disp();                                              /* optional Screen mailbox; NULL = run without it */
    pthread_t th; pthread_create(&th, NULL, reader, NULL);
    int active = 0; uint32_t rid = 0, last_id = 0, last_seq = 0, rejected = 0; int first = 1;
    int64_t t_rsent = 0, t_rrecv = 0, last_good = 0, last_warn = 0, last_state = 0;
    for (;;) {
        fd_set rs; FD_ZERO(&rs); FD_SET(se, &rs); struct timeval tv = {0, active ? 3000 : 20000};
        if (select(se + 1, &rs, NULL, NULL, &tv) > 0) { gmsg_t m; recvfrom(se, &m, sizeof(m), 0, NULL, NULL); }   /* wake-up only; state is read from shm */
        int64_t now = now_ns();
        uint32_t g = C->gear, id = C->gear_id;
        if (g && id && id != last_id) {                         /* new R (or restarted while already in R) */
            last_id = id; rid = id; active = 1; first = 1; last_seq = 0; rejected = 0;
            t_rsent = C->gear_t_sent; t_rrecv = now; last_good = now; last_warn = 0;
            pthread_mutex_lock(&lk); lf.t_got = 0; lf.h.seq = 0; lf.n = 0; pthread_mutex_unlock(&lk);   /* only frames read after R count */
            want = 1; send_state(1, rid, t_rsent, t_rrecv);
        } else if (!g && active) { active = 0; want = 0; send_state(0, rid, t_rsent, t_rrecv); }
        if (!active) { if (now - last_state > 500000000LL) { send_state(0, rid, 0, 0); last_state = now; } continue; }
        pthread_mutex_lock(&lk);
        int have_new = lf.h.seq != 0 && lf.h.seq != last_seq;
        int64_t t_got = lf.t_got; uint32_t seq = lf.h.seq; int64_t t_cap = lf.h.t_cap; int cok = lf.content_ok;
        int fresh = have_new && (now - t_cap <= FRESH_NS);
        int good = fresh && cok;
        if (good) memcpy(pkt + sizeof(pkt_hdr_t), lf.pix, FRAME_BYTES);
        pthread_mutex_unlock(&lk);
        if (have_new && !good) rejected++;
        if (have_new) last_seq = seq;                            /* examine each frame once */
        if (good) {
            pkt_hdr_t *ph = (pkt_hdr_t *)pkt; memset(ph, 0, sizeof(*ph));
            ph->magic = PMAGIC; ph->kind = K_FRAME; ph->flags = first ? F_FIRST : 0; ph->rid = rid; ph->seq = seq; ph->t_cap = t_cap;
            ph->t_rsent = t_rsent; ph->t_rrecv = t_rrecv; ph->aux = rejected; rejected = 0;
            ai_ovl_t *ov = (ai_ovl_t *)(pkt + sizeof(pkt_hdr_t) + FRAME_BYTES);
            ai_overlay(now_ns(), ov);                            /* optional AI overlay: non-blocking read of AI_SHM (see above) */
            ph->t_send = now_ns();                               /* just before sendto */
            host_send(C, so, pkt, sizeof(pkt));
            { uint32_t i = sent_i++ % 64; sent[i].seq = seq; sent[i].t_cap = t_cap; }   /* own record of sent frames (AI result check) */
            disp_put(D_FRAME, rid, seq, 0, t_cap, ph->t_send, pkt + sizeof(pkt_hdr_t), ov);   /* after the send: Screen / AI copy */
            first = 0; last_good = now;
        } else if (now - last_good >= WARN_AFTER_NS && now - last_warn >= WARN_PERIOD_NS) {
            uint32_t reason = (t_got == 0 || now - t_got > 150000000LL) ? WR_NOCAM : (!cok ? WR_BAD : WR_STALE);
            pkt_hdr_t h; memset(&h, 0, sizeof(h)); h.magic = PMAGIC; h.kind = K_WARN; h.rid = rid; h.seq = seq; h.t_cap = t_cap;
            h.t_rsent = t_rsent; h.t_rrecv = t_rrecv; h.reason = reason; h.aux = (uint32_t)((now - last_good) / 1000000); h.t_send = now_ns();
            host_send(C, so, &h, sizeof(h));
            disp_put(D_WARN, rid, seq, reason, t_cap, h.t_send, NULL, NULL);
            last_warn = now;
        }
    }
}
