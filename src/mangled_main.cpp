// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// Entry point for XJ380 programs that declare `main` with a mangled asm label.
//
// A few programs in XJ380's tree write:
//
//     extern "C" int taskmgr_main_cpp(...) asm("_Z4mainiPPcS0_");
//
// because XJ380's crt looks the entry point up under the mangled C++ name. On
// Linux the compiler does not mangle `main`, so such a translation unit produces
// no `main` symbol at all and the link fails with "undefined reference to main".
//
// This object carries a weak `main` that forwards to that mangled symbol. Being
// weak and living in the archive, it is only pulled in when nothing else defines
// `main` -- applications with a normal entry point never see it. The mangled
// symbol is declared weak too, so linking a program that does not provide it
// still succeeds and reports the problem at run time instead of at link time.

#include <cstdio>

extern "C" int _Z4mainiPPcS0_(int argc, char** argv, char** envp) __attribute__((weak));

int main(int argc, char** argv, char** envp) {
    if (!_Z4mainiPPcS0_) {
        std::fprintf(stderr,
                     "xsk: this program declares its entry point as _Z4mainiPPcS0_ but links "
                     "no such symbol\n");
        return 127;
    }
    return _Z4mainiPPcS0_(argc, argv, envp);
}
