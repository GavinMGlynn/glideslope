# leash_check.cmake - a test that times out leaves no program of its own
# behind (tests/cmake/leash.cmake, tests/tools/leash.cpp).
#
#   cmake -DWORK=dir -DLEASH=glideslope_leash -P leash_check.cmake
#
# **Hung programs, built so**: each is leash_hung.cmake, which holds a lock
# of its own for as long as it lives and waits for ever. Five of them, in the
# two ways a test's programs outlive it:
#
#   1. **Its own timeout**: two commands piped as a multi-process test pipes
#      its client and server, the first with a grandchild of its own, under
#      glideslope_execute_process's TIMEOUT. Plain execute_process reports
#      the timeout and leaves all three running (CMake 3.31.8 here; CMake's
#      fix kills only the two it started).
#   2. **The test itself ended** (ctest's timeout): a script whose
#      glideslope_execute_process has no TIMEOUT, with a program and its
#      grandchild, is itself ended from outside, by a leash's deadline.
#
# Each program says it is ready before it hangs, and a run in which one did
# not is a failure, never a pass: the situation is built, not hoped for. Once
# the call returns, every lock must be free at once - each holder gone.

include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

set(_hung "${CMAKE_CURRENT_LIST_DIR}/leash_hung.cmake")
set(_gate "${WORK}/gate.lock")

if(DEFINED INNER)
    # Case 2's script, ended from outside while it waits.
    glideslope_execute_process(
        COMMAND "${CMAKE_COMMAND}" -DLOCK=${WORK}/c.lock -DREADY=${WORK}/c.ready
                -DCHILD=${WORK}/c2 -DGATE=${_gate} -P "${_hung}")
    message(FATAL_ERROR "the hung program ended by itself")
endif()

message(STATUS "on CMake ${CMAKE_VERSION}")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(LOCK "${_gate}" GUARD PROCESS TIMEOUT 0 RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "could not take the gate ${_gate}: ${_rc}")
endif()

# Every lock free at once, or which holders are still running.
function(all_gone _case)
    set(_left "")
    set(_count 0)
    foreach(_name IN LISTS ARGN)
        if(NOT EXISTS "${WORK}/${_name}.ready")
            message(FATAL_ERROR "${_case}: hung program ${_name} never said it was ready, so "
                                "this did not test what it is for")
        endif()
        file(LOCK "${WORK}/${_name}.lock" GUARD FUNCTION TIMEOUT 0 RESULT_VARIABLE _rc)
        if(NOT _rc EQUAL 0)
            list(APPEND _left "${_name}")
        endif()
        math(EXPR _count "${_count} + 1")
    endforeach()
    list(LENGTH ARGN _of)
    if(NOT _left STREQUAL "")
        message(FATAL_ERROR "${_case}: hung programs ${_left} are still running after the call "
                            "returned (of ${_of})")
    endif()
    message(STATUS "${_case}: ${_count} of ${_of} hung programs ended")
endfunction()

# 1. Its own timeout.
glideslope_execute_process(
    COMMAND "${CMAKE_COMMAND}" -DLOCK=${WORK}/a.lock -DREADY=${WORK}/a.ready
            -DCHILD=${WORK}/a2 -DGATE=${_gate} -P "${_hung}"
    COMMAND "${CMAKE_COMMAND}" -DLOCK=${WORK}/b.lock -DREADY=${WORK}/b.ready
            -DGATE=${_gate} -P "${_hung}"
    TIMEOUT 10
    RESULT_VARIABLE _rc RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _rc STREQUAL "Process terminated due to timeout")
    message(FATAL_ERROR "the hung pipeline did not read as timed out: '${_rc}' (${_rcs})\n"
                        "${_out}${_err}")
endif()
all_gone("its own timeout" a a2 b)

# 2. The test itself ended from outside.
execute_process(
    COMMAND "${LEASH}" --seconds 10 -- "${CMAKE_COMMAND}" -DINNER=1 -DWORK=${WORK}
            -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 60)
if(NOT _rc STREQUAL "124")
    message(FATAL_ERROR "the hung script was not ended at its deadline: '${_rc}'\n${_out}${_err}")
endif()
all_gone("the test ended" c c2)
