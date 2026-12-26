# XJ380's own GUI programs, compiled from XJ380's tree with no edits.
#
# These are the acceptance tests for the port: each file below is byte-identical
# to XJ380/user/<name>/<name>.cpp and is built only with extra -I paths.

set(XJ380_USER ${XSK_XJ380_DIR}/user)

# calendar: no special options.
if(EXISTS ${XJ380_USER}/calendar/calendar.cpp)
    xsk_add_app(xj380-calendar
        SOURCES ${XJ380_USER}/calendar/calendar.cpp
        INCLUDE ${XJ380_USER}/include)
endif()

# taskmgr: its entry point is declared with a mangled asm label, so it needs the
# generated forwarding shim (see MANGLED_MAIN in cmake/xsk_add_app.cmake).
if(EXISTS ${XJ380_USER}/taskmgr/taskmgr.cpp)
    xsk_add_app(xj380-taskmgr
        SOURCES ${XJ380_USER}/taskmgr/taskmgr.cpp
        INCLUDE ${XJ380_USER}/include
        MANGLED_MAIN)
endif()
