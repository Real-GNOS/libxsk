// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// The x3 tier: XJ380's spellings and small helpers on top of the xapi layer.
//
// Nothing here is a translation of a Linux facility — it is the glue that lets an
// application's unmodified source find the names it uses (xapi_PrintLine,
// UserInfo, toRGB, pathacat) in libxsk instead of in XJ380's kernel.

#include <cctype>
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>
#include <unistd.h>

#include "x3api.h"
#include "xi18n.h"
#include "internal.h"

namespace {

// XJ380 language ids: 0 zh_CN, 1 en_US, 2 zh_TW, 3 ja_JP, 4 ko_KR, 5 ru_RU, 6 es_ES.
int language_from_locale() {
    const char* lang = std::getenv("LC_ALL");
    if (!lang || !*lang) lang = std::getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = std::getenv("LANG");
    if (!lang || !*lang) return 0;
    if (std::strncmp(lang, "zh_TW", 5) == 0 || std::strncmp(lang, "zh_HK", 5) == 0 ||
        std::strncmp(lang, "zh_TW", 5) == 0)
        return 2;
    if (std::strncmp(lang, "zh", 2) == 0) return 0;
    if (std::strncmp(lang, "ja", 2) == 0) return 3;
    if (std::strncmp(lang, "ko", 2) == 0) return 4;
    if (std::strncmp(lang, "ru", 2) == 0) return 5;
    if (std::strncmp(lang, "es", 2) == 0) return 6;
    if (std::strncmp(lang, "en", 2) == 0) return 1;
    return 1;  // unknown locales read as en_US rather than pretending to be zh_CN
}

}  // namespace

extern "C" {

// --- i18n ------------------------------------------------------------------

const char* xapi_Translate(int language, const char* key, const char* fallback) {
    (void)language;
    // No catalogs: XJ380's documented last resort is fallback, then the key.
    if (fallback && *fallback) return fallback;
    return key ? key : "";
}

int xapi_GetLanguage(void) { return language_from_locale(); }

int xapi_GetLoginLanguage(const char* username) {
    (void)username;  // no account database: the login language is the locale's
    return language_from_locale();
}

// --- console, spelled as XJ380 spells it -----------------------------------

void xapi_PrintLine(WSTR str) { xapi_Printline(str); }
void xapi_EndLine(void) { xapi_Endline(); }
void xapi_OutputSerial(WSTR str) {
    if (str) enter_syscall(XAPI_OUTPUT_SERIAL, (uint64_t)str, 0, 0, 0, 0, 0);
}

char xapi_Getch(void) {
    return (char)(uint8_t)enter_syscall(XAPI_GETCH, 0, 0, 0, 0, 0, 0);
}

void xapi_Getline(WSTR str) {
    if (str) enter_syscall(XAPI_INPUT, (uint64_t)str, XAPI_GETLINE_BUFFER_SIZE, 0, 0, 0, 0);
}

void xapi_Input(WSTR str) { xapi_Getline(str); }

void xapi_Exit(UINT64 value) { enter_syscall(60 /* exit */, value, 0, 0, 0, 0, 0); }

INT64 xapi_GetEnvironment(char* buffer, UINT64 capacity, UINT64 reload) {
    (void)reload;
    return (INT64)enter_syscall(XAPI_ENVIRONMENT, (uint64_t)buffer, capacity, 0, 0, 0, 0);
}

UINT64 xapi_FileDialog(UINT64 mode, WSTR title, WSTR initial_path, char* out_path,
                       UINT64 out_size) {
    (void)mode;
    (void)title;
    (void)initial_path;
    if (out_path && out_size) out_path[0] = '\0';
    // A file picker is the desktop shell's job on XJ380 too; there is no honest
    // answer without one, so the call says so instead of inventing a path.
    return (uint64_t)(int64_t)-38 /* -ENOSYS */;
}

// --- colour helpers --------------------------------------------------------

UINT32 toRGB(UINT8 r, UINT8 g, UINT8 b) {
    return ((UINT32)r << 16) | ((UINT32)g << 8) | (UINT32)b;
}

UINT32 toRGBA(UINT32 color) {
    // Opaque alpha in the 0xAARRGGBB order XJ380 uses for its own constants.
    return 0xFF000000u | (color & 0x00FFFFFFu);
}

// --- number/string helpers -------------------------------------------------

UINT64 xcr_char2int(WSTR str) {
    if (!str) return 0;
    return (UINT64)std::strtoull(str, nullptr, 0);
}

WSTR xcr_int2char(UINT64 dec) {
    static char buf[32];
    std::snprintf(buf, sizeof(buf), "%llu", (unsigned long long)dec);
    return buf;
}

WSTR xcr_hex2char(UINT64 hex) {
    static char buf[32];
    std::snprintf(buf, sizeof(buf), "%llX", (unsigned long long)hex);
    return buf;
}

char* pathacat(char* p1, char* p2) {
    const char* a = p1 ? p1 : "";
    const char* b = p2 ? p2 : "";
    const size_t alen = std::strlen(a);
    const size_t blen = std::strlen(b);
    const bool slash = alen > 0 && a[alen - 1] != '/' && blen > 0 && b[0] != '/';
    char* out = (char*)std::malloc(alen + blen + 2);
    if (!out) return nullptr;
    std::memcpy(out, a, alen);
    if (slash) out[alen] = '/';
    std::memcpy(out + alen + (slash ? 1 : 0), b, blen);
    out[alen + (slash ? 1 : 0) + blen] = '\0';
    return out;
}

int fls(unsigned int x) {
    int r = 0;
    while (x) {
        ++r;
        x >>= 1;
    }
    return r;
}

int skip_atoi(const char** s) {
    int i = 0;
    while (s && *s && std::isdigit((unsigned char)**s)) i = i * 10 + *(*s)++ - '0';
    return i;
}

int cmd_parse_limit(const char* cmd_str, char** argv, char token, int max_argc) {
    if (!cmd_str || !argv) return 0;
    const int limit = max_argc > 0 ? max_argc : 64;
    int count = 0;
    const char* p = cmd_str;
    while (*p && count < limit) {
        while (*p == token || *p == ' ') ++p;
        if (!*p) break;
        const char* start = p;
        while (*p && *p != token && *p != ' ') ++p;
        const size_t len = (size_t)(p - start);
        char* word = (char*)std::malloc(len + 1);
        if (!word) break;
        std::memcpy(word, start, len);
        word[len] = '\0';
        argv[count++] = word;
    }
    return count;
}

int cmd_parse(const char* cmd_str, char** argv, char token) {
    return cmd_parse_limit(cmd_str, argv, token, 0);
}

void cmd_free(char** argv, int argc) {
    if (!argv) return;
    for (int i = 0; i < argc; ++i) std::free(argv[i]);
}

// --- files resolved through the xapi layer --------------------------------

}  // extern "C"
