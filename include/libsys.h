// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XJ380's libsys.h, satisfied by libxsk.
//
// An XJ380 application writes `#include "libsys.h"` and links libxsk. Nothing
// else changes: the names below are the ones its source already uses.

#pragma once

#include "xskkpi/xskkpi.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef WSTR
typedef char* WSTR;
#endif
#ifndef UINT64
typedef uint64_t UINT64;
#endif
#ifndef UINT32
typedef uint32_t UINT32;
#endif
#ifndef UINT8
typedef uint8_t UINT8;
#endif
#ifndef INT32
typedef int32_t INT32;
#endif
#ifndef INT64
typedef int64_t INT64;
#endif
#ifndef INT8
typedef int8_t INT8;
#endif

#ifdef __cplusplus
}
#endif
