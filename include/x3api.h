// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// x3api.h — the header XJ380 applications include, satisfied by libxsk.
//
// XJ380 stacks it as xapi + xposix + krlibc. On Linux the POSIX half IS the C
// library, so xposix.h forwards to the system headers and krlibc.h keeps the few
// helpers XJ380 added on top of them.

#pragma once

#include "xapi.h"
#include "xposix.h"
#include "krlibc.h"
