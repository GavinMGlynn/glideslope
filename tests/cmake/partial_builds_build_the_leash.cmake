# **Every partial build a workflow makes for ctest builds the leash too.**
# Every program a test script runs is run under glideslope_leash
# (leash.cmake), so a job that builds only the programs its tests name, with
# `cmake --build ... --target`, and then runs ctest, fails every test at once
# without it: nightly 50924189499 (2026-12-21), its macOS network checks and
# held-up-unevenly jobs, each test failed in 0.01 s, "glideslope_execute_process
# needs GLIDESLOPE_LEASH".
#
# Read here: every `cmake --build` in .github/workflows/*.yml, a line
# continued with a trailing `\` read as one with the next. One that names
# targets (`--target X`, `--target=X`, `-t X`) must name glideslope_leash,
# unless it is exempt below with its reason. A build of every target needs
# nothing.
#
# Run: cmake -DROOT=<source> -P partial_builds_build_the_leash.cmake
cmake_minimum_required(VERSION 3.28)

# Exempt: a partial build in a job that runs no ctest, matched by its
# targets.
set(_exempt_targets "--target glideslope_cli$")
set(_exempt_why "the plan-speeds job builds glideslope_cli alone and runs it, no ctest")

file(GLOB _workflows "${ROOT}/.github/workflows/*.yml")
set(_builds 0)
set(_partial 0)
set(_exempt_seen 0)
set(_problems "")
foreach(_wf IN LISTS _workflows)
    get_filename_component(_name "${_wf}" NAME)
    file(READ "${_wf}" _text)
    # A `\` at a line's end continues it: read the two as one.
    string(REGEX REPLACE "\\\\\n[ \t]*" " " _text "${_text}")
    # One list item a line (a `;` in a line would split it: none is wanted).
    string(REPLACE ";" "," _text "${_text}")
    string(REPLACE "\n" ";" _lines "${_text}")
    foreach(_line IN LISTS _lines)
        if(NOT _line MATCHES "cmake --build ")
            continue()
        endif()
        math(EXPR _builds "${_builds} + 1")
        if(NOT _line MATCHES "(--target[ =]|[ \t]-t[ \t])")
            continue()
        endif()
        math(EXPR _partial "${_partial} + 1")
        string(STRIP "${_line}" _line)
        if(_line MATCHES "glideslope_leash")
            continue()
        endif()
        if(_line MATCHES "${_exempt_targets}")
            math(EXPR _exempt_seen "${_exempt_seen} + 1")
            continue()
        endif()
        string(APPEND _problems "\n  ${_name}: ${_line}")
    endforeach()
endforeach()
# nightly.yml alone has two partial builds (three until the held-up-unevenly
# job went, 2026-12-25); a reading of fewer is broken.
if(_partial LESS 2 OR _builds LESS 10)
    message(FATAL_ERROR "read only ${_builds} builds, ${_partial} partial, in "
                        "${ROOT}/.github/workflows: the reading is broken")
endif()
if(NOT _exempt_seen EQUAL 1)
    string(APPEND _problems "\n  the exemption (${_exempt_why}) matched ${_exempt_seen} "
                            "builds, not 1: mend it or take it out")
endif()
if(_problems)
    message(FATAL_ERROR "a partial build without glideslope_leash, so every test ctest runs "
                        "after it fails:${_problems}")
endif()
message(STATUS "${_builds} builds read, ${_partial} of them partial: each with the leash "
               "but 1 exempt, because ${_exempt_why}")
