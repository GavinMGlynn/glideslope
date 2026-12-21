# leash_coverage.cmake - every program a test's script runs is on the leash:
# every execute_process in tests/cmake is glideslope_execute_process or
# glideslope_run_programs (leash.cmake), but for the exemptions named below,
# each with its reason.
#
#   cmake -DSCRIPTS=<tests/cmake> -P leash_coverage.cmake
#
# **Why**: a plain execute_process's programs outlive its TIMEOUT, and a
# script ended from outside, holding their ports (leash.cmake says why). One
# plain call is one test that can leave them.
#
# **How a call is read**: a line whose first word is execute_process(,
# glideslope_execute_process( or glideslope_run_programs(, comment lines aside - every call in these
# scripts begins its line. The text "execute_process(" elsewhere on a line
# is in a string (the scripts that read others' calls, and leash.cmake's own
# making of one), and is no call.

cmake_minimum_required(VERSION 3.28)

# The exemptions: script, and why its plain calls are plain.
set(_exempt leash_check.cmake leash_hung.cmake)
set(_why_leash_check.cmake
    "it runs ctest and glideslope_orphan plainly: on a leash of their own, that leash would end what only the leash under test should")
set(_why_leash_hung.cmake
    "its grandchild is started plainly: it is what the leash is shown to end")

file(GLOB _scripts "${SCRIPTS}/*.cmake")
list(LENGTH _scripts _script_count)
set(_problems "")
set(_leashed 0)
set(_plain_exempt 0)
set(_with_calls 0)
set(_exempt_seen "")
foreach(_path IN LISTS _scripts)
    get_filename_component(_name "${_path}" NAME)
    # Read whole: a script's lines are not CMake list elements (a ";" or
    # "[" in one splits or joins them), so each kind of call is counted in
    # the text.
    file(READ "${_path}" _text)
    string(REGEX MATCHALL "(^|\n)[ \t]*glideslope_(execute_process|run_programs)[ \t]*\\(" _l "${_text}")
    string(REGEX MATCHALL "(^|\n)[ \t]*execute_process[ \t]*\\(" _p "${_text}")
    list(LENGTH _l _nl)
    list(LENGTH _p _np)
    math(EXPR _leashed "${_leashed} + ${_nl}")
    set(_had_call FALSE)
    if(_nl GREATER 0 OR _np GREATER 0)
        set(_had_call TRUE)
    endif()
    # And leash.cmake included before the first call, in the text: a call
    # read before it, in a branch run first (a script that runs itself
    # again), is an unknown command.
    if(_nl GREATER 0)
        string(FIND "${_text}" "include(\"\${CMAKE_CURRENT_LIST_DIR}/leash.cmake\")" _inc)
        string(REGEX MATCH "(^|\n)[ \t]*glideslope_(execute_process|run_programs)[ \t]*\\(" _first "${_text}")
        string(FIND "${_text}" "${_first}" _call)
        if(_inc EQUAL -1 OR _inc GREATER _call)
            string(APPEND _problems "\n  ${_name}: leash.cmake is not included before its "
                                    "first glideslope_execute_process or glideslope_run_programs")
        endif()
    endif()
    if(_np GREATER 0)
        if(_name IN_LIST _exempt)
            math(EXPR _plain_exempt "${_plain_exempt} + ${_np}")
            list(APPEND _exempt_seen "${_name}")
        else()
            string(APPEND _problems "\n  ${_name}: ${_np} plain execute_process - make each "
                                    "glideslope_execute_process, or exempt it here with "
                                    "its reason")
        endif()
    endif()
    if(_had_call)
        math(EXPR _with_calls "${_with_calls} + 1")
    endif()
endforeach()
foreach(_name IN LISTS _exempt)
    if(NOT _name IN_LIST _exempt_seen)
        string(APPEND _problems "\n  ${_name} is exempt but has no plain call: take it out")
    endif()
endforeach()
# A reading that finds too little is broken, not clean.
math(EXPR _calls "${_leashed} + ${_plain_exempt}")
if(_script_count LESS 200 OR _with_calls LESS 180 OR _calls LESS 500)
    message(FATAL_ERROR "read only ${_script_count} scripts, ${_with_calls} with calls and "
                        "${_calls} calls: the reading is broken, not the scripts")
endif()
if(_problems)
    message(FATAL_ERROR "not every program a test runs is on the leash:${_problems}")
endif()
foreach(_name IN LISTS _exempt)
    message(STATUS "exempt: ${_name}, because ${_why_${_name}}")
endforeach()
message(STATUS "${_calls} calls in ${_with_calls} of ${_script_count} scripts read: "
               "${_leashed} on the leash, ${_plain_exempt} plain in the exemptions above")
