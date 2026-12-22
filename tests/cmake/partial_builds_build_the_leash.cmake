# **Every partial build a workflow makes for ctest builds the leash too.**
# Every program a test script runs is run under glideslope_leash
# (leash.cmake), so a job that builds only the programs its tests name, with
# `cmake --build ... --target`, and then runs ctest, fails every test at once
# without it: nightly 50924189499 (2026-12-21), its macOS network checks and
# held-up-unevenly jobs, each test failed in 0.01 s, "glideslope_execute_process
# needs GLIDESLOPE_LEASH".
#
# Read here: every `--target` build in .github/workflows/*.yml. One that
# builds glideslope_server - the programs tests run together - must name
# glideslope_leash as well. One that builds no server (the plan-speeds job's
# glideslope_cli alone) runs no ctest and is counted, not held.
#
# Run: cmake -DROOT=<source> -P partial_builds_build_the_leash.cmake
cmake_minimum_required(VERSION 3.28)

file(GLOB _workflows "${ROOT}/.github/workflows/*.yml")
set(_held 0)
set(_counted 0)
set(_problems "")
foreach(_wf IN LISTS _workflows)
    get_filename_component(_name "${_wf}" NAME)
    file(STRINGS "${_wf}" _lines REGEX "cmake --build .*--target ")
    foreach(_line IN LISTS _lines)
        if(_line MATCHES "glideslope_server")
            math(EXPR _held "${_held} + 1")
            if(NOT _line MATCHES "glideslope_leash")
                string(STRIP "${_line}" _line)
                string(APPEND _problems "\n  ${_name}: ${_line}")
            endif()
        else()
            math(EXPR _counted "${_counted} + 1")
        endif()
    endforeach()
endforeach()
# nightly.yml alone has two that build a server; a reading of fewer is broken.
if(_held LESS 2)
    message(FATAL_ERROR "read only ${_held} partial builds with a server in "
                        "${ROOT}/.github/workflows: the reading is broken")
endif()
if(_problems)
    message(FATAL_ERROR "a partial build for ctest without glideslope_leash, so every test "
                        "it runs fails:${_problems}")
endif()
message(STATUS "${_held} partial builds with a server, each with the leash; "
               "${_counted} without a server, running no ctest")
