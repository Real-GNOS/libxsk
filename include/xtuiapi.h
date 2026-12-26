// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// xtuiapi.h — XJ380's text/user/file API, with its original spellings.
//
// The point of this file is that a ported application does not get edited:
// xapi_PrintLine, xapi_Getch, UserInfo, DirNode and the rest keep the names and
// signatures the application already compiles against. Where the canonical
// XSKKPI entry point has a different spelling (xapi_Printline, xapi_type_UserInfo)
// both exist and mean the same syscall.

#pragma once

#include "libsys.h"
#include "permission_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef xapi_type_UserInfo UserInfo;
typedef xapi_type_UserInfo LoginUserInfo;
typedef XAPIT_DirNode DirNode;

// 3-1 console, spelled the way XJ380 spells it
void xapi_PrintLine(WSTR str);
void xapi_EndLine(void);
char xapi_Getch(void);
void xapi_Getline(WSTR str);
#define XAPI_GETLINE_BUFFER_SIZE 1024U
void xapi_Input(WSTR str);
void xapi_OutputSerial(WSTR str);

// 3-3 helpers
UINT64 xcr_char2int(WSTR str);
WSTR xcr_int2char(UINT64 dec);
WSTR xcr_hex2char(UINT64 hex);
UINT32 toRGB(UINT8 r, UINT8 g, UINT8 b);
UINT32 toRGBA(UINT32 color);

// 3-4 processes
void xapi_Exit(UINT64 value);
INT64 xapi_GetEnvironment(char* buffer, UINT64 capacity, UINT64 reload);

// 3-2 files that need a desktop shell on XJ380; -ENOSYS here
UINT64 xapi_FileDialog(UINT64 mode, WSTR title, WSTR initial_path, char* out_path,
                       UINT64 out_size);
#define XAPI_FILE_DIALOG_OPEN 0
#define XAPI_FILE_DIALOG_SAVE 1

#ifdef __cplusplus
}
#endif
