// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XJ380 user classes. The values are the ABI's, so an app that switches on them
// keeps working; on Linux they come from the uid (root → XUT_Root, else
// XUT_Visitor).
#pragma once

#include <stdint.h>

#ifndef __cplusplus
#include <stdbool.h>
#endif

typedef enum {
    XUT_Root = 0,
    XUT_System = 1,
    XUT_Admin = 2,
    XUT_Visitor = 3,
    XUT_Custom = 4
} UserType;
