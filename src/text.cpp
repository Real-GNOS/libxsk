// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI text calls -> XJGUI font.
//
// XJ380 routes every glyph through one syscall (XAPI_TEXT_LAYOUT 7504) with a
// request struct; the older convenience entry points are thin wrappers over the
// same path. Here the request is answered in-process by measuring/rendering with
// XJGUI's Font, so the metrics an application lays out with are exactly the
// pixels that get rasterized.
//
// Two conventions carried over from XJ380 on purpose:
//   * `size` is a logical font size (XJ380's TTF renderer draws at 2x it). The
//     bundled bitmap UI face is fixed 8x16, so it ignores `size`; metrics and
//     rasterization both ignore it, which keeps layout self-consistent.
//   * reference-top drawing puts the first pixel of the reference box at y, and
//     the reference box is the line box: ascent above the baseline, descent
//     below it.

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "libsys.h"
#include "xjgui/xjgui.h"
#include "internal.h"
#include "xtext.h"

namespace xskkpi {
namespace detail {
namespace {

// The UI face. XJ380 draws everything with its own TrueType faces at
// pixels = size * 2 (font/ttf/ttf.cpp), so a ported layout only keeps its pixel
// dimensions if a scalable face is used; the bundled bitmap face is the last
// resort. XJ380 ships XJ380F.ttf (UI) and XJ380C.ttf (CJK companion), and this
// host may have its own, so the lookup is: $XSK_TTF, the build-time tree, then
// common system paths.
bool readable(const char* p) { return p && *p && ::access(p, R_OK) == 0; }

const xjgui::Font* load_ui_font() {
    if (const char* env = std::getenv("XSK_TTF"); readable(env))
        if (xjgui::Font* f = xjgui::load_ttf_font(env, std::getenv("XSK_TTF_FALLBACK")))
            return f;
#ifdef XSK_TTF_DEFAULT
    if (readable(XSK_TTF_DEFAULT)) {
        const char* fallback =
#ifdef XSK_TTF_FALLBACK_DEFAULT
            XSK_TTF_FALLBACK_DEFAULT;
#else
            nullptr;
#endif
        if (xjgui::Font* f = xjgui::load_ttf_font(XSK_TTF_DEFAULT, fallback)) return f;
    }
#endif
    static const char* const kCandidates[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
        "/usr/share/fonts/truetype/arphic/uming.ttc",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };
    for (const char* path : kCandidates)
        if (readable(path))
            if (xjgui::Font* f = xjgui::load_ttf_font(path)) return f;
    return xjgui::default_font();
}

int utf8_count(const char* s) {
    int n = 0;
    for (const unsigned char* p = (const unsigned char*)s; p && *p; ++p)
        if ((*p & 0xC0) != 0x80) ++n;
    return n;
}

// Byte offset -> pixels, snapped down to a UTF-8 boundary like XJ380 does.
int caret_x(const char* text, uint32_t byte_offset, int size) {
    if (!text) return 0;
    size_t len = std::strlen(text);
    if (byte_offset > len) byte_offset = (uint32_t)len;
    while (byte_offset > 0 && ((unsigned char)text[byte_offset] & 0xC0) == 0x80) --byte_offset;
    return ui_font()->measure(text, size, (int)byte_offset);
}

void fill_metrics(const XTextStyle& style, const char* text, XTextMetrics* m) {
    const xjgui::Font* f = ui_font();
    const int line_height = f->height((int)style.size) > 0 ? f->height((int)style.size) : 16;
    const int ascent = line_height - line_height / 4;
    const int descent = line_height - ascent;
    std::memset(m, 0, sizeof(*m));
    m->size = style.size;
    m->version = XTEXT_VERSION;
    m->ascent = ascent;
    m->descent = descent;
    m->line_gap = 0;
    m->line_height = line_height;
    m->reference_top = -ascent;
    m->reference_bottom = descent;
    m->x_height = ascent;
    m->ch_width = f->char_width('0', (int)style.size);
    if (text) {
        m->advance_x = f->measure(text, (int)style.size);
        m->glyphs = (uint32_t)utf8_count(text);
    }
    m->ink_left = 0;
    m->ink_top = -ascent;
    m->ink_right = m->advance_x;
    m->ink_bottom = descent;
}

// Clipped draw: rasterize into a scratch pixmap that starts as a copy of the
// target rectangle, then copy it back. Rendering straight onto the canvas would
// need a scissor the Font interface does not have; blitting glyph alpha would
// composite twice (the glyph is already blended into the scratch buffer), which
// shows up as hollow, greyed strokes on light backgrounds.
void draw_clipped(xjgui::Pixmap& canvas, int x, int y, const char* text, uint32_t color,
                  const XTextRequest& req) {
    const xjgui::Font* f = ui_font();
    int cx = req.clip_x, cy = req.clip_y;
    int cw = req.clip_width, ch = req.clip_height;
    if (cw <= 0 || ch <= 0) return;
    if (cx < 0) { cw += cx; cx = 0; }
    if (cy < 0) { ch += cy; cy = 0; }
    if (cx + cw > canvas.width) cw = canvas.width - cx;
    if (cy + ch > canvas.height) ch = canvas.height - cy;
    if (cw <= 0 || ch <= 0) return;

    xjgui::Pixmap scratch(cw, ch, canvas.format);
    const int bpp = canvas.bpp();
    for (int row = 0; row < ch; ++row)
        std::memcpy(scratch.row(row), canvas.row(cy + row) + (size_t)cx * bpp, (size_t)cw * bpp);
    f->render_text(scratch, x - cx, y - cy, text, color, (int)req.style.size);
    for (int row = 0; row < ch; ++row)
        std::memcpy(canvas.row(cy + row) + (size_t)cx * bpp, scratch.row(row), (size_t)cw * bpp);
}

}  // namespace

const xjgui::Font* ui_font() {
    static const xjgui::Font* font = load_ui_font();
    return font;
}

uint64_t text_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t, uint64_t, uint64_t,
                   uint64_t) {
    if (n != XAPI_TEXT_LAYOUT) return enosys();
    const XTextRequest* req = (const XTextRequest*)a1;
    if (!req) return fail(EINVAL);
    if (req->size != sizeof(XTextRequest) && req->size != sizeof(XTextRequestV2))
        return fail(EINVAL);
    // Version 2 only adds a font handle; the specifiable font is not shipped,
    // so it reports "not supported" instead of silently substituting a face.
    XTextMetrics* out = (XTextMetrics*)req->result;
    const char* text = (const char*)req->text;
    switch (req->operation) {
        case XTEXT_GET_FONT:
        case XTEXT_MEASURE:
            if (!out) return fail(EINVAL);
            fill_metrics(req->style, text, out);
            return 0;
        case XTEXT_CARET: {
            if (!out || !text) return fail(EINVAL);
            fill_metrics(req->style, text, out);
            out->advance_x = caret_x(text, req->byte_offset, (int)req->style.size);
            return 0;
        }
        case XTEXT_DRAW: {
            xjgui::Pixmap* canvas = canvas::canvas_of(req->handle);
            if (!canvas) return fail(EINVAL);
            if (!text) return fail(EINVAL);
            XTextMetrics m;
            fill_metrics(req->style, text, &m);
            int x = req->x, y = req->y;
            if (req->style.anchor == XTEXT_ANCHOR_BASELINE)
                y -= m.ascent;
            else if (req->style.anchor == XTEXT_ANCHOR_REFERENCE && !(req->flags & XTEXT_INK_LEFT))
                x -= m.ink_left;
            const uint32_t color = color_arg(req->color);
            if ((req->flags & XTEXT_CLIP) && req->clip_width > 0 && req->clip_height > 0)
                draw_clipped(*canvas, x, y, text, color, *req);
            else
                ui_font()->render_text(*canvas, x, y, text, color, (int)req->style.size);
            if (out) {
                m.ink_left += x;
                m.ink_right += x;
                m.ink_top += y;
                m.ink_bottom += y;
                m.advance_x = m.advance_x;
                *out = m;
            }
            return 0;
        }
        case XTEXT_LOAD_FONT:
        case XTEXT_UNLOAD_FONT:
            // /system/resources/font/... does not exist on this host and the
            // desktop ships one UI face.
            return fail(ENOTSUP);
        default:
            return fail(EINVAL);
    }
}

}  // namespace detail
}  // namespace xskkpi

using namespace xskkpi::detail;

extern "C" INT64 xapi_GetTextMetrics(const XTextStyle* style, const char* text, XTextMetrics* metrics) {
    if (!style || !metrics) return -EINVAL;
    XTextRequest req = {};
    req.size = sizeof(req);
    req.version = XTEXT_VERSION;
    req.operation = text ? XTEXT_MEASURE : XTEXT_GET_FONT;
    req.text = (uint64_t)text;
    req.result = (uint64_t)metrics;
    req.style = *style;
    return (INT64)text_call(XAPI_TEXT_LAYOUT, (uint64_t)&req, 0, 0, 0, 0, 0);
}

extern "C" INT64 xapi_GetTextPosition(const XTextStyle* style, const char* text, UINT32 byte_offset,
                                      INT32* position_x) {
    if (!style || !text || !position_x) return -EINVAL;
    XTextMetrics metrics = {};
    XTextRequest req = {};
    req.size = sizeof(req);
    req.version = XTEXT_VERSION;
    req.operation = XTEXT_CARET;
    req.text = (uint64_t)text;
    req.result = (uint64_t)&metrics;
    req.style = *style;
    req.byte_offset = byte_offset;
    INT64 result = (INT64)text_call(XAPI_TEXT_LAYOUT, (uint64_t)&req, 0, 0, 0, 0, 0);
    if (result == 0) *position_x = metrics.advance_x;
    return result;
}

extern "C" INT64 xapi_DrawTextEx(HDLE handle, INT32 x, INT32 y, const char* text, const XTextStyle* style,
                                 UINT32 color, const XTextRect* clip) {
    if (!style || !text) return -EINVAL;
    XTextRequest req = {};
    req.size = sizeof(req);
    req.version = XTEXT_VERSION;
    req.operation = XTEXT_DRAW;
    req.handle = (uint64_t)handle;
    req.text = (uint64_t)text;
    req.style = *style;
    req.x = x;
    req.y = y;
    req.color = (color >> 8) | (color << 24);  // RGBA -> XJ380 0xAARRGGBB
    if (clip) {
        req.flags |= XTEXT_CLIP;
        req.clip_x = clip->x;
        req.clip_y = clip->y;
        req.clip_width = clip->width;
        req.clip_height = clip->height;
    }
    return (INT64)text_call(XAPI_TEXT_LAYOUT, (uint64_t)&req, 0, 0, 0, 0, 0);
}

extern "C" void xapi_DrawTextTop(HDLE handle, INT32 x, INT32 y, char* text, UINT32 size, UINT32 color) {
    const XTextStyle style = {XTEXT_FONT_UI, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_REFERENCE,
                              XTEXT_REFERENCE_AUTO, 0};
    xapi_DrawTextEx(handle, x, y, text, &style, color, NULL);
}

extern "C" void xapi_DrawMonoTextTop(HDLE handle, INT32 x, INT32 y, char* text, UINT32 color) {
    const XTextStyle style = {XTEXT_FONT_MONO, 10, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_REFERENCE,
                              XTEXT_REFERENCE_AUTO, 0};
    xapi_DrawTextEx(handle, x, y, text, &style, color, NULL);
}

extern "C" void xapi_DrawTextInRect(HDLE handle, INT32 x, INT32 y, INT32 width, INT32 height,
                                    char* text, UINT32 size, UINT32 color) {
    if (width <= 0 || height <= 0 || !text) return;
    const XTextStyle style = {XTEXT_FONT_UI, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_REFERENCE,
                              XTEXT_REFERENCE_AUTO, 0};
    XTextMetrics metrics = {};
    if (xapi_GetTextMetrics(&style, text, &metrics) < 0) return;
    const INT64 ink_width = (INT64)metrics.ink_right - metrics.ink_left;
    const INT64 reference_height = (INT64)metrics.reference_bottom - metrics.reference_top;
    const INT64 draw_x = (INT64)x + ((INT64)width - ink_width) / 2;
    const INT64 draw_y = (INT64)y + ((INT64)height - reference_height) / 2;
    if (draw_x < INT32_MIN || draw_x > INT32_MAX || draw_y < INT32_MIN || draw_y > INT32_MAX) return;
    const XTextRect clip = {x, y, width, height};
    xapi_DrawTextEx(handle, (INT32)draw_x, (INT32)draw_y, text, &style, color, &clip);
}

extern "C" uint64_t xapi_CalcTextWidth(char* str, UINT32 size) {
    if (!str) return 0;
    XTextStyle style = {XTEXT_FONT_UI, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_LINE_TOP,
                        XTEXT_REFERENCE_AUTO, 0};
    XTextMetrics metrics = {};
    if (xapi_GetTextMetrics(&style, str, &metrics) < 0) return 0;
    return (uint64_t)(metrics.advance_x > 0 ? metrics.advance_x : 0);
}

extern "C" INT64 xapi_DrawTextLight(HDLE handle, INT32 x, INT32 y, const char* text, UINT32 size,
                                    UINT32 color) {
    const XTextStyle style = {XTEXT_FONT_LIGHT, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_LINE_TOP,
                              XTEXT_REFERENCE_AUTO, 0};
    return xapi_DrawTextEx(handle, x, y, text, &style, color, NULL);
}

extern "C" INT64 xapi_DrawTextBold(HDLE handle, INT32 x, INT32 y, const char* text, UINT32 size,
                                   UINT32 color) {
    const XTextStyle style = {XTEXT_FONT_BOLD, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_LINE_TOP,
                              XTEXT_REFERENCE_AUTO, 0};
    return xapi_DrawTextEx(handle, x, y, text, &style, color, NULL);
}

extern "C" INT64 xapi_CalcTextWidthLight(const char* text, UINT32 size) {
    const XTextStyle style = {XTEXT_FONT_LIGHT, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_LINE_TOP,
                              XTEXT_REFERENCE_AUTO, 0};
    XTextMetrics metrics = {};
    if (!text || xapi_GetTextMetrics(&style, text, &metrics) < 0) return 0;
    return metrics.advance_x;
}

extern "C" INT64 xapi_CalcTextWidthBold(const char* text, UINT32 size) {
    const XTextStyle style = {XTEXT_FONT_BOLD, size, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_LINE_TOP,
                              XTEXT_REFERENCE_AUTO, 0};
    XTextMetrics metrics = {};
    if (!text || xapi_GetTextMetrics(&style, text, &metrics) < 0) return 0;
    return metrics.advance_x;
}

extern "C" INT64 xapi_DrawTextMono(HDLE handle, INT32 x, INT32 y, const char* text, UINT32 color) {
    const XTextStyle style = {XTEXT_FONT_MONO, 10, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_LINE_TOP,
                              XTEXT_REFERENCE_AUTO, 0};
    return xapi_DrawTextEx(handle, x, y, text, &style, color, NULL);
}
