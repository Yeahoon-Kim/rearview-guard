/* ai_depth: optional depth distance (RG_DEPTH), test C9c. A separate, low-priority, CPU-budgeted, memory-capped process.
 *   ai_depth                                   normal mode (started and restarted by the supervisor)
 *   ai_depth selftest <frame.raw> [index] [out.pgm]   run once on frame <index> of a raw 256x192 gray file, print fit + nearest obstacle;
 *                                               out.pgm: depth map (8-bit, min-max, white = near) next to the frame, for looking at it
 * Input: the frame copy in the display mailbox DISP_SHM (the same one-way copy ai_dist and screen_view read; rear_view never waits for this
 * process; the mailbox and the control block are mapped READ-ONLY). It takes the newest frame each time it is free (about 5 per second).
 * Model: Depth Anything V2 Small, community ncnn export, resized to a fixed 350x196 input by scripts/depth_make_model.py (weights are NOT in
 * this repository; `make deploy` copies them to DEPTH_DIR on the target). fp32, RG_DEPTH_THREADS (default 2) OpenMP threads. The gray
 * 256x192 frame is given as three equal channels, stretched to 350x196 (ImageNet mean/std). Output: relative inverse depth (larger = nearer).
 * Metres (floor-band fit, research/cnn-on-qnx/DEPTH_REPORT.md): pinhole camera at height h, pitched down by p, horizontal field of view
 * hfov (focal f = (W/2)/tan(hfov/2)), principal point (cx, cy). A floor pixel in row v has inverse distance
 *     1/Z(v) = tan(p + atan((v + 0.5 - cy) / f)) / h
 * The model output d is fitted as d = s * (1/Z) + t on a floor band just above the masked bumper rows (per row the median of d over the
 * band columns, so an obstacle covering less than half of a row does not move it; then least squares over the rows); then any pixel has
 * Z = s / (d - t). The fit FAILS (result "no depth distance") if the band reaches the horizon, has fewer than 8 rows, s <= 0, or the
 * correlation over the rows r < RG_DEPTH_FIT_MIN_R (e.g. an obstacle covering most of the band, a uniform picture). Obstacle pixels in the searched region (lower picture, bumper rows masked): Z <
 * RG_DEPTH_MAX_M and Z < RG_DEPTH_OBST_RATIO * (floor distance of that row; infinite above the horizon). If at least RG_DEPTH_MIN_FRAC of
 * the region are obstacle pixels, the distance is their 10th percentile, the box covers those within 1.25 x that distance, and the label
 * is WALL if the box spans >= RG_DEPTH_WALL_FRAC of the searched width, else OBSTACLE. Otherwise "clear".
 * Parameters (environment; defaults are PLACEHOLDERS, not a calibration of any camera; the same placeholder camera as ai_dist):
 *     RG_DEPTH_CAM_H_M=1.0 RG_DEPTH_PITCH_DEG=15 RG_DEPTH_HFOV_DEG=65 RG_DEPTH_CX=128 RG_DEPTH_CY=96
 *     RG_DEPTH_BUMPER_FRAC=0.05 (bottom rows masked)  RG_DEPTH_BAND_TOP=0.70 (floor band = rows 0.70*H .. bumper)
 *     RG_DEPTH_BAND_L=0.05 RG_DEPTH_BAND_R=0.95 (floor band columns)
 *     RG_DEPTH_ROI_TOP=0.20 RG_DEPTH_ROI_L=0.15 RG_DEPTH_ROI_R=0.85  RG_DEPTH_FIT_MIN_R=0.6 RG_DEPTH_OBST_RATIO=0.8 RG_DEPTH_MAX_M=5
 *     RG_DEPTH_MIN_FRAC=0.02 RG_DEPTH_WALL_FRAC=0.5
 * Distance accuracy is not tested and not claimed.
 * Scheduling: SCHED_SPORADIC priority DEPTH_PRIO (11), budget RG_DEPTH_BUDGET_MS per RG_DEPTH_PERIOD_MS (default 40/100 ms), then
 * DEPTH_LOW_PRIO (5) - set by the supervisor before exec, re-applied here, and set EXPLICITLY by every OpenMP worker thread on itself
 * (each thread records what it inherited and what it has, in DEPTH_SHM and the log). Memory: RLIMIT_AS by the supervisor (RG_DEPTH_MEM_MB).
 * C9c fault hook (test only): the control block field depth_fault_seq changes -> do depth_fault:
 *   'c' crash (NULL write)  's' spin (EVERY compute thread raises itself to priority 45, still SCHED_SPORADIC with the same budget, endless
 *   loop; stops itself after 10 s)  'b' block (main thread waits forever on a pipe)  'm' mem (allocate and touch 1 MB until RLIMIT_AS stops it,
 *   then hold; stops itself after 20 s)
 * Logging: /tmp/rg_ai_depth.log; stdout/stderr go to /dev/null in normal mode. */
#include "net.h"
#include "rg.h"
#include <omp.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <stdarg.h>
#include <sys/resource.h>

static const int IN_W = 350, IN_H = 196;
static FILE *lg;
static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...) { if (!lg) return; va_list ap; va_start(ap, fmt); vfprintf(lg, fmt, ap); va_end(ap); fflush(lg); }
static double envd(const char *n, double d) { const char *e = getenv(n); return e && *e ? atof(e) : d; }

static double cam_h, pitch, hfov, focal, pcx, pcy, bumper_f, band_top, band_l, band_r, roi_top, roi_l, roi_r, min_r, ratio, max_m, min_frac, wall_frac;
static int nthreads;
static void read_config(void) {
    cam_h = envd("RG_DEPTH_CAM_H_M", 1.0); pitch = envd("RG_DEPTH_PITCH_DEG", 15.0) * M_PI / 180; hfov = envd("RG_DEPTH_HFOV_DEG", 65.0) * M_PI / 180;
    focal = (W / 2.0) / tan(hfov / 2); pcx = envd("RG_DEPTH_CX", W / 2.0); pcy = envd("RG_DEPTH_CY", H / 2.0);
    bumper_f = envd("RG_DEPTH_BUMPER_FRAC", 0.05); band_top = envd("RG_DEPTH_BAND_TOP", 0.70);
    band_l = envd("RG_DEPTH_BAND_L", 0.05); band_r = envd("RG_DEPTH_BAND_R", 0.95);
    roi_top = envd("RG_DEPTH_ROI_TOP", 0.20); roi_l = envd("RG_DEPTH_ROI_L", 0.15); roi_r = envd("RG_DEPTH_ROI_R", 0.85);
    min_r = envd("RG_DEPTH_FIT_MIN_R", 0.6); ratio = envd("RG_DEPTH_OBST_RATIO", 0.8); max_m = envd("RG_DEPTH_MAX_M", 5.0);
    min_frac = envd("RG_DEPTH_MIN_FRAC", 0.02); wall_frac = envd("RG_DEPTH_WALL_FRAC", 0.5);
    nthreads = (int)envd("RG_DEPTH_THREADS", DEPTH_THREADS); if (nthreads < 1) nthreads = 1; if (nthreads > DEPTH_MAXTHR) nthreads = DEPTH_MAXTHR;
}
static double inv_z(double v) {                 /* floor inverse distance (1/m) of frame row v, or -1 at / above the horizon */
    double b = pitch + atan((v + 0.5 - pcy) / focal);
    return b < 1.0 * M_PI / 180 ? -1 : tan(b) / cam_h;
}
static float sample(const ncnn::Mat &d, float x, float y) {   /* bilinear, frame pixel (x, y) -> depth map */
    float u = (x + 0.5f) * d.w / W - 0.5f, v = (y + 0.5f) * d.h / H - 0.5f;
    u = std::min(std::max(u, 0.f), d.w - 1.f); v = std::min(std::max(v, 0.f), d.h - 1.f);
    int u0 = (int)u, v0 = (int)v, u1 = std::min(u0 + 1, d.w - 1), v1 = std::min(v0 + 1, d.h - 1);
    float a = u - u0, b = v - v0; const float *r0 = d.row(v0), *r1 = d.row(v1);
    return (1 - b) * ((1 - a) * r0[u0] + a * r0[u1]) + b * ((1 - a) * r1[u0] + a * r1[u1]);
}
struct Fit { int ok, n, kept; double s, t, r; };
/* Floor fit on row medians: for each frame row of the band, the median of d over the band columns (robust while an obstacle covers less
 * than half of the row), then a least-squares line d = s * (1/Z(row)) + t over the rows; r = correlation over the rows. n = rows. */
static Fit fit_floor(const ncnn::Mat &d) {
    Fit F; memset(&F, 0, sizeof(F));
    int y1 = (int)lround(H * (1 - bumper_f)), y0 = (int)lround(H * band_top), x0 = (int)lround(W * band_l), x1 = (int)lround(W * band_r);
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, syy = 0; std::vector<float> row;
    for (int y = y0; y < y1; y++) {
        double iz = inv_z(y); if (iz <= 0) return F;           /* band at / above the horizon: no fit */
        row.clear(); for (int x = x0; x < x1; x += 2) row.push_back(sample(d, x, y));
        if (row.empty()) return F;
        std::nth_element(row.begin(), row.begin() + row.size() / 2, row.end()); double m = row[row.size() / 2];
        n++; sx += iz; sy += m; sxx += iz * iz; sxy += iz * m; syy += m * m;
    }
    F.n = F.kept = (int)n;
    double vx = n * sxx - sx * sx, vy = n * syy - sy * sy;
    if (n < 8 || vx <= 0) return F;
    F.s = (n * sxy - sx * sy) / vx; F.t = (sy - F.s * sx) / n; F.r = vy > 0 ? (n * sxy - sx * sy) / sqrt(vx * vy) : 0;
    F.ok = F.s > 0 && F.r >= min_r;
    return F;
}
/* fills r (state, cls, dist_cm, box, n_det, score_pm); returns the fit */
static Fit analyse(const ncnn::Mat &d, ai_ovl_t *r) {
    Fit F = fit_floor(d);
    r->magic = DEPTHMAGIC; r->cls = 0xFF; r->score_pm = (uint32_t)lround(std::max(F.r, 0.0) * 1000);
    if (!F.ok) { r->state = AI_NODIST; return F; }
    int y0 = (int)lround(H * roi_top), y1 = (int)lround(H * (1 - bumper_f)), x0 = (int)lround(W * roi_l), x1 = (int)lround(W * roi_r);
    struct P { float z; int16_t x, y; }; std::vector<P> ob; int nroi = 0;
    for (int y = y0; y < y1; y += 2) {
        double iz = inv_z(y), zf = iz > 0 ? 1 / iz : 1e9;
        for (int x = x0; x < x1; x += 2) {
            nroi++; double dd = sample(d, x, y) - F.t; if (dd <= 1e-6) continue;
            double z = F.s / dd;
            if (z < max_m && z < ratio * zf) ob.push_back(P{(float)z, (int16_t)x, (int16_t)y});
        }
    }
    r->n_det = (uint32_t)ob.size();
    if (ob.empty() || (double)ob.size() < min_frac * nroi) { r->state = AI_CLEAR; return F; }
    std::vector<float> zs; for (const P &p : ob) zs.push_back(p.z);
    std::nth_element(zs.begin(), zs.begin() + zs.size() / 10, zs.end()); float dist = zs[zs.size() / 10];
    int bx0 = W, by0 = H, bx1 = 0, by1 = 0;
    for (const P &p : ob) if (p.z <= dist * 1.25f) { bx0 = std::min<int>(bx0, p.x); by0 = std::min<int>(by0, p.y); bx1 = std::max<int>(bx1, p.x + 2); by1 = std::max<int>(by1, p.y + 2); }
    r->state = AI_OBST; r->dist_cm = (uint32_t)std::min(65534.0, std::round(dist * 100.0));
    r->cls = (bx1 - bx0) >= wall_frac * (x1 - x0) ? DCLS_WALL : DCLS_OBST;
    r->x1 = (int16_t)bx0; r->y1 = (int16_t)by0; r->x2 = (int16_t)std::min(bx1, W); r->y2 = (int16_t)std::min(by1, H);
    return F;
}
static ncnn::Mat infer(ncnn::Net &net, const uint8_t *gray) {
    ncnn::Mat in = ncnn::Mat::from_pixels_resize(gray, ncnn::Mat::PIXEL_GRAY2RGB, W, H, IN_W, IN_H);
    const float mean[3] = {0.485f * 255.f, 0.456f * 255.f, 0.406f * 255.f}, norm[3] = {1.f / (0.229f * 255.f), 1.f / (0.224f * 255.f), 1.f / (0.225f * 255.f)};
    in.substract_mean_normalize(mean, norm);
    ncnn::Extractor ex = net.create_extractor(); ex.input("image", in);
    ncnn::Mat out; ex.extract("depth", out); return out;
}
static int load_net(ncnn::Net &net, const char *dir) {
    char pp[256], bp[256]; snprintf(pp, sizeof(pp), "%s/%s.param", dir, DEPTH_MODEL); snprintf(bp, sizeof(bp), "%s/%s.bin", dir, DEPTH_MODEL);
    net.opt.use_vulkan_compute = false; net.opt.num_threads = nthreads; net.opt.lightmode = true;
    return net.load_param(pp) || net.load_model(bp);
}

static depth_shm_t *S;
static void set_sporadic(int prio, int *pol_out, int *prio_out) {   /* on the CALLING thread */
    struct sched_param sp; memset(&sp, 0, sizeof(sp));
    sp.sched_priority = prio; sp.sched_ss_low_priority = DEPTH_LOW_PRIO; sp.sched_ss_max_repl = 5;
    int64_t b = (int64_t)envd("RG_DEPTH_BUDGET_MS", DEPTH_BUDGET_MS) * 1000000LL, T = (int64_t)envd("RG_DEPTH_PERIOD_MS", DEPTH_PERIOD_MS) * 1000000LL;
    sp.sched_ss_repl_period.tv_sec = T / 1000000000LL; sp.sched_ss_repl_period.tv_nsec = T % 1000000000LL;
    sp.sched_ss_init_budget.tv_sec = b / 1000000000LL; sp.sched_ss_init_budget.tv_nsec = b % 1000000000LL;
    int e = pthread_setschedparam(pthread_self(), SCHED_SPORADIC, &sp);
    int pol = 0; struct sched_param g; pthread_getschedparam(pthread_self(), &pol, &g);
    if (pol_out) *pol_out = pol;
    if (prio_out) *prio_out = g.sched_priority;
    logf_("sched: tid %d SCHED_SPORADIC prio %d low %d budget %lld/%lld ms -> rc=%d now policy=%d prio=%d\n", (int)pthread_self(), prio, DEPTH_LOW_PRIO,
          (long long)(b / 1000000), (long long)(T / 1000000), e, pol, g.sched_priority);
}
/* Every compute thread (OpenMP thread 0 = this main thread, 1.. = libgomp workers, the same pool ncnn uses) records what it inherited and
 * then sets SCHED_SPORADIC on itself explicitly. Called after the warm-up (which created the pool), so these are the threads ncnn uses. */
static void register_threads(void) {
    S->nthr = (uint32_t)nthreads;
#pragma omp parallel num_threads(nthreads)
    {
        int i = omp_get_thread_num(), pol = 0, pr = 0; struct sched_param g;
        pthread_getschedparam(pthread_self(), &pol, &g);
        if (i < DEPTH_MAXTHR) { S->thr_inh_pol[i] = pol; S->thr_inh_prio[i] = g.sched_priority; }
        unsigned rm = 0, im = 0; rg_runmask(0, 0, &rm, &im);   /* read only: C10 CPU pinning inherited from the supervisor */
        logf_("thread %d tid %d inherited policy=%d prio=%d (SCHED_SPORADIC=%d) runmask=0x%x inherit_mask=0x%x\n", i, (int)pthread_self(), pol, g.sched_priority,
              SCHED_SPORADIC, rm, im);
        set_sporadic(DEPTH_PRIO, &pol, &pr);
        if (i < DEPTH_MAXTHR) { S->thr_tid[i] = (int)pthread_self(); S->thr_pol[i] = pol; S->thr_prio[i] = pr; }
    }
}
static void do_fault(int f) {
    S->fault = (uint32_t)f; S->t_fault = now_ns();
    logf_("FAULT %c at %lld\n", f, (long long)S->t_fault);
    if (f == 'c') { volatile int *p = NULL; *p = 1; }
    else if (f == 's') {                                        /* every compute thread raises itself above rear_view (40); budget stays */
        int64_t t0 = now_ns();
#pragma omp parallel num_threads(nthreads)
        {
            int i = omp_get_thread_num(), pol = 0, pr = 0;
            set_sporadic(45, &pol, &pr);
            if (i < DEPTH_MAXTHR) { S->spin_tid[i] = (int)pthread_self(); S->spin_pol[i] = pol; S->spin_prio_t[i] = pr; }
#pragma omp barrier
#pragma omp single nowait
            { int mn = 1000; for (int k = 0; k < nthreads && k < DEPTH_MAXTHR; k++) mn = std::min(mn, (int)S->spin_prio_t[k]); S->spin_prio = (uint32_t)mn; }
            volatile double x = 1.0;
            for (;;) { for (int k = 0; k < 2000; k++) x = x * 1.0000001 + 0.5; if (now_ns() - t0 > 10000000000LL) _exit(99); }   /* test safety: 10 s */
        }
    } else if (f == 'b') {
        int pfd[2]; if (pipe(pfd) == 0) { char c; for (;;) if (read(pfd[0], &c, 1) < 0 && errno != EINTR) break; }
        for (;;) sleep(1000);
    } else if (f == 'm') {
        int64_t t0 = now_ns(); uint32_t mb = 0;
        for (;;) {
            void *p = malloc(1 << 20);
            if (p) { memset(p, 0x5a, 1 << 20); S->mem_mb = ++mb; }
            else sleep_ns(10000000LL);
            if (now_ns() - t0 > 20000000000LL) _exit(98);       /* test safety: 20 s */
        }
    }
}
static void log_vmstat(const char *when) {   /* QNX: address-space / RSS numbers of this process */
    FILE *f = fopen("/proc/self/vmstat", "r"); if (!f) return;
    char line[256]; logf_("vmstat %s:", when);
    while (fgets(line, sizeof(line), f)) if (strstr(line, "as_stats") || strstr(line, "vmem") || strstr(line, "rss")) { line[strcspn(line, "\n")] = 0; logf_(" %s", line); }
    logf_("\n"); fclose(f);
}

int main(int argc, char **argv) {
    read_config();
    omp_set_dynamic(0); omp_set_num_threads(nthreads);
    const char *dir = getenv("RG_DEPTH_MODEL_DIR") ? getenv("RG_DEPTH_MODEL_DIR") : DEPTH_DIR;
    if (argc >= 3 && !strcmp(argv[1], "selftest")) {
        static uint8_t g[FRAME_BYTES]; long idx = argc > 3 ? atol(argv[3]) : 0;
        FILE *f = fopen(argv[2], "rb"); if (!f || fseek(f, idx * FRAME_BYTES, SEEK_SET) || fread(g, 1, FRAME_BYTES, f) != FRAME_BYTES) { fprintf(stderr, "cannot read frame %ld of %s\n", idx, argv[2]); return 1; }
        fclose(f);
        ncnn::Net net; if (load_net(net, dir)) { fprintf(stderr, "cannot load model %s/%s.*\n", dir, DEPTH_MODEL); return 3; }
        ncnn::Mat d; for (int i = 0; i < 4; i++) { int64_t t0 = now_ns(); d = infer(net, g); printf("TIME %d %.1f ms threads %d\n", i, (now_ns() - t0) / 1e6, nthreads); }
        ai_ovl_t r; memset(&r, 0, sizeof(r)); Fit F = analyse(d, &r);
        printf("FIT ok=%d n=%d kept=%d s=%.4f t=%.4f r=%.3f\n", F.ok, F.n, F.kept, F.s, F.t, F.r);
        printf("RESULT state=%u (1 no depth distance, 2 clear, 3 obstacle) label=%s dist_m=%.2f box=%d,%d,%d,%d obstacle_px=%u\n", r.state,
               r.cls == DCLS_WALL ? "WALL" : r.cls == DCLS_OBST ? "OBSTACLE" : "-", r.dist_cm / 100.0, r.x1, r.y1, r.x2, r.y2, r.n_det);
        printf("CONFIG UNCALIBRATED cam_h_m=%.2f pitch_deg=%.1f hfov_deg=%.1f focal_px=%.1f horizon_row=%.1f bumper_frac=%.2f band_top=%.2f\n", cam_h, pitch * 180 / M_PI,
               hfov * 180 / M_PI, focal, pcy - focal * tan(pitch), bumper_f, band_top);
        if (argc > 4) {   /* frame | depth map, both 256x192 */
            float mn = 1e9f, mx = -1e9f; for (int y = 0; y < d.h; y++) for (int x = 0; x < d.w; x++) { mn = std::min(mn, d.row(y)[x]); mx = std::max(mx, d.row(y)[x]); }
            FILE *o = fopen(argv[4], "wb"); fprintf(o, "P5\n%d %d\n255\n", 2 * W, H);
            for (int y = 0; y < H; y++) { fwrite(g + y * W, 1, W, o); for (int x = 0; x < W; x++) { uint8_t v = (uint8_t)lround(255.0 * (sample(d, x, y) - mn) / std::max(mx - mn, 1e-6f)); fputc(v, o); } }
            fclose(o); printf("wrote %s\n", argv[4]);
        }
        return 0;
    }
    lg = fopen("/tmp/rg_ai_depth.log", "a");
    int nf = open("/dev/null", O_RDWR); if (nf >= 0) { dup2(nf, 1); dup2(nf, 2); }
    set_sporadic(DEPTH_PRIO, NULL, NULL);
    struct rlimit rl; getrlimit(RLIMIT_AS, &rl);
    logf_("ai_depth start pid %d threads %d RLIMIT_AS %lld MB  UNCALIBRATED cam_h_m=%.2f pitch_deg=%.1f hfov_deg=%.1f bumper_frac=%.2f band_top=%.2f fit_min_r=%.2f\n",
          getpid(), nthreads, rl.rlim_cur == RLIM_INFINITY ? -1LL : (long long)(rl.rlim_cur >> 20), cam_h, pitch * 180 / M_PI, hfov * 180 / M_PI, bumper_f, band_top, min_r);
    const ctl_t *C = NULL;
    { int fd = shm_open(SHM_NAME, O_RDONLY, 0); if (fd >= 0) { void *p = mmap(NULL, sizeof(ctl_t), PROT_READ, MAP_SHARED, fd, 0); close(fd); if (p != MAP_FAILED) C = (const ctl_t *)p; } }
    if (!C) { logf_("no control block (stack not started?)\n"); sleep_ns(1000000000LL); return 2; }
    int fd = shm_open(DEPTH_SHM, O_RDWR | O_CREAT, 0644);
    if (fd < 0 || ftruncate(fd, sizeof(depth_shm_t)) < 0) { logf_("cannot create %s\n", DEPTH_SHM); sleep_ns(1000000000LL); return 2; }
    S = (depth_shm_t *)mmap(NULL, sizeof(depth_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); close(fd);
    if (S == MAP_FAILED) { logf_("mmap %s failed\n", DEPTH_SHM); sleep_ns(1000000000LL); return 2; }
    S->t_start = S->t_beat = now_ns(); S->t_ready = 0; S->fault = 0; S->mem_mb = 0; S->spin_prio = 0; S->magic = DEPTHMAGIC;
    for (int i = 0; i < DEPTH_MAXTHR; i++) S->spin_tid[i] = S->spin_pol[i] = S->spin_prio_t[i] = 0;
    int last_fault = C->depth_fault_seq;
    ncnn::Net net;
    if (load_net(net, dir)) { logf_("ERROR cannot load model %s/%s.param/.bin\n", dir, DEPTH_MODEL); return 3; }   /* exit 3: not retried */
    static uint8_t pix[FRAME_BYTES];
    memset(pix, 128, sizeof(pix)); infer(net, pix);              /* warm-up: also creates the OpenMP worker threads */
    register_threads();
    S->t_ready = now_ns();
    logf_("model loaded and warmed up in %.1f ms\n", (S->t_ready - S->t_start) / 1e6); log_vmstat("ready");
    const disp_t *D = NULL; int64_t d_try = 0; uint32_t last_seq = 0; int64_t last_cap = 0; int logged = 0;
    for (;;) {
        int64_t now = now_ns(); S->t_beat = now;
        if (C->depth_fault_seq != last_fault) { last_fault = C->depth_fault_seq; do_fault(C->depth_fault); }
        if (!D) {
            if (now - d_try > 100000000LL) { d_try = now; int f2 = shm_open(DISP_SHM, O_RDONLY, 0); if (f2 >= 0) { void *p = mmap(NULL, sizeof(disp_t), PROT_READ, MAP_SHARED, f2, 0); close(f2); if (p != MAP_FAILED) D = (const disp_t *)p; } }
            sleep_ns(5000000LL); continue;
        }
        uint32_t g1 = __atomic_load_n(&D->gen, __ATOMIC_ACQUIRE);
        if (g1 & 1 || D->kind != D_FRAME || (D->seq == last_seq && D->t_cap == last_cap)) { sleep_ns(5000000LL); continue; }
        uint32_t seq = D->seq; int64_t t_cap = D->t_cap;
        memcpy(pix, (const void *)D->pix, FRAME_BYTES); __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&D->gen, __ATOMIC_RELAXED) != g1) continue;
        last_seq = seq; last_cap = t_cap;
        int64_t t0 = now_ns(); ncnn::Mat d = infer(net, pix);
        ai_ovl_t r; memset(&r, 0, sizeof(r)); Fit F = analyse(d, &r); int64_t t1 = now_ns();
        r.ai_seq = seq; r.ai_t_cap = t_cap; r.ai_t_done = t1; r.infer_us = (uint32_t)((t1 - t0) / 1000);
        __atomic_fetch_add(&S->gen, 1, __ATOMIC_ACQ_REL);
        S->r = r; S->n_results++; S->fit_s = (float)F.s; S->fit_t = (float)F.t; S->fit_r = (float)F.r; S->fit_ok = (uint32_t)F.ok; if (!F.ok) S->n_fit_fail++;
        __atomic_fetch_add(&S->gen, 1, __ATOMIC_RELEASE);
        if (logged < 3) { logged++; logf_("result %u: infer+fit %.1f ms fit ok=%d s=%.4f t=%.4f r=%.3f state=%u dist_cm=%u\n", S->n_results, (t1 - t0) / 1e6, F.ok, F.s, F.t, F.r, r.state, r.dist_cm); if (logged == 3) log_vmstat("after 3 results"); }
    }
}
