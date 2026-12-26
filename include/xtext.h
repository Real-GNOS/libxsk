// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// xtext.h — XJ380's text ABI: one syscall (XAPI_TEXT_LAYOUT 7504) carrying a
// request struct, plus the caller-owned XTTF storage.
//
// The ABI is reproduced byte for byte (the static_asserts below are XJ380's own)
// because applications declare these structs themselves and pass pointers.

#pragma once

#include <stdint.h>

#define XAPI_TEXT_LAYOUT 7504
#define XTEXT_VERSION 1U
#define XTEXT_VERSION_SPECIFY 2U
#define XTEXT_FONT_UI 0U
#define XTEXT_FONT_MONO 1U
#define XTEXT_FONT_LIGHT 2U
#define XTEXT_FONT_BOLD 3U
#define XTEXT_FONT_SPECIFY 4U
#define XTEXT_SIZE_NATIVE 0U
#define XTEXT_SIZE_EM_PIXELS 1U
#define XTEXT_ANCHOR_REFERENCE 0U
#define XTEXT_ANCHOR_BASELINE 1U
#define XTEXT_ANCHOR_LINE_TOP 2U
#define XTEXT_REFERENCE_AUTO 0U
#define XTEXT_REFERENCE_H 1U
#define XTEXT_REFERENCE_HAN 2U
#define XTEXT_CLIP 1U
#define XTEXT_INK_LEFT 2U
#define XTEXT_GET_FONT 0U
#define XTEXT_MEASURE 1U
#define XTEXT_DRAW 2U
#define XTEXT_CARET 3U
#define XTEXT_LOAD_FONT 4U
#define XTEXT_UNLOAD_FONT 5U
#define XTTF_VERSION 1U

typedef struct XTTF {
    uint32_t size, version;
    uint64_t handle;
    uint32_t font, reserved;
    uint64_t file_size;
} XTTF;

typedef struct XTextStyle {
    uint32_t font, size, unit, anchor, reference, reserved;
} XTextStyle;

typedef struct XTextMetrics {
    uint32_t size, version;
    int32_t ascent, descent, line_gap, line_height;
    int32_t reference_top, reference_bottom, x_height, ch_width;
    int32_t advance_x, ink_left, ink_top, ink_right, ink_bottom;
    uint32_t glyphs;
} XTextMetrics;

typedef struct XTextRequest {
    uint32_t size, version, operation, flags;
    uint64_t handle, text, result;
    XTextStyle style;
    int32_t x, y, clip_x, clip_y, clip_width, clip_height;
    uint32_t color;
    uint32_t byte_offset;
} XTextRequest;

typedef struct XTextRequestV2 {
    XTextRequest base;
    uint64_t font_handle;
} XTextRequestV2;

#ifdef __cplusplus
static_assert(sizeof(XTextStyle) == 24, "XTextStyle ABI");
static_assert(sizeof(XTextMetrics) == 64, "XTextMetrics ABI");
static_assert(sizeof(XTextRequest) == 96, "XTextRequest ABI");
static_assert(sizeof(XTTF) == 32, "XTTF ABI");
static_assert(sizeof(XTextRequestV2) == 104, "XTextRequestV2 ABI");
#endif
