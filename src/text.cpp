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
#include <string>
#include <unistd.h>

#include "libsys.h"
#include "xjgui/xjgui.h"
#include "internal.h"
#include "xtext.h"

namespace xskkpi {
namespace detail {
namespace {

// XJ380 draws with TrueType faces at pixels = size * 2 (font/ttf/ttf.cpp), and
// assigns each of its four roles to a different face:
//
//     XTEXT_FONT_UI     XJ380F.ttf   Source Han Sans CN Normal
//     XTEXT_FONT_MONO   XJ380C.ttf   the cell-quantized terminal/table face
//     XTEXT_FONT_LIGHT  XJ380L.ttf
//     XTEXT_FONT_BOLD   XJ380B.ttf
//
// Porting all four matters beyond looks: taskmgr places "CPU%" at a fixed x and
// the table columns on a cell grid, so drawing the mono role with a proportional
// face pushes labels past the window edge. The bundled bitmap face is the last
// resort — it ignores `size` and has no CJK.
bool readable(const char* p) { return p && *p && ::access(p, R_OK) == 0; }

struct Face {
    const xjgui::Font* font = nullptr;
    bool mono = false;
};

const xjgui::Font* load_path(const char* path, const char* fallback) {
    if (!readable(path)) return nullptr;
    return xjgui::load_ttf_font(path, readable(fallback) ? fallback : nullptr);
}

const xjgui::Font* first_readable(const char* const* paths, int count, const char* fallback) {
    for (int i = 0; i < count; ++i)
        if (const xjgui::Font* f = load_path(paths[i], fallback)) return f;
    return nullptr;
}

Face load_face(uint32_t role) {
    const char* env = std::getenv("XSK_TTF");
    const char* env_mono = std::getenv("XSK_TTF_MONO");
    Face face;

#ifdef XSK_TTF_DEFAULT
    const char* kUiDefault = XSK_TTF_DEFAULT;
#else
    const char* kUiDefault = nullptr;
#endif
#ifdef XSK_TTF_FALLBACK_DEFAULT
    const char* kFallbackDefault = XSK_TTF_FALLBACK_DEFAULT;
#else
    const char* kFallbackDefault = nullptr;
#endif
#ifdef XSK_TTF_MONO_DEFAULT
    const char* kMonoDefault = XSK_TTF_MONO_DEFAULT;
#else
    const char* kMonoDefault = nullptr;
#endif
#ifdef XSK_TTF_LIGHT_DEFAULT
    const char* kLightDefault = XSK_TTF_LIGHT_DEFAULT;
#else
    const char* kLightDefault = nullptr;
#endif
#ifdef XSK_TTF_BOLD_DEFAULT
    const char* kTextBoldDefault = XSK_TTF_BOLD_DEFAULT;
#else
    const char* kTextBoldDefault = nullptr;
#endif

    // The mono role keeps its cell widths even when a glyph has to come from the
    // UI face, so its fallback is always the UI face, never the other way round.
    const char* ui_path = readable(env) ? env : kUiDefault;
    const xjgui::Font* ui =
        load_path(ui_path, kFallbackDefault) ?: first_readable(
            (const char* const[]){"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                  "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
                                  "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
                                  "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
                                  "/usr/share/fonts/truetype/arphic/uming.ttc",
                                  "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"},
            6, nullptr);
    if (!ui) ui = xjgui::default_font();

    switch (role) {
        case XTEXT_FONT_MONO: {
            const char* path = readable(env_mono) ? env_mono : kMonoDefault;
            const xjgui::Font* mono =
                load_path(path, nullptr) ?: first_readable(
                    (const char* const[]){"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
                                          "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
                                          "/usr/share/fonts/opentype/noto/NotoSansMono-Regular.ttf"},
                    3, nullptr);
            face.font = mono ? mono : ui;
            face.mono = mono != nullptr;
            return face;
        }
        case XTEXT_FONT_LIGHT: face.font = load_path(kLightDefault, kFallbackDefault); break;
        case XTEXT_FONT_BOLD: face.font = load_path(kTextBoldDefault, kFallbackDefault); break;
        default: break;
    }
    if (!face.font) face.font = ui;
    return face;
}

bool wide_scalar(uint32_t cp) {
    return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFF01 && cp <= 0xFF60) || (cp >= 0xFFE0 && cp <= 0xFFE6) ||
           (cp >= 0x20000 && cp <= 0x3FFFD);
}

uint32_t next_scalar(const char** cursor) {
    const unsigned char* p = (const unsigned char*)*cursor;
    uint32_t cp;
    int used;
    if (p[0] < 0x80) { cp = p[0]; used = 1; }
    else if ((p[0] & 0xE0) == 0xC0) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); used = 2; }
    else if ((p[0] & 0xF0) == 0xE0) {
        cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        used = 3;
    } else if ((p[0] & 0xF8) == 0xF0) {
        cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        used = 4;
    } else { cp = '?'; used = 1; }
    *cursor += used;
    return cp;
}

// Cell width of the mono face: XJ380 calibrates it from '0' and draws every
// narrow scalar into one cell and every wide (CJK) scalar into two.
int mono_cell(const Face& face, int size) {
    int cell = face.font->char_width('0', size);
    return cell > 0 ? cell : (size > 0 ? size : 8);
}

int run_advance(const Face& face, const char* text, int size) {
    if (!text) return 0;
    if (!face.mono) return face.font->measure(text, size);
    const int cell = mono_cell(face, size);
    int pen = 0;
    const char* p = text;
    while (*p) {
        uint32_t cp = next_scalar(&p);
        if (cp == '\n') continue;  // a newline is the caller's business
        int glyph = face.font->char_width(cp, size);
        if (glyph == 0) continue;  // combining mark: zero advance
        pen += wide_scalar(cp) ? cell * 2 : cell;
    }
    return pen;
}

int run_draw(const Face& face, xjgui::Pixmap& dst, int x, int y, const char* text, uint32_t color,
             int size) {
    if (!text) return x;
    if (!face.mono) {
        face.font->render_text(dst, x, y, text, color, size);
        return x + face.font->measure(text, size);
    }
    const int cell = mono_cell(face, size);
    int pen = x;
    const char* p = text;
    while (*p) {
        uint32_t cp = next_scalar(&p);
        if (cp == '\n') continue;
        if (face.font->char_width(cp, size) == 0) {
            face.font->render(dst, pen, y, cp, color, size);
            continue;
        }
        face.font->render(dst, pen, y, cp, color, size);
        pen += wide_scalar(cp) ? cell * 2 : cell;
    }
    return pen;
}

// One face per role, loaded on first use. Cache lives here so the inline
// helpers below can ask for a role without an external declaration.
Face resolve_face(uint32_t role) {
    static Face faces[5];
    static bool loaded[5] = {false};
    const uint32_t id = role < 5 ? role : XTEXT_FONT_UI;
    if (!loaded[id]) {
        faces[id] = load_face(id);
        loaded[id] = true;
    }
    return faces[id];
}

int utf8_count(const char* s) {
    int n = 0;
    for (const unsigned char* p = (const unsigned char*)s; p && *p; ++p)
        if ((*p & 0xC0) != 0x80) ++n;
    return n;
}

// Byte offset -> pixels, snapped down to a UTF-8 boundary like XJ380 does.
int caret_x(const Face& face, const char* text, uint32_t byte_offset, int size) {
    if (!text) return 0;
    size_t len = std::strlen(text);
    if (byte_offset > len) byte_offset = (uint32_t)len;
    while (byte_offset > 0 && ((unsigned char)text[byte_offset] & 0xC0) == 0x80) --byte_offset;
    std::string prefix(text, byte_offset);
    return run_advance(face, prefix.c_str(), size);
}

// Metrics for the role the caller asked for. Reference bounds are baseline
// relative, ink bounds follow the selected anchor, and advance is the logical pen
// movement measured by exactly the routine that draws.
void fill_metrics(const XTextStyle& style, const char* text, XTextMetrics* m) {
    const Face face = resolve_face(style.font);
    const xjgui::Font* f = face.font;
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
    const int zero = f->char_width('0', (int)style.size);
    m->ch_width = face.mono ? mono_cell(face, (int)style.size) : (zero > 0 ? zero : (int)style.size);
    if (text) {
        m->advance_x = run_advance(face, text, (int)style.size);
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
    const Face face = resolve_face(req.style.font);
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
    run_draw(face, scratch, x - cx, y - cy, text, color, (int)req.style.size);
    for (int row = 0; row < ch; ++row)
        std::memcpy(canvas.row(cy + row) + (size_t)cx * bpp, scratch.row(row), (size_t)cw * bpp);
}

}  // namespace

const xjgui::Font* ui_font() { return resolve_face(XTEXT_FONT_UI).font; }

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
            out->advance_x = caret_x(resolve_face(req->style.font), text, req->byte_offset,
                                     (int)req->style.size);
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
                run_draw(resolve_face(req->style.font), *canvas, x, y, text, color,
                         (int)req->style.size);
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
