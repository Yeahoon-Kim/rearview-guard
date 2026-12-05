/* ai_inline: the AI detector linked INTO rear_view (binary rear_view_inline, control configuration RG_AI=inline, test C9b only).
 * To be sure the inline AI is the same code as the separate process, this file compiles src/ai_dist.cpp unchanged (its main() is
 * renamed and never called) and only adds two C entry points used by src/rear_view.c built with -DRG_INLINE:
 *   rg_ai_inline_init()          load NanoDet-Plus-m 416 (RG_AI_MODEL_DIR, default BASE "ai"), one thread, plus the same warm-up run
 *   rg_ai_inline_detect(gray, r) the same detect() + nearest() + timing as one iteration of ai_dist's main loop */
#define main rg_ai_dist_main_unused
#include "ai_dist.cpp"
#undef main

static ncnn::Net g_net;
static float g_thr;
static uint8_t g_bgr[FRAME_BYTES * 3];

extern "C" int rg_ai_inline_init(void) {
    read_config();
    const char *dir = getenv("RG_AI_MODEL_DIR") ? getenv("RG_AI_MODEL_DIR") : BASE "ai";
    g_thr = (float)envd("RG_AI_SCORE", 0.35);
    if (load_net(g_net, dir)) return 3;
    static uint8_t pix[FRAME_BYTES];
    memset(pix, 128, sizeof(pix)); gray_bgr(pix, g_bgr); detect(g_net, g_bgr, W, H, g_thr);   /* warm-up, as in ai_dist */
    return 0;
}

extern "C" void rg_ai_inline_detect(const uint8_t *gray, ai_ovl_t *r) {
    gray_bgr(gray, g_bgr);
    int64_t t0 = now_ns(); std::vector<Obj> v = detect(g_net, g_bgr, W, H, g_thr); int64_t t1 = now_ns();
    nearest(v, r); r->ai_t_done = t1; r->infer_us = (uint32_t)((t1 - t0) / 1000);
}
