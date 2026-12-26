add_executable(xsk_selftest xsk_selftest.cpp)
target_link_libraries(xsk_selftest PRIVATE xsk)
add_test(NAME xsk_selftest COMMAND xsk_selftest)

# An XJ380-style source file: only original header names, no xskkpi, no XJGUI.
add_executable(xsk_header_compat xsk_header_compat.cpp)
target_link_libraries(xsk_header_compat PRIVATE xsk)
add_test(NAME xsk_header_compat COMMAND xsk_header_compat)

# The real thing: XJ380's own ccompat_demo.c, compiled and linked untouched.
if(XSK_XJ380_DIR)
    xsk_add_app(xj380_ccompat SOURCES ${XSK_XJ380_DIR}/user/ccompat_demo.c)
    add_test(NAME xj380_ccompat COMMAND xj380_ccompat)
endif()
