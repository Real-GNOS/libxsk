// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI translation -> XJ380's `translations/` tree.
//
// XJ380 compiles its catalogs into the program (tools/gen_i18n.py ->
// out/i18n/catalog.h). libxsk cannot, because the catalog is per-application and
// grows with the tree, so it reads the same JSON at runtime instead: the root
// file `<lang>.json` plus every `<lang>/*.json` fragment, merged in directory
// order, key -> UTF-8 text. That is exactly the merge the generator documents
// for the zh_CN/en_US/zh_MS/zh_TW/ja_JP/fr/de resources.
//
// Catalog root lookup order:
//   $XSK_I18N_DIR, the build-time XJ380 tree, /system/translations,
//   /usr/local/share/xj380/translations, /usr/share/xj380/translations.
//
// Missing key -> caller's fallback -> the key itself, which is XJ380's
// documented order and what makes an untranslated label still show something.

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "libsys.h"
#include "xi18n.h"

namespace {

const char* const kLanguageCodes[7] = {"zh_CN", "en_US", "zh_MS", "zh_TW", "ja_JP", "fr", "de"};

std::string g_root;

bool is_dir(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool is_file(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string catalog_root() {
    if (!g_root.empty()) return g_root;
    if (const char* env = std::getenv("XSK_I18N_DIR"); env && *env && is_dir(env)) {
        g_root = env;
        return g_root;
    }
#ifdef XSK_I18N_DIR_DEFAULT
    if (is_dir(XSK_I18N_DIR_DEFAULT)) {
        g_root = XSK_I18N_DIR_DEFAULT;
        return g_root;
    }
#endif
    for (const char* c : {"/system/translations", "/usr/local/share/xj380/translations",
                          "/usr/share/xj380/translations"}) {
        if (is_dir(c)) {
            g_root = c;
            return g_root;
        }
    }
    g_root = "/nonexistent";
    return g_root;
}

uint32_t decode_utf8(const char* s, int* used) {
    const unsigned char* p = (const unsigned char*)s;
    if (p[0] < 0x80) { *used = 1; return p[0]; }
    if ((p[0] & 0xE0) == 0xC0) { *used = 2; return ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); }
    if ((p[0] & 0xF0) == 0xE0) {
        *used = 3;
        return ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    }
    if ((p[0] & 0xF8) == 0xF0) {
        *used = 4;
        return ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    }
    *used = 1;
    return '?';
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back((char)cp);
    } else if (cp < 0x800) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

// The catalogs are flat "key": "text" objects, so a full JSON parser is not
// needed -- just enough string scanning to survive escapes and nested braces.
void load_file(const std::string& path, std::map<std::string, std::string>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return;
    std::string body;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) body.append(buf, n);
    std::fclose(f);

    size_t i = 0;
    auto read_string = [&](std::string& result) -> bool {
        while (i < body.size() && body[i] != '"') ++i;
        if (i >= body.size()) return false;
        ++i;
        result.clear();
        while (i < body.size() && body[i] != '"') {
            if (body[i] == '\\' && i + 1 < body.size()) {
                char e = body[i + 1];
                i += 2;
                switch (e) {
                    case 'n': result.push_back('\n'); break;
                    case 't': result.push_back('\t'); break;
                    case 'r': result.push_back('\r'); break;
                    case 'b': result.push_back('\b'); break;
                    case 'f': result.push_back('\f'); break;
                    case 'u': {
                        if (i + 4 > body.size()) return true;
                        uint32_t cp = (uint32_t)std::strtoul(body.substr(i, 4).c_str(), nullptr, 16);
                        i += 4;
                        append_utf8(result, cp);
                        break;
                    }
                    default: result.push_back(e); break;
                }
            } else {
                result.push_back(body[i++]);
            }
        }
        if (i < body.size()) ++i;
        return true;
    };

    while (i < body.size()) {
        if (body[i] != '"') { ++i; continue; }
        std::string key;
        if (!read_string(key)) break;
        while (i < body.size() && body[i] != ':' && body[i] != ',') ++i;
        if (i >= body.size() || body[i] == ',') continue;
        ++i;
        std::string value;
        if (!read_string(value)) break;
        out[key] = value;
    }
}

struct Catalog {
    std::map<std::string, std::string> strings;
    bool loaded = false;
};

Catalog& catalog_for(int language) {
    static Catalog catalogs[7];
    static bool attempted[7] = {false};
    int id = (language < 0 || language >= 7) ? 0 : language;
    Catalog& c = catalogs[id];
    if (attempted[id]) return c;
    attempted[id] = true;
    const std::string root = catalog_root();
    const std::string code = kLanguageCodes[id];
    load_file(root + "/" + code + ".json", c.strings);
    const std::string dir = root + "/" + code;
    if (DIR* d = ::opendir(dir.c_str())) {
        std::vector<std::string> names;
        while (struct dirent* e = ::readdir(d)) {
            const char* nm = e->d_name;
            size_t len = std::strlen(nm);
            if (len > 5 && std::strcmp(nm + len - 5, ".json") == 0) names.push_back(nm);
        }
        ::closedir(d);
        for (const std::string& nm : names) load_file(dir + "/" + nm, c.strings);
    }
    c.loaded = !c.strings.empty();
    return c;
}

int language_from_locale() {
    const char* lang = std::getenv("LC_ALL");
    if (!lang || !*lang) lang = std::getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = std::getenv("LANG");
    if (!lang || !*lang) return 1;  // XJ380 installs default to en_US
    if (std::strncmp(lang, "zh_TW", 5) == 0 || std::strncmp(lang, "zh_HK", 5) == 0) return 3;
    if (std::strncmp(lang, "zh_MS", 5) == 0) return 2;
    if (std::strncmp(lang, "zh", 2) == 0) return 0;
    if (std::strncmp(lang, "ja", 2) == 0) return 4;
    if (std::strncmp(lang, "fr", 2) == 0) return 5;
    if (std::strncmp(lang, "de", 2) == 0) return 6;
    return 1;
}

}  // namespace

extern "C" const char* xapi_Translate(int language, const char* key, const char* fallback) {
    if (!key) return fallback ? fallback : "";
    const Catalog& c = catalog_for(language);
    auto it = c.strings.find(key);
    if (it != c.strings.end()) return it->second.c_str();
    if (fallback && *fallback) return fallback;
    return key;
}

extern "C" int xapi_GetLanguage(void) { return language_from_locale(); }

extern "C" int xapi_GetLoginLanguage(const char* username) {
    (void)username;  // no account database: the login language is the locale's
    return language_from_locale();
}
