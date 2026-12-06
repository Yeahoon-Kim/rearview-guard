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
 * picture / warning decisions depends on it.
 * Optional depth distance (RG_DEPTH): the same for the depth result of ai_depth (DEPTH_SHM): a second 56-byte record (magic DEPTHMAGIC) is
 * appended after the AI record and copied into the mailbox; its own age limit is DEPTH_STALE_NS (800 ms). See depth_overlay().
 * Control configuration RG_AI=inline (test C9b only; built as a separate binary rear_view_inline with -DRG_INLINE, the default
 * rear_view binary contains none of the RG_INLINE code): see the RG_INLINE block below. */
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
static void disp_put(uint32_t kind, uint32_t rid, uint32_t seq, uint32_t reason, int64_t t_cap, int64_t t_send, const uint8_t *pix, const ai_ovl_t *ov, const ai_ovl_t *dv) {
    if (!D) return;
    __atomic_fetch_add(&D->gen, 1, __ATOMIC_ACQ_REL);           /* odd: being written */
    D->kind = kind; D->rid = rid; D->seq = seq; D->reason = reason; D->t_cap = t_cap; D->t_send = t_send;
    if (pix) memcpy(D->pix, pix, FRAME_BYTES);
    if (ov) D->ai = *ov; else { memset(&D->ai, 0, sizeof(D->ai)); D->ai.state = AI_OFF; D->ai.cls = 0xFF; }
    if (dv) D->dep = *dv; else { memset(&D->dep, 0, sizeof(D->dep)); D->dep.state = AI_OFF; D->dep.cls = 0xFF; }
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
#ifndef RG_INLINE                                                /* inline: A is set by ai_inline_start() only */
    if (!A && now - a_try > 500000000LL) {
        a_try = now; int fd = shm_open(AI_SHM, O_RDONLY, 0);
        if (fd >= 0) { struct stat st; if (fstat(fd, &st) == 0 && st.st_size >= (off_t)sizeof(ai_shm_t)) { void *p = mmap(NULL, sizeof(ai_shm_t), PROT_READ, MAP_SHARED, fd, 0); if (p != MAP_FAILED) A = p; } close(fd); }
    }
#endif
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

/* Optional depth overlay (RG_DEPTH): same rules as ai_overlay() for the depth result in DEPTH_SHM (written by ai_depth), with the age limit
 * DEPTH_STALE_NS. A fresh result whose floor fit failed (state AI_NODIST from ai_depth) stays NO DISTANCE. */
static const depth_shm_t *P;
static int64_t p_try;
static void depth_overlay(int64_t now, ai_ovl_t *o) {
    memset(o, 0, sizeof(*o)); o->magic = DEPTHMAGIC; o->state = AI_OFF; o->cls = 0xFF;
    if (!P && now - p_try > 500000000LL) {
        p_try = now; int fd = shm_open(DEPTH_SHM, O_RDONLY, 0);
        if (fd >= 0) { struct stat st; if (fstat(fd, &st) == 0 && st.st_size >= (off_t)sizeof(depth_shm_t)) { void *p = mmap(NULL, sizeof(depth_shm_t), PROT_READ, MAP_SHARED, fd, 0); if (p != MAP_FAILED) P = p; } close(fd); }
    }
    if (!P || P->magic != DEPTHMAGIC) return;
    o->state = AI_NODIST;
    ai_ovl_t r; int ok = 0;
    for (int k = 0; k < 2 && !ok; k++) {
        uint32_t g = __atomic_load_n(&P->gen, __ATOMIC_ACQUIRE); if (g & 1) continue;
        memcpy(&r, (const void *)&P->r, sizeof(r)); __atomic_thread_fence(__ATOMIC_ACQUIRE);
        ok = __atomic_load_n(&P->gen, __ATOMIC_RELAXED) == g && g != 0;
    }
    if (!ok || r.magic != DEPTHMAGIC) return;
    int64_t tc = 0;
    for (int i = 0; i < 64; i++) if (sent[i].seq == r.ai_seq && sent[i].t_cap == r.ai_t_cap && r.ai_seq) { tc = sent[i].t_cap; break; }
    o->ai_seq = r.ai_seq; o->ai_t_cap = tc; o->ai_t_done = r.ai_t_done; o->n_det = r.n_det; o->infer_us = r.infer_us; o->score_pm = r.score_pm;
    if (r.state != AI_CLEAR && r.state != AI_OBST) return;   /* floor fit failed: NO DISTANCE */
    if (!tc || now - tc > DEPTH_STALE_NS || now < tc) return;
    o->state = r.state; o->cls = r.state == AI_OBST ? r.cls : 0xFF; o->dist_cm = r.state == AI_OBST ? r.dist_cm : 0;
    o->x1 = r.x1; o->y1 = r.y1; o->x2 = r.x2; o->y2 = r.y2;
}

#ifdef RG_INLINE
/* ---- Control configuration RG_AI=inline (test C9b, docs/architecture.md section 11) ----
 * The AI runs INSIDE rear_view: no ai_dist process, no SCHED_SPORADIC budget, no RLIMIT_AS. After a frame has been sent (the same
 * point at which the default configuration copies it for ai_dist), rear_view itself runs the same NanoDet detector and distance code
 * (src/ai_inline.cpp compiles src/ai_dist.cpp unchanged) on that frame, at most once per 100 ms (= AI_MIN_GAP_NS of ai_dist), in its
 * own main thread (priority 40). The result goes into AI_SHM (written by rear_view, same layout) and is shown through the same
 * ai_overlay() checks as in the default configuration. The model is loaded when rear_view starts, before its main loop.
 * Fault hooks (the same control-block fields as ai_dist: rg_test c9 / rg_ctl ai ...), polled once per main-loop iteration (every
 * 3 to 20 ms, like ai_dist polls them once per loop), so a fault is active at the time of R exactly as in C9:
 *   'c' crash: NULL write -> SIGSEGV kills rear_view (the supervisor restarts it as in the default configuration; no core file)
 *   's' spin: the main thread raises itself to SCHED_RR 45 and loops; stops itself after SPIN_SAFETY_NS (3 s, VM safety) by exiting
 *   'b' block: waits forever on a pipe nobody writes to   'm' (A-mem) is not supported inline (no memory cap) and is ignored. */
#include <sys/resource.h>
int rg_ai_inline_init(void);                                 /* src/ai_inline.cpp: load NanoDet + warm-up; 0 = ok */
void rg_ai_inline_detect(const uint8_t *gray, ai_ovl_t *r);  /* detector + nearest-obstacle distance, fills r (not ai_seq / ai_t_cap) */
#define AI_INLINE_GAP_NS 100000000LL
static ai_shm_t *S;
static int32_t last_fault;
static int64_t ai_last_run;
static void ai_inline_start(void) {
    struct rlimit rc = {0, 0}; setrlimit(RLIMIT_CORE, &rc);   /* a crash must not fill the small /data partition with core files */
    a_try = 0;
    int fd = shm_open(AI_SHM, O_RDWR | O_CREAT, 0644);
    if (fd < 0 || ftruncate(fd, sizeof(ai_shm_t)) < 0) { if (fd >= 0) close(fd); host_event(C, "rear_view (inline AI): cannot create /rg_ai, running without AI"); return; }
    void *p = mmap(NULL, sizeof(ai_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close(fd);
    if (p == MAP_FAILED) return;
    S = (ai_shm_t *)p; S->magic = 0; S->t_start = S->t_beat = now_ns(); S->t_ready = 0; S->fault = 0; S->mem_mb = 0; S->spin_prio = 0;
    last_fault = C->ai_fault_seq;
    if (rg_ai_inline_init()) { host_event(C, "rear_view (inline AI): cannot load the model, running without AI"); S = NULL; return; }
    S->t_ready = now_ns(); S->magic = AIMAGIC; A = S;
}
static void ai_inline_fault(int f) {
    S->fault = (uint32_t)f; S->t_fault = now_ns();
    if (f == 'c') { volatile int *p = NULL; *p = 1; }
    else if (f == 's') {
        struct sched_param sp; memset(&sp, 0, sizeof(sp)); sp.sched_priority = 45; pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
        int pol = 0; struct sched_param g; pthread_getschedparam(pthread_self(), &pol, &g); S->spin_prio = (uint32_t)g.sched_priority;
        volatile double x = 1.0; int64_t t0 = now_ns();
        for (;;) { for (int i = 0; i < 2000; i++) x = x * 1.0000001 + 0.5; if (now_ns() - t0 > SPIN_SAFETY_NS) _exit(99); }   /* test safety: 3 s */
    } else if (f == 'b') {
        int pfd[2]; if (pipe(pfd) == 0) { char c; for (;;) if (read(pfd[0], &c, 1) < 0 && errno != EINTR) break; }
        for (;;) sleep(1000);
    }
}
static void ai_inline_poll(int64_t now) {                    /* every main-loop iteration: heartbeat + fault hook */
    if (!S) return;
    S->t_beat = now;
    if (C->ai_fault_seq != last_fault) { last_fault = C->ai_fault_seq; ai_inline_fault(C->ai_fault); }
}
static void ai_inline_run(int64_t now, const uint8_t *pix, uint32_t seq, int64_t t_cap) {   /* after a frame was sent */
    if (!A || now - ai_last_run < AI_INLINE_GAP_NS) return;
    ai_last_run = now;
    ai_ovl_t r; memset(&r, 0, sizeof(r)); r.magic = AIMAGIC;
    rg_ai_inline_detect(pix, &r); r.ai_seq = seq; r.ai_t_cap = t_cap;
    __atomic_fetch_add(&S->gen, 1, __ATOMIC_ACQ_REL);
    S->r = r; S->n_results++;
    __atomic_fetch_add(&S->gen, 1, __ATOMIC_RELEASE);
}
#endif

static int so;
static uint8_t pkt[sizeof(pkt_hdr_t) + FRAME_BYTES + 2 * sizeof(ai_ovl_t)];   /* header, pixels, AI record, depth record */
static void send_state(int engaged, uint32_t rid, int64_t t_rsent, int64_t t_rrecv) {
    pkt_hdr_t h; memset(&h, 0, sizeof(h)); h.magic = PMAGIC; h.kind = K_STATE; h.rid = rid; h.t_rsent = t_rsent; h.t_rrecv = t_rrecv; h.aux = engaged; h.t_send = now_ns();
    host_send(C, so, &h, sizeof(h));
    disp_put(engaged ? D_ENGAGED : D_IDLE, rid, 0, 0, 0, h.t_send, NULL, NULL, NULL);
}

int main(void) {
    set_rr(40);
    C = map_ctl(0);
    so = socket(AF_INET, SOCK_DGRAM, 0);
    int sb = 262144; setsockopt(so, SOL_SOCKET, SO_SNDBUF, &sb, sizeof(sb));
    int se = sock_udp_bind_local(PORT_VIEW);
    D = map_disp();                                              /* optional Screen mailbox; NULL = run without it */
#ifdef RG_INLINE
    ai_inline_start();                                           /* C9b control: model loaded here, before the main loop */
#endif
    pthread_t th; pthread_create(&th, NULL, reader, NULL);
    int active = 0; uint32_t rid = 0, last_id = 0, last_seq = 0, rejected = 0; int first = 1;
    int64_t t_rsent = 0, t_rrecv = 0, last_good = 0, last_warn = 0, last_state = 0;
    for (;;) {
        fd_set rs; FD_ZERO(&rs); FD_SET(se, &rs); struct timeval tv = {0, active ? 3000 : 20000};
        if (select(se + 1, &rs, NULL, NULL, &tv) > 0) { gmsg_t m; recvfrom(se, &m, sizeof(m), 0, NULL, NULL); }   /* wake-up only; state is read from shm */
        int64_t now = now_ns();
#ifdef RG_INLINE
        ai_inline_poll(now);
#endif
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
            ai_ovl_t *dv = ov + 1; depth_overlay(now_ns(), dv);  /* optional depth overlay: non-blocking read of DEPTH_SHM */
            ph->t_send = now_ns();                               /* just before sendto */
            host_send(C, so, pkt, sizeof(pkt));
            { uint32_t i = sent_i++ % 64; sent[i].seq = seq; sent[i].t_cap = t_cap; }   /* own record of sent frames (AI result check) */
            disp_put(D_FRAME, rid, seq, 0, t_cap, ph->t_send, pkt + sizeof(pkt_hdr_t), ov, dv);   /* after the send: Screen / AI copy */
#ifdef RG_INLINE
            ai_inline_run(now, pkt + sizeof(pkt_hdr_t), seq, t_cap);   /* C9b control: the detector runs here, in rear_view's own thread */
#endif
            first = 0; last_good = now;
        } else if (now - last_good >= WARN_AFTER_NS && now - last_warn >= WARN_PERIOD_NS) {
            uint32_t reason = (t_got == 0 || now - t_got > 150000000LL) ? WR_NOCAM : (!cok ? WR_BAD : WR_STALE);
            pkt_hdr_t h; memset(&h, 0, sizeof(h)); h.magic = PMAGIC; h.kind = K_WARN; h.rid = rid; h.seq = seq; h.t_cap = t_cap;
            h.t_rsent = t_rsent; h.t_rrecv = t_rrecv; h.reason = reason; h.aux = (uint32_t)((now - last_good) / 1000000); h.t_send = now_ns();
            host_send(C, so, &h, sizeof(h));
            disp_put(D_WARN, rid, seq, reason, t_cap, h.t_send, NULL, NULL, NULL);
            last_warn = now;
        }
    }
}
