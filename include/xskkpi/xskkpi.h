// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XSKKPI — the XJ380 Syscall Kernel KPI translated onto Linux.
//
// ---------------------------------------------------------------------------
// The problem
// ---------------------------------------------------------------------------
// An XJ380 program never links libc for its kernel interface: it calls
// `enter_syscall(n, a1..a6)`, which is one `syscall` instruction with the
// number in rax and the six arguments in rdi/rsi/rdx/r10/r8/r9 — the same
// register convention Linux x86-64 uses. The kernel behind that instruction is
// XJ380's own: numbers 7381..7523 are the XJ380 API (XAPI: windows, drawing,
// files, processes), and the low numbers are a POSIX subset that XJ380
// deliberately numbered to match Linux.
//
// So an XJ380 binary dropped on Linux executes its `syscall` instructions on
// the wrong kernel: 7381 is ENOSYS (or worse, an unrelated Linux syscall on a
// kernel with a much larger table), and even the POSIX numbers land in a
// different ABI (XJ380 has no fd table semantics for `open` beyond 2/3, no
// `struct stat` layout guarantee, no /proc).
//
// ---------------------------------------------------------------------------
// The answer
// ---------------------------------------------------------------------------
// XSKKPI replaces exactly one symbol — `enter_syscall` — with a demultiplexer:
//
//     enter_syscall(n, ...)
//        ├─ n in 7381..7523  -> xapi handler  -> Linux syscalls + XJGUI
//        └─ n in 0..~450     -> forwarded verbatim: syscall(n, ...) on Linux
//
// The POSIX half needs no translation *by number* because XJ380 copied Linux's
// numbers; it only needs the process to stop calling a kernel that isn't there.
// The XAPI half is where the real work is: every handler below is written in
// terms of Linux facilities (openat/read/pread64/getdents64/mmap/clock_gettime/
// sysinfo//proc/…) and, for the GUI, in terms of XJGUI.
//
// Consequences worth knowing before porting:
//   - Link order matters: libxskkpi must provide enter_syscall. Do not also
//     link XJ380's user/xapi trampoline, or you will get duplicate symbols —
//     which is the point: exactly one of the two kernels is in the binary.
//   - Numbers XJ380 has and Linux does not (or that have no honest meaning on
//     Linux: users, power actions, installers, IME) return -ENOSYS and are
//     counted, so a port can be audited instead of silently half-working.
//   - GUI state is per-process, in-process: a window here is an XJGUI window,
//     and messages are delivered by xskkpi_pump() (which xapi_Sleep() also
//     drives), not by a kernel message thread.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// ---------------------------------------------------------------------------
// 1. XJ380 ABI types (copied shape-for-shape from include/syscall/pxapi.h and
//    user/xapi/include/xguiapi.h, minus the kernel-only members)
// ---------------------------------------------------------------------------

#ifdef __cplusplus
extern "C" {
#endif

// A window handle is an opaque pointer in the XJ380 ABI. Only the fields the
// client can legitimately touch are meaningful here; the rest is private.
typedef struct WINDOW_HANDLE {
    void* WindowNodePtr;
    bool dirty;
    bool is_paint_surface;
    int dirty_x1;
    int dirty_y1;
    int dirty_x2;
    int dirty_y2;
} WINDOW_HANDLE;

typedef WINDOW_HANDLE* HDLE;

typedef struct XWINDOW {
    uint32_t width;
    uint32_t height;
    char* title;
    uint8_t sets;
} XWINDOW;

typedef void (*MsgPrcor)(uint64_t Type, uint64_t hData, uint64_t lData);

// Window `sets` bits.
enum {
    XWIN_NORMAL = 0,
    XWIN_FRAME_OFF = 1,
    XWIN_FULL_SCR = 2,
    XWIN_DESKTOP = 3,
    XWIN_DOCK = 4,
    XWIN_LOGIN = 5,
    XWIN_TYPE_MASK = 0x0f,
    XWIN_CLIENT_CLOSE_REQUEST = 0x40,
    XWIN_SUPPORT_RESIZEABLE = 0x80,
};

// Message types delivered to MsgPrcor. hData/lData packing is XJ380's:
// mouse messages carry x in hData and y in lData, MSG_CHAR carries the byte in
// lData.
enum {
    MSG_CLOSE = 20,
    MSG_CHAR = 0,
    MSG_MOVE = 1,
    MSG_LBUTTON = 2,
    MSG_RBUTTON = 3,
    MSG_MBUTTON = 4,
    MSG_ROLLER = 5,
    MSG_CRL = 6,
    MSG_SPCHAR = 7,
    MSG_RESIZE = 8,
    MSG_KEYUP = 9,
    MSG_KEYDOWN = 10,
    MSG_KEYLONGPRESS = 16,
    MSG_LBUTTONDOWN = 11,
    MSG_LBUTTONUP = 12,
    MSG_LBUTTON_PRESS = 13,
    MSG_MBUTTON_PRESS = 14,
    MSG_RBUTTON_PRESS = 15,
};

typedef struct {
    char filename[256];
    uint64_t length;
    uint64_t filetype;
} XAPIT_DirNode;

typedef struct {
    uint64_t length;
    void* buffer;
    // 以下成员隐藏 (hidden follow XJ380): the backing path, used by CloseFile.
    char path[256];
} XFILE;

typedef struct {
    uint64_t pid;
    uint64_t ppid;
    uint64_t tid;
    uint64_t cpu_id;
    uint64_t task_level;
    uint64_t thread_count;
    uint64_t window_count;
    uint64_t memory_bytes;
    uint64_t cpu_runtime_ticks;
    uint32_t process_status;
    uint32_t thread_status;
    char process_name[32];
    char thread_name[32];
} XapiTaskInfo;

typedef struct {
    uint64_t cpu_total_ticks;
    uint64_t cpu_busy_ticks;
    uint64_t cpu_count;
    uint64_t memory_total_bytes;
    uint64_t memory_free_bytes;
    uint64_t timestamp_ns;
} XapiSystemStats;

typedef struct {
    char name[64];
    uint64_t user_type;
} xapi_type_UserInfo;

// P3.6.2 notifications, exactly as XJ380 declares them: the request is a plain
// struct of pointers, and the icon is either a builtin enum or a file path.
typedef enum {
    XNOTIFY_ICON_NONE = 0,
    XNOTIFY_ICON_INFO = 1,
    XNOTIFY_ICON_SUCCESS = 2,
    XNOTIFY_ICON_WARNING = 3,
    XNOTIFY_ICON_ERROR = 4,
    XNOTIFY_ICON_APP = 5
} XNotifyBuiltinIcon;

typedef struct {
    uint64_t key;
    char* title;
    char* text;
    uint64_t builtin_icon;
    char* icon_path;
    char* action0_text;
    uint64_t action0_id;
    char* action1_text;
    uint64_t action1_id;
} XApiNotificationRequest;

typedef void (*XApiNotifyPrcor)(uint64_t notification_id, uint64_t action_id);

#ifdef __cplusplus
}  // extern "C"
#endif

// ---------------------------------------------------------------------------
// 2. Syscall numbers (XJ380's table; only what this layer answers is listed
//    here, the rest of 7381..7523 resolves to -ENOSYS and is accounted for)
// ---------------------------------------------------------------------------

#ifdef __cplusplus
namespace xskkpi {

// XWINDOW_STATE_* bits returned by XAPI_WINDOW_CONTROL(XWINDOW_QUERY). XJ380's
// xwindow_control.h defines the same values; they are repeated here because the
// dispatcher must answer without the application's header.
constexpr uint64_t XWIN_STATE_MAXIMIZED = 1;
constexpr uint64_t XWIN_STATE_CLIENT_DECORATED = 2;
constexpr uint64_t XWIN_STATE_RESIZING = 4;
constexpr uint64_t XWIN_STATE_MOVING = 8;
constexpr uint64_t XWIN_STATE_FULLSCREEN = 16;

constexpr uint64_t kXapiFirst = 7381;
constexpr uint64_t kXapiLast = 7523;

// XJ380 defines its numbers as macros, so do we: an application may use them
// from C as well as C++.
#define XAPI_OUTPUT                      7381
#define XAPI_INPUT                       7382
#define XAPI_GETCH                       7383
#define XAPI_ENDLINE                     7384
#define XAPI_PRINTLINE                   7385
#define XAPI_PRINTF                      7386
#define XAPI_OUTPUT_SERIAL               7427
#define XAPI_OPEN_FILE                   7387
#define XAPI_CLOSE_FILE                  7388
#define XAPI_SEARCH_FILE                 7416
#define XAPI_SEARCH_FILE_FREEM           7471
#define XAPI_MAKEDIR                     7425
#define XAPI_CREATE_FILE                 7420
#define XAPI_DELETE_FILE                 7421
#define XAPI_RENAME_FILE                 7422
#define XAPI_READ_FILE                   7423
#define XAPI_WRITE_FILE                  7424
#define XAPI_REMOVEDIR                   7444
#define XAPI_FILE_DIALOG                 7450
#define XAPI_FORK                        7389
#define XAPI_EXECVE                      7390
#define XAPI_GET_TASK_LIST               7448
#define XAPI_KILL_PROCESS                7449
#define XAPI_GET_VERSION                 7391
#define XAPI_GET_TIME                    7412
#define XAPI_GET_CURRENT_USER            7413
#define XAPI_GET_TIME_X                  7433
#define XAPI_GET_CPU_MODEL               7434
#define XAPI_GET_MEMORY_SIZE             7435
#define XAPI_GET_TIME_NANO               7459
#define XAPI_FLUSH_TIME                  7445
#define XAPI_POWER_ACTION                7464
#define XAPI_BROKEN                      7428
#define XAPI_SEND_APP_MSG                7429
#define XAPI_SLEEP                       7430
#define XAPI_RUN                         7439
#define XAPI_RUN_ARGS                    7451
#define XAPI_RUN_ENV                     7520
#define XAPI_ENVIRONMENT                 7521
#define XAPI_USER_OOBE_REQUIRED          7452
#define XAPI_USER_LIST                   7453
#define XAPI_USER_LOGIN                  7454
#define XAPI_USER_CREATE_FIRST           7455
#define XAPI_CREATE_WINDOW               7392
#define XAPI_SET_WINDOW_TITLE            7393
#define XAPI_CLOSE_WINDOW                7394
#define XAPI_SET_ICON                    7395
#define XAPI_GET_WIN_SZIE                7426
#define XAPI_DRAW_POINT                  7396
#define XAPI_DRAW_LINE                   7397
#define XAPI_DRAW_RECT                   7398
#define XAPI_DRAW_RECT_FILL              7399
#define XAPI_DRAW_CIRCLE                 7400
#define XAPI_DRAW_CIRCLE_FILL            7401
#define XAPI_DRAW_TEXT                   7402
#define XAPI_DRAW_TEXT_L                 7414
#define XAPI_DRAW_TEXT_SW                7415
#define XAPI_CALC_TEXT_WIDTH             7431
#define XAPI_DRAW_BMP                    7403
#define XAPI_DRAW_PNG                    7404
#define XAPI_DRAW_PICTURE                7419
#define XAPI_GET_PIC_SIZE                7440
#define XAPI_LOAD_PICTURE                7463
#define XAPI_SET_MSH_PROCOR              7405
#define XAPI_READBUFFER                  7406
#define XAPI_WRITEBUFFER                 7407
#define XAPI_READBUFFERA                 7417
#define XAPI_WRITEBUFFERA                7408
#define XAPI_REFRESH_WINDOW              7409
#define XAPI_REFRESH_PART_WINDOW         7438
#define XAPI_BUTTON                      7410
#define XAPI_BUTTON_EMP                  7411
#define XAPI_DELETE_BUTTON               7432
#define XAPI_REG_RB_MENU                 7436
#define XAPI_URG_RB_MENU                 7437
#define XAPI_PUT_TEXT_INBOX              7456
#define XAPI_GET_TEXT_INBOX              7457
#define XAPI_DEL_TEXT_INBOX              7458
#define XAPI_PUT_SWITCH                  7460
#define XAPI_SET_SWITCH                  7461
#define XAPI_DEL_SWITCH                  7462
#define XAPI_PUT_VERTICAL_SCROLL_BAR     7467
#define XAPI_PUT_HORIZONTAL_SCROLL_BAR   7468
#define XAPI_DELETE_SCROLL_BAR           7469
#define XAPI_SET_SCROLL_BAR_POSITION     7470
#define XAPI_GET_SYSTEM_STATS            7472
#define XAPI_CAPTURE_SCREEN              7473
#define XAPI_WINDOW_CONTROL              7510
#define XAPI_NOTIFY_SEND                 7465
#define XAPI_NOTIFY_SET_PROCOR           7466
#define XAPI_MALLOC                      7441
#define XAPI_FREE                        7442
#define XAPI_MAP_MEMORY                  7443

// ---------------------------------------------------------------------------
// 3. The trampoline and the accounting
// ---------------------------------------------------------------------------

struct Stats {
    uint64_t total;         // every enter_syscall()
    uint64_t posix_forwarded;  // numbers handed verbatim to Linux
    uint64_t xapi_handled;     // XAPI numbers this layer implemented
    uint64_t unsupported;      // XAPI numbers answered with -ENOSYS
    uint64_t gui_calls;        // subset of xapi_handled that touched a window
};

const Stats& stats();
void reset_stats();
void stats_dump(FILE* out);

// XSKKPI_TRACE=1 logs unsupported numbers once each; =2 logs every call.
int trace_level();

// Human-readable name for a syscall number ("XAPI_DRAW_RECT", "read", "…").
const char* number_name(uint64_t n);

// Where the POSIX half goes. Exposed so tests can prove the forwarding is
// register-for-register identical to a raw syscall().
uint64_t linux_syscall(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                       uint64_t a5, uint64_t a6);

// XAPI dispatch, without the POSIX fallback.
uint64_t dispatch(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                  uint64_t a6);

// Drives the GUI: drains pending XJGUI events and delivers them to the MsgPrcor
// registered on each window. Returns the number of messages delivered.
int pump();

// Flush every window that has pending drawing.
void present_all();

}  // namespace xskkpi
#endif  // __cplusplus

// ---------------------------------------------------------------------------
// 4. The one symbol that replaces XJ380's kernel trampoline
// ---------------------------------------------------------------------------

#ifdef __cplusplus
extern "C"
#endif
uint64_t enter_syscall(uint64_t syscall_number, uint64_t arg1, uint64_t arg2,
                                  uint64_t arg3, uint64_t arg4, uint64_t arg5, uint64_t arg6);

// ---------------------------------------------------------------------------
// 5. The XJ380 client API, as `xapi_*` C entry points
//    (signatures match user/xapi/*.cpp so ported sources compile unchanged)
// ---------------------------------------------------------------------------

#ifdef __cplusplus
extern "C" {
#endif

// console
void xapi_Output(char* str);
void xapi_Printline(char* str);
void xapi_Printf(char* fmt, ...) __attribute__((format(printf, 1, 2)));
void xapi_Endline(void);

// files
XFILE* xapi_OpenFile(char* path);
void xapi_CloseFile(XFILE* fsptr);
uint64_t xapi_ReadFile(char* filename, char* buffer, uint64_t size, uint64_t offset);
uint64_t xapi_WriteFile(char* filename, char* buffer, uint64_t size, uint64_t offset);
uint64_t xapi_CreateFile(char* filename);
uint64_t xapi_Mkdir(char* path);
uint64_t xapi_Rmdir(char* path);
uint64_t xapi_DeleteFile(char* path);
uint64_t xapi_RenameFile(char* old_path, char* new_path);
void xapi_SearchFile(char* path, int32_t* count, XAPIT_DirNode** dir);
void xapi_SearchFile_freem(XAPIT_DirNode* dir, int32_t count);

// processes
uint64_t xapi_Fork(void);
uint64_t xapi_Execve(char* path, char** argv, char** envp);
uint64_t xapi_Run(char* path);
uint64_t xapi_RunArgs(char* path, char** argv);
uint64_t xapi_RunEnv(char* path, char** argv, char** envp);
uint64_t xapi_GetTaskList(XapiTaskInfo* buffer, uint64_t max_count);
uint64_t xapi_KillProcess(uint64_t pid);
void xapi_Sleep(uint64_t ms);

// time / machine / identity
uint64_t xapi_GetTime(void);
uint64_t xapi_GetTimeNano(void);
void xapi_GetTimeX(void* tt);
void xapi_GetSystemVersion(char* str);
void xapi_GetCurrentUser(xapi_type_UserInfo* dst);
uint64_t xapi_GetCpuModel(char* str);
uint64_t xapi_GetMemorySize(void);
uint64_t xapi_GetSystemStats(XapiSystemStats* out);
void xapi_Broken(char* info);

// --- notifications ---------------------------------------------------------
//
// XJ380 hands these to its own notification daemon. On Linux the honest
// equivalent is the desktop's notification service, reached through a program
// that effectively every distribution already ships: notify-send(1) from
// libnotify, or gdbus(1) talking to org.freedesktop.Notifications when
// libnotify is absent. Actions come back through XApiNotifyPrcor.
uint64_t xapi_SendNotification(const XApiNotificationRequest* req);
uint64_t xapi_SetNotifyPrcor(XApiNotifyPrcor func);
void xapi_SendAppMessage(char* title, char* text);

// windows
void xapi_CreateWindow(HDLE* handle, XWINDOW* xwin);
void xapi_SetWindowTitle(HDLE handle, char* str);
// XJ380 stores a per-window icon path; XJGUI has no icon slot, so this is
// accepted and remembered (never fails, never draws).
void xapi_SetIcon(HDLE handle, char* path);
void xapi_CloseWindow(HDLE handle);
void xapi_GetWindowSize(HDLE handle, uint64_t* width, uint64_t* height);
void xapi_SetMsgProc(HDLE handle, MsgPrcor func);

// XJ380's calendar/time record (user/xapi/include/xtuapi.h). Full year, months
// 1..12, tm_wday 1..7 with Sunday == 1 -- applications index tables with these.
typedef struct TimeType {
    int tm_sec;
    int tm_min;
    int tm_hour;
    int tm_mday;
    int tm_mon;
    int tm_year;
    int tm_wday;
    int tm_yday;
    int tm_isdst;
} TimeType;

// drawing
void xapi_DrawPoint(HDLE handle, uint32_t x, uint32_t y, uint32_t color);
void xapi_DrawLine(HDLE handle, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2, uint32_t color);
void xapi_DrawRect(HDLE handle, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2, uint32_t color,
                   bool fill);
void xapi_DrawCircle(HDLE handle, uint32_t x, uint32_t y, uint32_t radius, uint32_t color,
                     bool fill);
void xapi_DrawText(HDLE handle, uint32_t x, uint32_t y, char* str, uint32_t size, uint32_t color);
void xapi_DrawSWText(HDLE handle, uint32_t x, uint32_t y, char* str, uint32_t color);
uint64_t xapi_CalcTextWidth(char* str, uint32_t size);

// pictures (XJ380 4-3)
//
// XCOLORA is R,G,B,A in memory, byte for byte the layout of an RGBA8888
// Pixmap, which is why xapi_LoadPicture can hand a buffer straight to a caller.
typedef struct XCOLORA {
    uint8_t Red;
    uint8_t Green;
    uint8_t Blue;
    uint8_t Alpha;
} XCOLORA;

void xapi_DrawBMP(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                  char* path);
void xapi_DrawPNG(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                  char* path);
void xapi_DrawPicture(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                      char* path);
bool xapi_LoadPicture(XCOLORA* buffer, uint32_t width, uint32_t height, char* path);
void xapi_GetPicSize(uint32_t* width, uint32_t* height, char* path);

// --- XJ380's key names ------------------------------------------------------
//
// A non-printable key arrives as MSG_SPCHAR with hData set to one of these; the
// values are XJ380's, so an application's switch statement keeps working.
enum XAPI_SPECIAL_KEY {
    XKEY_ESC = 128,
    XKEY_BACKSPACE,
    XKEY_TAB,
    XKEY_ENTER,
    XKEY_CAPS,
    XKEY_SHIFT,
    XKEY_CTRL,
    XKEY_ALT,
    XKEY_SPACE,
    XKEY_F1,
    XKEY_F2,
    XKEY_F3,
    XKEY_F4,
    XKEY_F5,
    XKEY_F6,
    XKEY_F7,
    XKEY_F8,
    XKEY_F9,
    XKEY_F10,
    XKEY_F11,
    XKEY_F12,
    XKEY_NUML,
    XKEY_SCROLL,
    XKEY_HOME,
    XKEY_UP,
    XKEY_PAGE_UP,
    XKEY_LEFT,
    XKEY_RIGHT,
    XKEY_END,
    XKEY_DOWN,
    XKEY_PAGE_DOWN,
    XKEY_INSERT,
    XKEY_DELETE
};

// XJ380 spells the message-proc setter both ways.
void SetMsgPrcor(HDLE handle, MsgPrcor func);

// --- text (XJ380's product text ABI, XAPI_TEXT_LAYOUT 7504) ----------------
//
// One request struct covers measuring, drawing and caret placement, so the
// metrics an application lays out with are the pixels that get rasterized.
// XTextRect edges are exclusive; clip rectangles are honoured exactly.
#include "xtext.h"

typedef struct XTextRect {
    int32_t x, y, width, height;
} XTextRect;

int64_t xapi_GetTextMetrics(const XTextStyle* style, const char* text, XTextMetrics* metrics);
int64_t xapi_GetTextPosition(const XTextStyle* style, const char* text, uint32_t byte_offset,
                             int32_t* position_x);
int64_t xapi_DrawTextEx(HDLE handle, int32_t x, int32_t y, const char* text, const XTextStyle* style,
                        uint32_t color, const XTextRect* clip);
int64_t xapi_DrawTextBaseline(HDLE handle, int32_t x, int32_t y, const char* text,
                              const XTextStyle* style, uint32_t color, const XTextRect* clip);
// XJ380 keeps these three as void: they centre a label inside a rectangle and
// shrink the requested size until it fits.
void xapi_DrawTextTop(HDLE handle, int32_t x, int32_t y, char* text, uint32_t size, uint32_t color);
void xapi_DrawMonoTextTop(HDLE handle, int32_t x, int32_t y, char* text, uint32_t color);
void xapi_DrawTextInRect(HDLE handle, int32_t x, int32_t y, int32_t width, int32_t height, char* text,
                         uint32_t size, uint32_t color);
int64_t xapi_DrawTextLight(HDLE handle, int32_t x, int32_t y, const char* text, uint32_t size,
                           uint32_t color);
int64_t xapi_DrawTextBold(HDLE handle, int32_t x, int32_t y, const char* text, uint32_t size,
                          uint32_t color);
int64_t xapi_CalcTextWidthLight(const char* text, uint32_t size);
int64_t xapi_CalcTextWidthBold(const char* text, uint32_t size);
// Mono face at a fixed logical size, as the UI rows use it.
int64_t xapi_DrawTextMono(HDLE handle, int32_t x, int32_t y, const char* text, uint32_t color);


// surfaces
void xapi_ReadBuffer(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                     void* buffer);
void xapi_WriteBuffer(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                      void* buffer);
void xapi_RefreshWindow(HDLE handle);
void xapi_RefreshPartWindow(HDLE handle, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2);

// controls (drawn by this layer, delivered through MsgPrcor as MSG_CRL)
void xapi_Button(HDLE handle, uint32_t x, uint32_t y, uint64_t CRLid, char* text);
void xapi_DeleteButton(HDLE handle, uint64_t CRLid);
void xapi_PutSwitch(HDLE handle, uint32_t x, uint32_t y, uint64_t status, uint64_t CRLid);

// --- text input boxes ------------------------------------------------------
//
// An editable field: Put returns its control id (0 for a bad window, as XJ380
// does), Get copies the current text into the caller's buffer, Delete removes
// it. While a field has focus it owns keystrokes; Enter and Escape are passed
// through so the application can submit or cancel.
uint64_t xapi_PutTextInputBox(HDLE handle, uint64_t x, uint64_t y, uint64_t width, char* text);
void xapi_GetTextInputBox(uint64_t id, char* text);
void xapi_DeleteTextInputBox(uint64_t id);

// --- additive window control ----------------------------------------------
//
// (handle, operation, argument) -> nonnegative state, or -errno. See
// xwindow_control.h for the operation table.
int64_t xapi_WindowControl(HDLE handle, uint32_t operation, uint32_t argument);
void xapi_SetSwitch(HDLE handle, uint64_t CRLid, uint64_t status);

#ifdef __cplusplus
}  // extern "C"
#endif
