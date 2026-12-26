# libxsk — the XJ380 xapi_* application API on Linux syscalls.
#
# Standalone build:
#   cmake -S . -B build -DXSK_XJGUI_DIR=/path/to/OpenGlass
#   cmake --build build -j8
#
# As a subproject: add_subdirectory(libxsk) and link `xsk`, or install it and
# use pkg-config ("xsk").

cmake_minimum_required(VERSION 3.16)

# In-source configure puts executables beside source directories of the same
# name (apps/xsk-demo is both), where the link step then fails with "cannot open
# output file xsk-demo: is a directory", and it scatters CMakeCache.txt through
# the checkout. Refuse and name the supported command instead.
if(CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR
        "Refusing to configure inside the source tree.\n"
        "Use an out-of-source build directory:\n"
        "  rm -f CMakeCache.txt Makefile cmake_install.cmake && rm -rf CMakeFiles\n"
        "  cmake -S . -B build && make -C build\n"
        "or simply: make            (the root GNUmakefile does this)")
endif()

project(xsk VERSION 1.0.0 LANGUAGES C CXX)

# Standalone: executables in <build>/bin. As a subproject the parent decides.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(XSK_BUILD_TESTS "Build the libxsk self-tests" ON)
option(XSK_BUILD_DEMOS "Build the libxsk demo application" ON)
set(XSK_XJGUI_DIR "" CACHE PATH "XJGUI source tree (OpenGlass) to build against")
set(XSK_XJ380_DIR "" CACHE PATH "XJ380 source tree, to build its demos unmodified")

# --- dependency: XJGUI -------------------------------------------------------
# libxsk needs a window system; XJGUI is the one this API was designed against.
if(NOT TARGET xjgui)
    find_package(xjgui QUIET CONFIG)
endif()

# --- locating XJGUI ----------------------------------------------------------
# A relative XSK_XJGUI_DIR is resolved against this tree, and a path that exists
# only with different capitalisation is reported as such. add_subdirectory's own
# "not an existing directory" reads like the checkout is missing, when in fact
# ../OpenGlass and ../Openglass are two different directories on a case-sensitive
# filesystem — which is exactly how this failed the first time it was used.
if(XSK_XJGUI_DIR)
    get_filename_component(_xsk_xjgui "${XSK_XJGUI_DIR}" ABSOLUTE)
    if(NOT IS_DIRECTORY "${_xsk_xjgui}" OR NOT EXISTS "${_xsk_xjgui}/CMakeLists.txt")
        get_filename_component(_xsk_parent "${_xsk_xjgui}" DIRECTORY)
        get_filename_component(_xsk_want "${_xsk_xjgui}" NAME)
        string(TOLOWER "${_xsk_want}" _xsk_want_lc)
        set(_xsk_hint "")
        file(GLOB _xsk_siblings LIST_DIRECTORIES true "${_xsk_parent}/*")
        foreach(_xsk_dir ${_xsk_siblings})
            if(IS_DIRECTORY "${_xsk_dir}" AND EXISTS "${_xsk_dir}/CMakeLists.txt")
                get_filename_component(_xsk_name "${_xsk_dir}" NAME)
                string(TOLOWER "${_xsk_name}" _xsk_name_lc)
                if(_xsk_name_lc STREQUAL _xsk_want_lc)
                    set(_xsk_hint "${_xsk_dir}")
                endif()
            endif()
        endforeach()
        if(_xsk_hint)
            message(FATAL_ERROR
                "XSK_XJGUI_DIR does not exist:\n"
                "  ${_xsk_xjgui}\n"
                "but this does, and the two differ only in case:\n"
                "  ${_xsk_hint}\n"
                "Use:\n"
                "  make XSK_XJGUI_DIR=${_xsk_hint}")
        endif()
        message(FATAL_ERROR
            "Not an XJGUI checkout (no CMakeLists.txt at\n"
            "  ${_xsk_xjgui}\n"
            "Point XSK_XJGUI_DIR at the OpenGlass tree, or install XJGUI.")
    endif()
    set(XSK_XJGUI_DIR "${_xsk_xjgui}")
endif()

# No explicit path: try a sibling checkout before falling back to a preinstalled
# archive, so `make` works from a directory that sits next to the toolkit.
if(NOT TARGET xjgui AND NOT XSK_XJGUI_DIR)
    foreach(_xsk_guess OpenGlass Openglass openglass XJGUI xjgui)
        if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../${_xsk_guess}"
           AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../${_xsk_guess}/CMakeLists.txt")
            set(XSK_XJGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../${_xsk_guess}"
                CACHE PATH "XJGUI source tree (OpenGlass) to build against" FORCE)
            message(STATUS "libxsk: found a sibling XJGUI checkout at ${XSK_XJGUI_DIR}")
            break()
        endif()
    endforeach()
endif()

if(NOT TARGET xjgui AND XSK_XJGUI_DIR)
    set(XJGUI_BACKEND x11 CACHE STRING "" FORCE)
    set(XJGUI_BUILD_APPS OFF CACHE BOOL "" FORCE)
    set(XJGUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(XJGUI_BUILD_XSKKPI OFF CACHE BOOL "" FORCE)
    # Install the toolkit as well. Building XJGUI here without its install rules
    # would put only libxsk.a into the prefix, and every consumer would then fail
    # with `undefined reference to xjgui::…` and no libxjgui.a to link against.
    set(XJGUI_INSTALL ON CACHE BOOL "" FORCE)
    add_subdirectory(${XSK_XJGUI_DIR} ${CMAKE_CURRENT_BINARY_DIR}/_xjgui)
    message(STATUS "libxsk: XJGUI is built from ${XSK_XJGUI_DIR}; "
                   "`cmake --install` will install libxjgui.a and xjgui.pc too")
endif()

if(NOT TARGET xjgui)
    # A preinstalled libxjgui.a found through the default search path. It is a
    # static archive whose platform layer calls Xlib directly, so whoever links
    # against it must also link X11, Xext (XShape lives there), SM and ICE — the
    # same set xjgui.pc publishes. Without them every X* symbol comes back
    # undefined, and the failure points at libxjgui.a rather than at the missing
    # -l flags.
    find_library(XJGUI_LIBRARY NAMES xjgui)
    find_path(XJGUI_INCLUDE_DIR NAMES xjgui/xjgui.h)
    if(XJGUI_LIBRARY AND XJGUI_INCLUDE_DIR)
        add_library(xjgui UNKNOWN IMPORTED)
        set_target_properties(xjgui PROPERTIES
            IMPORTED_LOCATION ${XJGUI_LIBRARY}
            INTERFACE_INCLUDE_DIRECTORIES ${XJGUI_INCLUDE_DIR})
        message(STATUS "libxsk: using preinstalled XJGUI ${XJGUI_LIBRARY}")

        find_package(X11 REQUIRED)
        set(XJGUI_SYSTEM_LIBS ${X11_X11_LIB} ${X11_Xext_LIB})
        find_library(SM_LIBRARY NAMES SM)
        find_library(ICE_LIBRARY NAMES ICE)
        if(SM_LIBRARY)
            list(APPEND XJGUI_SYSTEM_LIBS ${SM_LIBRARY})
        endif()
        if(ICE_LIBRARY)
            list(APPEND XJGUI_SYSTEM_LIBS ${ICE_LIBRARY})
        endif()
        set_target_properties(xjgui PROPERTIES
            INTERFACE_LINK_LIBRARIES "${XJGUI_SYSTEM_LIBS};${CMAKE_DL_LIBS}")

        # The archive may predate this checkout. Say so once, loudly enough to
        # notice, instead of letting a stale copy answer for the source tree.
        if(XSK_XJGUI_DIR)
            message(WARNING
                "Both XSK_XJGUI_DIR and a preinstalled libxjgui were available; "
                "the source tree is preferred but the preinstalled copy at "
                "${XJGUI_LIBRARY} takes part in the link search. Remove it if it "
                "is stale (it hides newer symbols).")
        endif()
    endif()
endif()

if(NOT TARGET xjgui)
    message(FATAL_ERROR
        "libxsk needs XJGUI. Pass -DXSK_XJGUI_DIR=/path/to/OpenGlass, install "
        "XJGUI so find_package(xjgui) succeeds, or add libxsk as a subdirectory "
        "of a project that already has the xjgui target.")
endif()

# --- the library -------------------------------------------------------------
add_library(xsk STATIC
    src/xskkpi.cpp
    src/console.cpp
    src/fs.cpp
    src/proc.cpp
    src/sys.cpp
    src/gui.cpp
    src/picture.cpp
    src/text.cpp
    src/notify.cpp
    src/xapi_c.cpp
    src/x3.cpp
    src/i18n.cpp
    src/mangled_main.cpp)
# A ported application keeps XJ380's translated labels: the catalogs live in
# the tree's translations/ directory, so point the loader at it by default.
# XJ380's own faces keep a ported layout's pixel dimensions (text is drawn at
# 2x the logical size). CJK falls back to the companion face.
if(XSK_XJ380_DIR AND EXISTS ${XSK_XJ380_DIR}/font/ttf/XJ380F.ttf)
    # XJ380 splits its four text roles across four faces; using one for all of
    # them shifts every fixed-position label (taskmgr's table header is the
    # clearest case, its "CPU%" column runs off the window edge).
    set(XSK_FONT_DIR ${XSK_XJ380_DIR}/font/ttf)
    target_compile_definitions(xsk PRIVATE
        XSK_TTF_DEFAULT="${XSK_FONT_DIR}/XJ380F.ttf"
        XSK_TTF_FALLBACK_DEFAULT="${XSK_FONT_DIR}/XJ380C.ttf"
        XSK_TTF_MONO_DEFAULT="${XSK_FONT_DIR}/XJ380C.ttf"
        XSK_TTF_LIGHT_DEFAULT="${XSK_FONT_DIR}/XJ380L.ttf"
        XSK_TTF_BOLD_DEFAULT="${XSK_FONT_DIR}/XJ380B.ttf")
endif()
if(XSK_XJ380_DIR AND IS_DIRECTORY ${XSK_XJ380_DIR}/translations)
    target_compile_definitions(xsk PRIVATE
        XSK_I18N_DIR_DEFAULT="${XSK_XJ380_DIR}/translations")
endif()

target_include_directories(xsk PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_link_libraries(xsk PUBLIC xjgui)
target_compile_features(xsk PUBLIC cxx_std_17)

include(GNUInstallDirs)
install(TARGETS xsk ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# pkg-config: static archives mean the consumer must also link XJGUI's own
# window-system libraries, so they are published here rather than left implicit.
# The pc file depends on xjgui for the toolkit itself and its X11 system
# libraries, so nothing about X11 is duplicated here; see xjgui.pc.
configure_file(cmake/xsk.pc.in ${CMAKE_CURRENT_BINARY_DIR}/xsk.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/xsk.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)

# --- the helper an XJ380 application's build calls --------------------------
include(cmake/xsk_add_app.cmake)

if(XSK_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(XSK_BUILD_DEMOS)
    add_subdirectory(apps)
endif()
if(XSK_XJ380_DIR)
    add_subdirectory(apps/xj380)
endif()
