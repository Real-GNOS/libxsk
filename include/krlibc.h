// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// krlibc.h — the handful of helpers XJ380 added on top of its libc.
//
// XJ380 declares its own memcpy/strlen/… because it has no libc. Linux does, so
// this header includes the real ones instead of redeclaring them, and adds only
// the functions that are genuinely XJ380-specific.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// XJ380 decimal formatter: its GUI code formats numbers with this, not printf.
void uint64_to_string(uint64_t num, char* buffer, int buffer_size);

// p1 + p2, allocating the result. The caller frees it.
char* pathacat(char* p1, char* p2);

// find last set: index of the highest set bit, 0 for 0.
int fls(unsigned int x);

int skip_atoi(const char** s);

// Split cmd_str in place on `token`, at most max_argc entries (0 = unlimited).
// Returns the count; cmd_free() releases the vector.
int cmd_parse_limit(const char* cmd_str, char** argv, char token, int max_argc);
int cmd_parse(const char* cmd_str, char** argv, char token);
void cmd_free(char** argv, int argc);

static inline char* LeadingWhitespace(char* beg, char* end)
{
    while (beg < end && (*beg == ' ' || *beg == '\t')) ++beg;
    return beg;
}

// Nothing preempts an application on Linux the way XJ380's kernel does; a
// caller asking is always told the truth.
static inline bool are_interrupts_enabled(void) { return true; }

#ifdef __cplusplus
}
#endif
