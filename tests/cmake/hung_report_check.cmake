# hung_report_check.cmake - a call whose programs hang fails saying HUNG,
# with every program's exit state, standard output and standard error, the
# first of a pipeline too; and the hung walk's stand-in does the same.
#
#   cmake -DWORK=<a scratch directory> -P hung_report_check.cmake
#
# **Why**: glideslope_run_programs (leash.cmake) is the one place every test
# that runs programs together says what they said when one hangs; this is
# that place, shown on programs whose output and hang are made here.
#
# **The cases**, each a script of its own (this one, -DCHILD=...), so that its
# failure is read from outside, as ctest would read it:
# - `hang`: two programs, the first saying a line on each output and ending,
#   the second saying a line on each and then waiting for a grandchild that
#   sleeps ten minutes. The test's time limit is 30 s, so the call has 15 s.
#   It must fail with HUNG within that and a margin, both programs' four
#   lines under their own headings, the first's exit 0 and the second's
#   timeout, and the SHOW_IF_HUNG file's text.
# - `walk`: two programs that end at once, with the walk on for call 1 and
#   its deadline 3 s: the second is the leash's stand-in, which says so and
#   hangs; the call fails with HUNG and the stand-in's words.
# - `ends`: two programs that end: it returns their results and the last
#   one's output, as glideslope_execute_process would.
# - `timeout`: a TIMEOUT of a call's own is refused.
# - `unread`: no time limit given (GLIDESLOPE_TEST_TIMEOUT unset) is refused.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

set(_me "${CMAKE_CURRENT_LIST_FILE}")

if(CHILD STREQUAL "say")
    message(STATUS "${WHO} says this on its standard output")
    message(NOTICE "${WHO} says this on its standard error")
    if(HANG)
        glideslope_execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 600)
    endif()
    return()
endif()
if(CHILD STREQUAL "hang")
    glideslope_run_programs(
        COMMAND "${CMAKE_COMMAND}" -DCHILD=say -DWHO=first -P "${_me}"
        COMMAND "${CMAKE_COMMAND}" -DCHILD=say -DWHO=second -DHANG=TRUE -P "${_me}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err
        SHOW_IF_HUNG "${WORK}/shown.txt")
    message(FATAL_ERROR "the hung call returned (${_rc})")
endif()
if(CHILD STREQUAL "walk")
    glideslope_run_programs(
        COMMAND "${CMAKE_COMMAND}" -DCHILD=say -DWHO=first -P "${_me}"
        COMMAND "${CMAKE_COMMAND}" -DCHILD=say -DWHO=second -P "${_me}"
        RESULT_VARIABLE _rc)
    message(FATAL_ERROR "the walked call returned (${_rc})")
endif()
if(CHILD STREQUAL "ends")
    glideslope_run_programs(
        COMMAND "${CMAKE_COMMAND}" -DCHILD=say -DWHO=first -P "${_me}"
        COMMAND "${CMAKE_COMMAND}" -DCHILD=say -DWHO=second -P "${_me}"
        RESULTS_VARIABLE _rcs RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    message(STATUS "ended: results ${_rcs}, result ${_rc}; out [${_out}]; err [${_err}]")
    return()
endif()
if(CHILD STREQUAL "timeout")
    glideslope_run_programs(COMMAND "${CMAKE_COMMAND}" -E true
                            COMMAND "${CMAKE_COMMAND}" -E true TIMEOUT 60)
    return()
endif()
if(CHILD STREQUAL "unread")
    glideslope_run_programs(COMMAND "${CMAKE_COMMAND}" -E true
                            COMMAND "${CMAKE_COMMAND}" -E true)
    return()
endif()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/shown.txt" "the shown file's own words\n")

# Each child is the outermost script of a test whose limit is 30 s.
function(run_child case)
    set(ENV{GLIDESLOPE_TEST_BEGAN} "")
    set(ENV{GLIDESLOPE_TEST_DEPTH} "")
    set(ENV{GLIDESLOPE_TEST_TIMEOUT} 30)
    string(TIMESTAMP _began "%s")
    glideslope_execute_process(
        COMMAND "${CMAKE_COMMAND}" -DCHILD=${case} -DWORK=${WORK} -P "${_me}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 120)
    string(TIMESTAMP _now "%s")
    math(EXPR _took "${_now} - ${_began}")
    set(_rc "${_rc}" PARENT_SCOPE)
    set(_said "${_out}${_err}" PARENT_SCOPE)
    set(_took ${_took} PARENT_SCOPE)
endfunction()

function(expect case what pattern)
    if(NOT _said MATCHES "${pattern}")
        message(FATAL_ERROR "${case}: ${what} is not said:\n${_said}")
    endif()
endfunction()

set(_cases 0)

# hang
run_child(hang)
if(_rc EQUAL 0)
    message(FATAL_ERROR "hang: the script did not fail:\n${_said}")
endif()
if(_took GREATER 25)
    message(FATAL_ERROR "hang: it took ${_took} s, not the 15 s it had and a margin")
endif()
expect(hang "HUNG" "HUNG: 2 program\\(s\\) run together")
expect(hang "the first program's exit, 0"
       "--- program 1 of 2, cmake[^:\n]*: exit state 0 ---")
expect(hang "the first program's standard output"
       "program 1 of 2[^\n]*\n--- its standard output, the last 64 KiB ---\n[^\n]*first says this on its standard output\n--- its standard error")
expect(hang "the first program's standard error"
       "program 1 of 2[^\n]*\n[^\n]*\n[^\n]*\n--- its standard error, the last 64 KiB ---\nfirst says this on its standard error")
expect(hang "the second program's timeout"
       "--- program 2 of 2, cmake[^:\n]*: exit state Process terminated due to timeout ---")
expect(hang "the second program's standard output"
       "program 2 of 2[^\n]*\n--- its standard output, the last 64 KiB ---\n[^\n]*second says this on its standard output\n")
expect(hang "the second program's standard error"
       "--- its standard error, the last 64 KiB ---\nsecond says this on its standard error")
expect(hang "the shown file" "shown.txt ---\nthe shown file's own words")
message(STATUS "hang: failed after ${_took} s, saying HUNG and both programs' four lines")
math(EXPR _cases "${_cases} + 1")

# walk
set(ENV{GLIDESLOPE_HUNG_WALK} 1)
set(ENV{GLIDESLOPE_HUNG_WALK_SECONDS} 3)
run_child(walk)
unset(ENV{GLIDESLOPE_HUNG_WALK})
unset(ENV{GLIDESLOPE_HUNG_WALK_SECONDS})
if(_rc EQUAL 0)
    message(FATAL_ERROR "walk: the script did not fail:\n${_said}")
endif()
expect(walk "HUNG" "HUNG: 2 program\\(s\\) run together[^\n]*within 3 s")
expect(walk "the walk" "program 2 is the leash's stand-in")
expect(walk "the first program's standard output"
       "program 1 of 2[^\n]*: exit state 0 ---\n--- its standard output, the last 64 KiB ---\n[^\n]*first says this on its standard output")
expect(walk "the stand-in's words on its standard output"
       "program 2 of 2[^\n]*timeout ---\n--- its standard output, the last 64 KiB ---\nglideslope_leash: standing in for [^\n]*cmake")
message(STATUS "walk: failed after ${_took} s, the stand-in hung and said so")
math(EXPR _cases "${_cases} + 1")

# ends
run_child(ends)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ends: the script failed:\n${_said}")
endif()
expect(ends "both results and the last one's output"
       "ended: results 0;0, result 0; out \\[-- second says this on its standard output\n\\]")
expect(ends "both standard errors"
       "err \\[[^]]*first says this on its standard error")
expect(ends "both standard errors" "err \\[[^]]*second says this on its standard error")
if(_said MATCHES "HUNG")
    message(FATAL_ERROR "ends: said HUNG:\n${_said}")
endif()
message(STATUS "ends: returned as glideslope_execute_process does")
math(EXPR _cases "${_cases} + 1")

# timeout
run_child(timeout)
if(_rc EQUAL 0 OR NOT _said MATCHES "takes no TIMEOUT")
    message(FATAL_ERROR "timeout: a call's own TIMEOUT was not refused:\n${_said}")
endif()
math(EXPR _cases "${_cases} + 1")

# unread
set(ENV{GLIDESLOPE_TEST_TIMEOUT} "")
glideslope_execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=GLIDESLOPE_TEST_TIMEOUT
            "${CMAKE_COMMAND}" -DCHILD=unread -DWORK=${WORK} -P "${_me}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 120)
if(_rc EQUAL 0 OR NOT "${_out}${_err}" MATCHES "needs GLIDESLOPE_TEST_TIMEOUT")
    message(FATAL_ERROR "unread: no time limit was not refused:\n${_out}${_err}")
endif()
math(EXPR _cases "${_cases} + 1")

if(NOT _cases EQUAL 5)
    message(FATAL_ERROR "${_cases} of the 5 cases were run")
endif()
message(STATUS "all ${_cases} cases: hang, walk, ends, timeout, unread")
