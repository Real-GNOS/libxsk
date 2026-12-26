// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XJ380's additive native window-control ABI, as libxsk ships it.
//
// An application compiles against these names unchanged. What differs is the
// answer: XSKKPI implements QUERY, FULLSCREEN_CAPABILITIES and
// POINTER_CAPABILITIES/STATUS truthfully (zero when it cannot do the thing), and
// returns -ENOTSUP for the operations this window system has no request for.
// That is the point of the ABI: a client that probes degrades correctly.

#pragma once

#include "libsys.h"

#define XAPI_WINDOW_CONTROL 7510
#define XWIN_CLIENT_DECORATED 0x20

enum XWindowOperation {
    XWINDOW_QUERY = 0,
    XWINDOW_MOVE = 1,
    XWINDOW_RESIZE = 2,
    XWINDOW_MINIMIZE = 3,
    XWINDOW_MAXIMIZE = 4,
    XWINDOW_RESTORE = 5,
    XWINDOW_ACTIVATE = 6,
    XWINDOW_POINTER_CAPABILITIES = 7,
    XWINDOW_POINTER_LOCK = 8,
    XWINDOW_POINTER_RELEASE = 9,
    XWINDOW_POINTER_STATUS = 10,
    XWINDOW_FULLSCREEN = 11,
    XWINDOW_UNFULLSCREEN = 12,
    XWINDOW_FULLSCREEN_CAPABILITIES = 13
};

// Nonnegative results describe actual state; failure is a negative errno.
#define XWINDOW_STATE_MAXIMIZED 1
#define XWINDOW_STATE_CLIENT_DECORATED 2
#define XWINDOW_STATE_RESIZING 4
#define XWINDOW_STATE_MOVING 8
#define XWINDOW_STATE_FULLSCREEN 16

#define XWINDOW_FULLSCREEN_CAP_MANAGED 1
