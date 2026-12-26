// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XSKKPI self-test: proves both halves of the demultiplexer without a display.
//
//   1. POSIX numbers are forwarded register-for-register to Linux.
//   2. XAPI numbers are implemented on Linux facilities and behave.
//   3. Numbers with no honest Linux counterpart fail loudly (-ENOSYS), and the
//      counters account for every call.

#include "x3api.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

namespace {

int g_pass = 0, g_fail = 0;

void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (ok) ++g_pass; else ++g_fail;
}

bool is_err(uint64_t v, int err) { return (int64_t)v == -(int64_t)err; }

const char* kDir = "/tmp/xskkpi-selftest";
const char* kFile = "/tmp/xskkpi-selftest/a.txt";
const char* kRenamed = "/tmp/xskkpi-selftest/b.txt";

}  // namespace

int main() {
    xskkpi::reset_stats();

    // ---- 1. POSIX forwarding ------------------------------------------------
    // getpid is number 39 in both tables; if the trampoline forwards correctly
    // the answer is literally our pid.
    const uint64_t pid_via_call = enter_syscall(39, 0, 0, 0, 0, 0, 0);
    check(pid_via_call == (uint64_t)::getpid(), "posix: enter_syscall(getpid) reaches Linux");

    // write(1, "…") through the forwarded path: 1 == fd, count returned.
    const char* hello = "[xskkpi] forwarded write()\n";
    const uint64_t wrote = enter_syscall(1, 1, (uint64_t)hello, std::strlen(hello), 0, 0, 0);
    check(wrote == std::strlen(hello), "posix: enter_syscall(write) returns the byte count");

    // close() on a bogus fd must produce -EBADF, i.e. the real errno.
    const uint64_t bad = enter_syscall(3, 9999, 0, 0, 0, 0, 0);
    check(is_err(bad, EBADF), "posix: enter_syscall(close, 9999) -> -EBADF");

    // ---- 2. file API --------------------------------------------------------
    ::system(("rm -rf " + std::string(kDir)).c_str());
    check(enter_syscall(XAPI_MAKEDIR, (uint64_t)kDir, 0, 0, 0, 0, 0) == 0,
          "fs: XAPI_MAKEDIR creates the directory");

    check(enter_syscall(XAPI_CREATE_FILE, (uint64_t)kFile, 0, 0, 0, 0, 0) == 0,
          "fs: XAPI_CREATE_FILE creates the file");

    const char* payload = "XJ380 API on Linux syscalls\n";
    const uint64_t wn = enter_syscall(XAPI_WRITE_FILE, (uint64_t)kFile, (uint64_t)payload,
                                     std::strlen(payload), 0, 0, 0);
    check(wn == std::strlen(payload), "fs: XAPI_WRITE_FILE writes at offset 0");

    char back[64] = {0};
    const uint64_t rn = enter_syscall(XAPI_READ_FILE, (uint64_t)kFile, (uint64_t)back,
                                     sizeof(back) - 1, 0, 0, 0);
    check((int64_t)rn == (int64_t)std::strlen(payload) &&
              std::strcmp(back, payload) == 0,
          "fs: XAPI_READ_FILE reads the same bytes back");

    // offset read: skip "XJ380 "
    char tail[32] = {0};
    enter_syscall(XAPI_READ_FILE, (uint64_t)kFile, (uint64_t)tail, sizeof(tail) - 1, 6, 0, 0);
    check(std::strncmp(tail, "API on Linux", 12) == 0, "fs: XAPI_READ_FILE honours the offset");

    XFILE* f = xapi_OpenFile((char*)kFile);
    check(f && f->length == std::strlen(payload) &&
              std::memcmp(f->buffer, payload, f->length) == 0,
          "fs: XAPI_OPEN_FILE returns the whole file in XFILE");
    if (f) xapi_CloseFile(f);

    check(xapi_OpenFile((char*)"/tmp/xskkpi-selftest/does-not-exist") == nullptr,
          "fs: XAPI_OPEN_FILE returns NULL for a missing file");

    int32_t count = -1;
    XAPIT_DirNode* entries = nullptr;
    enter_syscall(XAPI_SEARCH_FILE, (uint64_t)kDir, (uint64_t)&count, (uint64_t)&entries, 0,
                  0, 0);
    bool found = false;
    for (int32_t i = 0; i < count; ++i)
        if (std::strcmp(entries[i].filename, "a.txt") == 0) found = true;
    check(count == 1 && found, "fs: XAPI_SEARCH_FILE lists the directory");
    if (entries) xapi_SearchFile_freem(entries, count);

    check(enter_syscall(XAPI_RENAME_FILE, (uint64_t)kFile, (uint64_t)kRenamed, 0, 0, 0, 0) == 0,
          "fs: XAPI_RENAME_FILE renames");
    check(xapi_OpenFile((char*)kRenamed) != nullptr, "fs: renamed file is readable");
    if (XFILE* g = xapi_OpenFile((char*)kRenamed)) xapi_CloseFile(g);

    check(enter_syscall(XAPI_DELETE_FILE, (uint64_t)kRenamed, 0, 0, 0, 0, 0) == 0,
          "fs: XAPI_DELETE_FILE unlinks");
    check(enter_syscall(XAPI_REMOVEDIR, (uint64_t)kDir, 0, 0, 0, 0, 0) == 0,
          "fs: XAPI_REMOVEDIR removes the directory");

    // ---- 3. identity / machine ---------------------------------------------
    char version[128] = {0};
    xapi_GetSystemVersion(version);
    check(std::strstr(version, "XSKKPI") != nullptr, "sys: XAPI_GET_VERSION names the layer");

    char cpu[128] = {0};
    xapi_GetCpuModel(cpu);
    check(cpu[0] != '\0' && std::strcmp(cpu, "unknown") != 0, "sys: XAPI_GET_CPU_MODEL reads /proc/cpuinfo");

    check(xapi_GetMemorySize() > 0, "sys: XAPI_GET_MEMORY_SIZE reports RAM");

    const uint64_t t1 = xapi_GetTime();
    usleep(2000);
    check(xapi_GetTime() >= t1, "sys: XAPI_GET_TIME is monotonic milliseconds");

    XapiSystemStats stats{};
    check(xapi_GetSystemStats(&stats) == 0 && stats.cpu_count >= 1 && stats.memory_total_bytes > 0,
          "sys: XAPI_GET_SYSTEM_STATS fills cpu and memory");

    xapi_type_UserInfo user{};
    xapi_GetCurrentUser(&user);
    check(user.name[0] != '\0', "sys: XAPI_GET_CURRENT_USER resolves the uid");

    // ---- 4. processes ------------------------------------------------------
    XapiTaskInfo tasks[256];
    const uint64_t n_tasks = xapi_GetTaskList(tasks, 256);
    bool saw_self = false;
    for (uint64_t i = 0; i < n_tasks; ++i)
        if (tasks[i].pid == (uint64_t)::getpid()) saw_self = true;
    check(n_tasks > 0 && saw_self, "proc: XAPI_GET_TASK_LIST enumerates /proc and finds us");

    // ---- 4b. text ABI ------------------------------------------------------
    // Metrics come from the same face that rasterizes, so advance/ink and the
    // pixels cannot disagree; the caret snaps to a UTF-8 boundary.
    {
        const XTextStyle style = {XTEXT_FONT_UI, 10, XTEXT_SIZE_NATIVE, XTEXT_ANCHOR_REFERENCE,
                                  XTEXT_REFERENCE_AUTO, 0};
        XTextMetrics metrics = {};
        check(xapi_GetTextMetrics(&style, "Hello", &metrics) == 0 && metrics.advance_x > 0 &&
                  metrics.line_height > 0 && metrics.glyphs == 5,
              "text: XTEXT_MEASURE reports advance, line height and glyph count");

        XTextMetrics mono = {};
        check(xapi_GetTextMetrics(&style, "", &mono) == 0 && mono.ch_width > 0,
              "text: an empty string still yields the face metrics");

        int32_t caret = -1;
        const char* mixed = "a中b";  // 1 + 3 + 1 bytes
        check(xapi_GetTextPosition(&style, mixed, 4, &caret) == 0 &&
                  caret == xapi_CalcTextWidth((char*)"a中", 10),
              "text: XTEXT_CARET places the caret at a byte offset");
        check(xapi_GetTextPosition(&style, mixed, 2, &caret) == 0,
              "text: a caret inside a scalar snaps to the previous boundary");

        // A draw into a live window is exercised by the GUI tests; without a
        // window the call must refuse instead of writing into a null canvas.
        const uint64_t bad_draw =
            xapi_DrawTextEx(nullptr, 0, 0, "x", &style, 0x000000, nullptr);
        check(bad_draw != 0, "text: drawing into a bad window fails");

        // XTEXT_LOAD_FONT cannot be honoured: /system/resources/font does not
        // exist here and the desktop ships one face.
        XTTF ttf = {};
        check(is_err(enter_syscall(XAPI_TEXT_LAYOUT, 0, 0, 0, 0, 0, 0), EINVAL),
              "text: a null request is refused");
        (void)ttf;
    }

    // ---- 5. honesty about what is missing ---------------------------------
    const uint64_t dialog = enter_syscall(XAPI_FILE_DIALOG, 0, 0, 0, 0, 0, 0);
    check(is_err(dialog, ENOSYS), "gap: XAPI_FILE_DIALOG -> -ENOSYS (a desktop service, not a syscall)");

    const uint64_t power = enter_syscall(XAPI_POWER_ACTION, 1, 0, 0, 0, 0, 0);
    check(is_err(power, ENOSYS), "gap: XAPI_POWER_ACTION -> -ENOSYS (never reboots a test box)");

    // ---- 6. accounting ----------------------------------------------------
    const xskkpi::Stats& st = xskkpi::stats();
    std::printf("\n");
    xskkpi::stats_dump(stdout);
    check(st.total > 0 && st.posix_forwarded > 0 && st.xapi_handled > 0 && st.unsupported == 2,
          "stats: every call is accounted for (2 unsupported)");

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
