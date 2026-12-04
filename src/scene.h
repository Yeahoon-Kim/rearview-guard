/* scene.h - optional frame sources for cam_drv (default synthetic frame is unchanged; this is an addition).
 *   RG_CAM unset or "default": moving square (used for all measurements)
 *   RG_CAM=scene            : synthetic reversing scene (road, guide lines, obstacle that approaches), frame number and time stamped
 *   RG_CAM=raw:<file>       : loop a raw 256x192 8-bit grayscale file (made from a video by scripts/video_to_raw.sh); frame number/time stamped
 * Same frame size, same 30 fps, same header/checksum/freshness rules for every source. The scene is a pure function of the
 * sequence number, so host/viewer.py can re-create it exactly (host/scene.py) and check every received frame. */
#ifndef SCENE_H
#define SCENE_H
#include "rg.h"
static const char FONT_CHARS[] = "0123456789:.FT ";
static const uint8_t FONT[15][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},{0x1F,0x01,0x02,0x04,0x08,0x08,0x08},{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},{0x00,0x04,0x00,0x00,0x04,0x00,0x00},{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},{0x1F,0x04,0x04,0x04,0x04,0x04,0x04},{0,0,0,0,0,0,0}};
static inline int scene_xl(int y) { return 110 - (y - 100) * 50 / 91; }
static inline int scene_xr(int y) { return 146 + (y - 100) * 50 / 91; }
/* static part: sky, ground, road, guide lines (does not depend on the frame number) */
static void scene_base(uint8_t *img) {
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int p;
            if (y < 80) p = 150 + y / 2;
            else {
                int hw = (y - 80) * 100 / 112 + 2, dx = x > 128 ? x - 128 : 128 - x;
                p = dx <= hw ? 60 + (y - 80) / 6 : 100 - (y - 80) / 4;
            }
            if (y >= 100) {
                int xl = scene_xl(y), xr = scene_xr(y), v = y < 130 ? 230 : y < 160 ? 200 : 255;
                if ((x == xl || x == xl + 1) || (x == xr || x == xr - 1)) p = v;
                if ((y == 122 || y == 123 || y == 152 || y == 153 || y == 188 || y == 189) && x >= xl && x <= xr) p = 255;
            }
            img[y * W + x] = (uint8_t)p;
        }
}
/* frame-dependent part: approaching obstacle (10 s cycle), then the stamp bar (frame number and time) */
static void scene_dynamic(uint8_t *img, uint32_t seq) {
    int k = (int)(seq % 300), w = 16 + k * 100 / 300, h = w * 3 / 4, yb = 100 + k * 80 / 300;
    int x0 = 128 - w / 2, x1 = x0 + w, y0 = yb - h;
    for (int y = y0; y < yb; y++)
        for (int x = x0; x < x1; x++)
            if (x >= 0 && x < W && y >= 0 && y < H) img[y * W + x] = (x == x0 || x == x1 - 1 || y == y0 || y == yb - 1) ? 250 : 35;
}
static void stamp(uint8_t *img, uint32_t seq) {
    unsigned ms = (unsigned)((unsigned long long)seq * 1000 / 30);
    char t[24]; snprintf(t, sizeof(t), "F%06u T%02u:%02u.%u", seq % 1000000, (ms / 60000) % 100, (ms / 1000) % 60, (ms / 100) % 10);
    memset(img, 0, W * 9);
    for (int c = 0; t[c]; c++) {
        int gi = 14; for (int i = 0; i < 15; i++) if (FONT_CHARS[i] == t[c]) gi = i;
        for (int r = 0; r < 7; r++) for (int b = 0; b < 5; b++) if (FONT[gi][r] & (0x10 >> b)) img[(1 + r) * W + 2 + c * 6 + b] = 255;
    }
}
#endif
