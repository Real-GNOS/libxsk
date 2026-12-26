// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI console calls -> Linux file descriptors.
//
// XJ380 gives every process an implicit console. On Linux that is fd 1 for
// output and fd 0 for input, which is exactly what a terminal-launched port
// wants; XAPI_OUTPUT_SERIAL goes to fd 2 so it stays visible even when stdout
// is redirected into a pipe.

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

#include "internal.h"

namespace xskkpi {
namespace detail {

uint64_t console_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t, uint64_t,
                      uint64_t) {
    switch (n) {
        case XAPI_OUTPUT: {
            if (!a1) return fail(EINVAL);
            const char* s = (const char*)a1;
            return (uint64_t)linux_syscall(1, 1, (uint64_t)s, std::strlen(s), 0, 0, 0);
        }
        case XAPI_PRINTLINE: {
            if (!a1) return fail(EINVAL);
            const char* s = (const char*)a1;
            linux_syscall(1, 1, (uint64_t)s, std::strlen(s), 0, 0, 0);
            return (uint64_t)linux_syscall(1, 1, (uint64_t) "\n", 1, 0, 0, 0);
        }
        case XAPI_PRINTF: {
            // The XJ380 client formats first and passes the finished string, so
            // there is nothing to interpret here.
            if (!a1) return fail(EINVAL);
            const char* s = (const char*)a1;
            return (uint64_t)linux_syscall(1, 1, (uint64_t)s, std::strlen(s), 0, 0, 0);
        }
        case XAPI_OUTPUT_SERIAL: {
            if (!a1) return fail(EINVAL);
            const char* s = (const char*)a1;
            return (uint64_t)linux_syscall(1, 2, (uint64_t)s, std::strlen(s), 0, 0, 0);
        }
        case XAPI_ENDLINE:
            return (uint64_t)linux_syscall(1, 1, (uint64_t) "\n", 1, 0, 0, 0);
        case XAPI_GETCH: {
            unsigned char c = 0;
            const int64_t r = (int64_t)linux_syscall(0, 0, (uint64_t)&c, 1, 0, 0, 0);
            if (r <= 0) return (uint64_t)-1;
            return c;
        }
        case XAPI_INPUT: {
            // str/capacity; reads one line, strips the newline, returns length.
            char* dst = (char*)a1;
            const size_t cap = (size_t)a2;
            if (!dst || cap == 0) return fail(EINVAL);
            size_t used = 0;
            while (used + 1 < cap) {
                char c = 0;
                const int64_t r = (int64_t)linux_syscall(0, 0, (uint64_t)&c, 1, 0, 0, 0);
                if (r <= 0) break;
                if (c == '\n') break;
                dst[used++] = c;
            }
            dst[used] = '\0';
            return used;
        }
        default: return enosys();
    }
}

}  // namespace detail
}  // namespace xskkpi
