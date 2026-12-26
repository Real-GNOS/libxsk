# The X3 text layer: XJ380's text ABI on XJGUI

This is the second tier of XSKKPI. The first tier answers XJ380's *kernel* calls
(files, process, windows, drawing primitives). This tier answers XJ380's *text*
calls, which is what every real GUI application's layout code is built on.

## One number, one struct

XJ380 routes all text through a single syscall:

```c
#define XAPI_TEXT_LAYOUT 7504

typedef struct XTextRequest {   /* 96 bytes, static_assert'd in xtext.h */
    uint32_t size, version, operation, flags;
    uint64_t handle, text, result;
    XTextStyle style;           /* font, size, unit, anchor, reference, reserved */
    int32_t x, y, clip_x, clip_y, clip_width, clip_height;
    uint32_t color;             /* raw ABI: 0xAARRGGBB */
    uint32_t byte_offset;       /* XTEXT_CARET only */
} XTextRequest;
```

`operation` is `GET_FONT`, `MEASURE`, `DRAW`, `CARET`, `LOAD_FONT` or
`UNLOAD_FONT`. `libxsk` implements the first four and returns `-ENOTSUP` for the
two font-handle operations: `/system/resources/font` does not exist on this host
and substituting a different face behind the application's back would be a lie,
not a port.

The struct is reproduced byte for byte. Applications declare it themselves and
pass a pointer, so a field inserted anywhere would corrupt every call.

## Why the metrics matter

`xtext_layout.h` — which libxsk ships under XJ380's own name — is nothing but
inline layout over this ABI. `xtext_draw_ui_rect()` shrinks the font size until
the label fits, `xtext_draw_ui_wrapped_rect()` wraps by measuring each growing
prefix, `xtext_reference_position()` converts a byte offset into a pixel column.
All of that is `XTEXT_MEASURE` and `XTEXT_CARET` calls.

So the implementation rule is: **measure and rasterize through the same face,
in the same coordinate convention.** `fill_metrics()` and `draw_clipped()` both
call `ui_font()`, and both treat `y` as the top of the reference box, i.e. the
line box: ascent above the baseline, descent below it.

If measure and draw ever disagree, a ported application does not render "slightly
off" — it renders text spilling out of its buttons, or labels that shrink to
illegible size because the fit loop never converges.

## The face

XJ380 renders TrueType at `pixels = size * 2` (its `font/ttf/ttf.cpp`), and its
UI constants are chosen against that scale. The bundled `BitmapFont` in XJGUI is
a fixed 8x16 half-width face: it ignores `size` and has no CJK, so using it as
the UI face collapses every size into one and turns Chinese labels into blank
space.

`ui_font()` therefore loads, once per process:

1. `$XSK_TTF` (with optional `$XSK_TTF_FALLBACK`);
2. the build-time XJ380 tree — `font/ttf/XJ380F.ttf`, falling back to
   `font/ttf/XJ380C.ttf` for CJK;
3. common system CJK faces (Noto Sans CJK, WenQuanYi, Droid Sans Fallback,
   AR PL UMing, DejaVu Sans);
4. the bitmap face, as a last resort.

`xjgui::load_ttf_font()` already provides the fallback chain, so a missing glyph
in the Latin face renders from the CJK companion instead of a `.notdef` box.

## Clipping, and the mistake worth not repeating

A clip rectangle is honoured exactly: text is rasterized into a scratch pixmap
the size of the clip, then copied back.

The first implementation blitted the scratch buffer with a colour key instead,
which composites glyph alpha *twice* — the glyph is already blended into the
scratch buffer — and produced hollow, greyed strokes on light backgrounds. The
fix is to seed the scratch buffer with a copy of the target rectangle and copy it
back verbatim, so the only blending happens once, against the real destination.

Anchors: `XTEXT_ANCHOR_REFERENCE` puts the reference-box top at `y`,
`XTEXT_ANCHOR_BASELINE` subtracts the ascent, `XTEXT_ANCHOR_LINE_TOP` is `y`
unchanged. `XTEXT_INK_LEFT` means the caller already placed the ink's left edge,
which is what the legacy `xapi_DrawText*` entry points pass.

## Translations

XJ380 compiles its catalogs in (`tools/gen_i18n.py` → `out/i18n/catalog.h`).
libxsk cannot, because catalogs are per-application and grow with the tree, so
`xapi_Translate()` reads the same JSON at runtime: `<lang>.json` plus every
`<lang>/*.json` fragment, merged key → text. Root lookup is `$XSK_I18N_DIR`,
the build-time tree, then `/system/translations` and the usual `share/` paths.

Missing key → caller's fallback → the key itself, which is XJ380's documented
order. That is why an app with no catalog prints `calendar.month_format_12`
instead of nothing, and why shipping the tree's `translations/` directory is all
it takes to get real labels.

Language numbers are XJ380's authoritative persisted IDs —
`0 zh_CN, 1 en_US, 2 zh_MS, 3 zh_TW, 4 ja_JP, 5 fr, 6 de` — not a lookalike
ordering, since applications index tables with them.

## Acceptance: XJ380's own programs, unmodified

`cmake/xsk_add_app.cmake` compiles a file out of XJ380's tree with no wrapper,
no renamed entry point and no edit:

```cmake
xsk_add_app(xj380-calendar
    SOURCES ${XSK_XJ380_DIR}/user/calendar/calendar.cpp
    INCLUDE ${XSK_XJ380_DIR}/user/include)
```

Two programs currently build and run this way:

| Program | Source | Result |
| --- | --- | --- |
| `calendar` | `user/calendar/calendar.cpp` (294 lines) | real month grid, today highlighted, buttons and arrow keys work |
| `taskmgr` | `user/taskmgr/taskmgr.cpp` | live `/proc` process table with memory and CPU% |

`taskmgr` needs one build-level accommodation: it declares its entry point with a
mangled asm label (`asm("_Z4mainiPPcS0_")`) because XJ380's crt looks up the C++
name, and on Linux the compiler does not mangle `main`. `MANGLED_MAIN` generates
a two-line forwarding `main`. The application source is still untouched.

What `picturer` still needs is the image tier (`XAPI_GET_PIC_SIZE`,
`XAPI_LOAD_PICTURE`, `XAPI_DRAW_PICTURE`, `XCOLORA`, file-access permissions);
that is the next tier, not this one.
