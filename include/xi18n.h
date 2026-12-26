// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// xi18n.h — XJ380's translation entry points.
//
// There are no compiled-in catalogs here. xapi_Translate() returns the caller's
// fallback when it has one, otherwise the key itself, which is exactly XJ380's
// documented last resort ("Missing translations use fallback, then zh_CN/en_US,
// then key"). xapi_GetLanguage() maps the process locale onto XJ380's 0..6.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

const char* xapi_Translate(int language, const char* key, const char* fallback);
int xapi_GetLanguage(void);
int xapi_GetLoginLanguage(const char* username);

#ifdef __cplusplus
}
#endif
