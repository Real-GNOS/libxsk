// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI picture calls (7403 DRAW_BMP, 7404 DRAW_PNG, 7419 DRAW_PICTURE,
// 7440 GET_PIC_SIZE, 7463 LOAD_PICTURE).
//
// XJ380 decodes the file inside the kernel and blends the result into the
// window sheet; the caller only ever names a path and a destination rectangle,
// never a file format's details. The port answers with XJGUI's image layer —
// stb_image behind the same straight-alpha "over" blend the toolkit uses for its
// own icons — so a program that draws a PNG here gets the pixels it drew there.
//
// One deliberate difference: XJ380's kernelside decoders are BMP and PNG only
// for the DRAW_BMP / DRAW_PNG entry points. Here all three entry points accept
// whatever the image layer can read (PNG, BMP, JPEG, TGA, GIF, PSD, HDR), which
// is a superset. DRAW_BMP still works on BMP, so nothing that ran before stops
// running; a program that passes a JPEG to DRAW_PNG simply succeeds.

#include "internal.h"

#include "xjgui/image.h"

#include <cerrno>
#include <cstring>
#include <utility>

namespace xskkpi {
namespace detail {

namespace {

// Decode `path` and scale it to exactly (w, h). XJ380 never draws an image at
// its native size by accident: the caller passes the destination rectangle, and
// the picture is resampled into it. Doing the same here is what keeps ported
// layouts pixel-identical.
bool decode_scaled(const char* path, uint32_t w, uint32_t h, xjgui::Pixmap& out) {
    if (!path || !*path || w == 0 || h == 0) return false;
    xjgui::Pixmap src;
    if (!xjgui::load_png(path, src)) return false;
    if (src.width == (int)w && src.height == (int)h) {
        out = std::move(src);
        return out.width > 0 && out.height > 0;
    }
    out = xjgui::resize_png(src, (int)w, (int)h);
    return out.width > 0 && out.height > 0;
}

}  // namespace

// Native size of the file, so a caller can size a window before drawing into it.
bool picture_size(const char* path, uint32_t* w, uint32_t* h) {
    if (w) *w = 0;
    if (h) *h = 0;
    if (!path || !*path) return false;
    xjgui::Pixmap src;
    if (!xjgui::load_png(path, src)) return false;
    if (w) *w = (uint32_t)src.width;
    if (h) *h = (uint32_t)src.height;
    return true;
}

// Blend a file into a window canvas at (x, y) with the given size. Returns
// -ENOENT when the file cannot be decoded, so a caller that prints the result of
// the syscall sees a reason rather than a silent no-op.
uint64_t draw_picture(uint64_t handle, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      const char* path) {
    xjgui::Pixmap* canvas = canvas::canvas_of(handle);
    if (!canvas) return fail(EINVAL);
    xjgui::Pixmap img;
    if (!decode_scaled(path, w, h, img)) return fail(ENOENT);
    xjgui::blend_png(*canvas, (int)x, (int)y, img, 255);
    return 0;
}

// Fill a caller-owned XCOLORA buffer (R,G,B,A byte order == RGBA8888 memory) with
// the image scaled to width×height. XJ380's shortcut icons do exactly this:
// decode once, keep the pixels, blit many times.
uint64_t load_picture(void* buffer, uint32_t w, uint32_t h, const char* path) {
    if (!buffer || w == 0 || h == 0) return fail(EINVAL);
    xjgui::Pixmap img;
    if (!decode_scaled(path, w, h, img)) return fail(ENOENT);
    uint8_t* dst = (uint8_t*)buffer;
    const size_t row = (size_t)w * 4;
    for (uint32_t j = 0; j < h; ++j)
        std::memcpy(dst + (size_t)j * row, img.data + (size_t)j * img.stride, row);
    return 0;
}

}  // namespace detail
}  // namespace xskkpi
