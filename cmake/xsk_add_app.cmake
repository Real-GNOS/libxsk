# xsk_add_app(<target> SOURCES <file>... [INCLUDE <dir>...])
#
# Build an XJ380 application against libxsk. Its sources are compiled as they
# are: no wrapper, no renamed entry point, no edit. XJ380 applications already
# define main(), and libxsk supplies everything main() calls.
function(xsk_add_app target)
    cmake_parse_arguments(APP "" "" "SOURCES;INCLUDE" ${ARGN})
    if(NOT APP_SOURCES)
        message(FATAL_ERROR "xsk_add_app(${target}) needs SOURCES")
    endif()
    add_executable(${target} ${APP_SOURCES})
    target_link_libraries(${target} PRIVATE xsk)
    if(APP_INCLUDE)
        target_include_directories(${target} PRIVATE ${APP_INCLUDE})
    endif()
endfunction()
