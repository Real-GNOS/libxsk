# Building an XJ380 program against libxsk by hand

Two link failures account for almost every manual build problem, and neither is
a missing feature.

## Failure 1: `undefined reference to main`

```
/usr/bin/ld: Scrt1.o: in function `_start': undefined reference to `main'
```

The program declares its entry point under a mangled name:

```cpp
extern "C" int taskmgr_main_cpp(int argc, char *argv[], char *envp[]) asm("_Z4mainiPPcS0_");
```

XJ380's crt looks the entry point up as `_Z4mainiPPcS0_`, so its source says so
explicitly. On Linux the compiler never mangles `main`; a translation unit that
renames it produces no `main` symbol at all, so the C runtime has nothing to
call.

`libxsk.a` carries a weak `main` that forwards to `_Z4mainiPPcS0_`. It lives in
the archive, so it is pulled in only when nothing else defines `main` — programs
with a normal entry point are unaffected, and a program that provides neither is
reported at run time instead of by the linker.

If you build with CMake, `xsk_add_app(<target> ... MANGLED_MAIN)` generates the
same shim into the build directory.

## Failure 2: hundreds of `undefined reference to xjgui::…`

```
undefined reference to `xjgui::kfill_rect(...)`
undefined reference to `xjgui::Font::render_text(...)`
undefined reference to `xjgui::Window::present()'
```

`libxsk.a` is the syscall/ABI layer; the pixels come from `libxjgui.a`. Both are
static archives, and a static archive only contributes the objects the link
actually needs, in command-line order. So:

* `-lxjgui` must be present, and
* it must come **after** `-lxsk`, and
* the X11 system libraries `libxjgui` itself needs must come last.

`-lXext` is not optional on an X11 build: the shape-mask path (transparent panel,
cursor overlay) calls `XShapeCombineMask`, which lives in libXext.

The shortest correct line:

```sh
g++ -std=c++17 -O2 \
    -I/path/to/libxsk/include \
    -I/path/to/openglass/include \
    -c /path/to/XJ380/user/taskmgr/taskmgr.cpp -o taskmgr.o

g++ taskmgr.o -o taskmgr \
    -L/path/to/libxsk/build -L/path/to/openglass/build \
    -lxsk -lxjgui -lX11 -lXext
```

Or let pkg-config emit the whole line, which is why both `.pc` files exist:

```sh
export PKG_CONFIG_PATH=/path/to/libxsk/build:/path/to/openglass/build
g++ taskmgr.o -o taskmgr $(pkg-config --libs xsk)
# -lxsk -lxjgui -lSM -lICE -lX11 -lXext
```

`xsk.pc` deliberately says `Requires: xjgui` and lists nothing about X11 itself:
one file owns the toolkit's system dependencies, and the other owns the layer.

## The warning is not an error

```
warning: ISO C++11 does not allow conversion from string literal to 'char *'
   xapi_SetIcon(g_window, "/system/resources/icon/unknowexe.png");
```

XJ380's headers take `char *` for strings, and its tree passes literals
everywhere. The ABI is a pointer either way; this only matters under
`-Werror=writable-strings`, which clang turns on by default in C++11 mode. Add
`-Wno-writable-strings` rather than editing XJ380's source.

## Runtime note

A program that opens a window needs a display and the toolkit's resource root
(the vendored TTF faces and bitmap font live in the XJGUI tree):

```sh
DISPLAY=:0 XJGUI_RESOURCE_ROOT=/path/to/openglass ./taskmgr
```

Translations are read from the tree at run time; point the loader at them with
`XSK_I18N_DIR=/path/to/XJ380/translations` if the build did not already bake the
path in.
