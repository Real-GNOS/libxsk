// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI window/drawing/control calls -> XJGUI.
//
// XJ380's window server is in its kernel; here it is XJGUI, running in the same
// process. A window handle owns one XJGUI window plus its CPU canvas, so a
// DrawRect is a raster operation on a Pixmap and a RefreshWindow is a present.
//
// The one semantic difference that matters when porting: XJ380 delivers
// messages from a kernel message thread, so an app can block in Getch and still
// receive clicks. Here there is no other thread, so messages are delivered by
// pump() — which xapi_Sleep() calls, and which a port can also call itself
// between frames.

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "xjgui/xjgui.h"
#include "internal.h"

namespace xskkpi {
namespace detail {
namespace {

using xjgui::Pixmap;

struct Control {
    enum Kind { Button, Switch, VScroll, HScroll, TextInput } kind;
    int x, y, w, h;
    uint64_t id;
    std::string text;
    bool on;
    int position;
    // TextInput only: XJ380 keeps a byte cursor inside a 255-byte buffer and
    // scrolls the text horizontally rather than wrapping.
    size_t cursor = 0;
    bool focused = false;
    static constexpr size_t kMaxText = 255;
};

struct WindowState {
    xjgui::Window* win = nullptr;
    MsgPrcor proc = nullptr;
    int w = 0, h = 0;
    std::string title;
    std::vector<Control> controls;
    bool closed = false;
    uint64_t id = 0;
};

std::map<uint64_t, WindowState*>& registry() {
    static std::map<uint64_t, WindowState*> r;
    return r;
}

uint64_t g_next_id = 1;

WindowState* state_of(uint64_t handle) {
    auto* h = (WINDOW_HANDLE*)handle;
    if (!h || !h->WindowNodePtr) return nullptr;
    return (WindowState*)h->WindowNodePtr;
}

Pixmap* canvas_of(uint64_t handle) {
    WindowState* st = state_of(handle);
    if (!st || !st->win) return nullptr;
    // Every drawing call reaches the canvas through here, and a window is only
    // repainted when it is dirty. XJ380's kernel paints the sheet immediately and
    // the compositor picks it up; XJGUI keeps a backing pixmap and presents on
    // dirty, so painting without marking leaves a black window. Marking here
    // covers all of them — drawing primitives, text and pictures alike — instead
    // of repeating it in every case.
    st->win->mark_dirty();
    return &st->win->canvas();
}

void deliver(WindowState* st, uint64_t type, uint64_t hi, uint64_t lo) {
    if (st && st->proc) st->proc(type, hi, lo);
}

void draw_controls(WindowState* st, Pixmap& c) {
    for (const Control& k : st->controls) {
        const uint32_t face = from_rgb(k.on ? 0x2D7FF9 : 0xF2F4F7);
        const uint32_t text = from_rgb(k.on ? 0xFFFFFF : 0x1B1E23);
        switch (k.kind) {
            case Control::Button:
            case Control::Switch:
                xjgui::kfill_rect(c, k.x, k.y, k.x + k.w - 1, k.y + k.h - 1, face);
                xjgui::kframe_rect(c, k.x, k.y, k.x + k.w - 1, k.y + k.h - 1,
                                   from_rgb(0xC7CCD4));
                if (!k.text.empty()) {
                    const int tw = ui_font()->measure(k.text.c_str(), 10);
                    ui_font()->render_text(c, k.x + (k.w - tw) / 2,
                                                       k.y + (k.h - 14) / 2, k.text.c_str(), text,
                                                       10);
                }
                break;
            case Control::TextInput: {
                const uint32_t ink = from_rgb(0x1B1E23);
                const uint32_t edge = from_rgb(k.focused ? 0x2D7FF9 : 0xB8C0CC);
                xjgui::kfill_rect(c, k.x, k.y, k.x + k.w - 1, k.y + k.h - 1, from_rgb(0xFFFFFF));
                // Border: two 1px passes make focus visible without a second colour.
                xjgui::kframe_rect(c, k.x, k.y, k.x + k.w - 1, k.y + k.h - 1, edge);
                if (k.focused)
                    xjgui::kframe_rect(c, k.x + 1, k.y + 1, k.x + k.w - 2, k.y + k.h - 2, edge);

                const xjgui::Font* font = ui_font();
                const int pad = 5;
                const int inner = k.w - 2 * pad;
                // Scroll so the cursor stays inside the field, which is how the
                // XJ380 component behaves with long text in a narrow box.
                int before = k.cursor ? font->measure(k.text.c_str(), 10, k.cursor) : 0;
                int view = 0;
                if (before > inner) view = before - inner;
                font->render_text(c, k.x + pad - view, k.y + (k.h - 14) / 2, k.text.c_str(), ink,
                                  10);
                if (k.focused) {
                    const int cx = k.x + pad + before - view;
                    const int caret_h = 14;
                    xjgui::kfill_rect(c, cx, k.y + (k.h - caret_h) / 2, cx,
                                      k.y + (k.h + caret_h) / 2 - 1, from_rgb(0x1B1E23));
                }
                break;
            }
            case Control::VScroll:
            case Control::HScroll: {
                const bool v = k.kind == Control::VScroll;
                xjgui::kfill_rect(c, k.x, k.y, k.x + k.w - 1, k.y + k.h - 1,
                                  from_rgb(0xE9ECF0));
                const int track = v ? k.h : k.w;
                const int thumb = track / 3;
                const int pos = (int)((int64_t)(track - thumb) * k.position / 100);
                if (v)
                    xjgui::kfill_rect(c, k.x + 1, k.y + pos, k.x + k.w - 2, k.y + pos + thumb,
                                      from_rgb(0x9AA3AE));
                else
                    xjgui::kfill_rect(c, k.x + pos, k.y + 1, k.x + pos + thumb, k.y + k.h - 2,
                                      from_rgb(0x9AA3AE));
                break;
            }
        }
    }
}

// The focused text field of a window, if any. focus_of() also clears the focus
// of every other field, because two carets in one window is a bug.
Control* focused_input(WindowState* st) {
    for (auto& k : st->controls)
        if (k.kind == Control::TextInput && k.focused) return &k;
    return nullptr;
}

void focus_input(WindowState* st, Control* target) {
    for (auto& k : st->controls)
        if (k.kind == Control::TextInput) k.focused = (&k == target);
}

// One key press inside a text field. Returns true when the field consumed it,
// which is XJ380's behaviour: the component owns the keystroke and the
// application reads the text back with GetTextInputBox.
bool edit_input(Control* k, int key) {
    const size_t len = k->text.size();
    switch (key) {
        case xjgui::KEY_LEFT:
            if (k->cursor > 0) --k->cursor;
            return true;
        case xjgui::KEY_RIGHT:
            if (k->cursor < len) ++k->cursor;
            return true;
        case xjgui::KEY_HOME: k->cursor = 0; return true;
        case xjgui::KEY_END: k->cursor = len; return true;
        case xjgui::KEY_BACKSPACE:
            if (k->cursor > 0) {
                k->text.erase(k->cursor - 1, 1);
                --k->cursor;
            }
            return true;
        case xjgui::KEY_DELETE:
            if (k->cursor < len) k->text.erase(k->cursor, 1);
            return true;
        case xjgui::KEY_ENTER:
        case xjgui::KEY_ESC: return false;  // the application decides what they mean
        default: break;
    }
    if (key >= 0x20 && key < 0x7F && len < Control::kMaxText) {
        k->text.insert(k->cursor, 1, (char)key);
        ++k->cursor;
        return true;
    }
    return false;
}

Control* control_at(WindowState* st, int x, int y) {
    for (auto& k : st->controls) {
        if (x >= k.x && x < k.x + k.w && y >= k.y && y < k.y + k.h) return &k;
    }
    return nullptr;
}

}  // namespace

xjgui::Pixmap* canvas::canvas_of(uint64_t handle) { return ::xskkpi::detail::canvas_of(handle); }

uint64_t gui_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                  uint64_t a6) {
    switch (n) {
        case XAPI_CREATE_WINDOW: {
            WINDOW_HANDLE** out = (WINDOW_HANDLE**)a1;
            XWINDOW* desc = (XWINDOW*)a2;
            if (!out || !desc) return fail(EINVAL);
            xjgui::WindowConfig cfg;
            cfg.width = (int)(desc->width ? desc->width : 640);
            cfg.height = (int)(desc->height ? desc->height : 480);
            cfg.title = desc->title ? desc->title : "XJ380";
            WindowState* st = new WindowState();
            st->w = cfg.width;
            st->h = cfg.height;
            st->title = cfg.title;
            st->id = g_next_id++;
            st->win = new xjgui::Window(cfg);
            if (!st->win->running()) {
                delete st->win;
                delete st;
                return fail(ENODEV);
            }
            WINDOW_HANDLE* h = (WINDOW_HANDLE*)std::calloc(1, sizeof(WINDOW_HANDLE));
            if (!h) {
                delete st->win;
                delete st;
                return fail(ENOMEM);
            }
            h->WindowNodePtr = st;
            h->is_paint_surface = true;
            registry()[st->id] = st;
            *out = h;
            return 0;
        }
        case XAPI_SET_WINDOW_TITLE: {
            WindowState* st = state_of(a1);
            if (!st || !a2) return fail(EINVAL);
            st->title = (const char*)a2;
            return 0;
        }
        case XAPI_CLOSE_WINDOW: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            if (st->win) st->win->close();
            st->closed = true;
            registry().erase(st->id);
            return 0;
        }
        case XAPI_GET_WIN_SZIE: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            if (a2) *(uint64_t*)a2 = (uint64_t)st->w;
            if (a3) *(uint64_t*)a3 = (uint64_t)st->h;
            return 0;
        }
        case XAPI_SET_MSH_PROCOR: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            st->proc = (MsgPrcor)a2;
            return 0;
        }
        case XAPI_DRAW_POINT: {
            Pixmap* c = canvas_of(a1);
            if (!c) return fail(EINVAL);
            xjgui::kfill_rect(*c, (int)a2, (int)a3, (int)a2, (int)a3, color_arg(a4));
            return 0;
        }
        case XAPI_DRAW_LINE: {
            Pixmap* c = canvas_of(a1);
            if (!c) return fail(EINVAL);
            xjgui::line(*c, (int)a2, (int)a3, (int)a4, (int)a5, color_arg(a6));
            return 0;
        }
        case XAPI_DRAW_RECT:
        case XAPI_DRAW_RECT_FILL: {
            Pixmap* c = canvas_of(a1);
            if (!c) return fail(EINVAL);
            const bool fill = n == XAPI_DRAW_RECT_FILL;
            if (fill)
                xjgui::kfill_rect(*c, (int)a2, (int)a3, (int)a4, (int)a5, color_arg(a6));
            else
                xjgui::kframe_rect(*c, (int)a2, (int)a3, (int)a4, (int)a5, color_arg(a6));
            return 0;
        }
        case XAPI_DRAW_CIRCLE:
        case XAPI_DRAW_CIRCLE_FILL: {
            Pixmap* c = canvas_of(a1);
            if (!c) return fail(EINVAL);
            const int cx = (int)a2, cy = (int)a3, r = (int)a4;
            const uint32_t col = color_arg(a5);
            if (r <= 0) return 0;
            // Midpoint circle, filled or outlined; XJ380's circle API is the
            // same shape of call, so this keeps ported drawing identical.
            const bool fill = n == XAPI_DRAW_CIRCLE_FILL;
            for (int dy = -r; dy <= r; ++dy) {
                const int span = (int)(std::sqrt((double)(r * r - dy * dy)));
                if (fill) {
                    xjgui::kfill_rect(*c, cx - span, cy + dy, cx + span, cy + dy, col);
                } else {
                    xjgui::kfill_rect(*c, cx - span, cy + dy, cx - span, cy + dy, col);
                    xjgui::kfill_rect(*c, cx + span, cy + dy, cx + span, cy + dy, col);
                }
            }
            return 0;
        }
        case XAPI_DRAW_TEXT:
        case XAPI_DRAW_TEXT_L:
        case XAPI_DRAW_TEXT_SW: {
            Pixmap* c = canvas_of(a1);
            if (!c) return fail(EINVAL);
            int x = 0, y = 0;
            uint64_t str_p = 0, size = 10, color = 0;
            if (n == XAPI_DRAW_TEXT) {
                x = (int)a2;
                y = (int)a3;
                str_p = a4;
                size = a5;
                color = a6;
            } else if (n == XAPI_DRAW_TEXT_L) {
                // xapi_DrawTextl packs (x << 32) | y into one argument.
                x = (int)(a2 >> 32);
                y = (int)(a2 & 0xFFFFFFFFu);
                str_p = a3;
                size = a4;
                color = a5;
            } else {
                x = (int)a2;
                y = (int)a3;
                str_p = a4;
                size = 10;
                color = a5;
            }
            if (!str_p) return fail(EINVAL);
            // One text path only. These three calls used to rasterize through
            // Font::render_text, which walks glyphs differently from the X3 text
            // layer that measure(), the layout helpers and every ported program
            // use — and in practice produced no pixels at all. Routing them
            // through the same layer means a label's width and its ink agree no
            // matter which of the 7402/7414/7415 entry points drew it.
            (void)c;
            // Build the request here rather than through xapi_DrawTextEx: that
            // wrapper rewrites the colour as (c>>8)|(c<<24), which mangles an
            // XJ380 0xRRGGBB value. The text layer itself takes 0xAARRGGBB and
            // converts it once, so hand it that.
            XTextRequest req = {};
            req.size = sizeof(req);
            req.version = XTEXT_VERSION;
            req.operation = XTEXT_DRAW;
            req.handle = a1;
            req.text = str_p;
            req.style.font = XTEXT_FONT_UI;
            req.style.size = (uint32_t)size;
            req.style.unit = XTEXT_SIZE_NATIVE;
            req.style.anchor = XTEXT_ANCHOR_REFERENCE;
            req.style.reference = XTEXT_REFERENCE_AUTO;
            req.x = x;
            req.y = y;
            req.color = 0xFF000000u | ((uint32_t)color & 0xFFFFFFu);
            return text_call(XAPI_TEXT_LAYOUT, (uint64_t)&req, 0, 0, 0, 0, 0);
        }
        case XAPI_CALC_TEXT_WIDTH: {
            if (!a1) return fail(EINVAL);
            return (uint64_t)ui_font()->measure((const char*)a1, (int)a2);
        }
        case XAPI_READBUFFER:
        case XAPI_READBUFFERA: {
            Pixmap* c = canvas_of(a1);
            uint8_t* dst = (uint8_t*)a6;
            if (!c || !dst) return fail(EINVAL);
            const int x = (int)a2, y = (int)a3, w = (int)a4, h = (int)a5;
            const size_t bpp = 4;
            for (int row = 0; row < h; ++row)
                std::memcpy(dst + (size_t)row * w * bpp, c->row(y + row) + (size_t)x * bpp,
                            (size_t)w * bpp);
            return 0;
        }
        case XAPI_WRITEBUFFER:
        case XAPI_WRITEBUFFERA: {
            Pixmap* c = canvas_of(a1);
            const uint8_t* src = (const uint8_t*)a6;
            if (!c || !src) return fail(EINVAL);
            const int x = (int)a2, y = (int)a3, w = (int)a4, h = (int)a5;
            const size_t bpp = 4;
            for (int row = 0; row < h; ++row)
                std::memcpy(c->row(y + row) + (size_t)x * bpp, src + (size_t)row * w * bpp,
                            (size_t)w * bpp);
            return 0;
        }
        case XAPI_REFRESH_WINDOW:
        case XAPI_REFRESH_PART_WINDOW: {
            WindowState* st = state_of(a1);
            if (!st || !st->win) return fail(EINVAL);
            Pixmap& c = st->win->canvas();
            draw_controls(st, c);
            st->win->mark_dirty();
            st->win->present();
            return 0;
        }
        case XAPI_BUTTON:
        case XAPI_BUTTON_EMP: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            Control k{Control::Button, (int)a2, (int)a3, 0, 24, a4, ""};
            if (a5) k.text = (const char*)a5;
            if (k.w == 0) k.w = a5 ? ui_font()->measure(k.text.c_str(), 10) + 24 : 80;
            st->controls.push_back(k);
            return 0;
        }
        case XAPI_PUT_TEXT_INBOX: {
            // xapi_PutTextInputBox(handle, x, y, width, text) -> id
            WindowState* st = state_of(a1);
            if (!st) return 0;  // XJ380 returns 0, not an errno, for a bad window
            int width = (int)a4;
            if (width <= 0) width = 180;              // TEXT_INPUT_BOX_DEFAULT_WIDTH
            if (width < 24) width = 24;               // TEXT_INPUT_BOX_MIN_WIDTH
            Control k{};
            k.kind = Control::TextInput;
            k.x = (int)a2;
            k.y = (int)a3;
            k.w = width;
            k.h = 24;                                  // TEXT_INPUT_BOX_HEIGHT
            k.id = g_next_id++;
            if (a5) {
                const char* src = (const char*)a5;
                size_t n = std::strlen(src);
                if (n > Control::kMaxText) n = Control::kMaxText;
                k.text.assign(src, n);
            }
            k.cursor = k.text.size();
            st->controls.push_back(k);
            st->win->mark_dirty();
            return st->controls.back().id;
        }
        case XAPI_GET_TEXT_INBOX: {
            // xapi_GetTextInputBox(id, buffer) -> 1/0
            char* dst = (char*)a2;
            if (!dst) return 0;
            for (auto& kv : registry()) {
                WindowState* st = kv.second;
                if (!st) continue;
                for (const Control& k : st->controls) {
                    if (k.kind == Control::TextInput && k.id == a1) {
                        std::memcpy(dst, k.text.c_str(), k.text.size() + 1);
                        return 1;
                    }
                }
            }
            return 0;
        }
        case XAPI_DEL_TEXT_INBOX: {
            for (auto& kv : registry()) {
                WindowState* st = kv.second;
                if (!st) continue;
                for (size_t i = 0; i < st->controls.size(); ++i) {
                    if (st->controls[i].kind == Control::TextInput && st->controls[i].id == a1) {
                        st->controls.erase(st->controls.begin() + (long)i);
                        st->win->mark_dirty();
                        return 1;
                    }
                }
            }
            return 0;
        }
        case XAPI_WINDOW_CONTROL: {
            // Additive ABI: (handle, operation, argument) -> state or -errno.
            // Answer only what this backend can actually do; an app that probes
            // a capability must be able to tell that we cannot.
            const uint64_t op = a2, arg = a3;
            switch (op) {
                case 0: {  // XWINDOW_QUERY
                    WindowState* st = state_of(a1);
                    if (!st) return (uint64_t)(int64_t)-EINVAL;
                    // Client decorated: XJGUI paints the frame itself. Not
                    // maximized, not resizing/moving, not fullscreen.
                    return XWIN_STATE_CLIENT_DECORATED;
                }
                case 13:  // XWINDOW_FULLSCREEN_CAPABILITIES (handle may be 0)
                    return 0;  // no fullscreen: clients must not advertise it
                case 7:   // XWINDOW_POINTER_CAPABILITIES
                    return 0;  // no pointer lock
                case 10:  // XWINDOW_POINTER_STATUS
                    return 0;  // never locked
                default: break;
            }
            if (arg != 0) return (uint64_t)(int64_t)-EINVAL;  // spec: arg must be zero
            // MOVE/RESIZE/MINIMIZE/MAXIMIZE/RESTORE/ACTIVATE/FULLSCREEN/…:
            // xjgui::Window has no such requests, and pretending otherwise
            // would leave a window that believes it is maximized.
            return (uint64_t)(int64_t)-ENOTSUP;
        }
        case XAPI_DELETE_BUTTON: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            auto& v = st->controls;
            for (size_t i = 0; i < v.size(); ++i)
                if (v[i].id == a2) {
                    v.erase(v.begin() + (long)i);
                    break;
                }
            return 0;
        }
        case XAPI_PUT_SWITCH: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            st->controls.push_back(Control{Control::Switch, (int)a2, (int)a3, 44, 24, a5, "", a4 != 0, 0});
            return 0;
        }
        case XAPI_SET_SWITCH: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            for (auto& k : st->controls)
                if (k.id == a2 && k.kind == Control::Switch) k.on = a3 != 0;
            return 0;
        }
        case XAPI_DEL_SWITCH: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            auto& v = st->controls;
            for (size_t i = 0; i < v.size(); ++i)
                if (v[i].id == a2) {
                    v.erase(v.begin() + (long)i);
                    break;
                }
            return 0;
        }
        case XAPI_PUT_VERTICAL_SCROLL_BAR:
        case XAPI_PUT_HORIZONTAL_SCROLL_BAR: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            const bool v = n == XAPI_PUT_VERTICAL_SCROLL_BAR;
            Control k{v ? Control::VScroll : Control::HScroll, (int)a2, (int)a3, v ? 14 : (int)a4,
                      v ? (int)a4 : 14, a5, "", false, 0};
            st->controls.push_back(k);
            return 0;
        }
        case XAPI_DELETE_SCROLL_BAR: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            auto& v = st->controls;
            for (size_t i = 0; i < v.size(); ++i)
                if (v[i].id == a2) {
                    v.erase(v.begin() + (long)i);
                    break;
                }
            return 0;
        }
        case XAPI_SET_SCROLL_BAR_POSITION: {
            WindowState* st = state_of(a1);
            if (!st) return fail(EINVAL);
            for (auto& k : st->controls)
                if (k.id == a2) k.position = (int)(a3 > 100 ? 100 : a3);
            return 0;
        }
        case XAPI_DRAW_BMP:
        case XAPI_DRAW_PNG:
        case XAPI_DRAW_PICTURE: {
            // (handle, x, y, width, height, path) — the destination rectangle is
            // part of the contract, so the picture is always scaled into it.
            if (!a6) return fail(EINVAL);
            return draw_picture(a1, (uint32_t)a2, (uint32_t)a3, (uint32_t)a4, (uint32_t)a5,
                                (const char*)a6);
        }
        case XAPI_GET_PIC_SIZE: {
            // (uint32_t* w, uint32_t* h, path)
            if (!a3) return fail(EINVAL);
            uint32_t w = 0, h = 0;
            if (!picture_size((const char*)a3, &w, &h)) {
                if (a1) *(uint32_t*)a1 = 0;
                if (a2) *(uint32_t*)a2 = 0;
                return fail(ENOENT);
            }
            if (a1) *(uint32_t*)a1 = w;
            if (a2) *(uint32_t*)a2 = h;
            return 0;
        }
        case XAPI_LOAD_PICTURE: {
            // (XCOLORA* buffer, width, height, path)
            if (!a1) return fail(EINVAL);
            return load_picture((void*)a1, (uint32_t)a2, (uint32_t)a3, (const char*)a4);
        }
        case XAPI_CAPTURE_SCREEN: {
            // The XJGUI desktop can be captured, but a single process (this one)
            // does not own the screen: return ENOSYS rather than a wrong picture.
            return fail(ENOSYS);
        }
        default: return enosys();
    }
}

int pump() {
    // Notification action clicks are delivered the same way window messages are:
    // while the application is inside pump().
    notify_pump();
    int delivered = 0;
    for (auto& kv : registry()) {
        WindowState* st = kv.second;
        if (!st || !st->win) continue;
        xjgui::Event e;
        while (st->win->poll(e)) {
            switch (e.type) {
                case xjgui::EventType::Quit:
                    deliver(st, MSG_CLOSE, 0, 0);
                    ++delivered;
                    break;
                case xjgui::EventType::MouseDown: {
                    Control* k = control_at(st, e.x, e.y);
                    if (k && k->id) {
                        if (k->kind == Control::TextInput) {
                            focus_input(st, k);
                            st->win->mark_dirty();
                        } else if (k->kind == Control::Switch) {
                            k->on = !k->on;
                        }
                        deliver(st, MSG_CRL, (uint64_t)k->id, (uint64_t)(k->on ? 1 : 0));
                        ++delivered;
                    } else {
                        deliver(st, MSG_LBUTTONDOWN, (uint64_t)e.x, (uint64_t)e.y);
                        deliver(st, MSG_LBUTTON, (uint64_t)e.x, (uint64_t)e.y);
                        delivered += 2;
                    }
                    break;
                }
                case xjgui::EventType::MouseUp:
                    deliver(st, MSG_LBUTTONUP, (uint64_t)e.x, (uint64_t)e.y);
                    ++delivered;
                    break;
                case xjgui::EventType::MouseMove:
                    deliver(st, MSG_MOVE, (uint64_t)e.x, (uint64_t)e.y);
                    ++delivered;
                    break;
                case xjgui::EventType::KeyDown: {
                    // A focused text field eats the keystroke, exactly as the
                    // XJ380 component does; Enter and Escape fall through so the
                    // application still sees them and can submit or cancel.
                    if (Control* box = focused_input(st)) {
                        if (edit_input(box, e.key)) {
                            st->win->mark_dirty();
                            ++delivered;
                            break;
                        }
                    }
                    // MSG_CHAR carries one byte; anything outside printable
                    // ASCII is reported as MSG_SPCHAR with the keysym, which is
                    // how XJ380 distinguishes "text" from "key".
                    if (e.key >= 0x20 && e.key < 0x7F) {
                        deliver(st, MSG_CHAR, 0, e.key);
                    } else {
                        deliver(st, MSG_SPCHAR, (uint64_t)e.key, 0);
                    }
                    ++delivered;
                    break;
                }
                case xjgui::EventType::KeyUp:
                    deliver(st, MSG_KEYUP, (uint64_t)e.key, 0);
                    ++delivered;
                    break;
                case xjgui::EventType::Resize:
                    st->w = e.width;
                    st->h = e.height;
                    deliver(st, MSG_RESIZE, (uint64_t)e.width, (uint64_t)e.height);
                    ++delivered;
                    break;
                default: break;
            }
        }
    }
    // XJ380's kernel draws straight onto the sheet, so an application never asks
    // for its window to be shown: drawing is visible by definition. XJGUI keeps a
    // backing pixmap and only puts it on screen when asked, so every pump ends by
    // presenting. Without this a program that only draws and waits — no widgets,
    // no input — paints into memory forever and the window stays black.
    present_all();
    return delivered;
}

void present_all() {
    for (auto& kv : registry()) {
        WindowState* st = kv.second;
        if (st && st->win) st->win->present();
    }
}

}  // namespace

int pump() { return detail::pump(); }
void present_all() { detail::present_all(); }

}  // namespace xskkpi
