// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI file calls -> Linux file syscalls.
//
// XJ380's file API is path-based (there is no per-process fd table exposed to
// applications: XAPI_OPEN_FILE hands back an XFILE that already holds the whole
// file). That maps cleanly onto Linux, where every call here becomes
// openat/read/pread64/write/close/getdents64/stat and the handle is just
// userspace memory.

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "internal.h"

namespace xskkpi {
namespace detail {
namespace {

// Raw Linux numbers, so the translation is visible in one place. (These are the
// same numbers XJ380's own header defines, which is the whole reason XSKKPI can
// forward the POSIX half verbatim.)
enum : uint64_t {
    SYS_read = 0,
    SYS_write = 1,
    SYS_close = 3,
    SYS_pread64 = 17,
    SYS_pwrite64 = 18,
    SYS_openat = 257,
    SYS_mkdirat = 258,
    SYS_unlinkat = 263,
    SYS_renameat = 264,
    SYS_getdents64 = 217,
    kAtFdcwd = (uint64_t)(int64_t)-100,  // == Linux AT_FDCWD
    O_RDONLY_ = 0,
    O_WRONLY_ = 1,
    O_CREAT_ = 0100,
    O_TRUNC_ = 01000,
};

int xopen(const char* path, uint64_t flags) {
    const uint64_t r = linux_syscall(SYS_openat, kAtFdcwd, (uint64_t)path, flags, 0644, 0, 0);
    return (int)(int64_t)r;
}

int64_t xread(int fd, void* buf, size_t n) {
    return (int64_t)linux_syscall(SYS_read, (uint64_t)fd, (uint64_t)buf, n, 0, 0, 0);
}

int64_t xpread(int fd, void* buf, size_t n, uint64_t off) {
    return (int64_t)linux_syscall(SYS_pread64, (uint64_t)fd, (uint64_t)buf, n, off, 0, 0);
}

int64_t xwrite(int fd, const void* buf, size_t n) {
    return (int64_t)linux_syscall(SYS_write, (uint64_t)fd, (uint64_t)buf, n, 0, 0, 0);
}

void xclose(int fd) { linux_syscall(SYS_close, (uint64_t)fd, 0, 0, 0, 0, 0); }

// XJ380 asks for a whole file at once; that is what XFILE.length is for.
bool slurp(const char* path, char** out, uint64_t* len) {
    int fd = xopen(path, O_RDONLY_);
    if (fd < 0) return false;
    struct stat st;
    if (::fstat(fd, &st) != 0 || S_ISDIR(st.st_mode)) {
        xclose(fd);
        errno = EISDIR;
        return false;
    }
    const size_t n = (size_t)st.st_size;
    char* buf = (char*)std::malloc(n ? n : 1);
    if (!buf) {
        xclose(fd);
        errno = ENOMEM;
        return false;
    }
    size_t got = 0;
    while (got < n) {
        const int64_t r = xread(fd, buf + got, n - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    xclose(fd);
    *out = buf;
    *len = got;
    return true;
}

// filetype: 1 = directory, 2 = character/block device, 3 = fifo/socket,
// 0 = regular file. XJ380 only distinguishes "can be entered" from "can be
// opened", so the rest is documentation rather than behaviour.
uint64_t filetype_of(mode_t m) {
    if (S_ISDIR(m)) return 1;
    if (S_ISCHR(m) || S_ISBLK(m)) return 2;
    if (S_ISFIFO(m) || S_ISSOCK(m)) return 3;
    return 0;
}

uint64_t search_impl(uint64_t path_p, uint64_t count_p, uint64_t dir_p) {
    const char* path = (const char*)path_p;
    int32_t* count = (int32_t*)count_p;
    if (!path || !count) return fail(EINVAL);
    *count = 0;
    if (dir_p) *(XAPIT_DirNode**)dir_p = nullptr;

    DIR* d = ::opendir(path);
    if (!d) return fail(errno);

    std::vector<XAPIT_DirNode> items;
    struct dirent* e;
    while ((e = ::readdir(d)) != nullptr) {
        if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0) continue;
        XAPIT_DirNode node{};
        std::snprintf(node.filename, sizeof(node.filename), "%s", e->d_name);
        struct stat st;
        const std::string full = std::string(path) + "/" + e->d_name;
        if (::stat(full.c_str(), &st) == 0) {
            node.length = (uint64_t)st.st_size;
            node.filetype = filetype_of(st.st_mode);
        }
        items.push_back(node);
    }
    ::closedir(d);

    *count = (int32_t)items.size();
    if (items.empty()) {
        if (dir_p) *(XAPIT_DirNode**)dir_p = nullptr;
        return 0;
    }
    // malloc/free, not new/delete: the caller releases this with
    // XAPI_SEARCH_FILE_FREEM, which is specified in terms of free().
    XAPIT_DirNode* out = (XAPIT_DirNode*)std::malloc(sizeof(XAPIT_DirNode) * items.size());
    if (!out) {
        *count = 0;
        return fail(ENOMEM);
    }
    std::memcpy(out, items.data(), sizeof(XAPIT_DirNode) * items.size());
    if (dir_p) *(XAPIT_DirNode**)dir_p = out;
    return 0;
}

}  // namespace

uint64_t fs_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t, uint64_t) {
    switch (n) {
        case XAPI_OPEN_FILE: {
            const char* path = (const char*)a1;
            if (!path) return 0;
            char* buf = nullptr;
            uint64_t len = 0;
            if (!slurp(path, &buf, &len)) return 0;
            XFILE* f = (XFILE*)std::calloc(1, sizeof(XFILE));
            if (!f) {
                std::free(buf);
                return 0;
            }
            f->length = len;
            f->buffer = buf;
            std::snprintf(f->path, sizeof(f->path), "%s", path);
            return (uint64_t)f;
        }
        case XAPI_CLOSE_FILE: {
            XFILE* f = (XFILE*)a1;
            if (!f) return fail(EINVAL);
            std::free(f->buffer);
            std::free(f);
            return 0;
        }
        case XAPI_READ_FILE: {
            const char* path = (const char*)a1;
            void* buf = (void*)a2;
            const size_t size = (size_t)a3;
            const uint64_t off = a4;
            if (!path || !buf) return fail(EINVAL);
            int fd = xopen(path, O_RDONLY_);
            if (fd < 0) return fail(-fd);
            const int64_t r = xpread(fd, buf, size, off);
            xclose(fd);
            return (uint64_t)r;
        }
        case XAPI_WRITE_FILE: {
            const char* path = (const char*)a1;
            const void* buf = (const void*)a2;
            const size_t size = (size_t)a3;
            const uint64_t off = a4;
            if (!path || (!buf && size)) return fail(EINVAL);
            int fd = xopen(path, O_WRONLY_ | O_CREAT_);
            if (fd < 0) return fail(-fd);
            // A write at an offset is a pwrite() on Linux; XJ380 spells it
            // "write file at offset", which is the same thing without the fd.
            const int64_t w = (int64_t)linux_syscall(SYS_pwrite64, (uint64_t)fd, (uint64_t)buf, size,
                                                     off, 0, 0);
            xclose(fd);
            return (uint64_t)w;
        }
        case XAPI_CREATE_FILE: {
            const char* path = (const char*)a1;
            if (!path) return fail(EINVAL);
            int fd = xopen(path, O_WRONLY_ | O_CREAT_ | O_TRUNC_);
            if (fd < 0) return fail(-fd);
            xclose(fd);
            return 0;
        }
        case XAPI_MAKEDIR: {
            if (!a1) return fail(EINVAL);
            const int64_t r = (int64_t)linux_syscall(SYS_mkdirat, kAtFdcwd, a1, 0755, 0, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_REMOVEDIR: {
            if (!a1) return fail(EINVAL);
            const int64_t r = (int64_t)linux_syscall(SYS_unlinkat, kAtFdcwd, a1, 0x200 /*AT_REMOVEDIR*/, 0, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_DELETE_FILE: {
            if (!a1) return fail(EINVAL);
            const int64_t r = (int64_t)linux_syscall(SYS_unlinkat, kAtFdcwd, a1, 0, 0, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_RENAME_FILE: {
            if (!a1 || !a2) return fail(EINVAL);
            const int64_t r =
                (int64_t)linux_syscall(SYS_renameat, kAtFdcwd, a1, kAtFdcwd, a2, 0, 0);
            return (uint64_t)r;
        }
        case XAPI_SEARCH_FILE: return search_impl(a1, a2, a3);
        case XAPI_SEARCH_FILE_FREEM: {
            std::free((void*)a1);
            return 0;
        }
        case XAPI_FILE_DIALOG:
            // A file picker is a desktop service in XJ380, not a kernel call.
            // The port supplies its own dialog (see docs/XSKKPI.md).
            return fail(ENOSYS);
        default: return enosys();
    }
}

}  // namespace detail
}  // namespace xskkpi
