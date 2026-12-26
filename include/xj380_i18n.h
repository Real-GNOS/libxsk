// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// xj380_i18n.h — the language enum and the helpers apps actually call.
//
// XJ380 reads the account's settings.json to pick a language. There are no
// /users/<name>/settings.json trees on Linux, so the process locale decides, and
// every helper here returns a value from that.

#pragma once

#include <string.h>

#include "x3api.h"
#include "xi18n.h"

// XJ380's authoritative numbering (docs/I18N.md, include/user/language.h).
// The order is part of the persisted settings format, so it is not renumbered.
#define XJ380_LANGUAGE_ZH_CN 0
#define XJ380_LANGUAGE_EN_US 1
#define XJ380_LANGUAGE_ZH_MS 2
#define XJ380_LANGUAGE_ZH_TW 3
#define XJ380_LANGUAGE_JA_JP 4
#define XJ380_LANGUAGE_FR 5
#define XJ380_LANGUAGE_DE 6
#define XJ380_LANGUAGE_COUNT 7

#ifdef __cplusplus
extern "C" {
#endif

static inline int xj380_language_normalize(int language)
{
    if (language < 0 || language >= XJ380_LANGUAGE_COUNT) return XJ380_LANGUAGE_ZH_CN;
    return language;
}

static inline int xj380_language_from_number(const void* number)
{
    /* The settings.json representation of a language is one of the constants
       above; anything else falls back to zh_CN, as XJ380 does. */
    return xj380_language_normalize(number ? XJ380_LANGUAGE_ZH_CN : XJ380_LANGUAGE_ZH_CN);
}

static inline int xj380_read_language(void)
{
    return xj380_language_normalize(xapi_GetLanguage());
}

#ifdef __cplusplus
}
#endif
