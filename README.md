# libxsk — run XJ380 applications on Linux without editing them

`libxsk` implements the XJ380 application API — `xapi_*` — on top of Linux
syscalls and XJGUI. An XJ380 program links `-lxsk` and runs: its sources stay
byte-for-byte what they were.

```sh
cmake -S . -B build -DXSK_XJGUI_DIR=/path/to/OpenGlass
cmake --build build -j8
./build/tests/xsk_selftest        # 25 assertions, no display
```

## Why it works at all

XJ380 applications reach their kernel through **one symbol**, `enter_syscall`
(an inline `syscall` with `rax` = number, args in `rdi/rsi/rdx/r10/r8/r9`), and
that register order is exactly Linux x86-64's. Its `SYS_*` numbers are copied
from Linux too. So `libxsk` is not an emulator, it is a demultiplexer:

```
enter_syscall(n, a1..a6)
  n ∈ [7381, 7523]  → XAPI handler   (Linux syscalls + XJGUI, implemented here)
  otherwise         → syscall(n, …)  (Linux answers, unchanged)
```

`-ENOSYS` is returned, and counted, for the numbers that have no honest Linux
counterpart (power actions, IME, screen capture, dialogs owned by a shell). The
counter is the porting scoreboard, not a silence.

## Linking: one line, no source edits

```cmake
xsk_add_app(myapp SOURCES xj380/user/myapp/main.cpp)   # helper from libxsk
```

or by hand:

```cmake
pkg_check_modules(XSK REQUIRED xsk)
target_link_libraries(myapp PRIVATE ${XSK_LIBRARIES})
target_include_directories(myapp PRIVATE ${XSK_INCLUDE_DIRS})
```

What `-lxsk` brings:

| The application writes | Resolved by libxsk |
|---|---|
| `#include "x3api.h"` / `"xapi.h"` / `"libsys.h"` / `"xtuiapi.h"` / `"xguiapi.h"` / `"xi18n.h"` / `"xwindow_control.h"` / `"xj380_i18n.h"` / `"xposix.h"` / `"krlibc.h"` | headers under their XJ380 names |
| `xapi_CreateWindow`, `xapi_DrawRect`, `xapi_ReadFile`, `xapi_PrintLine`, `xapi_Getch`, `xapi_PutTextInputBox`, … | 60+ `xapi_*` entry points in `libxsk.a` |
| `UserInfo`, `DirNode`, `TimeType`, `UserType`, `XFILE` | XJ380's type names, its layouts |
| `toRGB`, `xcr_*`, `pathacat`, `fls`, `cmd_parse` | the X3 helpers XJ380 added on top of its libc |
| `enter_syscall(n, …)` | the trampoline described above |

Verified: `XJ380/user/ccompat_demo.c` — an untouched XJ380 source file — is
compiled by `tests/CMakeLists.txt` when `-DXSK_XJ380_DIR=` is set, and runs:

```
$ ./build/tests/xj380_ccompat
ccompat_demo.titleccompat_demo.description
ccompat_demo.ticksccompat_demo.user
ccompat_demo.exit
```

(It prints catalog *keys* because there are no translation catalogs here; see
"Honest gaps" below.)

## What is implemented

| Tier | Calls | Backing |
|---|---|---|
| console | `OUTPUT`, `PRINTLINE`, `PRINTF`, `ENDLINE`, `GETCH`, `INPUT` | `write(1/2, …)`, `read(0, …)` |
| files | `OPEN/CLOSE/READ/WRITE/CREATE/DELETE/RENAME_FILE`, `MAKEDIR`, `REMOVEDIR`, `SEARCH_FILE(+FREEM)` | `openat`/`pread64`/`pwrite64`/`renameat`/`unlinkat`/`getdents64` |
| processes | `FORK`, `EXECVE`, `RUN(_ARGS/_ENV)`, `KILL_PROCESS`, `SLEEP`, `GET_TASK_LIST` | `fork`/`execve`/`kill`/`nanosleep`, `/proc` |
| machine & identity | `GET_VERSION`, `GET_TIME(_NANO/_X)`, `GET_CPU_MODEL`, `GET_MEMORY_SIZE`, `GET_SYSTEM_STATS`, `GET_CURRENT_USER`, `ENVIRONMENT`, `BROKEN` | `/proc`, `sysinfo`, `getpwuid` |
| windows, drawing, controls | `CREATE_WINDOW`, `SET_WINDOW_TITLE`, `CLOSE_WINDOW`, `GET_WIN_SZIE`, `SET_MSH_PROCOR`, `DRAW_*`, `CALC_TEXT_WIDTH`, `READ/WRITEBUFFER`, `REFRESH(_PART)_WINDOW`, `BUTTON`, `SWITCH`, `SCROLL_BAR` | XJGUI canvas + `kfill_rect`/`kframe_rect` (inclusive rects, `0xRRGGBB` in) |
| text input boxes | `PUT/GET/DEL_TEXT_INBOX` | an editable control: 24 px tall, width 180 default / 24 min, 255-byte buffer, cursor, horizontal scroll; a focused field owns keystrokes |
| window control | `WINDOW_CONTROL` | `QUERY` reports client decoration only; capability probes return 0; unimplementable ops return `-ENOTSUP` |
| notifications | `NOTIFY_SEND`, `NOTIFY_SET_PROCOR`, `SEND_APP_MSG` | `notify-send` (libnotify), else `gdbus` + `org.freedesktop.Notifications`; actions come back as `XApiNotifyPrcor` |
| pictures | `DRAW_PNG`, `DRAW_BMP`, `DRAW_PICTURE`, `GET_PIC_SIZE`, `LOAD_PICTURE` | XJGUI's `image.h` (stb_image + stb_image_resize): decode, scale to the rectangle the caller asked for, straight-alpha blend; `LOAD_PICTURE` fills a caller-owned `XCOLORA[]` (`32 bpp`, RGBA byte order) |

## Honest gaps

* **i18n catalogs.** `xapi_Translate()` returns the caller's fallback, else the
  key — XJ380's documented last resort. There is no catalog file format here yet.
* **GUI-heavy XJ380 apps** (`calendar`, `taskmgr`, `picturer`, …) also include
  `xtext_layout.h`, `xpaint.h`, `ime_utf8.h`, `xpermissions.h`. Those are the X3
  drawing/IME/permission tier, not the syscall ABI: they are the next layer, not
  part of this one. Console-tier and `xapi`-tier programs need no edit today.
* `FILE_DIALOG`, power actions, user login/OOBE, IME, animations, `DRAW_SVG`/`DRAW_FA`,
  screen capture, right-button menus: `-ENOSYS`, counted.

### Pictures: the rectangle is the size

`xapi_DrawPNG`/`DrawBMP`/`DrawPicture` take `(x, y, width, height)` and the image is
**always scaled to that rectangle** — XJ380 never draws at native size, and neither
does this layer. `xapi_GetPicSize` is how a program asks for the native size first;
`xapi_LoadPicture` hands back decoded pixels (`width * height` `XCOLORA`, i.e.
RGBA8888) so a program can keep one decode and re-blend it itself.

`apps/xsk-picture-demo` exercises all five against `resources/icons`: one icon at
three scales, a 300×300 panel drawn into 96×96, and a `LOAD_PICTURE` buffer
re-plotted point by point to prove the bytes really land.

## What works today

XJ380's own GUI programs compile and run against libxsk **without a single edit**:

| Program | What it needs from the layer |
| --- | --- |
| `calendar` | text ABI (`XAPI_TEXT_LAYOUT`), i18n catalogs, `TimeType` |
| `taskmgr` | text ABI, controls, `XAPI_GET_TASK_LIST`, `/proc` stats |

```sh
cmake -S . -B build -DXSK_XJGUI_DIR=../openglass -DXSK_XJ380_DIR=../XJ380
make -C build -j8
DISPLAY=:0 ./build/bin/xj380-calendar
DISPLAY=:0 ./build/bin/xj380-taskmgr
```

### Build and install

```sh
make                 # configure once, then build
make install         # ~/.local (PREFIX=... to change)
make test
```

`make`/`make install` are thin wrappers over CMake (the file is `GNUmakefile`,
which make reads first and CMake never overwrites); `cmake --install build` is
equivalent. Executables land in `build/bin/`, and linking uses the archives at
`build/libxsk.a`.

Do **not** configure in the source tree (`cmake .`). The top-level CMakeLists
refuses it: `apps/xsk-demo` is both a source directory and a target name, so the
link step would fail with `cannot open output file xsk-demo: is a directory`, and
`CMakeCache.txt` would be scattered through the checkout. Installing the toolkit with `-DXSK_DIR=…libxsk` installs `libxjgui.a`,
`libxsk.a` and both `.pc` files together.

### Linking by hand

`libxsk.a` is the ABI layer; the pixels come from `libxjgui.a`, and both are
static archives, so order and the X11 system libraries matter:

```sh
g++ taskmgr.o -o taskmgr -L…/libxsk/build -L…/openglass/build \
    -lxsk -lxjgui -lX11 -lXext
# or: $(pkg-config --libs xsk)
```

`undefined reference to main` on programs such as `taskmgr` is expected and
already handled: they declare their entry point as `_Z4mainiPPcS0_` for XJ380's
crt, and libxsk ships a weak forwarding `main` that is only pulled in when
nothing else defines one. See `docs/LINKING.md` — it covers both common link
failures, the `-Wwritable-strings` warning, and the runtime resource paths.

See `docs/X3-TEXT.md` for the text tier (metrics, clipping, font choice,
catalogs) and `docs/XSKKPI.md` for the syscall demultiplexer.

## Layout

```
include/        XJ380's header names, plus xskkpi/xskkpi.h (the ABI itself)
src/            xskkpi.cpp (the trampoline), one file per handler group, x3.cpp
tests/          xsk_selftest (no display), xsk_header_compat, xj380_ccompat
apps/           xsk-demo: a window drawn only through xapi_*, no XJGUI headers
cmake/          xsk_add_app() and xsk.pc
docs/XSKKPI.md  the design notes: ABI facts, pitfalls, gap table
```

## Licence

Apache-2.0. Portions derive from XJ380 (`XINGJI Interactive Software`) and
XJGUI/OpenGlass (`Real-GNOS`); see `NOTICE`.

## Mirrors

| Remote | URL |
|---|---|
| GitHub (canonical) | https://github.com/Real-GNOS/libxsk |
| Gitee (mirror) | https://gitee.com/yajn-yin/libxsk |

`main` is pushed to both; a release is only tagged once the two agree. Push both
with:

```sh
git push origin HEAD:main && git push gitee HEAD:main
```

## Building against it

```sh
make                        # finds the toolkit next door by itself
make XSK_XJGUI_DIR=../Openglass XSK_XJ380_DIR=../XJ380   # or name it
sudo make install           # both archives + both .pc files
pkg-config --libs xsk       # -lxsk -lxjgui -lSM -lICE -lX11 -lXext
```

With no `XSK_XJGUI_DIR`, a sibling `OpenGlass` / `Openglass` / `openglass`
checkout is used, and the choice is printed. A path that exists only with
different capitalisation is reported with the correct spelling instead of
`add_subdirectory given source ... which is not an existing directory` — on a
case-sensitive filesystem `../OpenGlass` and `../Openglass` are different
places, which is the first thing that goes wrong.

`make install` puts `libxjgui.a` next to `libxsk.a` no matter which repository is
the top level; linking `-lxsk` alone cannot work, since the pixels come from the
toolkit's archive.
