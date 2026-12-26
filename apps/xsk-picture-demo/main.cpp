// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// Pictures, drawn only through xapi_* calls.
//
// This is the shape an XJ380 image program has: ask how big the file is, then
// draw it into a rectangle the layout already decided. Nothing here includes an
// XJGUI header, and nothing knows whether the pixels came from a kernel decoder
// or from stb_image.
//
// Four calls, one window:
//   GET_PIC_SIZE     the file's own size, before any layout decision
//   DRAW_PNG         the same file at 24, 48 and 96 px — the scaling is ours
//   DRAW_PICTURE     a second file filling a panel
//   LOAD_PICTURE     decode once into an XCOLORA buffer, then paint the buffer
//                    back with DrawPoint, which proves the bytes really landed

#include "x3api.h"
#include "xskkpi/xskkpi.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

HDLE g_win = nullptr;
char g_dir[512] = "/system/resources/icons";
uint32_t g_icon_w = 0, g_icon_h = 0;
uint32_t g_panel_w = 0, g_panel_h = 0;
XCOLORA* g_pixels = nullptr;
uint32_t g_pixels_ok = 0;

constexpr uint32_t kHead = 0x2D7FF9;
constexpr uint32_t kSheet = 0xF4F6FA;
constexpr uint32_t kInk = 0x1B1E23;
constexpr uint32_t kDim = 0x6B7480;
constexpr uint32_t kCard = 0xFFFFFF;
constexpr uint32_t kEdge = 0xD7DCE4;

void path_of(char* out, size_t n, const char* name) {
    std::snprintf(out, n, "%s/%s", g_dir, name);
}

void draw() {
    if (!g_win) return;
    xapi_DrawRect(g_win, 0, 0, 519, 379, kSheet, true);
    xapi_DrawRect(g_win, 0, 0, 519, 44, kHead, true);
    xapi_DrawText(g_win, 16, 8, (char*)"图片", 16, 0xFFFFFF);
    xapi_DrawText(g_win, 66, 15, (char*)"xapi_DrawPNG / DrawPicture / LoadPicture / GetPicSize", 9,
                  0xD8E7FF);

    char file[640];
    char buf[256];
    path_of(file, sizeof(file), "bdown.png");

    // GET_PIC_SIZE: the answer comes from the file, not from the rectangle.
    std::snprintf(buf, sizeof(buf), "GET_PIC_SIZE  bdown.png  ->  %u × %u", g_icon_w, g_icon_h);
    xapi_DrawText(g_win, 16, 54, buf, 10, kInk);

    // One file, three sizes. If the scaling were ignored, all three would be
    // the same size and the third would overlap the panel.
    xapi_DrawText(g_win, 16, 76, (char*)"DRAW_PNG 24 / 48 / 96", 9, kDim);
    xapi_DrawRect(g_win, 14, 92, 194, 194, kCard, true);
    xapi_DrawRect(g_win, 14, 92, 194, 194, kEdge, false);
    xapi_DrawPNG(g_win, 24, 102, 24, 24, file);
    xapi_DrawPNG(g_win, 60, 102, 48, 48, file);
    xapi_DrawPNG(g_win, 92, 100, 96, 96, file);
    std::snprintf(buf, sizeof(buf), "%ux%u", g_icon_w, g_icon_h);
    xapi_DrawText(g_win, 16, 200, buf, 8, kDim);

    // DRAW_PICTURE: another file, filling a panel at its own aspect ratio.
    path_of(file, sizeof(file), "bin.png");
    xapi_DrawText(g_win, 208, 76, (char*)"DRAW_PICTURE", 9, kDim);
    xapi_DrawRect(g_win, 206, 92, 505, 194, kCard, true);
    xapi_DrawRect(g_win, 206, 92, 505, 194, kEdge, false);
    xapi_DrawPicture(g_win, 232, 100, 96, 96, file);
    std::snprintf(buf, sizeof(buf), "bin.png  %u × %u", g_panel_w, g_panel_h);
    xapi_DrawText(g_win, 208, 200, buf, 8, kDim);

    // LOAD_PICTURE: decode once into a caller-owned buffer, then paint the
    // buffer back pixel by pixel. The two swatches must match the icon above.
    xapi_DrawText(g_win, 16, 220, (char*)"LOAD_PICTURE  ->  XCOLORA buffer  ->  DrawPoint", 9,
                  kDim);
    xapi_DrawRect(g_win, 14, 236, 505, 340, kCard, true);
    xapi_DrawRect(g_win, 14, 236, 505, 340, kEdge, false);
    if (g_pixels) {
        for (uint32_t y = 0; y < 32; ++y) {
            for (uint32_t x = 0; x < 32; ++x) {
                const XCOLORA p = g_pixels[y * 32 + x];
                if (p.Alpha == 0) continue;  // straight alpha: nothing to over-blend here
                xapi_DrawPoint(g_win, 28 + x * 3, 250 + y * 3, (uint32_t)p.Red << 16 |
                                                                    (uint32_t)p.Green << 8 |
                                                                    (uint32_t)p.Blue);
            }
        }
    }
    std::snprintf(buf, sizeof(buf), "buffer 32 × 32  RGBA8  %s", g_pixels_ok ? "loaded" : "missing");
    xapi_DrawText(g_win, 140, 250, buf, 10, kInk);
    xapi_DrawText(g_win, 140, 270, (char*)"同一份像素：解码一次，之后每次绘制都不碰文件。", 10, kDim);

    xapi_DrawText(g_win, 16, 350, (char*)"xapi_* -> libxsk -> XJGUI image layer (PNG/BMP/JPEG)", 9,
                  kDim);
}

void on_message(uint64_t type, uint64_t h, uint64_t l) {
    (void)h;
    (void)l;
    if (type == MSG_CLOSE) g_win = nullptr;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && argv[1] && *argv[1]) {
        std::snprintf(g_dir, sizeof(g_dir), "%s", argv[1]);
    }

    char file[640];
    path_of(file, sizeof(file), "bdown.png");
    xapi_GetPicSize(&g_icon_w, &g_icon_h, file);
    path_of(file, sizeof(file), "bin.png");
    xapi_GetPicSize(&g_panel_w, &g_panel_h, file);

    g_pixels = (XCOLORA*)std::calloc(32 * 32, sizeof(XCOLORA));
    path_of(file, sizeof(file), "bdown.png");
    if (g_pixels && xapi_LoadPicture(g_pixels, 32, 32, file)) g_pixels_ok = 1;

    XWINDOW desc{};
    desc.width = 520;
    desc.height = 380;
    desc.title = (char*)"图片";
    desc.sets = XWIN_NORMAL;
    xapi_CreateWindow(&g_win, &desc);
    if (!g_win) {
        std::fprintf(stderr, "xsk-picture-demo: no window (no display?)\n");
        return 1;
    }
    xapi_SetMsgProc(g_win, on_message);
    draw();

    while (g_win) {
        xapi_Sleep(50);
        draw();
    }

    if (g_pixels) std::free(g_pixels);
    return 0;
}
