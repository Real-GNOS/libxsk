// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI identity/machine calls -> clock_gettime, uname, sysinfo, /proc, getpwuid.
//
// These are the calls a port needs first, because almost every XJ380 app stamps
// its UI with the version string and a clock, and the task manager reads the
// same numbers GetSystemStats() returns.

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <pwd.h>
#include <string>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "internal.h"

namespace xskkpi {
namespace detail {
namespace {

// Cached once: /proc/cpuinfo and uname do not change under a running process.
const std::string& cached_cpu_model() {
    static std::string model = [] {
        std::FILE* f = std::fopen("/proc/cpuinfo", "rb");
        if (!f) return std::string("unknown");
        char line[512];
        std::string out = "unknown";
        while (std::fgets(line, sizeof(line), f)) {
            if (std::strncmp(line, "model name", 10) == 0) {
                const char* colon = std::strchr(line, ':');
                if (colon) {
                    const char* p = colon + 1;
                    while (*p == ' ' || *p == '\t') p++;
                    out = p;
                    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
                }
                break;
            }
            if (std::strncmp(line, "Hardware", 8) == 0 || std::strncmp(line, "cpu model", 9) == 0) {
                const char* colon = std::strchr(line, ':');
                if (colon) {
                    const char* p = colon + 1;
                    while (*p == ' ' || *p == '\t') p++;
                    out = p;
                    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
                }
                break;
            }
        }
        std::fclose(f);
        return out;
    }();
    return model;
}

uint64_t mono_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

// XJ380's GET_TIME_X fills its own TimeType (user/xapi/include/xtuapi.h):
// {tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday,
//  tm_isdst}. It is a plain `int` record, the year is a full year, months run
// 1..12 and tm_wday is 1..7 with Sunday == 1, so the fields cannot be
// reordered or renumbered without breaking every app that prints a date.
struct TimeType {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
};

}  // namespace

uint64_t sys_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t, uint64_t,
                  uint64_t) {
    switch (n) {
        case XAPI_GET_VERSION: {
            if (!a1) return fail(EINVAL);
            struct utsname u;
            if (::uname(&u) != 0) return fail(errno);
            std::snprintf((char*)a1, 128, "XJGUI 1.0 (XSKKPI) Linux %s", u.release);
            return 0;
        }
        case XAPI_GET_TIME:
            // Milliseconds since boot: the unit XJ380's scheduler tick produces,
            // and what a progress timer in a ported UI expects.
            return mono_ns() / 1000000ULL;
        case XAPI_GET_TIME_NANO: return mono_ns();
        case XAPI_GET_TIME_X: {
            TimeType* out = (TimeType*)a1;
            if (!out) return fail(EINVAL);
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            struct tm tm{};
            localtime_r(&ts.tv_sec, &tm);
            out->tm_sec = tm.tm_sec;
            out->tm_min = tm.tm_min;
            out->tm_hour = tm.tm_hour;
            out->tm_mday = tm.tm_mday;
            out->tm_mon = tm.tm_mon + 1;
            out->tm_year = tm.tm_year + 1900;
            out->tm_wday = tm.tm_wday + 1;   // XJ380: Sunday == 1
            out->tm_yday = tm.tm_yday;
            out->tm_isdst = tm.tm_isdst;
            return 0;
        }
        case XAPI_FLUSH_TIME:
            // There is no kernel RTC cache to flush on Linux.
            return 0;
        case XAPI_GET_CPU_MODEL: {
            if (!a1) return fail(EINVAL);
            std::snprintf((char*)a1, 128, "%s", cached_cpu_model().c_str());
            return 0;
        }
        case XAPI_GET_MEMORY_SIZE: {
            struct sysinfo si;
            if (::sysinfo(&si) != 0) return fail(errno);
            return (uint64_t)si.totalram * (uint64_t)si.mem_unit;
        }
        case XAPI_GET_SYSTEM_STATS: {
            XapiSystemStats* out = (XapiSystemStats*)a1;
            if (!out) return fail(EINVAL);
            std::memset(out, 0, sizeof(*out));
            // cpu line of /proc/stat: user nice system idle iowait irq softirq steal
            if (std::FILE* f = std::fopen("/proc/stat", "rb")) {
                unsigned long long v[8] = {0};
                if (std::fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1],
                                &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) >= 4) {
                    out->cpu_total_ticks = v[0] + v[1] + v[2] + v[3] + v[4] + v[5] + v[6] + v[7];
                    out->cpu_busy_ticks = out->cpu_total_ticks - (v[3] + v[4]);
                }
                std::fclose(f);
            }
            out->cpu_count = (uint64_t)sysconf(_SC_NPROCESSORS_ONLN);
            struct sysinfo si;
            if (::sysinfo(&si) == 0) {
                out->memory_total_bytes = (uint64_t)si.totalram * (uint64_t)si.mem_unit;
                out->memory_free_bytes = (uint64_t)si.freeram * (uint64_t)si.mem_unit;
            }
            out->timestamp_ns = mono_ns();
            return 0;
        }
        case XAPI_GET_CURRENT_USER: {
            xapi_type_UserInfo* out = (xapi_type_UserInfo*)a1;
            if (!out) return fail(EINVAL);
            struct passwd* pw = ::getpwuid(::getuid());
            std::snprintf(out->name, sizeof(out->name), "%s", pw ? pw->pw_name : "user");
            // XJ380's UserType: 0 is the first/administrator account.
            out->user_type = ::getuid() == 0 ? 0 : 1;
            return 0;
        }
        case XAPI_BROKEN: {
            if (!a1) return fail(EINVAL);
            const char* s = (const char*)a1;
            std::fprintf(stderr, "XJ380 app broke: %s\n", s);
            return 0;
        }
        case XAPI_ENVIRONMENT: {
            // Serialise the environment as "K=V\n" lines into the caller's buffer.
            char* dst = (char*)a1;
            const size_t cap = (size_t)a2;
            if (!dst || cap == 0) return fail(EINVAL);
            size_t used = 0;
            // ::environ — the process environment of *this* Linux process.
            for (char** e = ::environ; e && *e && used + 1 < cap; ++e) {
                const size_t len = std::strlen(*e);
                const size_t room = cap - used - 1;
                const size_t take = len < room ? len : room;
                std::memcpy(dst + used, *e, take);
                used += take;
                if (used + 1 < cap) dst[used++] = '\n';
            }
            dst[used] = '\0';
            return used;
        }
        case XAPI_POWER_ACTION:
        case XAPI_USER_OOBE_REQUIRED:
        case XAPI_USER_LIST:
        case XAPI_USER_LOGIN:
        case XAPI_USER_CREATE_FIRST:
        case XAPI_SET_ICON:
            // Users and power state are the *desktop's* business in XJ380, not
            // the kernel's; a Linux port gets them from the shell it runs under.
            // Notifications are handled in notify.cpp instead - those map onto
            // a service Linux already has.
            return fail(ENOSYS);
        default: return enosys();
    }
}

}  // namespace detail
}  // namespace xskkpi
