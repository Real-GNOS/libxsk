# XSKKPI — the XJ380 API on top of Linux syscalls

> This library now lives in its own repository, **Real-GNOS/libxsk**; the file
> name is kept so the design notes stay findable. The section below on linking
> is superseded by `README.md` (one line: `-lxsk`, or `xsk_add_app()`).

XSKKPI is the layer that lets an XJ380 application run **unmodified** on Linux/X11
with XJGUI as its window system. It is not a re-implementation of the programs and
not a re-port of each app's drawing code: it implements the ABI they already call.

```
    XJ380 app  (calc / xjver / picturer / taskmgr …)
        │  xapi_CreateWindow(), xapi_DrawRect(), xapi_ReadFile() …
        ▼
    libxsk.a
        │  enter_syscall(n, a1..a6)      ← the only symbol replaced
        ├─ n in 7381..7523 ──► XAPI handler ──► Linux syscall + XJGUI
        └─ any other n     ──► syscall(n, …) forwarded verbatim to Linux
        ▼
    Linux x86-64 kernel  +  X11 (through XJGUI's X11 backend)
```

## 1. Why this is possible at all

Three properties of XJ380 made a compatibility layer cheaper than a port:

| # | Fact | Consequence |
|---|------|-------------|
| 1 | XJ380 apps touch the kernel through **one** symbol, `enter_syscall`, in `user/xapi/libsys.cpp` — an inline `syscall` with `rax` = number, args in `rdi/rsi/rdx/r10/r8/r9` | Interposing one function intercepts everything |
| 2 | That register order is **identical** to Linux x86-64 `syscall` | No argument shuffling: forwarding is `syscall(n, a1..a6)` |
| 3 | XJ380's `SYS_*` numbers are **copied from Linux** (`read 0`, `write 1`, `open 2`, `mmap 9`, `fork 57`, `execve 59`, `exit 60`, `getdents64 217`, `openat 257` …) | POSIX half needs **no per-call translation table at all** |

So XSKKPI is a demultiplexer, not an emulator:

```
enter_syscall(n, …)
  n ∈ [7381, 7523]  → XAPI handler    (real work: Linux syscalls + XJGUI)
  otherwise         → syscall(n, …)   (Linux answers, unchanged)
```

Requests with no honest Linux counterpart (power actions, the installer, IME, screen
capture, dialogs owned by a desktop shell) return **`-ENOSYS`** and are counted, so
the gap list is measurable rather than hidden.

## 2. Building and linking: one line, no source changes

```sh
cmake -S . -B build -DXJGUI_BACKEND=x11 -DXJGUI_BUILD_XSKKPI=ON
make -C build -j8
```

The artefact is **`libxsk.a`** (CMake target `xsk`; `xskkpi` is kept as an alias),
plus `build/bin/xskkpi-demo` and `build/bin/{xskkpi_selftest,xsk_header_compat}`.

An application links `-lxsk` and is done:

```cmake
find_package(PkgConfig REQUIRED)
pkg_check_modules(XSK REQUIRED xsk)
target_link_libraries(myapp PRIVATE ${XSK_LIBRARIES})
target_include_directories(myapp PRIVATE ${XSK_INCLUDE_DIRS})
```

`xsk.pc` carries `Cflags: -I…/include/xsk -I…/include` and `Libs: -lxsk`, so
`-lxsk` alone brings in everything the program expects:

| What the app writes | Where it resolves |
|---|---|
| `#include "libsys.h"` | `include/xsk/libsys.h` → the whole API + `WSTR`, `UINT64` |
| `#include "xguiapi.h"` | `include/xsk/xguiapi.h` |
| `#include "xwindow_control.h"`, `"xanimation.h"` | same directory, original names |
| `xapi_CreateWindow`, `xapi_DrawRect`, `xapi_ReadFile`, … | 55 `xapi_*` functions in `libxsk.a` |
| `enter_syscall(n, …)` | replaced symbol: XAPI range → XSKKPI, else → Linux |

`tests/xsk_header_compat.cpp` is exactly that proof: it includes only
`libsys.h` + `xguiapi.h` + `xwindow_control.h`, creates a window, draws, sends a
notification and prints the kernel string — a file that would compile unchanged in
an XJ380 tree.

Linking rules:

* Link `xsk` **instead of** XJ380's `user/xapi` — never both. `xapi_*` and
  `enter_syscall` would be defined twice.
* Nothing else is needed: no `-lpthread`, no `-lX11` (that comes through `xjgui`).
* `libxsk.a` depends on `xjgui` (PUBLIC), so `target_link_libraries(app PRIVATE
  xskkpi)` is enough; the include path `include/` comes with it.
* An XJ380 app keeps its own `#include`s (`libsys.h`, `xguiapi.h`) — only the `.cpp`
  files of `user/xapi` are dropped from the build.

## 3. Porting an app: what changes

Nothing in the source. What has to change is the **runtime contract**:

1. **Entry point** — XJ380 apps are entered by the kernel with a window already
   created. On Linux, `main()` runs and the app calls `xapi_CreateWindow()` itself
   (see `apps/xskkpi-demo/main.cpp`).
2. **Message delivery** — the kernel used to have a message thread. Here messages
   are pumped in-process by `xskkpi::pump()`, which `xapi_Sleep()` also drives, so a
   normal `while (running) { xapi_Sleep(16); }` loop keeps working.
3. **Cursor coordinate origin** — `MSG_LBUTTONDOWN`/`MSG_LBUTTON` carry window-local
   coordinates; the XJGUI side already subtracts the decoration, so no
   `-decoration_height` fudge is needed.

## 4. What is implemented

### Console (`console.cpp`)
`XAPI_OUTPUT` `XAPI_PRINTLINE` `XAPI_PRINTF` `XAPI_ENDLINE` → `write(1, …)`;
`XAPI_OUTPUT_SERIAL` → `write(2, …)`; `XAPI_GETCH` single-byte read;
`XAPI_INPUT` line read into `(dst, cap)`.

### Files (`fs.cpp`) — path-based, like XJ380
`OPEN_FILE` (whole file into `XFILE{length,buffer,path}`), `CLOSE_FILE`,
`READ_FILE`/`WRITE_FILE` (`openat` + `pread64`/`pwrite64` + `close`),
`CREATE_FILE` (with `O_TRUNC`), `MAKEDIR` (`mkdirat 0755`),
`REMOVEDIR` (`unlinkat AT_REMOVEDIR`), `DELETE_FILE`, `RENAME_FILE` (`renameat`),
`SEARCH_FILE` (`opendir/readdir/stat` → `XAPIT_DirNode[]`), `SEARCH_FILE_FREEM`.
`filetype`: 1 directory, 2 char/block device, 3 fifo/socket, 0 regular file.

### Processes (`proc.cpp`)
`FORK`/`EXECVE` forwarded; `RUN`, `RUN_ARGS`, `RUN_ENV` = `fork`+`execve`;
`KILL_PROCESS` = `kill(pid, SIGTERM)`; `SLEEP` = `nanosleep` + `pump()`;
`GET_TASK_LIST` reads `/proc` — `comm` for the name, `stat` fields 2… for state and
`utime+stime`, `rss × 4096` for RSS, `status` for `PPid`.

### Text input boxes (`gui.cpp`)
`XAPI_PUT_TEXT_INBOX`, `GET_TEXT_INBOX`, `DEL_TEXT_INBOX` — a real editable
field, matching the XJ380 component: `24 px` tall, default width `180` (`min 24`),
`255`-byte buffer, byte cursor, horizontal scroll instead of wrapping, and
`Put` returns the control id (`0` for a bad window, exactly as the kernel does).

While a field has focus it **owns** keystrokes — printable bytes insert at the
cursor, Backspace/Delete/Left/Right/Home/End edit, and the application reads the
result with `GetTextInputBox` instead of seeing `MSG_CHAR`. `Enter` and `Escape`
are passed through as `MSG_SPCHAR` so a caller can still submit or cancel. The
kernel adds `12,27` to the coordinates when a server frame exists; here the field
is positioned in client coordinates and needs no correction.

### Additive window control (`gui.cpp`)
`XAPI_WINDOW_CONTROL` (`xwindow_control.h`), answered as capability, not as
wishes:

| Operation | Result |
|---|---|
| `QUERY` | `XWINDOW_STATE_CLIENT_DECORATED` (2) — XJGUI paints the frame; never claims maximized/moving/fullscreen |
| `FULLSCREEN_CAPABILITIES`, `POINTER_CAPABILITIES`, `POINTER_STATUS` | `0` — clients must not advertise what does not exist |
| `MOVE`, `RESIZE`, `MINIMIZE`, `MAXIMIZE`, `RESTORE`, `ACTIVATE`, `FULLSCREEN`, `UNFULLSCREEN`, `POINTER_LOCK/RELEASE` with `arg==0` | `-ENOTSUP`: `xjgui::Window` has no such request, and a window that believes it is maximized is worse than one that knows it is not |
| any operation with `arg != 0` | `-EINVAL`, per the ABI's own rule |

### Notifications (`notify.cpp`) — through the notifier Linux already has
`XAPI_NOTIFY_SEND`, `XAPI_SET_NOTIFY_PROCOR`, `XAPI_SEND_APP_MSG`.
The request is handed to **`notify-send`** (libnotify), which is preinstalled on
essentially every distribution; if libnotify is absent, **`gdbus`** calls
`org.freedesktop.Notifications.Notify` directly (glib is a harder dependency of
X11 desktops than libnotify). Neither present ⇒ `-ENOSYS` and a counted gap, which
is the honest answer on a box with no notification service.

* Builtin icons map to freedesktop names (`dialog-information`, `dialog-warning`,
  `dialog-error`, …); `icon_path` wins when set.
* `action0_text`/`action1_text` become `-A a0=…` / `-A a1=…`. A supervisor child
  reads notify-send's stdout, and every click is queued and delivered as
  `XApiNotifyPrcor(notification_id, action_id)` from `pump()` — i.e. inside
  `xapi_Sleep()`, the same place window messages arrive.
* Delivery needs a session bus and a notification daemon, which a bare Xvfb has
  neither of; the code path is verified, the daemon is the environment's job.

### Machine and identity (`sys.cpp`)
`GET_VERSION` → `"XJGUI 1.0 (XSKKPI) Linux <release>"`, `GET_TIME` (monotonic ms),
`GET_TIME_NANO`, `GET_TIME_X` → `XTimeX{year,month,day,hour,minute,second,weekday,millisecond}`
(local time), `GET_CPU_MODEL` (cached `/proc/cpuinfo`), `GET_MEMORY_SIZE`
(`sysinfo × mem_unit`), `GET_SYSTEM_STATS` (`/proc/stat` jiffies + cpu count + RAM),
`GET_CURRENT_USER` (`getpwuid`; `user_type` 0 for uid 0 else 1), `ENVIRONMENT`
(`K=V\n` serialisation), `BROKEN` → stderr.

### Windows, drawing, controls (`gui.cpp`)
`CREATE_WINDOW` (no size ⇒ 640×480, no title ⇒ "XJ380"), `SET_WINDOW_TITLE`,
`CLOSE_WINDOW`, `GET_WIN_SZIE`, `SET_MSH_PROCOR`; `DRAW_POINT/LINE/RECT/RECT_FILL/
CIRCLE/CIRCLE_FILL/TEXT/TEXT_SW`, `CALC_TEXT_WIDTH`; `READBUFFER`/`WRITEBUFFER`
(4 bpp, row by row); `REFRESH_WINDOW`, `REFRESH_PART_WINDOW` (draw controls, then
`mark_dirty()` + `present()`); controls `BUTTON`, `DELETE_BUTTON`, `PUT_SWITCH`,
`SET_SWITCH`, `PUT_*_SCROLL_BAR`, `SET_SCROLL_BAR_POSITION`.

Two ABI details that bite:

* `DrawRect(x1,y1,x2,y2)` is **inclusive** on both corners in XJ380. XJGUI's
  `kfill_rect`/`kframe_rect` are the inclusive variants — use those, not
  `fill_rect`/`rect`.
* XJ380 colours are `0xRRGGBB`; XJGUI pixels are `0xAABBGGRR`. Every colour goes
  through `from_rgb()`, otherwise light fills render pink.

### Messages, as XJ380 defined them
`Quit`→`MSG_CLOSE`; `MouseDown`→`MSG_CRL` if a control is hit (`hData`=id,
`lData`=on) else `MSG_LBUTTONDOWN` + `MSG_LBUTTON`; `MouseUp`→`MSG_LBUTTONUP`;
`MouseMove`→`MSG_MOVE`; printable key→`MSG_CHAR` (`lData`=char), other→`MSG_SPCHAR`
(`hData`=keysym); `KeyUp`→`MSG_KEYUP`; `Resize`→`MSG_RESIZE`. This matches how
`user/calc/calc.rs` decodes them (`MSG_LBUTTON => button_id_at(h, l)`,
`MSG_CHAR => l`).

## 5. What is deliberately missing

All of these return `-ENOSYS` and increment `stats().unsupported`:

| Area | Numbers |
|------|---------|
| Dialogs owned by a desktop shell | `FILE_DIALOG 7450` |
| Power / user / session | `POWER_ACTION`, `USER_*`, `SEND_APP_MSG` |
| IME | `7474..7485` |
| Animations | `7487..7490` |
| Image formats | `DRAW_SVG 7446`, `DRAW_FA 7447` (raster BMP/PNG and `DRAW_PICTURE`/`GET_PIC_SIZE`/`LOAD_PICTURE` *are* implemented) |
| Screen capture | `CAPTURE_SCREEN 7473` |
| Right-button menus | `REG_RB_MENU`, `URG_RB_MENU` — a context menu is the app's own drawing today |
| Rights & permissions | `LIFT/GET/REQUEST_PERMISSIONS`, `SPAWN_INHERITED`, `QUERY/REQUEST_FILE_ACCESS`, `REQUEST_SPECIAL_PERMISSION` |
| Misc | `SET_SECRET`, `DRAW_CHECKBOX 7522`, `GET_CHECKBOX 7523` |

`REG_RB_MENU`/`URG_RB_MENU` are the next useful pair: XJ380 owns the context menu
in its shell, while here the application has to draw one — the ABI needs
`MSG_RBUTTON` delivery plus a popup surface, both of which XJGUI already has.

## 6. Verifying

```sh
./build/tests/xskkpi_selftest          # no display required
Xvfb :17 -screen 0 1024x768x24 &
DISPLAY=:17 ./build/bin/xskkpi-demo   # then click / press q
```

The self-test asserts both halves of the demultiplexer: `enter_syscall(39)` equals
`getpid()` (POSIX path untouched), `close(9999)` yields `-EBADF` (errno survives),
every file call round-trips through `/tmp`, `/proc` enumeration finds the test
process, and the two gap calls return exactly `-ENOSYS` with the counters agreeing.

```sh
./build/tests/xsk_header_compat   # libxsk alone: window, text box, window control, notify
```

Set `XSKKPI_TRACE=1` to print each unsupported number once, `XSKKPI_TRACE=2` for
every call. `xskkpi::stats_dump(FILE*)` prints the audit line the demo prints on exit:

```
xskkpi: 29 calls | 3 forwarded to Linux | 24 XAPI handled (0 GUI) | 2 unsupported
```

That triple is the porting scoreboard: `unsupported` reaching zero for the numbers
an app actually uses is the definition of "this app is fully served".
