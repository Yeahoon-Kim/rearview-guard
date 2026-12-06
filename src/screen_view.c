/* screen_view: optional QNX Screen output of the rear view (low priority, separate process, best effort).
 *   screen_view            (started and restarted by the supervisor when RG_SCREEN is not "off")
 * Reads the display mailbox (DISP_SHM, written by rear_view AFTER it has sent a frame / warning on the display path, see rg.h)
 * and draws it into a QNX Screen window: the camera picture (2x), or a red CAMERA FAULT screen with the reason, or "not in reverse".
 * It never shows an old picture: a frame is drawn only if rear_view sent it at most 300 ms ago (same watchdog as the host viewer),
 * otherwise "NO SIGNAL".
 * This SDP has no graphics board-support package, so Screen runs with the software blitter (screen-sw) on a virtual display, and
 * the picture is seen through QNX vncserv (TCP 5900 in the VM). If the Screen server is not running, screen_view starts it (and
 * vncserv) from BASE "screen/" (copied from the SDP by `make deploy`, scripts/screen_put.sh) at priority SCR_SERVER_PRIO.
 * Isolation from the rear view: priority SCR_VIEW_PRIO (12) is below rear_view (40), cam_drv (45), gear_svc (48) and the
 * supervisor (50); rear_view never waits for this process (it only writes the mailbox), and a crash or hang here changes nothing
 * there. Statistics (posts, lag from rear_view's send to screen_post_window) go to /tmp/rg_screen_view.log, not to stdout.
 * Optional AI distance (RG_AI): rear_view's overlay record for the frame (ai_ovl_t in the mailbox) is drawn as a box and a colour band
 * under the picture (red < 1.0 m, amber < 2.0 m, green otherwise), "NO OBSTACLE DETECTED", or a grey "NO DISTANCE" band. The age is
 * checked again when drawing: a distance about a frame captured more than 500 ms ago is never drawn.
 * Optional depth distance (RG_DEPTH): the band shows the NEAREST obstacle of the two sources (rg_nearest(), each source's age re-checked
 * here: detection 500 ms, depth 800 ms): depth -> "WALL" / "OBSTACLE", detection -> class name; a person or animal detection gets a magenta
 * band and a thick box ("CHECK BEHIND"). A second line shows each source on its own (e.g. "DEPTH: NO DEPTH DISTANCE"). */
#include "rg.h"
#include <screen/screen.h>
#include <stdarg.h>

#define SCR_VIEW_PRIO 12
#define SCR_SERVER_PRIO 11
#define SHOW_MAX_AGE_NS 300000000LL       /* draw a frame only if it was sent <= 300 ms ago */
#define POLL_NS 8000000LL

static FILE *lg;
static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...) {
    if (!lg) return;
    va_list ap; va_start(ap, fmt); vfprintf(lg, fmt, ap); va_end(ap); fflush(lg);
}

/* 5x7 font, rows top to bottom, '#' = on. Lower case is drawn as upper case. */
static const char *COCO[80] = {"PERSON", "BICYCLE", "CAR", "MOTORCYCLE", "AIRPLANE", "BUS", "TRAIN", "TRUCK", "BOAT", "TRAFFIC LIGHT", "FIRE HYDRANT",
    "STOP SIGN", "PARKING METER", "BENCH", "BIRD", "CAT", "DOG", "HORSE", "SHEEP", "COW", "ELEPHANT", "BEAR", "ZEBRA", "GIRAFFE", "BACKPACK", "UMBRELLA",
    "HANDBAG", "TIE", "SUITCASE", "FRISBEE", "SKIS", "SNOWBOARD", "SPORTS BALL", "KITE", "BASEBALL BAT", "BASEBALL GLOVE", "SKATEBOARD", "SURFBOARD",
    "TENNIS RACKET", "BOTTLE", "WINE GLASS", "CUP", "FORK", "KNIFE", "SPOON", "BOWL", "BANANA", "APPLE", "SANDWICH", "ORANGE", "BROCCOLI", "CARROT",
    "HOT DOG", "PIZZA", "DONUT", "CAKE", "CHAIR", "COUCH", "POTTED PLANT", "BED", "DINING TABLE", "TOILET", "TV", "LAPTOP", "MOUSE", "REMOTE", "KEYBOARD",
    "CELL PHONE", "MICROWAVE", "OVEN", "TOASTER", "SINK", "REFRIGERATOR", "BOOK", "CLOCK", "VASE", "SCISSORS", "TEDDY BEAR", "HAIR DRIER", "TOOTHBRUSH"};
static const char *FONT[][8] = {
    {"A", ".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}, {"B", "####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."},
    {"C", ".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."}, {"D", "####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."},
    {"E", "#####", "#....", "#....", "####.", "#....", "#....", "#####"}, {"F", "#####", "#....", "#....", "####.", "#....", "#....", "#...."},
    {"G", ".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"}, {"H", "#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"},
    {"I", ".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}, {"J", "..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."},
    {"K", "#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}, {"L", "#....", "#....", "#....", "#....", "#....", "#....", "#####"},
    {"M", "#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}, {"N", "#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"},
    {"O", ".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}, {"P", "####.", "#...#", "#...#", "####.", "#....", "#....", "#...."},
    {"Q", ".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}, {"R", "####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"},
    {"S", ".####", "#....", "#....", ".###.", "....#", "....#", "####."}, {"T", "#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."},
    {"U", "#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}, {"V", "#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."},
    {"W", "#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}, {"X", "#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"},
    {"Y", "#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}, {"Z", "#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"},
    {"0", ".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."}, {"1", "..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."},
    {"2", ".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}, {"3", "#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."},
    {"4", "...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}, {"5", "#####", "#....", "####.", "....#", "....#", "#...#", ".###."},
    {"6", "..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."}, {"7", "#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."},
    {"8", ".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}, {"9", ".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."},
    {"-", ".....", ".....", ".....", "#####", ".....", ".....", "....."}, {".", ".....", ".....", ".....", ".....", ".....", ".##..", ".##.."},
    {":", ".....", ".##..", ".##..", ".....", ".##..", ".##..", "....."}, {"/", "....#", "...#.", "...#.", "..#..", ".#...", ".#...", "#...."},
    {"(", "...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#."}, {")", ".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..."},
    {"=", ".....", ".....", "#####", ".....", "#####", ".....", "....."}, {",", ".....", ".....", ".....", ".....", ".##..", "..#..", ".#..."},
};

static int SW, SH, stride;                 /* display / buffer size, stride in bytes */
static uint8_t *fb;                        /* current back buffer */
static inline uint32_t rgb(int r, int g, int b) { return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b; }   /* SCREEN_FORMAT_RGBX8888 = one 32-bit word, R in bits 16-23 */
static void fill(int x0, int y0, int w, int h, uint32_t c) {
    for (int y = y0; y < y0 + h && y < SH; y++) { if (y < 0) continue; uint32_t *r = (uint32_t *)(fb + y * stride);
        for (int x = x0; x < x0 + w && x < SW; x++) if (x >= 0) r[x] = c; }
}
static void text(int x, int y, int s, uint32_t c, const char *t) {   /* s = pixel scale */
    for (; *t; t++, x += 6 * s) {
        char ch = (*t >= 'a' && *t <= 'z') ? *t - 32 : *t;
        for (size_t g = 0; g < sizeof(FONT) / sizeof(FONT[0]); g++) if (FONT[g][0][0] == ch) {
            for (int ry = 0; ry < 7; ry++) for (int rx = 0; rx < 5; rx++) if (FONT[g][1 + ry][rx] == '#') fill(x + rx * s, y + ry * s, s, s, c);
            break;
        }
    }
}
static int text_w(int s, const char *t) { return (int)strlen(t) * 6 * s - s; }

static int dev_exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
static pid_t launch(const char *exe, const char *a1, const char *a2) {   /* exec a Screen tool from BASE screen/, low priority, quiet */
    pid_t p = fork();
    if (p == 0) {
        set_rr(SCR_SERVER_PRIO); setsid();                       /* own session: not tied to the shell / ssh that started the stack */
        int n = open("/dev/null", O_RDWR); if (n >= 0) { dup2(n, 0); dup2(n, 1); dup2(n, 2); }
        setenv("LD_LIBRARY_PATH", BASE "screen", 1);
        char path[160]; snprintf(path, sizeof(path), BASE "screen/%s", exe);
        execl(path, exe, a1, a2, (char *)NULL); _exit(127);
    }
    return p;
}
static void start_screen_services(void) {
    if (dev_exists("/dev/screen")) return;
    logf_("screen server not running: starting " BASE "screen/screen and vncserv (priority %d)\n", SCR_SERVER_PRIO);
    pid_t p = launch("screen", "-c", BASE "screen/screen.conf");
    int st; if (p > 0) waitpid(p, &st, 0);                         /* screen daemonizes; the launched process returns */
    for (int i = 0; i < 300 && !dev_exists("/dev/screen"); i++) sleep_ns(10000000);
    if (!dev_exists("/dev/screen")) { logf_("ERROR: /dev/screen did not appear\n"); return; }
    launch("vncserv", "-format=rgba8888", "-name=rearview-guard");  /* serves the display on TCP 5900; not waited for */
}

int main(void) {
    set_rr(SCR_VIEW_PRIO);
    lg = fopen("/tmp/rg_screen_view.log", "a");
    int n = open("/dev/null", O_RDWR); if (n >= 0) { dup2(n, 1); dup2(n, 2); }   /* never write into the test harness output */
    signal(SIGCHLD, SIG_IGN);                                    /* vncserv is not waited for */
    int fd = -1;
    for (int i = 0; i < 500 && fd < 0; i++) { fd = shm_open(DISP_SHM, O_RDONLY, 0); if (fd < 0) sleep_ns(10000000); }
    if (fd < 0) { logf_("no display mailbox " DISP_SHM " (rear_view not running?)\n"); sleep_ns(1000000000LL); return 2; }
    const disp_t *Dm = mmap(NULL, sizeof(disp_t), PROT_READ, MAP_SHARED, fd, 0); close(fd);
    if (Dm == MAP_FAILED) { logf_("mmap mailbox failed\n"); sleep_ns(1000000000LL); return 2; }
    signal(SIGCHLD, SIG_DFL); start_screen_services(); signal(SIGCHLD, SIG_IGN);

    screen_context_t ctx; screen_window_t win; screen_buffer_t buf[2];
    if (screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT)) { logf_("screen_create_context failed (%s)\n", strerror(errno)); sleep_ns(1000000000LL); return 3; }
    int ndisp = 0; screen_get_context_property_iv(ctx, SCREEN_PROPERTY_DISPLAY_COUNT, &ndisp);
    SW = 640; SH = 480;
    if (ndisp > 0) {
        screen_display_t dl[8]; if (ndisp > 8) ndisp = 8;
        screen_get_context_property_pv(ctx, SCREEN_PROPERTY_DISPLAYS, (void **)dl);
        int sz[2] = {0, 0}; screen_get_display_property_iv(dl[0], SCREEN_PROPERTY_SIZE, sz);
        if (sz[0] >= 560 && sz[1] >= 420) { SW = sz[0]; SH = sz[1]; }
    }
    int fmt = SCREEN_FORMAT_RGBX8888, usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE, size[2] = {SW, SH}, z = 10;
    if (screen_create_window(&win, ctx) || screen_set_window_property_iv(win, SCREEN_PROPERTY_FORMAT, &fmt) ||
        screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage) || screen_set_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE, size) ||
        screen_create_window_buffers(win, 2) || screen_get_window_property_pv(win, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)buf) ||
        screen_get_buffer_property_iv(buf[0], SCREEN_PROPERTY_STRIDE, &stride)) {
        logf_("Screen window setup failed (%s)\n", strerror(errno)); sleep_ns(1000000000LL); return 3;
    }
    screen_set_window_property_iv(win, SCREEN_PROPERTY_ZORDER, &z);
    logf_("screen_view up: display %dx%d (%d displays), window RGBX8888 x2 buffers, priority %d\n", SW, SH, ndisp, SCR_VIEW_PRIO);

    static uint8_t pix[FRAME_BYTES];
    int sc = (SW - 20) / W; if ((SH - 44 - 40) / H < sc) sc = (SH - 44 - 40) / H; if (sc < 1) sc = 1;
    int px = (SW - W * sc) / 2, py = 44, pw = W * sc, ph = H * sc, sy = py + ph + 4;   /* picture area, status bar y */
    uint32_t last_gen = 1, nb = 0, posts = 0, frames = 0; int last_shown = -1; int64_t last_post = 0, last_stat = now_ns();
    int64_t lag_max = 0, lag_sum = 0; uint32_t lag_n = 0;
    for (;;) {
        sleep_ns(POLL_NS);
        uint32_t g1 = __atomic_load_n(&Dm->gen, __ATOMIC_ACQUIRE), kind, seq, reason, rid; int64_t t_send, t_cap; ai_ovl_t ai, dep;
        if (g1 & 1) continue;
        kind = Dm->kind; seq = Dm->seq; reason = Dm->reason; rid = Dm->rid; t_send = Dm->t_send; t_cap = Dm->t_cap; (void)rid;
        int newdata = g1 != last_gen;
        if (newdata && kind == D_FRAME) memcpy(pix, (const void *)Dm->pix, FRAME_BYTES);
        memcpy(&ai, (const void *)&Dm->ai, sizeof(ai)); memcpy(&dep, (const void *)&Dm->dep, sizeof(dep));
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&Dm->gen, __ATOMIC_RELAXED) != g1) continue;   /* torn read: try again */
        int64_t now = now_ns();
        int show = kind;                                             /* 0 idle, 1 frame, 2 warning, 3 engaged, 4 no signal */
        if ((kind == D_FRAME || kind == D_WARN) && now - t_send > SHOW_MAX_AGE_NS) show = 4;
        if (!newdata && show == last_shown && show != D_FRAME && now - last_post < 500000000LL) continue;
        if (!newdata && show == D_FRAME) continue;
        last_gen = g1;
        fb = NULL; screen_get_buffer_property_pv(buf[nb], SCREEN_PROPERTY_POINTER, (void **)&fb); if (!fb) continue;
        uint32_t bg = rgb(16, 18, 22); fill(0, 0, SW, SH, bg);
        fill(0, 0, SW, 40, rgb(32, 36, 44));
        text(12, 10, 3, rgb(230, 230, 230), "REARVIEW GUARD");
        const char *tag = "QNX SCREEN"; text(SW - 12 - text_w(3, tag), 10, 3, rgb(140, 175, 220), tag);
        char line[128];
        if (show == D_FRAME) {
            for (int y = 0; y < H; y++) {
                uint32_t *r0 = (uint32_t *)(fb + (py + y * sc) * stride) + px;
                for (int x = 0; x < W; x++) { uint8_t v = pix[y * W + x]; uint32_t c = rgb(v, v, v); for (int k = 0; k < sc; k++) r0[x * sc + k] = c; }
                for (int k = 1; k < sc; k++) memcpy(fb + (py + y * sc + k) * stride + px * 4, r0, (size_t)pw * 4);
            }
            fill(px, sy, pw, 28, rgb(20, 90, 40));
            snprintf(line, sizeof(line), "REVERSE - LIVE - FRAME %u - AGE %d MS", seq, (int)((now - t_cap) / 1000000)); text(px + 8, sy + 7, 2, rgb(235, 255, 235), line);
            frames++;
            near_t nr; rg_nearest(&ai, &dep, now, &nr);           /* rear_view decided both records; ages re-checked here */
            if (nr.state != AI_OFF) {
                uint32_t st = nr.state;
                uint32_t bc = st == AI_OBST ? (nr.vru ? rgb(200, 40, 200) : nr.dist_cm < DIST_RED_CM ? rgb(210, 30, 30) : nr.dist_cm < DIST_AMBER_CM ? rgb(230, 150, 0) : rgb(40, 160, 70))
                            : st == AI_CLEAR ? rgb(50, 70, 70) : rgb(85, 85, 90);
                int by = sy + 32;
                fill(px, by, pw, 28, bc);
                if (st == AI_OBST) {
                    const char *nm = nr.src == SRC_DEPTH ? (nr.cls == DCLS_WALL ? "WALL" : "OBSTACLE") : nr.cls < 80 ? COCO[nr.cls] : "OBJECT";
                    snprintf(line, sizeof(line), "%s %u.%u M - %s", nm, (nr.dist_cm + 5) / 100, ((nr.dist_cm + 5) % 100) / 10,
                             nr.vru ? "CHECK BEHIND" : nr.src == SRC_DEPTH ? "DEPTH, CAMERA ONLY" : "AI CAMERA ONLY, ASSISTIVE");   /* rounded to 0.1 m */
                    int t = nr.vru ? 6 : 3;
                    int bx0 = px + nr.x1 * sc, by0 = py + nr.y1 * sc, bx1 = px + nr.x2 * sc, by1 = py + nr.y2 * sc;
                    fill(bx0, by0, bx1 - bx0, t, bc); fill(bx0, by1 - t, bx1 - bx0, t, bc); fill(bx0, by0, t, by1 - by0, bc); fill(bx1 - t, by0, t, by1 - by0, bc);
                } else snprintf(line, sizeof(line), "%s", st == AI_CLEAR ? "NO OBSTACLE DETECTED - AI CAMERA ONLY" : "NO DISTANCE - AI RESULT TOO OLD OR MISSING");
                text(px + 8, by + 7, 2, rgb(255, 255, 255), line);
                if (nr.det != AI_OFF && nr.dep != AI_OFF && SH - (by + 32) >= 24) {   /* both sources configured: each on its own */
                    char a[40], b[40];
                    if (nr.det == AI_OBST) snprintf(a, sizeof(a), "%s %u.%u M", ai.cls < 80 ? COCO[ai.cls] : "OBJECT", (ai.dist_cm + 5) / 100, ((ai.dist_cm + 5) % 100) / 10);
                    else snprintf(a, sizeof(a), "%s", nr.det == AI_CLEAR ? "CLEAR" : "NO DISTANCE");
                    if (nr.dep == AI_OBST) snprintf(b, sizeof(b), "%s %u.%u M", dep.cls == DCLS_WALL ? "WALL" : "OBSTACLE", (dep.dist_cm + 5) / 100, ((dep.dist_cm + 5) % 100) / 10);
                    else snprintf(b, sizeof(b), "%s", nr.dep == AI_CLEAR ? "CLEAR" : "NO DEPTH DISTANCE");
                    snprintf(line, sizeof(line), "DETECT: %s / DEPTH: %s", a, b);
                    text(px + 4, by + 34, 2, rgb(190, 190, 200), line);
                }
            }
        } else if (show == D_WARN) {
            fill(px, py, pw, ph, rgb(170, 20, 20));
            int s1 = pw >= 470 ? 6 : 4;
            text(px + (pw - text_w(s1, "CAMERA FAULT")) / 2, py + ph / 2 - 60, s1, rgb(255, 255, 255), "CAMERA FAULT");
            const char *why = reason == WR_NOCAM ? "NO CAMERA DATA" : reason == WR_STALE ? "STALE FRAMES REJECTED" : reason == WR_BAD ? "BAD FRAME CONTENT" : "FAULT";
            text(px + (pw - text_w(3, why)) / 2, py + ph / 2 + 10, 3, rgb(255, 230, 230), why);
            text(px + (pw - text_w(2, "NO OLD PICTURE IS SHOWN")) / 2, py + ph / 2 + 50, 2, rgb(255, 210, 210), "NO OLD PICTURE IS SHOWN");
            fill(px, sy, pw, 28, rgb(120, 20, 20));
            snprintf(line, sizeof(line), "REVERSE - WARNING - CHECK SURROUNDINGS"); text(px + 8, sy + 7, 2, rgb(255, 235, 235), line);
        } else {
            fill(px, py, pw, ph, rgb(8, 8, 10));
            const char *m = show == D_ENGAGED ? "REVERSE: WAITING FOR CAMERA" : show == 4 ? "NO SIGNAL" : "NOT IN REVERSE";
            text(px + (pw - text_w(3, m)) / 2, py + ph / 2 - 10, 3, show == 4 ? rgb(230, 180, 60) : rgb(150, 150, 150), m);
        }
        if (SH - (sy + 28) >= 22) text(12, SH - 18, 2, rgb(110, 110, 120), "SCREEN-SW, VIRTUAL DISPLAY, VNC - NO GPU");
        int rect[4] = {0, 0, SW, SH};
        if (screen_post_window(win, buf[nb], 1, rect, 0)) { logf_("screen_post_window failed (%s): Screen server gone? exiting\n", strerror(errno)); sleep_ns(1000000000LL); return 4; }
        int64_t t_post = now_ns(); nb ^= 1; posts++; last_post = t_post; last_shown = show;
        if (show == D_FRAME) { int64_t lag = t_post - t_send; lag_sum += lag; lag_n++; if (lag > lag_max) lag_max = lag; }
        if (t_post - last_stat > 10000000000LL) {
            logf_("posts=%u frames=%u lag_send_to_post_ms mean=%.2f max=%.2f (last 10 s)\n", posts, frames, lag_n ? lag_sum / 1e6 / lag_n : 0.0, lag_max / 1e6);
            lag_sum = lag_max = 0; lag_n = 0; last_stat = t_post;
        }
    }
}
