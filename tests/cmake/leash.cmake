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
#
# ---------------------------------------------------------------------------
#
#   glideslope_run_programs(COMMAND ... [COMMAND ...] [SHOW_IF_HUNG FILE...] ...)
#
# **Every call that runs programs together** - a client|server pipeline, a
# server that runs until its clients have gone (`--until-empty`), a stub and
# the script it serves - is this, not glideslope_execute_process
# (hung_coverage.cmake reads every script for it). It takes execute_process's
# arguments but TIMEOUT, and two things are its own.
#
# **Its time limit is the test's own**: what is left of the test's ctest
# TIMEOUT (GLIDESLOPE_TEST_TIMEOUT, which tests/CMakeLists.txt gives every
# test) since its script began, less GLIDESLOPE_HUNG_MARGIN_S to say so, and
# 10 s more for each level of a script run by a script, so that the innermost
# says first. That is never shorter than a slow machine needs, since ctest
# ends the test there anyway; what it buys is the test's saying why. A call
# cannot set a TIMEOUT of its own: anything shorter is a guess at a machine's
# speed (CLAUDE.md: nothing gives up on a slow machine sooner than it needs).
# A test with no TIMEOUT of its own is given the presets' (900 s). Under
# plain `ctest`, with no preset, ctest's own default for such a test is
# 1500 s (or its --timeout): the call still ends at the presets' 900 s less
# the margin, so the test fails saying HUNG sooner than ctest would have
# ended it, never later. A test's own TIMEOUT is the same either way.
# Its earlier work having used the whole budget, a call fails "no time
# left", which is not a hang and does not say HUNG.
#
# **A hang fails the test, saying HUNG and what every program said**: at its
# deadline every program and all they started are ended (the leash), and the
# script fails with each program's exit state and the last 64 KiB of each
# one's standard output and standard error, kept by its leash (`--keep`) -
# a pipeline's first program too, whose output was the next one's input -
# and any SHOW_IF_HUNG file (a client's `--heard`). A call whose programs
# end returns as glideslope_execute_process does, and is read as before.
#
# **The hung walk** (tools/hung_walk.py): GLIDESLOPE_HUNG_WALK=K makes the
# K-th call of this in a script at depth GLIDESLOPE_HUNG_WALK_DEPTH (0, the
# test's own script, unless set) run its last program as the leash's
# stand-in that hangs (`--hang`), with a deadline of
# GLIDESLOPE_HUNG_WALK_SECONDS (20 unless set), so that each call's hung path
# is shown on the real script, quickly. The calls before it run as always.
# Its report is also written to GLIDESLOPE_HUNG_WALK_REPORT, if set, as it
# was said, for a script run by a script whose own failure rewraps it.

include_guard(GLOBAL)

# When the test's script began, for glideslope_run_programs' budget: the
# outermost script's time, which a script it runs inherits, with its depth.
if("$ENV{GLIDESLOPE_TEST_BEGAN}" STREQUAL "")
    string(TIMESTAMP _gl_now "%s")
    set(ENV{GLIDESLOPE_TEST_BEGAN} "${_gl_now}")
    set(ENV{GLIDESLOPE_TEST_DEPTH} 0)
else()
    set(_gl_depth "$ENV{GLIDESLOPE_TEST_DEPTH}")
    if(NOT _gl_depth MATCHES "^[0-9]+$")
        set(_gl_depth 0)
    endif()
    math(EXPR _gl_depth "${_gl_depth} + 1")
    set(ENV{GLIDESLOPE_TEST_DEPTH} ${_gl_depth})
endif()
set(GLIDESLOPE_HUNG_MARGIN_S 15)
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
    # glideslope_run_programs' own: each program's outputs kept, in
    # LEASH_KEEP's directory as 1, 2, ..., and the last one a stand-in that
    # hangs (LEASH_HANG_LAST).
    set(_gl_keep "")
    set(_gl_hang_last FALSE)
    set(_gl_commands 0)
    foreach(_gl_i RANGE 0 ${_gl_last})
        if("${ARGV${_gl_i}}" STREQUAL "COMMAND")
            math(EXPR _gl_commands "${_gl_commands} + 1")
        elseif("${ARGV${_gl_i}}" STREQUAL "LEASH_KEEP")
            math(EXPR _gl_next "${_gl_i} + 1")
            set(_gl_keep "${ARGV${_gl_next}}")
        elseif("${ARGV${_gl_i}}" STREQUAL "LEASH_HANG_LAST")
            set(_gl_hang_last TRUE)
        endif()
    endforeach()
    set(_gl_command 0)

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
            math(EXPR _gl_command "${_gl_command} + 1")
            set(_gl_this "${_gl_prefix}")
            if(NOT _gl_keep STREQUAL "")
                string(APPEND _gl_this " --keep [==[${_gl_keep}/${_gl_command}]==]")
            endif()
            if(_gl_hang_last AND _gl_command EQUAL _gl_commands)
                string(APPEND _gl_this " --hang")
            endif()
            string(APPEND _gl_code "\n  COMMAND ${_gl_this} --")
        elseif(_gl_arg MATCHES "^(TIMEOUT|RESULT_VARIABLE|RESULTS_VARIABLE|LEASH_KEEP)$")
            set(_gl_skip "${_gl_arg}")
        elseif(_gl_arg STREQUAL "LEASH_HANG_LAST")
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

# The last BYTES of FILE, in OUT.
function(_glideslope_tail file bytes out)
    file(SIZE "${file}" _size)
    set(_from 0)
    if(_size GREATER bytes)
        math(EXPR _from "${_size} - ${bytes}")
    endif()
    file(READ "${file}" _text OFFSET ${_from})
    set(${out} "${_text}" PARENT_SCOPE)
endfunction()

function(glideslope_run_programs)
    set(_rp_timeout "$ENV{GLIDESLOPE_TEST_TIMEOUT}")
    if(NOT _rp_timeout MATCHES "^[0-9]+$")
        message(FATAL_ERROR "glideslope_run_programs needs GLIDESLOPE_TEST_TIMEOUT, the test's "
                            "ctest TIMEOUT in seconds, which tests/CMakeLists.txt gives every "
                            "test ('${_rp_timeout}')")
    endif()
    set(_rp_began "$ENV{GLIDESLOPE_TEST_BEGAN}")
    set(_rp_depth "$ENV{GLIDESLOPE_TEST_DEPTH}")
    string(TIMESTAMP _rp_now "%s")
    math(EXPR _rp_margin "${GLIDESLOPE_HUNG_MARGIN_S} + 10 * ${_rp_depth}")
    math(EXPR _rp_spent "${_rp_now} - ${_rp_began}")
    math(EXPR _rp_left "${_rp_timeout} - ${_rp_margin} - ${_rp_spent}")
    get_property(_rp_n GLOBAL PROPERTY GLIDESLOPE_RUN_PROGRAMS_CALLS)
    if(_rp_n STREQUAL "")
        set(_rp_n 0)
    endif()
    math(EXPR _rp_n "${_rp_n} + 1")
    set_property(GLOBAL PROPERTY GLIDESLOPE_RUN_PROGRAMS_CALLS ${_rp_n})

    # The arguments, as given but for its own; and what the report needs.
    set(_rp_code "glideslope_execute_process(")
    set(_rp_vars "")
    set(_rp_results "")
    set(_rp_show "")
    set(_rp_programs "")
    set(_rp_skip "")
    set(_rp_in_show FALSE)
    set(_rp_after_command FALSE)
    math(EXPR _rp_last "${ARGC} - 1")
    foreach(_rp_i RANGE 0 ${_rp_last})
        set(_rp_arg "${ARGV${_rp_i}}")
        string(FIND "${_rp_arg}" "]==]" _rp_closes)
        if(NOT _rp_closes EQUAL -1)
            message(FATAL_ERROR "glideslope_run_programs cannot pass an argument with ]==] in it")
        endif()
        if(_rp_after_command)
            get_filename_component(_rp_name "${_rp_arg}" NAME)
            list(APPEND _rp_programs "${_rp_name}")
            set(_rp_after_command FALSE)
        endif()
        if(NOT _rp_skip STREQUAL "")
            if(_rp_skip STREQUAL "RESULTS_VARIABLE")
                set(_rp_results "${_rp_arg}")
            else()
                list(APPEND _rp_vars "${_rp_arg}")
                string(APPEND _rp_code " ${_rp_skip} [==[${_rp_arg}]==]")
            endif()
            set(_rp_skip "")
            continue()
        endif()
        if(_rp_arg STREQUAL "TIMEOUT")
            message(FATAL_ERROR "glideslope_run_programs takes no TIMEOUT: its limit is what is "
                                "left of the test's own (leash.cmake says why)")
        elseif(_rp_arg MATCHES "^(LEASH_KEEP|LEASH_HANG_LAST)$")
            message(FATAL_ERROR "glideslope_run_programs: ${_rp_arg} is its own")
        elseif(_rp_arg STREQUAL "SHOW_IF_HUNG")
            set(_rp_in_show TRUE)
            continue()
        elseif(_rp_arg MATCHES "^(RESULT_VARIABLE|RESULTS_VARIABLE|OUTPUT_VARIABLE|ERROR_VARIABLE)$")
            set(_rp_in_show FALSE)
            set(_rp_skip "${_rp_arg}")
            continue()
        elseif(_rp_arg STREQUAL "COMMAND")
            set(_rp_in_show FALSE)
            set(_rp_after_command TRUE)
        elseif(_rp_in_show AND _rp_arg MATCHES "^[A-Z_]+$")
            set(_rp_in_show FALSE)
        endif()
        if(_rp_in_show)
            list(APPEND _rp_show "${_rp_arg}")
            continue()
        endif()
        string(APPEND _rp_code " [==[${_rp_arg}]==]")
    endforeach()
    list(LENGTH _rp_programs _rp_count)
    if(_rp_count EQUAL 0)
        message(FATAL_ERROR "glideslope_run_programs: no COMMAND")
    endif()

    set(_rp_walked FALSE)
    set(_rp_walk_depth "$ENV{GLIDESLOPE_HUNG_WALK_DEPTH}")
    if(_rp_walk_depth STREQUAL "")
        set(_rp_walk_depth 0)
    endif()
    if("$ENV{GLIDESLOPE_HUNG_WALK}" STREQUAL "${_rp_n}" AND _rp_depth EQUAL _rp_walk_depth)
        set(_rp_walked TRUE)
        set(_rp_walk_s "$ENV{GLIDESLOPE_HUNG_WALK_SECONDS}")
        if(NOT _rp_walk_s MATCHES "^[0-9]+$")
            set(_rp_walk_s 20)
        endif()
        if(_rp_walk_s LESS _rp_left)
            set(_rp_left ${_rp_walk_s})
        endif()
    endif()
    string(CONCAT _rp_said "this test's ${_rp_timeout} s ctest TIMEOUT, less ${_rp_margin} s "
           "to say so and the ${_rp_spent} s its script had run")
    string(REPLACE ";" ", " _rp_named "${_rp_programs}")
    if(_rp_left LESS 1)
        message(FATAL_ERROR "no time left to run ${_rp_named} (call ${_rp_n} of "
                            "glideslope_run_programs): nothing has hung here, but the "
                            "script's earlier work used all of ${_rp_said}")
    endif()

    # Where each program's leash keeps what it said: beside the leash, in
    # the build, by a name nobody else's call has.
    get_filename_component(_rp_kept "$ENV{GLIDESLOPE_LEASH}" DIRECTORY)
    string(RANDOM LENGTH 16 ALPHABET "0123456789abcdef" _rp_id)
    set(_rp_kept "${_rp_kept}/leash-kept/${_rp_id}")
    file(MAKE_DIRECTORY "${_rp_kept}")
    string(APPEND _rp_code " RESULTS_VARIABLE _rp_rcs TIMEOUT ${_rp_left} "
                           "LEASH_KEEP [==[${_rp_kept}]==]")
    if(_rp_walked)
        string(APPEND _rp_code " LEASH_HANG_LAST")
    endif()
    string(APPEND _rp_code ")")
    cmake_language(EVAL CODE "${_rp_code}")

    if(NOT _rp_rcs MATCHES "timeout")
        file(REMOVE_RECURSE "${_rp_kept}")
        foreach(_rp_var IN LISTS _rp_vars)
            set(${_rp_var} "${${_rp_var}}" PARENT_SCOPE)
        endforeach()
        if(NOT _rp_results STREQUAL "")
            set(${_rp_results} "${_rp_rcs}" PARENT_SCOPE)
        endif()
        return()
    endif()

    # What each said, verbatim on standard error (a FATAL_ERROR's text is
    # wrapped and indented), and then the failure, which names it.
    string(CONCAT _rp_headline "HUNG: ${_rp_count} program(s) run together (${_rp_named}) did "
           "not all end within ${_rp_left} s, what was left of ${_rp_said}. The leash has "
           "ended every one, and all they started (exit states ${_rp_rcs}).")
    if(_rp_walked)
        string(APPEND _rp_headline " (The hung walk: program ${_rp_count} is the leash's "
                                   "stand-in, which hangs.)")
    endif()
    # **The report is kept under 96 KiB**: ctest keeps only the first
    # 300 KiB of a failed test's output in its JUnit file and dashboard
    # (--test-output-size-failed, 307200 bytes; its console output with
    # --output-on-failure is whole), so each program's two outputs, and each
    # shown file, get an equal share of it, at most the 64 KiB kept and at
    # least 2 KiB - the last of each. And the programs that did not end come
    # first: theirs is the part a cut would lose.
    set(_rp_report "${_rp_headline}\n")
    list(LENGTH _rp_show _rp_shown)
    math(EXPR _rp_share "98304 / (2 * ${_rp_count} + ${_rp_shown})")
    if(_rp_share GREATER 65536)
        set(_rp_share 65536)
    elseif(_rp_share LESS 2048)
        set(_rp_share 2048)
    endif()
    math(EXPR _rp_share_kib "${_rp_share} / 1024")
    set(_rp_order "")
    set(_rp_ended "")
    math(EXPR _rp_last_i "${_rp_count} - 1")
    foreach(_rp_i RANGE 0 ${_rp_last_i})
        list(GET _rp_rcs ${_rp_i} _rp_rc)
        if(_rp_rc MATCHES "timeout")
            list(APPEND _rp_order ${_rp_i})
        else()
            list(APPEND _rp_ended ${_rp_i})
        endif()
    endforeach()
    list(APPEND _rp_order ${_rp_ended})
    foreach(_rp_i IN LISTS _rp_order)
        list(GET _rp_rcs ${_rp_i} _rp_rc)
        list(GET _rp_programs ${_rp_i} _rp_name)
        math(EXPR _rp_i "${_rp_i} + 1")
        string(APPEND _rp_report "--- program ${_rp_i} of ${_rp_count}, ${_rp_name}: "
                                 "exit state ${_rp_rc} ---\n")
        foreach(_rp_stream out err)
            if(_rp_stream STREQUAL "out")
                set(_rp_what "standard output")
            else()
                set(_rp_what "standard error")
            endif()
            set(_rp_file "${_rp_kept}/${_rp_i}.${_rp_stream}")
            if(EXISTS "${_rp_file}")
                _glideslope_tail("${_rp_file}" ${_rp_share} _rp_text)
                if(_rp_text STREQUAL "")
                    set(_rp_text "(nothing)\n")
                endif()
            else()
                set(_rp_text "(its leash kept nothing: it was killed outright)\n")
            endif()
            if(NOT _rp_text MATCHES "\n$")
                string(APPEND _rp_text "\n")
            endif()
            string(APPEND _rp_report "--- its ${_rp_what}, the last ${_rp_share_kib} KiB ---\n"
                                     "${_rp_text}")
        endforeach()
    endforeach()
    foreach(_rp_file IN LISTS _rp_show)
        if(EXISTS "${_rp_file}")
            _glideslope_tail("${_rp_file}" ${_rp_share} _rp_text)
        else()
            set(_rp_text "(not written)\n")
        endif()
        if(NOT _rp_text MATCHES "\n$")
            string(APPEND _rp_text "\n")
        endif()
        string(APPEND _rp_report "--- ${_rp_file}, the last ${_rp_share_kib} KiB ---\n"
                                 "${_rp_text}")
    endforeach()
    file(REMOVE_RECURSE "${_rp_kept}")
    # The walk reads the report as it was said, however a script that ran
    # this one passes it on.
    if(_rp_walked AND NOT "$ENV{GLIDESLOPE_HUNG_WALK_REPORT}" STREQUAL "")
        file(WRITE "$ENV{GLIDESLOPE_HUNG_WALK_REPORT}"
             "${_rp_report}--- end of what they said ---\n${CMAKE_CURRENT_LIST_FILE}\n")
    endif()
    message(NOTICE "${_rp_report}--- end of what they said ---")
    message(FATAL_ERROR "${_rp_headline} What each program said is above, from \"HUNG\" to "
                        "\"end of what they said\".")
endfunction()
cmake_policy(POP)
