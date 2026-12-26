// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// The demultiplexer: one `syscall` instruction, two kernels behind it.
//
// XJ380's own userspace issues kernel calls through
//
//     enter_syscall(n, a1..a6)   ->   syscall rax=n, rdi, rsi, rdx, r10, r8, r9
//
// and Linux x86-64 uses the very same register convention. That coincidence is
// what makes this file short: the POSIX half of XJ380's table is *already* a
// Linux table (read=0, write=1, open=2, close=3, mmap=9, fork=57, …), so those
// numbers are forwarded verbatim, and only the 7381..7523 XAPI range needs a
// translation layer.

#include "xskkpi/xskkpi.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "internal.h"

namespace xskkpi {
namespace {

Stats g_stats{};
std::mutex g_stats_mu;
// One bit per XAPI number, so "unsupported" is reported once per number instead
// of once per call: a missing API must not drown the log it is reported in.
uint8_t g_warned[(kXapiLast - kXapiFirst + 8) / 8];

int trace_cached = -1;

}  // namespace

int trace_level() {
    if (trace_cached < 0) {
        const char* v = getenv("XSKKPI_TRACE");
        trace_cached = v ? atoi(v) : 0;
        if (trace_cached < 0) trace_cached = 0;
    }
    return trace_cached;
}

const Stats& stats() { return g_stats; }

void reset_stats() {
    std::lock_guard<std::mutex> lk(g_stats_mu);
    g_stats = Stats{};
    std::memset(g_warned, 0, sizeof(g_warned));
}

void stats_dump(std::FILE* out) {
    if (!out) return;
    std::fprintf(out,
                 "xskkpi: %llu calls | %llu forwarded to Linux | %llu XAPI handled"
                 " (%llu GUI) | %llu unsupported\n",
                 (unsigned long long)g_stats.total, (unsigned long long)g_stats.posix_forwarded,
                 (unsigned long long)g_stats.xapi_handled, (unsigned long long)g_stats.gui_calls,
                 (unsigned long long)g_stats.unsupported);
}

namespace detail {
uint64_t enosys() { return fail(ENOSYS); }

uint32_t from_rgb(uint32_t rgb) {
    // Same conversion the ported apps use: swap R and B so a 0xRRGGBB literal
    // keeps its meaning once it is stored as 0xAABBGGRR.
    const uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    const uint32_t a = (rgb >> 24) & 0xFF;
    return (a << 24) | (b << 16) | (g << 8) | r;
}

uint32_t color_arg(uint64_t v) {
    const uint32_t c = (uint32_t)v;
    // 0xAARRGGBB with a real alpha -> already XJGUI order? No: XJ380 literals
    // are 0xRRGGBB with alpha implied 0xFF, and the ported code passes them
    // through from_rgb(). A value whose top byte is non-zero came from a
    // blended literal (e.g. the glass shell), so it is converted the same way.
    return from_rgb(c);
}
}  // namespace detail

uint64_t linux_syscall(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                       uint64_t a6) {
    uint64_t ret;
    register long r10 __asm__("r10") = (long)a4;
    register long r8 __asm__("r8") = (long)a5;
    register long r9 __asm__("r9") = (long)a6;
    __asm__ __volatile__("syscall"
                         : "=a"(ret)
                         : "a"(n), "D"(a1), "S"(a2), "d"(a3), "r"(r10), "r"(r8), "r"(r9)
                         : "rcx", "r11", "memory");
    return ret;
}

uint64_t dispatch(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                  uint64_t a6) {
    uint64_t r = detail::console_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    r = detail::fs_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    r = detail::proc_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    r = detail::sys_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    r = detail::notify_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    r = detail::gui_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    r = detail::text_call(n, a1, a2, a3, a4, a5, a6);
    if (r != detail::enosys()) return r;
    return detail::enosys();
}

const char* number_name(uint64_t n) {
    switch (n) {
        case XAPI_OUTPUT: return "XAPI_OUTPUT";
        case XAPI_INPUT: return "XAPI_INPUT";
        case XAPI_GETCH: return "XAPI_GETCH";
        case XAPI_ENDLINE: return "XAPI_ENDLINE";
        case XAPI_PRINTLINE: return "XAPI_PRINTLINE";
        case XAPI_PRINTF: return "XAPI_PRINTF";
        case XAPI_OUTPUT_SERIAL: return "XAPI_OUTPUT_SERIAL";
        case XAPI_OPEN_FILE: return "XAPI_OPEN_FILE";
        case XAPI_CLOSE_FILE: return "XAPI_CLOSE_FILE";
        case XAPI_SEARCH_FILE: return "XAPI_SEARCH_FILE";
        case XAPI_SEARCH_FILE_FREEM: return "XAPI_SEARCH_FILE_FREEM";
        case XAPI_MAKEDIR: return "XAPI_MAKEDIR";
        case XAPI_CREATE_FILE: return "XAPI_CREATE_FILE";
        case XAPI_DELETE_FILE: return "XAPI_DELETE_FILE";
        case XAPI_RENAME_FILE: return "XAPI_RENAME_FILE";
        case XAPI_READ_FILE: return "XAPI_READ_FILE";
        case XAPI_WRITE_FILE: return "XAPI_WRITE_FILE";
        case XAPI_REMOVEDIR: return "XAPI_REMOVEDIR";
        case XAPI_FILE_DIALOG: return "XAPI_FILE_DIALOG";
        case XAPI_FORK: return "XAPI_FORK";
        case XAPI_EXECVE: return "XAPI_EXECVE";
        case XAPI_GET_TASK_LIST: return "XAPI_GET_TASK_LIST";
        case XAPI_KILL_PROCESS: return "XAPI_KILL_PROCESS";
        case XAPI_GET_VERSION: return "XAPI_GET_VERSION";
        case XAPI_GET_TIME: return "XAPI_GET_TIME";
        case XAPI_GET_CURRENT_USER: return "XAPI_GET_CURRENT_USER";
        case XAPI_GET_TIME_X: return "XAPI_GET_TIME_X";
        case XAPI_TEXT_LAYOUT: return "XAPI_TEXT_LAYOUT";
        case XAPI_GET_CPU_MODEL: return "XAPI_GET_CPU_MODEL";
        case XAPI_GET_MEMORY_SIZE: return "XAPI_GET_MEMORY_SIZE";
        case XAPI_GET_TIME_NANO: return "XAPI_GET_TIME_NANO";
        case XAPI_FLUSH_TIME: return "XAPI_FLUSH_TIME";
        case XAPI_POWER_ACTION: return "XAPI_POWER_ACTION";
        case XAPI_BROKEN: return "XAPI_BROKEN";
        case XAPI_SEND_APP_MSG: return "XAPI_SEND_APP_MSG";
        case XAPI_NOTIFY_SEND: return "XAPI_NOTIFY_SEND";
        case XAPI_NOTIFY_SET_PROCOR: return "XAPI_NOTIFY_SET_PROCOR";
        case XAPI_PUT_TEXT_INBOX: return "XAPI_PUT_TEXT_INBOX";
        case XAPI_GET_TEXT_INBOX: return "XAPI_GET_TEXT_INBOX";
        case XAPI_DEL_TEXT_INBOX: return "XAPI_DEL_TEXT_INBOX";
        case XAPI_WINDOW_CONTROL: return "XAPI_WINDOW_CONTROL";
        case XAPI_SLEEP: return "XAPI_SLEEP";
        case XAPI_RUN: return "XAPI_RUN";
        case XAPI_RUN_ARGS: return "XAPI_RUN_ARGS";
        case XAPI_RUN_ENV: return "XAPI_RUN_ENV";
        case XAPI_ENVIRONMENT: return "XAPI_ENVIRONMENT";
        case XAPI_USER_OOBE_REQUIRED: return "XAPI_USER_OOBE_REQUIRED";
        case XAPI_USER_LIST: return "XAPI_USER_LIST";
        case XAPI_USER_LOGIN: return "XAPI_USER_LOGIN";
        case XAPI_USER_CREATE_FIRST: return "XAPI_USER_CREATE_FIRST";
        case XAPI_CREATE_WINDOW: return "XAPI_CREATE_WINDOW";
        case XAPI_SET_WINDOW_TITLE: return "XAPI_SET_WINDOW_TITLE";
        case XAPI_CLOSE_WINDOW: return "XAPI_CLOSE_WINDOW";
        case XAPI_SET_ICON: return "XAPI_SET_ICON";
        case XAPI_GET_WIN_SZIE: return "XAPI_GET_WIN_SZIE";
        case XAPI_DRAW_POINT: return "XAPI_DRAW_POINT";
        case XAPI_DRAW_LINE: return "XAPI_DRAW_LINE";
        case XAPI_DRAW_RECT: return "XAPI_DRAW_RECT";
        case XAPI_DRAW_RECT_FILL: return "XAPI_DRAW_RECT_FILL";
        case XAPI_DRAW_CIRCLE: return "XAPI_DRAW_CIRCLE";
        case XAPI_DRAW_CIRCLE_FILL: return "XAPI_DRAW_CIRCLE_FILL";
        case XAPI_DRAW_TEXT: return "XAPI_DRAW_TEXT";
        case XAPI_DRAW_TEXT_L: return "XAPI_DRAW_TEXT_L";
        case XAPI_DRAW_TEXT_SW: return "XAPI_DRAW_TEXT_SW";
        case XAPI_CALC_TEXT_WIDTH: return "XAPI_CALC_TEXT_WIDTH";
        case XAPI_DRAW_BMP: return "XAPI_DRAW_BMP";
        case XAPI_DRAW_PNG: return "XAPI_DRAW_PNG";
        case XAPI_DRAW_PICTURE: return "XAPI_DRAW_PICTURE";
        case XAPI_GET_PIC_SIZE: return "XAPI_GET_PIC_SIZE";
        case XAPI_LOAD_PICTURE: return "XAPI_LOAD_PICTURE";
        case XAPI_SET_MSH_PROCOR: return "XAPI_SET_MSH_PROCOR";
        case XAPI_READBUFFER: return "XAPI_READBUFFER";
        case XAPI_WRITEBUFFER: return "XAPI_WRITEBUFFER";
        case XAPI_READBUFFERA: return "XAPI_READBUFFERA";
        case XAPI_WRITEBUFFERA: return "XAPI_WRITEBUFFERA";
        case XAPI_REFRESH_WINDOW: return "XAPI_REFRESH_WINDOW";
        case XAPI_REFRESH_PART_WINDOW: return "XAPI_REFRESH_PART_WINDOW";
        case XAPI_BUTTON: return "XAPI_BUTTON";
        case XAPI_BUTTON_EMP: return "XAPI_BUTTON_EMP";
        case XAPI_DELETE_BUTTON: return "XAPI_DELETE_BUTTON";
        case XAPI_REG_RB_MENU: return "XAPI_REG_RB_MENU";
        case XAPI_URG_RB_MENU: return "XAPI_URG_RB_MENU";
        case XAPI_PUT_SWITCH: return "XAPI_PUT_SWITCH";
        case XAPI_SET_SWITCH: return "XAPI_SET_SWITCH";
        case XAPI_DEL_SWITCH: return "XAPI_DEL_SWITCH";
        case XAPI_PUT_VERTICAL_SCROLL_BAR: return "XAPI_PUT_VERTICAL_SCROLL_BAR";
        case XAPI_PUT_HORIZONTAL_SCROLL_BAR: return "XAPI_PUT_HORIZONTAL_SCROLL_BAR";
        case XAPI_DELETE_SCROLL_BAR: return "XAPI_DELETE_SCROLL_BAR";
        case XAPI_SET_SCROLL_BAR_POSITION: return "XAPI_SET_SCROLL_BAR_POSITION";
        case XAPI_GET_SYSTEM_STATS: return "XAPI_GET_SYSTEM_STATS";
        case XAPI_CAPTURE_SCREEN: return "XAPI_CAPTURE_SCREEN";
        case XAPI_MALLOC: return "XAPI_MALLOC";
        case XAPI_FREE: return "XAPI_FREE";
        case XAPI_MAP_MEMORY: return "XAPI_MAP_MEMORY";
        default: break;
    }
    // POSIX half: name the handful a trace actually shows, otherwise the number.
    switch (n) {
        case 0: return "read";
        case 1: return "write";
        case 2: return "open";
        case 3: return "close";
        case 8: return "lseek";
        case 9: return "mmap";
        case 10: return "mprotect";
        case 11: return "munmap";
        case 12: return "brk";
        case 13: return "rt_sigaction";
        case 14: return "rt_sigprocmask";
        case 16: return "ioctl";
        case 17: return "pread64";
        case 35: return "nanosleep";
        case 39: return "getpid";
        case 57: return "fork";
        case 59: return "execve";
        case 60: return "exit";
        case 61: return "wait4";
        case 62: return "kill";
        case 63: return "uname";
        case 72: return "fcntl";
        case 78: return "getdents";
        case 79: return "getcwd";
        case 80: return "chdir";
        case 83: return "mkdir";
        case 84: return "rmdir";
        case 85: return "creat";
        case 87: return "unlink";
        case 89: return "readlink";
        case 99: return "sysinfo";
        case 228: return "clock_gettime";
        case 231: return "exit_group";
        case 257: return "openat";
        case 258: return "mkdirat";
        case 262: return "newfstatat";
        case 263: return "unlinkat";
        case 264: return "renameat";
        case 268: return "fchmodat";
        case 217: return "getdents64";
        case 273: return "set_robust_list";
        case 334: return "rseq";
        default: return "?";
    }
}

}  // namespace xskkpi

extern "C" uint64_t enter_syscall(uint64_t syscall_number, uint64_t arg1, uint64_t arg2,
                                  uint64_t arg3, uint64_t arg4, uint64_t arg5, uint64_t arg6) {
    using namespace xskkpi;

    // The XAPI range is XJ380's own; everything else is Linux's, already
    // numbered identically, and is forwarded register-for-register.
    if (syscall_number < kXapiFirst || syscall_number > kXapiLast) {
        {
            std::lock_guard<std::mutex> lk(g_stats_mu);
            g_stats.total++;
            g_stats.posix_forwarded++;
        }
        if (trace_level() >= 2)
            std::fprintf(stderr, "xskkpi: %-24s (%llu) -> linux\n", number_name(syscall_number),
                         (unsigned long long)syscall_number);
        return linux_syscall(syscall_number, arg1, arg2, arg3, arg4, arg5, arg6);
    }

    uint64_t r = dispatch(syscall_number, arg1, arg2, arg3, arg4, arg5, arg6);
    const bool handled = ((int64_t)r != -(int64_t)ENOSYS);

    {
        std::lock_guard<std::mutex> lk(g_stats_mu);
        g_stats.total++;
        if (handled)
            g_stats.xapi_handled++;
        else
            g_stats.unsupported++;
    }

    if (!handled) {
        const size_t idx = (size_t)(syscall_number - kXapiFirst);
        const bool first = (g_warned[idx / 8] & (1u << (idx % 8))) == 0;
        if (first) {
            std::lock_guard<std::mutex> lk(g_stats_mu);
            g_warned[idx / 8] |= (uint8_t)(1u << (idx % 8));
        }
        if (trace_level() >= 1 && first)
            std::fprintf(stderr, "xskkpi: %s (%llu) has no Linux counterpart -> -ENOSYS\n",
                         number_name(syscall_number), (unsigned long long)syscall_number);
    } else if (trace_level() >= 2) {
        std::fprintf(stderr, "xskkpi: %-24s (%llu) -> %lld\n", number_name(syscall_number),
                     (unsigned long long)syscall_number, (long long)r);
    }
    return r;
}
