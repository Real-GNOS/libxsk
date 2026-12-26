// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// Internal wiring between the XSKKPI dispatcher and its handler groups.

#pragma once

#include "xjgui/font.h"
#include "xjgui/pixmap.h"
#include "xskkpi/xskkpi.h"

namespace xskkpi {
namespace detail {

// Each group answers for a slice of the 7381..7523 range and returns -ENOSYS
// (as a uint64_t) for numbers it does not own, so the dispatcher can decide
// whether the call was handled or merely swallowed.
uint64_t console_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                      uint64_t a6);
uint64_t fs_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                 uint64_t a6);
uint64_t proc_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                   uint64_t a6);
uint64_t sys_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                  uint64_t a6);
uint64_t notify_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                     uint64_t a6);
// Drains queued notification action clicks and calls XApiNotifyPrcor.
void notify_pump();
uint64_t gui_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                  uint64_t a6);
// XAPI picture numbers: decode through XJGUI's image layer and blend.
bool picture_size(const char* path, uint32_t* w, uint32_t* h);
uint64_t draw_picture(uint64_t handle, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      const char* path);
uint64_t load_picture(void* buffer, uint32_t w, uint32_t h, const char* path);

// XAPI_TEXT_LAYOUT (7504): measure / draw / caret against the XJGUI font.
uint64_t text_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                   uint64_t a6);

namespace canvas { xjgui::Pixmap* canvas_of(uint64_t handle); }

// The single UI face: XJ380's scalable text, used by every drawing path so
// measure() and the rasterized pixels always agree.
const xjgui::Font* ui_font();

uint64_t enosys();

// "-errno", spelled the way every XJ380 userspace caller already expects it.
inline uint64_t fail(int err) { return (uint64_t)(int64_t)(-err); }

// XJ380 colours are 0x00RRGGBB; XJGUI stores 0xAABBGGRR in memory on
// little-endian hosts. Everything XSKKPI draws goes through this.
uint32_t from_rgb(uint32_t rgb);

// True when the raw 32-bit colour already carries an alpha byte the caller
// meant to use (0xAARRGGBB with A != 0).
uint32_t color_arg(uint64_t v);

}  // namespace detail
}  // namespace xskkpi
