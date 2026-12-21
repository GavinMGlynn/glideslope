# leash.cmake - execute_process whose programs a timeout ends: every one of
# them, and everything they started, before it returns.
#
#   include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
#   glideslope_execute_process(COMMAND ... [COMMAND ...] TIMEOUT 300 ...)
#
# **Why**: execute_process's TIMEOUT reports a timeout and leaves the
# programs running, holding their ports (and once the heavy lock) after the
# test has failed. CMake has terminated nothing on a timeout since 3.28
# (cmUVProcessChain, 5420639a8d); its fix (#27378, 3.31 branch, November
# 2025) kills each command by its PID, which still leaves what those started,
# and this machine's 3.31.8 has not got it. tests/tools/leash.cpp says how
# the leash ends a program's whole group, and why not by a pattern.
#
# **It takes execute_process's arguments, exactly**: each COMMAND runs under
# glideslope_leash, with the TIMEOUT as the leash's deadline, and CMake's own
# TIMEOUT is kept 31 s later only as a backstop. The variables it is given
# are set in the caller's scope as execute_process sets them, and a command
# ended at its deadline reads "Process terminated due to timeout", as
# CMake's own timeout reads - in RESULT_VARIABLE, and in its RESULTS_VARIABLE
# place. A call with no TIMEOUT still has its programs ended when the script
# itself is ended (ctest's timeout).
#
# **Where it differs from execute_process**: the leash says its deadline by
# exiting 124, so a program that itself exits 124 reads as timed out too.
# None of this project's programs exits 124, and the leash also says
# "glideslope_leash: ... timed out" on standard error, where a test's own
# message shows it. And a program that cannot be started exits 127 with the
# leash's reason on standard error, where execute_process would have said
# "No such file or directory"; no script reads that text.
#
# The leash is GLIDESLOPE_LEASH, which tests/CMakeLists.txt gives every test;
# a script run by a script inherits it.

include_guard(GLOBAL)
# A script run with -P has no policies set; the function keeps these, which
# read a quoted "COMMAND" as a string, not a keyword (CMP0054).
cmake_policy(PUSH)
cmake_policy(VERSION 3.28)

function(glideslope_execute_process)
    set(_gl_leash "$ENV{GLIDESLOPE_LEASH}")
    if(_gl_leash STREQUAL "" OR NOT EXISTS "${_gl_leash}")
        message(FATAL_ERROR "glideslope_execute_process needs GLIDESLOPE_LEASH, the path of "
                            "glideslope_leash, which tests/CMakeLists.txt gives every test "
                            "('${_gl_leash}')")
    endif()
    # The deadline first, since every COMMAND carries it.
    set(_gl_seconds "")
    math(EXPR _gl_last "${ARGC} - 1")
    foreach(_gl_i RANGE 0 ${_gl_last})
        if("${ARGV${_gl_i}}" STREQUAL "TIMEOUT")
            math(EXPR _gl_next "${_gl_i} + 1")
            if(_gl_next GREATER _gl_last)
                message(FATAL_ERROR "glideslope_execute_process: TIMEOUT with no value")
            endif()
            set(_gl_seconds "${ARGV${_gl_next}}")
        endif()
    endforeach()
    set(_gl_prefix "[==[${_gl_leash}]==]")
    if(NOT _gl_seconds STREQUAL "")
        string(APPEND _gl_prefix " --seconds [==[${_gl_seconds}]==]")
    endif()
    string(APPEND _gl_prefix " --")

    set(_gl_code "execute_process(")
    set(_gl_result "")
    set(_gl_results "")
    set(_gl_outputs "")
    set(_gl_skip "")
    foreach(_gl_i RANGE 0 ${_gl_last})
        set(_gl_arg "${ARGV${_gl_i}}")
        string(FIND "${_gl_arg}" "]==]" _gl_closes)
        if(NOT _gl_closes EQUAL -1)
            message(FATAL_ERROR "glideslope_execute_process cannot pass an argument with ]==] in it")
        endif()
        if(NOT _gl_skip STREQUAL "")
            if(_gl_skip STREQUAL "RESULT_VARIABLE")
                set(_gl_result "${_gl_arg}")
            elseif(_gl_skip STREQUAL "RESULTS_VARIABLE")
                set(_gl_results "${_gl_arg}")
            endif()
            set(_gl_skip "")
            continue()
        endif()
        if(_gl_arg STREQUAL "COMMAND")
            string(APPEND _gl_code "\n  COMMAND ${_gl_prefix}")
        elseif(_gl_arg MATCHES "^(TIMEOUT|RESULT_VARIABLE|RESULTS_VARIABLE)$")
            set(_gl_skip "${_gl_arg}")
        else()
            if(_gl_arg MATCHES "^(OUTPUT_VARIABLE|ERROR_VARIABLE)$")
                math(EXPR _gl_next "${_gl_i} + 1")
                list(APPEND _gl_outputs "${ARGV${_gl_next}}")
            endif()
            string(APPEND _gl_code " [==[${_gl_arg}]==]")
        endif()
    endforeach()
    string(APPEND _gl_code "\n  RESULTS_VARIABLE _gl_rcs")
    if(NOT _gl_seconds STREQUAL "")
        string(REGEX REPLACE "\\..*$" "" _gl_whole "${_gl_seconds}")
        if(NOT _gl_whole MATCHES "^[0-9]+$")
            set(_gl_whole 0)
        endif()
        math(EXPR _gl_backstop "${_gl_whole} + 31")
        string(APPEND _gl_code " TIMEOUT ${_gl_backstop}")
    endif()
    string(APPEND _gl_code ")")
    cmake_language(EVAL CODE "${_gl_code}")

    # A leash that met its deadline exits 124; it reads as CMake's timeout.
    set(_gl_timeout "Process terminated due to timeout")
    set(_gl_read "")
    set(_gl_timed_out FALSE)
    foreach(_gl_rc IN LISTS _gl_rcs)
        if(_gl_rc STREQUAL "124")
            set(_gl_rc "${_gl_timeout}")
            set(_gl_timed_out TRUE)
        elseif(_gl_rc MATCHES "timeout")
            set(_gl_timed_out TRUE)
        endif()
        list(APPEND _gl_read "${_gl_rc}")
    endforeach()
    if(_gl_timed_out)
        set(_gl_last_rc "${_gl_timeout}")
    else()
        list(GET _gl_read -1 _gl_last_rc)
    endif()
    if(NOT _gl_result STREQUAL "")
        set(${_gl_result} "${_gl_last_rc}" PARENT_SCOPE)
    endif()
    if(NOT _gl_results STREQUAL "")
        set(${_gl_results} "${_gl_read}" PARENT_SCOPE)
    endif()
    foreach(_gl_out IN LISTS _gl_outputs)
        set(${_gl_out} "${${_gl_out}}" PARENT_SCOPE)
    endforeach()
endfunction()
cmake_policy(POP)
