/* ai_dist: optional AI obstacle distance (RG_AI), test C9. A separate, low-priority, resource-capped process.
 *   ai_dist                         normal mode (started and restarted by the supervisor)
 *   ai_dist img2raw <in.jpg> <out>  convert a picture to one raw 256x192 8-bit grayscale frame (for RG_CAM=raw:<out>)
 *   ai_dist selftest <in.jpg|raw>   run the detector once on a picture and print boxes + ground distances (no shared memory)
 * Input: the frame copy in the display mailbox DISP_SHM, which rear_view writes AFTER it has sent the frame (rear_view never waits for
 * this process, and this process maps the mailbox and the control block READ-ONLY). At most one frame per AI_MIN_GAP_NS is analysed.
 * Detector: NanoDet-Plus-m 416 (COCO, 80 classes; weights are NOT in this repository, `make deploy` copies them from DL=~/dl) on ncnn,
 * one thread. The grayscale camera frame is given to the network as three equal channels.
 * Distance: for each box, the bottom-centre pixel (u, v2) is assumed to be where the object touches a flat ground plane. Pinhole camera
 * at height h above the ground, pitched down by p, focal length f (pixels), principal point (cx, cy):
 *     angle below the horizon of that pixel  b = p + atan((v2 - cy) / f);   ground distance along the optical axis direction  d = h / tan(b)
 * (no lens distortion, flat ground, object touching the ground at the box bottom; boxes whose bottom is at or above the horizon (b < 1 deg)
 * are not given a distance). Parameters (environment, defaults are placeholders, NOT a calibration of any real camera):
 *     RG_AI_CAM_H_M=1.0  RG_AI_PITCH_DEG=15  RG_AI_FOCAL_PX=200  RG_AI_CX=128  RG_AI_CY=96  RG_AI_SCORE=0.35
 * Distance accuracy is not judged in test C9 (a tape-measured test is to be registered separately).
 * Output: the nearest obstacle (class, distance, box, frame number, capture time of the frame) in AI_SHM (seqlock, see rg.h).
 * Scheduling: SCHED_SPORADIC priority AI_PRIO (11) with a budget (RG_AI_BUDGET_MS per RG_AI_PERIOD_MS, default 40/100 ms), then AI_LOW_PRIO
 * (5) until replenished; set by the supervisor before exec and re-applied here. Memory: RLIMIT_AS set by the supervisor (RG_AI_MEM_MB).
 * C9 fault hook (test only): the control block field ai_fault_seq changes -> do ai_fault:
 *   'c' crash (NULL write, SIGSEGV)  's' spin (raise itself to priority 45, still SCHED_SPORADIC with the same budget, endless loop)
 *   'b' block (wait forever on a pipe nobody writes to)  'm' mem (allocate and touch 1 MB blocks until the RLIMIT stops it, then hold)
 * Logging: /tmp/rg_ai_dist.log (start, model, scheduling, faults); stdout/stderr go to /dev/null so nothing reaches the test harness. */
#include "net.h"
#include "simpleocv.h"
#include "rg.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include <stdarg.h>
#include <sys/resource.h>

static const char *kClassNames[80] = {
    "person", "bicycle", "car", "motorcycle", "airplane", "bus", "train", "truck", "boat", "traffic light",
    "fire hydrant", "stop sign", "parking meter", "bench", "bird", "cat", "dog", "horse", "sheep", "cow",
    "elephant", "bear", "zebra", "giraffe", "backpack", "umbrella", "handbag", "tie", "suitcase", "frisbee",
    "skis", "snowboard", "sports ball", "kite", "baseball bat", "baseball glove", "skateboard", "surfboard",
    "tennis racket", "bottle", "wine glass", "cup", "fork", "knife", "spoon", "bowl", "banana", "apple",
    "sandwich", "orange", "broccoli", "carrot", "hot dog", "pizza", "donut", "cake", "chair", "couch",
    "potted plant", "bed", "dining table", "toilet", "tv", "laptop", "mouse", "remote", "keyboard", "cell phone",
    "microwave", "oven", "toaster", "sink", "refrigerator", "book", "clock", "vase", "scissors", "teddy bear",
    "hair drier", "toothbrush"};
#define AI_MIN_GAP_NS 100000000LL          /* analyse at most 10 frames per second */

struct Obj { float x1, y1, x2, y2, score; int label; };
static const int kInput = 416, kNumClass = 80, kRegMax1 = 8;
static const int kStrides[4] = {8, 16, 32, 64};
static float iou(const Obj &a, const Obj &b) {
    float ix = std::max(0.f, std::min(a.x2, b.x2) - std::max(a.x1, b.x1)), iy = std::max(0.f, std::min(a.y2, b.y2) - std::max(a.y1, b.y1));
    float inter = ix * iy, u = (a.x2 - a.x1) * (a.y2 - a.y1) + (b.x2 - b.x1) * (b.y2 - b.y1) - inter;
    return u > 0 ? inter / u : 0.f;
}
/* NanoDet-Plus decode, same as experiments/cnn-qnx/src/nanodet_infer.cpp (stage 1, checked equal on host and QNX) */
static std::vector<Obj> detect(ncnn::Net &net, const uint8_t *bgr, int w0, int h0, float thr) {
    float scale = std::min((float)kInput / w0, (float)kInput / h0);
    int w = (int)std::lround(w0 * scale), h = (int)std::lround(h0 * scale);
    ncnn::Mat in = ncnn::Mat::from_pixels_resize(bgr, ncnn::Mat::PIXEL_BGR, w0, h0, w, h), in_pad;
    int top = (kInput - h) / 2, left = (kInput - w) / 2;
    ncnn::copy_make_border(in, in_pad, top, kInput - h - top, left, kInput - w - left, ncnn::BORDER_CONSTANT, 0.f);
    const float mean[3] = {103.53f, 116.28f, 123.675f}, norm[3] = {0.017429f, 0.017507f, 0.017125f};
    in_pad.substract_mean_normalize(mean, norm);
    ncnn::Extractor ex = net.create_extractor();
    ex.input("data", in_pad);
    ncnn::Mat out; ex.extract("output", out);
    std::vector<Obj> props; int idx = 0;
    for (int s = 0; s < 4; s++) {
        int st = kStrides[s], fw = (kInput + st - 1) / st, fh = fw;
        for (int y = 0; y < fh; y++)
            for (int x = 0; x < fw; x++, idx++) {
                const float *p = out.row(idx); int best = 0;
                for (int c = 1; c < kNumClass; c++) if (p[c] > p[best]) best = c;
                if (p[best] < thr) continue;
                float d[4];
                for (int k = 0; k < 4; k++) {
                    const float *r = p + kNumClass + k * kRegMax1; float m = r[0];
                    for (int j = 1; j < kRegMax1; j++) m = std::max(m, r[j]);
                    float sum = 0.f, acc = 0.f;
                    for (int j = 0; j < kRegMax1; j++) { float e = std::exp(r[j] - m); sum += e; acc += e * j; }
                    d[k] = acc / sum * st;
                }
                float cx = (float)x * st, cy = (float)y * st; Obj o;
                o.x1 = std::min(std::max((std::max(cx - d[0], 0.f) - left) / scale, 0.f), (float)w0);
                o.y1 = std::min(std::max((std::max(cy - d[1], 0.f) - top) / scale, 0.f), (float)h0);
                o.x2 = std::min(std::max((std::min(cx + d[2], (float)kInput) - left) / scale, 0.f), (float)w0);
                o.y2 = std::min(std::max((std::min(cy + d[3], (float)kInput) - top) / scale, 0.f), (float)h0);
                o.score = p[best]; o.label = best; props.push_back(o);
            }
    }
    std::stable_sort(props.begin(), props.end(), [](const Obj &a, const Obj &b) { return a.score > b.score; });
    std::vector<Obj> keep;
    for (const Obj &o : props) { bool ok = true; for (const Obj &k : keep) if (k.label == o.label && iou(k, o) > 0.5f) { ok = false; break; } if (ok) keep.push_back(o); }
    return keep;
}

static double envd(const char *n, double d) { const char *e = getenv(n); return e && *e ? atof(e) : d; }
static double cam_h, pitch, focal, pcx, pcy;
static double ground_dist(double v) {           /* metres, or -1 if the pixel row is at / above the horizon */
    double b = pitch + atan((v - pcy) / focal);
    return b < 1.0 * M_PI / 180 ? -1 : cam_h / tan(b);
}
static FILE *lg;
static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...) { if (!lg) return; va_list ap; va_start(ap, fmt); vfprintf(lg, fmt, ap); va_end(ap); fflush(lg); }

static int load_net(ncnn::Net &net, const char *dir) {
    char pp[256], bp[256]; snprintf(pp, sizeof(pp), "%s/nanodet-plus-m_416.param", dir); snprintf(bp, sizeof(bp), "%s/nanodet-plus-m_416.bin", dir);
    net.opt.use_vulkan_compute = false; net.opt.num_threads = 1; net.opt.lightmode = true;
    return net.load_param(pp) || net.load_model(bp);
}
/* gray 256x192 -> BGR (three equal channels) */
static void gray_bgr(const uint8_t *g, uint8_t *bgr) { for (int i = 0; i < FRAME_BYTES; i++) bgr[3 * i] = bgr[3 * i + 1] = bgr[3 * i + 2] = g[i]; }
static void nearest(const std::vector<Obj> &v, ai_ovl_t *r) {
    double best = 1e9; const Obj *bo = NULL;
    for (const Obj &o : v) { double d = ground_dist(o.y2); if (d > 0 && d < best) { best = d; bo = &o; } }
    r->n_det = (uint32_t)v.size(); r->cls = 0xFF; r->state = AI_CLEAR; r->dist_cm = 0;
    if (!bo) return;
    r->state = AI_OBST; r->cls = (uint32_t)bo->label; r->score_pm = (uint32_t)lround(bo->score * 1000);
    r->dist_cm = (uint32_t)std::min(65534.0, std::round(best * 100));
    r->x1 = (int16_t)bo->x1; r->y1 = (int16_t)bo->y1; r->x2 = (int16_t)bo->x2; r->y2 = (int16_t)bo->y2;
}
static void read_config(void) {
    cam_h = envd("RG_AI_CAM_H_M", 1.0); pitch = envd("RG_AI_PITCH_DEG", 15.0) * M_PI / 180; focal = envd("RG_AI_FOCAL_PX", 200.0);
    pcx = envd("RG_AI_CX", W / 2.0); pcy = envd("RG_AI_CY", H / 2.0);
}
static int load_gray(const char *path, uint8_t *g) {   /* raw 256x192 file (first frame) or any picture stb_image reads */
    size_t n = strlen(path);
    if (n > 4 && !strcmp(path + n - 4, ".raw")) { FILE *f = fopen(path, "rb"); if (!f) return -1; size_t r = fread(g, 1, FRAME_BYTES, f); fclose(f); return r == FRAME_BYTES ? 0 : -1; }
    cv::Mat a = cv::imread(path, 1); if (a.empty()) return -1;
    cv::Mat s; cv::resize(a, s, cv::Size(W, H));
    for (int i = 0; i < FRAME_BYTES; i++) { const uint8_t *p = s.data + 3 * i; g[i] = (uint8_t)((p[0] * 29 + p[1] * 150 + p[2] * 77) >> 8); }
    return 0;
}

static ai_shm_t *S;
static void publish(const ai_ovl_t &r) {
    __atomic_fetch_add(&S->gen, 1, __ATOMIC_ACQ_REL);
    S->r = r; S->n_results++;
    __atomic_fetch_add(&S->gen, 1, __ATOMIC_RELEASE);
}
static void set_sporadic(int prio) {
    struct sched_param sp; memset(&sp, 0, sizeof(sp));
    sp.sched_priority = prio; sp.sched_ss_low_priority = AI_LOW_PRIO; sp.sched_ss_max_repl = 5;
    int64_t b = (int64_t)envd("RG_AI_BUDGET_MS", AI_BUDGET_MS) * 1000000LL, T = (int64_t)envd("RG_AI_PERIOD_MS", AI_PERIOD_MS) * 1000000LL;
    sp.sched_ss_repl_period.tv_sec = T / 1000000000LL; sp.sched_ss_repl_period.tv_nsec = T % 1000000000LL;
    sp.sched_ss_init_budget.tv_sec = b / 1000000000LL; sp.sched_ss_init_budget.tv_nsec = b % 1000000000LL;
    int e = pthread_setschedparam(pthread_self(), SCHED_SPORADIC, &sp);
    int pol = 0; struct sched_param g; pthread_getschedparam(pthread_self(), &pol, &g);
    logf_("sched: SCHED_SPORADIC prio %d low %d budget %lld ms / %lld ms -> rc=%d now policy=%d prio=%d\n", prio, AI_LOW_PRIO, (long long)(b / 1000000),
          (long long)(T / 1000000), e, pol, g.sched_priority);
}
static void do_fault(int f) {
    S->fault = (uint32_t)f; S->t_fault = now_ns();
    logf_("FAULT %c at %lld\n", f, (long long)S->t_fault);
    if (f == 'c') { volatile int *p = NULL; *p = 1; }
    else if (f == 's') {
        set_sporadic(45);                                       /* the faulty AI raises itself above rear_view (40); the budget stays */
        int pol = 0; struct sched_param g; pthread_getschedparam(pthread_self(), &pol, &g); S->spin_prio = (uint32_t)g.sched_priority;
        volatile double x = 1.0; int64_t t0 = now_ns();
        for (;;) { for (int i = 0; i < 2000; i++) x = x * 1.0000001 + 0.5; if (now_ns() - t0 > 10000000000LL) _exit(99); }   /* test safety: 10 s */
    } else if (f == 'b') {
        int pfd[2]; if (pipe(pfd) == 0) { char c; for (;;) if (read(pfd[0], &c, 1) < 0 && errno != EINTR) break; }
        for (;;) sleep(1000);
    } else if (f == 'm') {
        int64_t t0 = now_ns(); uint32_t mb = 0;
        for (;;) {
            void *p = malloc(1 << 20);
            if (p) { memset(p, 0x5a, 1 << 20); S->mem_mb = ++mb; }
            else sleep_ns(10000000LL);                          /* limit reached: hold everything, keep trying */
            if (now_ns() - t0 > 20000000000LL) _exit(98);       /* test safety: 20 s */
        }
    }
}

int main(int argc, char **argv) {
    read_config();
    if (argc >= 4 && !strcmp(argv[1], "img2raw")) {
        static uint8_t g[FRAME_BYTES];
        if (load_gray(argv[2], g)) { fprintf(stderr, "ai_dist img2raw: cannot read %s\n", argv[2]); return 1; }
        FILE *f = fopen(argv[3], "wb"); if (!f || fwrite(g, 1, FRAME_BYTES, f) != FRAME_BYTES) { perror(argv[3]); return 1; }
        fclose(f); printf("wrote %s (256x192 gray)\n", argv[3]); return 0;
    }
    const char *dir = getenv("RG_AI_MODEL_DIR") ? getenv("RG_AI_MODEL_DIR") : BASE "ai";
    float thr = (float)envd("RG_AI_SCORE", 0.35);
    if (argc >= 3 && !strcmp(argv[1], "selftest")) {
        static uint8_t g[FRAME_BYTES], bgr[FRAME_BYTES * 3];
        if (load_gray(argv[2], g)) { fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
        ncnn::Net net; if (load_net(net, dir)) { fprintf(stderr, "cannot load model from %s\n", dir); return 3; }
        gray_bgr(g, bgr);
        for (int i = 0; i < 6; i++) {
            int64_t t0 = now_ns(); std::vector<Obj> v = detect(net, bgr, W, H, thr); int64_t t1 = now_ns();
            if (i == 0) for (const Obj &o : v) printf("DET %s %.3f box %.1f %.1f %.1f %.1f ground_dist_m %.2f\n", kClassNames[o.label], o.score, o.x1, o.y1, o.x2, o.y2, ground_dist(o.y2));
            printf("TIME %d %.2f ms\n", i, (t1 - t0) / 1e6);
        }
        printf("CONFIG cam_h_m=%.2f pitch_deg=%.1f focal_px=%.0f cx=%.0f cy=%.0f score=%.2f\n", cam_h, pitch * 180 / M_PI, focal, pcx, pcy, thr);
        return 0;
    }
    lg = fopen("/tmp/rg_ai_dist.log", "a");
    int n = open("/dev/null", O_RDWR); if (n >= 0) { dup2(n, 1); dup2(n, 2); }
    set_sporadic(AI_PRIO);
    struct rlimit rl; getrlimit(RLIMIT_AS, &rl);
    logf_("ai_dist start pid %d RLIMIT_AS %lld MB  cam_h_m=%.2f pitch_deg=%.1f focal_px=%.0f cx=%.0f cy=%.0f score=%.2f\n", getpid(),
          rl.rlim_cur == RLIM_INFINITY ? -1LL : (long long)(rl.rlim_cur >> 20), cam_h, pitch * 180 / M_PI, focal, pcx, pcy, thr);
    const ctl_t *C = NULL;
    { int fd = shm_open(SHM_NAME, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(ctl_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) C = (const ctl_t *)p; } }
    if (!C) { logf_("no control block (stack not started?)\n"); sleep_ns(1000000000LL); return 2; }
    int fd = shm_open(AI_SHM, O_RDWR | O_CREAT, 0644);
    if (fd < 0 || ftruncate(fd, sizeof(ai_shm_t)) < 0) { logf_("cannot create %s\n", AI_SHM); sleep_ns(1000000000LL); return 2; }
    S = (ai_shm_t *)mmap(NULL, sizeof(ai_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close(fd);
    if (S == MAP_FAILED) { logf_("mmap %s failed\n", AI_SHM); sleep_ns(1000000000LL); return 2; }
    S->t_start = S->t_beat = now_ns(); S->t_ready = 0; S->fault = 0; S->mem_mb = 0; S->spin_prio = 0; S->magic = AIMAGIC;
    int last_fault = C->ai_fault_seq;
    ncnn::Net net;
    if (load_net(net, dir)) { logf_("ERROR cannot load model from %s\n", dir); return 3; }   /* exit 3: the supervisor does not retry */
    static uint8_t pix[FRAME_BYTES], bgr[FRAME_BYTES * 3];
    memset(pix, 128, sizeof(pix)); gray_bgr(pix, bgr); detect(net, bgr, W, H, thr);   /* warm-up */
    S->t_ready = now_ns();
    logf_("model loaded and warmed up in %.1f ms\n", (S->t_ready - S->t_start) / 1e6);
    const disp_t *D = NULL; int64_t d_try = 0, last_run = 0; uint32_t last_seq = 0; int64_t last_cap = 0;
    for (;;) {
        int64_t now = now_ns(); S->t_beat = now;
        if (C->ai_fault_seq != last_fault) { last_fault = C->ai_fault_seq; do_fault(C->ai_fault); }
        if (!D) {
            if (now - d_try > 100000000LL) { d_try = now; int f2 = shm_open(DISP_SHM, O_RDONLY, 0); if (f2 >= 0) { void *p = mmap(NULL, sizeof(disp_t), PROT_READ, MAP_SHARED, f2, 0); close(f2); if (p != MAP_FAILED) D = (const disp_t *)p; } }
            sleep_ns(5000000LL); continue;
        }
        if (now - last_run < AI_MIN_GAP_NS) { sleep_ns(5000000LL); continue; }
        uint32_t g1 = __atomic_load_n(&D->gen, __ATOMIC_ACQUIRE);
        if (g1 & 1 || D->kind != D_FRAME || (D->seq == last_seq && D->t_cap == last_cap)) { sleep_ns(5000000LL); continue; }
        uint32_t seq = D->seq; int64_t t_cap = D->t_cap;
        memcpy(pix, (const void *)D->pix, FRAME_BYTES); __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&D->gen, __ATOMIC_RELAXED) != g1) continue;   /* torn: rear_view wrote meanwhile, take the next one */
        last_seq = seq; last_cap = t_cap; last_run = now;
        gray_bgr(pix, bgr);
        int64_t t0 = now_ns(); std::vector<Obj> v = detect(net, bgr, W, H, thr); int64_t t1 = now_ns();
        ai_ovl_t r; memset(&r, 0, sizeof(r)); r.magic = AIMAGIC;
        nearest(v, &r); r.ai_seq = seq; r.ai_t_cap = t_cap; r.ai_t_done = t1; r.infer_us = (uint32_t)((t1 - t0) / 1000);
        publish(r);
    }
}
