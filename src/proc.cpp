// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI process calls -> Linux process syscalls + /proc.
//
// XJ380's task list is a kernel array of XapiTaskInfo. Linux has no such call,
// but /proc is the same information, so GetTaskList() reads it: one directory
// per pid, status/stat for the fields XapiTaskInfo actually declares.

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "internal.h"

namespace xskkpi {
namespace detail {
namespace {

struct ProcRow {
    XapiTaskInfo info{};
};

bool read_file(const std::string& path, std::string* out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out->clear();
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, n);
    std::fclose(f);
    return true;
}

std::string proc_name(pid_t pid) {
    std::string comm;
    if (read_file("/proc/" + std::to_string(pid) + "/comm", &comm)) {
        while (!comm.empty() && (comm.back() == '\n' || comm.back() == '\r')) comm.pop_back();
    }
    return comm;
}

// /proc/<pid>/stat: field 3 is state, 5 is tty, 22 is starttime, 23 vsize,
// 24 rss (pages). Parsing past field 2 needs care: the comm in field 2 is
// parenthesised and may contain spaces, so the scan starts after the last ')'.
void fill_from_stat(pid_t pid, XapiTaskInfo* out) {
    std::string st;
    if (!read_file("/proc/" + std::to_string(pid) + "/stat", &st)) return;
    const size_t close = st.rfind(')');
    if (close == std::string::npos) return;
    std::vector<std::string> f;
    size_t i = close + 1;
    while (i < st.size()) {
        while (i < st.size() && st[i] == ' ') i++;
        size_t j = i;
        while (j < st.size() && st[j] != ' ') j++;
        if (j > i) f.push_back(st.substr(i, j - i));
        i = j;
    }
    // f[0] = field 3 (state), so field N is f[N-3].
    if (f.size() > 1) out->process_status = (uint32_t)f[1][0];
    if (f.size() > 21) {
        const unsigned long long rss_pages = std::strtoull(f[21].c_str(), nullptr, 10);
        out->memory_bytes = rss_pages * 4096ULL;
    }
    if (f.size() > 11) {
        out->cpu_runtime_ticks = std::strtoull(f[11].c_str(), nullptr, 10) +
                                 std::strtoull(f[12].c_str(), nullptr, 10);
    }
}

}  // namespace

uint64_t proc_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t, uint64_t,
                   uint64_t) {
    switch (n) {
        case XAPI_FORK: {
            const int64_t r = (int64_t)linux_syscall(57 /* fork */, 0, 0, 0, 0, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_EXECVE: {
            if (!a1) return fail(EINVAL);
            const int64_t r = (int64_t)linux_syscall(59 /* execve */, a1, a2 ? a2 : (uint64_t)nullptr,
                                                     a3 ? a3 : (uint64_t)nullptr, 0, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_RUN:
        case XAPI_RUN_ARGS:
        case XAPI_RUN_ENV: {
            const char* path = (const char*)a1;
            char** argv = n == XAPI_RUN ? nullptr : (char**)a2;
            if (!path) return fail(EINVAL);
            pid_t pid = ::fork();
            if (pid < 0) return fail(errno);
            if (pid == 0) {
                if (argv) {
                    const int64_t r = (int64_t)linux_syscall(59, (uint64_t)path, (uint64_t)argv,
                                                             (uint64_t)nullptr, 0, 0, 0);
                    _exit((int)(-r));
                }
                // No argv: execv() with the path as the only argument, which is
                // what an XJ380 launcher means by "run this".
                char* one[] = {(char*)path, nullptr};
                const int64_t r = (int64_t)linux_syscall(59, (uint64_t)path, (uint64_t)one,
                                                         (uint64_t)nullptr, 0, 0, 0);
                _exit((int)(-r));
            }
            return (uint64_t)pid;
        }
        case XAPI_KILL_PROCESS: {
            const int64_t r = (int64_t)linux_syscall(62 /* kill */, a1, 15 /* SIGTERM */, 0, 0, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_GET_TASK_LIST: {
            XapiTaskInfo* out = (XapiTaskInfo*)a1;
            const uint64_t max = a2;
            if (!out || max == 0) return fail(EINVAL);
            DIR* d = ::opendir("/proc");
            if (!d) return fail(errno);
            uint64_t used = 0;
            struct dirent* e;
            const pid_t self = ::getpid();
            while ((e = ::readdir(d)) != nullptr && used < max) {
                if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
                const pid_t pid = (pid_t)std::strtol(e->d_name, nullptr, 10);
                if (pid <= 0) continue;
                XapiTaskInfo row{};
                row.pid = (uint64_t)pid;
                row.ppid = 0;
                row.tid = (uint64_t)pid;
                row.cpu_id = 0;
                row.task_level = (uint64_t)(pid == 1 ? 0 : 1);
                row.thread_count = 1;
                row.window_count = 0;
                {
                    const std::string name = proc_name(pid);
                    std::snprintf(row.process_name, sizeof(row.process_name), "%s", name.c_str());
                    std::snprintf(row.thread_name, sizeof(row.thread_name), "%s", name.c_str());
                }
                fill_from_stat(pid, &row);
                {
                    // ppid lives in /proc/<pid>/status; cheaper than re-reading stat.
                    std::string status;
                    if (read_file("/proc/" + std::to_string(pid) + "/status", &status)) {
                        const size_t p = status.find("PPid:");
                        if (p != std::string::npos)
                            row.ppid = std::strtoull(status.c_str() + p + 5, nullptr, 10);
                    }
                }
                if (pid == self) row.task_level = 0;
                out[used++] = row;
            }
            ::closedir(d);
            return used;
        }
        case XAPI_SLEEP: {
            // Sleeping is also the natural place to deliver messages: XJ380
            // apps sleep inside their loop, and their message thread runs
            // independently. Here the pump runs between sleeps.
            const uint64_t ms = a1;
            struct timespec ts;
            ts.tv_sec = (time_t)(ms / 1000);
            ts.tv_nsec = (long)((ms % 1000) * 1000000L);
            const int64_t r = (int64_t)linux_syscall(35 /* nanosleep */, (uint64_t)&ts, 0, 0, 0, 0, 0);
            pump();
            return (uint64_t)r;
        }
        default: return enosys();
    }
}

}  // namespace detail
}  // namespace xskkpi
