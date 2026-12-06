/* rg.h - shared definitions for Rearview Guard (QNX 8.0, x86_64 or aarch64).
 * Process map and priorities (SCHED_RR):
 *   supervisor 50 | gear_svc 48 | cam_drv 45 | rear_view 40 | screen_view 12 (optional QNX Screen output) | dist_tx 12 and ai_dist 11 SCHED_SPORADIC
 *   (optional AI distance, RG_AI) | ai_depth 11 SCHED_SPORADIC on every compute thread (optional depth distance, RG_DEPTH) | infotainment 10
 *   | rg_test 60 (test harness only)
 * Time base: CLOCK_MONOTONIC of the QNX guest, everywhere. */
#ifndef RG_H
#define RG_H
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>

#define BASE "/data/home/root/rg/"       /* where `make deploy` puts the binaries on the target */
#define CAM_DEV "/dev/rg_cam0"            /* camera driver resource manager path */
#define SHM_NAME "/rg_ctl"                /* shared control block (pids, gear state, latch, counters) */
#define W 256
#define H 192
#define FRAME_BYTES (W * H)
#define FRAME_PERIOD_NS 33333333LL        /* 30 fps synthetic camera */
#define FRESH_NS 200000000LL              /* design variable: a frame is "fresh" if captured <= 200 ms ago */
#define WARN_AFTER_NS 250000000LL         /* design variable: no fresh frame for this long while in R -> warning */
#define WARN_PERIOD_NS 100000000LL        /* warning repeat period */
#define PROBE_PERIOD_NS 100000000LL       /* supervisor probe period (100 ms) */
#define STALL_NS 300000000LL              /* supervisor stall decision (300 ms) */
#define SPIN_SAFETY_NS 3000000000LL       /* test-only safety: a spinning cam_drv exits by itself after 3 s */
#define HOG_MAX_MS 3000                   /* C7 test-only safety: the CPU-load process (hog) never runs longer than 3 s */
#define PLMS_NAME "rg_plms"               /* C8: our PLMS instance mounts at /dev/rg_plms (does not touch any other PLMS) */
/* ports: 7830-range only. Host-facing UDP: 7830 (frames/warnings/events). Host viewer HTTP: 7831 (TCP, host side). */
#define PORT_HOST 7830
#define PORT_GEAR 7835                    /* 127.0.0.1: gear lever input (rg_ctl / test harness -> gear_svc) */
#define PORT_VIEW 7836                    /* 127.0.0.1: gear event (gear_svc -> rear_view / infotainment in mono mode) */
#define DEFAULT_HOST_IP "192.168.122.1"   /* host address as seen from the QNX VM (libvirt default network) */
#define FMAGIC 0x46524d45u
#define PMAGIC 0x52475031u
#define GMAGIC 0x47454152u

/* camera frame as read from /dev/rg_cam0: 32-byte header + 8-bit grayscale pixels */
typedef struct { uint32_t magic, seq; int64_t t_cap; uint32_t w, h, csum, pad; } frame_hdr_t;
#define FRAME_TOTAL (sizeof(frame_hdr_t) + FRAME_BYTES)
/* gear lever message (UDP): gear 'R' or 'D' */
typedef struct { uint32_t magic, id; int64_t t_sent; uint32_t gear, pad; } gmsg_t;
/* packet to the host viewer: 64-byte header (python struct '<4I4q4I') + optional pixels.
 * kind 1 = video frame, 2 = camera warning (no pixels), 3 = state (no pixels), 4 = event text (header + text) */
typedef struct { uint32_t magic, kind, rid, seq; int64_t t_cap, t_rsent, t_rrecv, t_send; uint32_t flags, reason, aux, pad; } pkt_hdr_t;
#define K_FRAME 1
#define K_WARN 2
#define K_STATE 3
#define K_EVENT 4
#define F_FIRST 1                         /* flags: first frame of this R */
/* warning reasons */
#define WR_NOCAM 1                        /* camera driver gives nothing (dead, blocked, no device) */
#define WR_STALE 2                        /* frames arrive but are old or not advancing (frozen) */
#define WR_BAD 3                          /* frames fresh but content invalid (checksum / uniform) */

typedef struct {
    volatile int32_t pid_sup, pid_gear, pid_cam, pid_view, pid_info;
    volatile int32_t restarts_cam, restarts_view, restarts_info, restarts_gear;
    volatile int32_t mono, info_init_ms, quit, latch_cam, info_ready;
    volatile int64_t t_sup_start, t_info_ready;
    volatile uint32_t gear, gear_id;      /* gear: 0 = not R, 1 = R (state survives restarts of gear_svc / rear_view) */
    volatile int64_t gear_t_sent;
    /* supervisor bookkeeping (read by test harness) */
    volatile int64_t t_probe_start, t_progress, t_detect, t_kill, t_death, t_respawn, t_probe_ok, t_fault, t_cam_ready;
    volatile int32_t cam_gen, kill_pending;
    volatile int32_t pid_cam_self, sup_plms;   /* cam_drv writes its own pid (needed when PLMS, not the supervisor, starts it); 1 = PLMS restarts cam_drv (C8) */
    volatile int64_t t_hog_start;             /* C7 load process: time its busy threads were created */
    volatile int32_t pid_cam_parent;          /* parent of the running cam_drv (evidence of who started it: plms or supervisor) */
    volatile int32_t pid_scr, restarts_scr;   /* optional QNX Screen output process (screen_view), 0 = not running */
    char host_ip[32];
    /* optional AI distance (RG_AI): ai_dist and dist_tx, see below. ai_dist maps this block READ-ONLY. */
    volatile int32_t pid_ai, restarts_ai, pid_tx, restarts_tx, ai_mode;   /* ai_mode: 0 off, 1 on */
    volatile int32_t ai_fault, ai_fault_seq;  /* C9 test hook: rg_test sets ai_fault ('c' crash,'s' spin,'b' block,'m' mem) then bumps ai_fault_seq */
    volatile int64_t t_ai_kill;               /* supervisor watchdog: last time it killed a silent ai_dist */
    /* optional depth distance (RG_DEPTH): ai_depth, see below. ai_depth maps this block READ-ONLY. */
    volatile int32_t pid_depth, restarts_depth, depth_mode;   /* depth_mode: 0 off, 1 on */
    volatile int32_t depth_fault, depth_fault_seq;             /* C9c test hook, same scheme as ai_fault / ai_fault_seq */
    volatile int64_t t_depth_kill;            /* supervisor watchdog: last time it killed a silent ai_depth */
} ctl_t;

/* Display mailbox for the optional QNX Screen output (screen_view). rear_view copies what it has ALREADY sent on the display path
 * (UDP, after t_send was stamped and sendto returned) into this shared memory; screen_view (low priority, separate process) reads it
 * and draws it into a Screen window. Seqlock: gen is odd while rear_view writes; the reader retries. rear_view never waits for the
 * reader, never reads anything back, and does not link libscreen, so the Screen path cannot delay or change the rear-view decisions. */
#define DISP_SHM "/rg_disp"
#define D_IDLE 0                          /* kind: not in R */
#define D_FRAME 1                         /* kind: a fresh valid frame was sent (pix holds it) */
#define D_WARN 2                          /* kind: a camera warning was sent (reason) */
#define D_ENGAGED 3                       /* kind: gear R engaged, no picture sent yet */

/* ---- Optional AI distance (RG_AI=auto|on|off; test C9) ----
 * ai_dist (priority 11, SCHED_SPORADIC budget, RLIMIT_AS, lower than every safety-path process) reads the frame copy in the display
 * mailbox (DISP_SHM, the same one-way copy screen_view uses; rear_view never waits for it), runs NanoDet, converts the bottom-centre of
 * each box to a ground distance (pinhole camera over a flat ground plane), and publishes the nearest obstacle in AI_SHM (seqlock).
 * rear_view reads AI_SHM read-only and without waiting (at most 2 tries, a torn read counts as "no result") when it sends a frame, checks
 * that the result refers to a frame IT sent (sequence number AND capture time from its own record), and attaches an overlay record
 * (ai_ovl_t) to the frame packet and the display mailbox: distance only if that frame was captured <= AI_STALE_NS ago, otherwise
 * "NO DISTANCE". dist_tx (priority 12) sends the same state as an 8-byte CAN-format message every 100 ms. */
#define AI_SHM "/rg_ai"
#define AIMAGIC 0x41494431u
#define AI_STALE_NS 500000000LL           /* pre-registered (C9-3): a result about a frame older than 500 ms is never shown as a distance */
#define AI_WD_NS 5000000000LL             /* supervisor: ai_dist alive but no heartbeat for 5 s -> SIGKILL (restart) */
#define AI_PRIO 11                        /* SCHED_SPORADIC high priority (<= 12, below every safety-path process) */
#define AI_LOW_PRIO 5                     /* priority after the budget is used up, until replenished */
#define AI_BUDGET_MS 40                   /* SCHED_SPORADIC budget per period (defaults; env RG_AI_BUDGET_MS / RG_AI_PERIOD_MS) */
#define AI_PERIOD_MS 100
#define AI_MEM_MB 256                     /* RLIMIT_AS of ai_dist (env RG_AI_MEM_MB): A-mem cannot take more than this */
#define TX_PRIO 12
#define AI_OFF 0                          /* overlay state: AI not configured / not running at all (nothing is drawn) */
#define AI_NODIST 1                       /* AI configured, but no result about a frame <= 500 ms old: "NO DISTANCE" */
#define AI_CLEAR 2                        /* fresh result, nothing detected on the ground */
#define AI_OBST 3                         /* fresh result, nearest obstacle: cls, dist_cm, box */
#define DIST_RED_CM 100                   /* colour band: < 1.0 m red, < 2.0 m amber, otherwise green */
#define DIST_AMBER_CM 200
typedef struct {                          /* 56 bytes, python struct '<6I4h2q2I' (host/viewer.py) */
    uint32_t magic, state, cls, dist_cm, ai_seq, score_pm;   /* cls: COCO class 0..79; ai_seq: camera frame the AI looked at */
    int16_t x1, y1, x2, y2;               /* box of the nearest obstacle, camera pixels (256x192) */
    int64_t ai_t_cap, ai_t_done;          /* capture time of that frame (verified by rear_view), time the AI finished */
    uint32_t n_det, infer_us;
} ai_ovl_t;
typedef struct {                          /* AI_SHM, written by ai_dist only */
    volatile uint32_t gen, magic;         /* seqlock: gen odd while writing */
    volatile int64_t t_beat, t_start, t_ready, t_fault;   /* heartbeat (main loop), process start, model loaded, fault hook taken */
    volatile uint32_t n_results, mem_mb, fault, spin_prio; /* results published; MB held by the A-mem fault; fault being executed; priority the A-spin fault obtained */
    ai_ovl_t r;                           /* latest result */
} ai_shm_t;
/* 8-byte CAN-format distance message (dist_tx, CAN id 0x3A0, 10 Hz). Since the depth option (C9c) it carries the NEAREST obstacle of the
 * two AI sources (rg_nearest() below). Compatibility: bits 2-3 of b0 were always 0 before and are new; b1 >= 0xF0 is new. With RG_DEPTH=off
 * only bit 3 (person/animal) can differ from the earlier format. A decoder that reads bits 0-1 of b0 and treats b1 >= 80 as "other" keeps working:
 *   b0 = state (bits 0-1: 0 inactive/not in R, 1 NO DISTANCE, 2 clear, 3 obstacle) | bit 2: source is the depth model | bit 3: a person or
 *        animal is detected (fresh) | rolling counter << 4
 *   b1 = COCO class 0..79 (detection) or 0xF0 OBSTACLE / 0xF1 WALL (depth) (0xFF none)   b2-3 = distance cm, little endian (0xFFFF = none)   b4-5 = camera frame number, low 16 bits
 *   b6 = age of the frame the distance is about, in 4 ms units (255 = >= 1020 ms)   b7 = 0xFF ^ (b0 + ... + b6) */
#define CAN_ID_DIST 0x3A0
#define K_CAN 5                           /* packet kind: copy of a CAN-format message (header + 8 bytes) for the host recorder */
#define PORT_CAN 7837                     /* UDP fallback "bus": dist_tx -> 127.0.0.1 (and the host recorder via PORT_HOST) */

/* ---- Optional depth distance (RG_DEPTH=auto|on|off; test C9c) ----
 * ai_depth (priority 11, SCHED_SPORADIC budget applied to EVERY compute thread - the main thread and each OpenMP worker - RLIMIT_AS, lower
 * than every safety-path process) reads the same frame copy as ai_dist (DISP_SHM; rear_view never waits), runs Depth Anything V2 Small
 * (ncnn fp32, input 350x196, 2 threads), converts the relative depth to metres with a floor-band fit (uncalibrated placeholder camera) and
 * publishes the nearest obstacle in the lower picture region (bumper rows masked) in DEPTH_SHM. rear_view checks it like the AI result
 * (frame number AND capture time from its own record) with its own age limit DEPTH_STALE_NS, and attaches it as a second overlay record
 * (ai_ovl_t, magic DEPTHMAGIC, cls DCLS_OBST / DCLS_WALL). Each consumer combines the two records with rg_nearest() (below), re-checking
 * each source's age at that moment: a stale source is dropped independently of the other. */
#define DEPTH_SHM "/rg_depth"
#define DEPTHMAGIC 0x44455031u
#define DEPTH_STALE_NS 800000000LL        /* pre-registered (C9c-3): a depth result about a frame older than 800 ms is never shown as a distance */
#define DEPTH_PRIO 11                     /* SCHED_SPORADIC high priority of every ai_depth compute thread (<= 12) */
#define DEPTH_LOW_PRIO 5
#define DEPTH_BUDGET_MS 40                /* per thread, per period (env RG_DEPTH_BUDGET_MS / RG_DEPTH_PERIOD_MS) */
#define DEPTH_PERIOD_MS 100
#define DEPTH_MEM_MB 320                  /* RLIMIT_AS of ai_depth (env RG_DEPTH_MEM_MB): steady address space about 210 MB, peak RSS measured 242 MB (stage 2) */
#define DEPTH_THREADS 2                   /* env RG_DEPTH_THREADS */
#define DEPTH_MAXTHR 8
#define DEPTH_DIR "/dev/shmem"            /* model location on the target (RAM file system, see docs/architecture.md section 12) */
#define DEPTH_MODEL "rg_depth_196x350"    /* <DEPTH_DIR>/<DEPTH_MODEL>.param / .bin, copied by `make deploy` (scripts/depth_put.sh) */
#define DCLS_OBST 0xF0                    /* depth overlay "class": something nearer than the floor would be */
#define DCLS_WALL 0xF1                    /* ... spanning at least half of the searched width */
typedef struct {                          /* DEPTH_SHM, written by ai_depth only */
    volatile uint32_t gen, magic;         /* seqlock: gen odd while writing */
    volatile int64_t t_beat, t_start, t_ready, t_fault;
    volatile uint32_t n_results, mem_mb, fault, spin_prio;  /* spin_prio: LOWEST priority any compute thread obtained in the D-spin fault */
    volatile uint32_t nthr, pad;
    volatile int32_t thr_tid[DEPTH_MAXTHR], thr_pol[DEPTH_MAXTHR], thr_prio[DEPTH_MAXTHR];   /* compute threads as registered (after warm-up) */
    volatile int32_t thr_inh_pol[DEPTH_MAXTHR], thr_inh_prio[DEPTH_MAXTHR];                  /* what each thread had BEFORE ai_depth set it (inheritance) */
    volatile int32_t spin_tid[DEPTH_MAXTHR], spin_pol[DEPTH_MAXTHR], spin_prio_t[DEPTH_MAXTHR]; /* D-spin: each thread after raising itself */
    volatile float fit_s, fit_t, fit_r;   /* last floor-band fit (model units), r = correlation */
    volatile uint32_t fit_ok, n_fit_fail;
    ai_ovl_t r;                           /* latest result (magic DEPTHMAGIC) */
} depth_shm_t;
/* Nearest obstacle from the two overlay records, each re-checked at `now` against its own age limit. */
typedef struct { uint32_t state, src, cls, dist_cm, seq, vru, det, dep; int64_t t_cap, t_det, t_dep; int16_t x1, y1, x2, y2; } near_t;
#define SRC_DET 0
#define SRC_DEPTH 1
static inline int rg_vru(uint32_t cls) { return cls == 0 || (cls >= 14 && cls <= 23); }   /* COCO person, bird .. giraffe */
static inline uint32_t rg_src_state(const ai_ovl_t *o, uint32_t magic, int64_t lim, int64_t now) {
    if (!o || o->magic != magic || o->state == AI_OFF) return AI_OFF;
    if ((o->state == AI_CLEAR || o->state == AI_OBST) && o->ai_t_cap && now >= o->ai_t_cap && now - o->ai_t_cap <= lim) return o->state;
    return AI_NODIST;
}
static inline void rg_nearest(const ai_ovl_t *det, const ai_ovl_t *dep, int64_t now, near_t *n) {
    memset(n, 0, sizeof(*n)); n->cls = 0xFF;
    n->det = rg_src_state(det, AIMAGIC, AI_STALE_NS, now); n->dep = rg_src_state(dep, DEPTHMAGIC, DEPTH_STALE_NS, now);
    if (n->det >= AI_CLEAR) n->t_det = det->ai_t_cap;
    if (n->dep >= AI_CLEAR) n->t_dep = dep->ai_t_cap;
    const ai_ovl_t *b = NULL;
    if (n->det == AI_OBST) { b = det; n->src = SRC_DET; }
    if (n->dep == AI_OBST && (!b || dep->dist_cm < b->dist_cm)) { b = dep; n->src = SRC_DEPTH; }
    n->vru = n->det == AI_OBST && rg_vru(det->cls);
    if (b) { n->state = AI_OBST; n->cls = b->cls; n->dist_cm = b->dist_cm; n->seq = b->ai_seq; n->t_cap = b->ai_t_cap; n->x1 = b->x1; n->y1 = b->y1; n->x2 = b->x2; n->y2 = b->y2; return; }
    if (n->det == AI_OFF && n->dep == AI_OFF) { n->state = AI_OFF; return; }
    if ((n->det == AI_OFF || n->det == AI_CLEAR) && (n->dep == AI_OFF || n->dep == AI_CLEAR)) {   /* every configured source fresh and clear */
        n->state = AI_CLEAR; n->src = n->dep == AI_CLEAR ? SRC_DEPTH : SRC_DET;
        const ai_ovl_t *o = n->dep == AI_CLEAR && (n->det != AI_CLEAR || dep->ai_t_cap < det->ai_t_cap) ? dep : det;   /* the older one */
        n->seq = o->ai_seq; n->t_cap = o->ai_t_cap; return;
    }
    n->state = AI_NODIST;
}
typedef struct {
    volatile uint32_t gen, kind, rid, seq, reason, pad;
    volatile int64_t t_cap, t_send;       /* frame capture time; time rear_view sent the frame / warning */
    uint8_t pix[FRAME_BYTES];
    ai_ovl_t ai;                          /* AI overlay decided by rear_view for this frame (state AI_OFF if none) */
    ai_ovl_t dep;                         /* depth overlay decided by rear_view for this frame (magic DEPTHMAGIC; state AI_OFF if none) */
} disp_t;
static inline uint8_t can_csum(const uint8_t *b) { uint8_t s = 0; for (int i = 0; i < 7; i++) s += b[i]; return 0xFF ^ s; }
static inline int64_t now_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec; }
static inline void sleep_ns(int64_t ns) { if (ns <= 0) return; struct timespec ts = {ns / 1000000000LL, ns % 1000000000LL}; nanosleep(&ts, NULL); }
static inline int set_rr(int prio) { struct sched_param sp; memset(&sp, 0, sizeof(sp)); sp.sched_priority = prio; return sched_setscheduler(0, SCHED_RR, &sp); }
static inline ctl_t *map_ctl(int create) {
    int fd = shm_open(SHM_NAME, create ? (O_RDWR | O_CREAT) : O_RDWR, 0666);
    if (fd < 0) { perror("shm_open (is the stack started?)"); exit(1); }
    if (create && ftruncate(fd, sizeof(ctl_t)) < 0) { perror("ftruncate"); exit(1); }
    ctl_t *c = (ctl_t *)mmap(NULL, sizeof(ctl_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (c == MAP_FAILED) { perror("mmap"); exit(1); }
    close(fd);
    return c;
}
/* checksum over the pixels (also used by the view to reject corrupt content) and a "not uniform" test (rejects black/green/blank frames) */
static inline uint32_t pix_csum(const uint8_t *p, int *uniform) {
    uint32_t s = 2166136261u; uint8_t mn = 255, mx = 0;
    for (int i = 0; i < FRAME_BYTES; i++) { s = (s ^ p[i]) * 16777619u; if (p[i] < mn) mn = p[i]; if (p[i] > mx) mx = p[i]; }
    if (uniform) *uniform = (mx - mn) < 8;
    return s;
}
static inline int sock_udp_bind_local(int port) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind"); exit(1); }
    return s;
}
static inline void gear_send(int gear_is_r, uint32_t id) {   /* gear lever input: what the harness / rg_ctl does */
    int64_t t0 = now_ns();   /* the lever moves now; socket creation/sendto can block when the network stack is starved (C7 B) */
    static int s = -1; static struct sockaddr_in a;
    if (s < 0) { s = socket(AF_INET, SOCK_DGRAM, 0); memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(PORT_GEAR); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); }
    gmsg_t m; memset(&m, 0, sizeof(m)); m.magic = GMAGIC; m.id = id; m.gear = gear_is_r ? 'R' : 'D'; m.t_sent = t0;
    sendto(s, &m, sizeof(m), 0, (struct sockaddr *)&a, sizeof(a));
}
/* cam_drv fault hook: write "F<c>\n" to the device. c: c crash, s spin, b block, f freeze, k black, x corrupt, 0 clear */
static inline int cam_fault_write(char c) {
    int fd = open(CAM_DEV, O_WRONLY); if (fd < 0) return -1;
    char cmd[4] = {'F', c, '\n', 0}; int r = (int)write(fd, cmd, 3);
    return r;   /* fd intentionally not closed here: close() on a stopped server can block; the process exits soon after */
}
static inline void host_send(ctl_t *c, int s, const void *buf, size_t n) {
    static struct sockaddr_in a; static int init;
    if (!init) { memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(PORT_HOST); inet_pton(AF_INET, c->host_ip[0] ? c->host_ip : DEFAULT_HOST_IP, &a.sin_addr); init = 1; }
    sendto(s, buf, n, 0, (struct sockaddr *)&a, sizeof(a));
}
static inline void host_event(ctl_t *c, const char *text) {   /* text event for the viewer's log */
    static int s = -1; if (s < 0) s = socket(AF_INET, SOCK_DGRAM, 0);
    uint8_t buf[sizeof(pkt_hdr_t) + 200]; pkt_hdr_t *h = (pkt_hdr_t *)buf; memset(h, 0, sizeof(*h));
    h->magic = PMAGIC; h->kind = K_EVENT; h->t_send = now_ns();
    size_t n = strnlen(text, 199); memcpy(buf + sizeof(*h), text, n);
    host_send(c, s, buf, sizeof(*h) + n);
}
/* CPU pinning (test C10). With RG_PIN=auto (default) and at least 4 CPUs, the supervisor pins itself and therefore everything it starts
 * (inherit mask: gear_svc, PLMS -> cam_drv, rear_view, infotainment, screen_view -> Screen / vncserv, dist_tx, can_vloop) to the safety
 * cores RG_SAFE_MASK, and ai_dist / ai_depth (with every thread they create, e.g. the OpenMP workers) to the AI cores RG_AI_MASK.
 * RG_PIN=off, or fewer than 4 CPUs (the 2-vCPU configuration): no pinning, as before. */
#define RG_SAFE_MASK 0x3u                 /* cores 0-1 */
#define RG_AI_MASK 0xCu                   /* cores 2-3 */
static inline int rg_ncpu(void) { return _syspage_ptr->num_cpu; }
static inline int rg_pin_on(void) { const char *e = getenv("RG_PIN"); return !(e && !strcmp(e, "off")) && rg_ncpu() >= 4; }
/* Set the calling thread's runmask and inherit mask (0 = leave unchanged); returns 0 or -1. *run_old / *inh_old get the previous values. */
static inline int rg_runmask(unsigned run, unsigned inh, unsigned *run_old, unsigned *inh_old) {
    struct { int size; unsigned run, inh; } r = {1, run, inh};   /* struct _thread_runmask with RMSK_SIZE = 1 (<= 32 CPUs) */
    int e = ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT, &r);
    if (run_old) *run_old = r.run;
    if (inh_old) *inh_old = r.inh;
    return e == -1 ? -1 : 0;
}
#endif
