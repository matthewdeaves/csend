cmake_minimum_required(VERSION 3.14)
project(csend C)

# Optimised unless told otherwise: -O2, which is what is measured
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_C_FLAGS)
    add_compile_options(-O2)
endif()

# GCC 16.1 can lose the offset of a store on the 68000 at -O2 and above
if(CMAKE_SYSTEM_NAME STREQUAL "Retro68" AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:-fno-fold-mem-offsets>)
endif()

if(NOT DEFINED PT_PLATFORM)     # as PeerTalk decides it
    if(CMAKE_SYSTEM_NAME MATCHES "Retro68")
        set(PT_PLATFORM "MACTCP")
    elseif(CMAKE_SYSTEM_NAME MATCHES "RetroPPC")
        set(PT_PLATFORM "OT")
    else()
        set(PT_PLATFORM "POSIX")
    endif()
endif()
message(STATUS "csend platform: ${PT_PLATFORM}")

# clog and PeerTalk: a folder given as CLOG_DIR or PEERTALK_DIR (here or in the
# environment), else the release named here, from GitHub
include(FetchContent)
function(csend_library name tag dir)
    string(TOUPPER "${name}_BUILD_TESTS" tests)
    set(${tests} OFF CACHE BOOL "" FORCE)
    if(NOT DEFINED ${dir} AND DEFINED ENV{${dir}})
        set(${dir} "$ENV{${dir}}")
    endif()
    if(DEFINED ${dir})
        message(STATUS "${name}: ${${dir}}")
        add_subdirectory(${${dir}} ${CMAKE_BINARY_DIR}/${name})
    else()
        message(STATUS "${name}: ${tag} from GitHub")
        FetchContent_Declare(${name}
            GIT_REPOSITORY https://github.com/matthewdeaves/${name}.git
            GIT_TAG        ${tag}
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(${name})
    endif()
endfunction()
csend_library(clog v1.7.4 CLOG_DIR)
csend_library(peertalk 8347e07deda17dc4e4a04eef865258377b705a2f PEERTALK_DIR)

set(WARNINGS -Wall -Wextra)
set(CHAT shared/chat.c shared/text.c)

if(PT_PLATFORM STREQUAL "POSIX")
    add_executable(csend-posix
        posix/main.c
        posix/command.c
        posix/input.c
        posix/screen_json.c
        posix/screen_words.c
        ${CHAT}
    )
    target_include_directories(csend-posix PRIVATE posix shared)
    target_link_libraries(csend-posix PRIVATE peertalk clog)
    set_target_properties(csend-posix PROPERTIES C_STANDARD 99)
    target_compile_options(csend-posix PRIVATE ${WARNINGS})

    enable_testing()
    add_subdirectory(tests)
else()
    add_application(csend-mac CREATOR CSnd
        classic_mac/main.c
        classic_mac/chat_window.c
        mac_ui/name_list.c
        mac_ui/scroll_text.c
        mac_ui/text_field.c
        ${CHAT}
        classic_mac/csend.r
    )
    target_include_directories(csend-mac PRIVATE classic_mac mac_ui shared)
    target_compile_definitions(csend-mac PRIVATE CSEND_CLASSIC)
    # No sound at all, for tests on Macs that somebody sleeps beside
    option(CSEND_SILENT "Never beep" OFF)
    if(CSEND_SILENT)
        target_compile_definitions(csend-mac PRIVATE CSEND_SILENT)
    endif()

    # A lab build that plays its part by itself and reports: how many others it
    # waits for (tests/part/part.h). 0: no such build
    set(CSEND_PART 0 CACHE STRING "Others to wait for, 0 for a normal build")
    option(CSEND_PART_GENTLE "The lab build asks little of the machines" OFF)
    if(CSEND_PART)
        target_sources(csend-mac PRIVATE tests/part/part.c tests/part/part_mac.c)
        target_include_directories(csend-mac PRIVATE tests/part)
        set(PART_COMMIT "unknown" CACHE STRING "The commit it is built from, for its report")
        string(REGEX MATCH "powerpc|m68k" PART_CPU "${CMAKE_C_COMPILER}")
        target_compile_definitions(csend-mac PRIVATE CSEND_PART CSEND_SILENT
            PART_OTHERS=${CSEND_PART} PART_GENTLE=$<BOOL:${CSEND_PART_GENTLE}> PART_COMMIT="${PART_COMMIT}"
            PART_KIND="${PART_CPU} ${PT_PLATFORM}")
    endif()
    target_link_libraries(csend-mac PRIVATE peertalk clog)
    target_compile_options(csend-mac PRIVATE ${WARNINGS}
        -Wno-unknown-pragmas -Wno-unused-parameter -Wno-pointer-sign)
endif()
