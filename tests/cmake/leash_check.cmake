# leash_check.cmake - a test that times out leaves no program of its own
# behind (tests/cmake/leash.cmake, tests/tools/leash.cpp).
#
#   cmake -DWORK=dir -DCTEST=ctest -DORPHAN=glideslope_orphan -P leash_check.cmake
#
# with GLIDESLOPE_LEASH set. **Hung programs, built so**: each is
# leash_hung.cmake, which holds a lock of its own for as long as it lives and
# waits for ever. Seven of them, in the three ways a test's programs outlive
# it:
#
#   1. **Its own timeout**: two commands piped as a multi-process test pipes
#      its client and server, the first with a grandchild of its own, under
#      glideslope_execute_process's TIMEOUT. Plain execute_process reports
#      the timeout and leaves all three running (CMake 3.31.8 here, 3.31.6
#      on Windows; CMake's fix kills only the two it started). Once the call
#      returns, every lock must be free at once.
#   2. **ctest's timeout**: a ctest project of one test, written here, whose
#      script's glideslope_execute_process has no TIMEOUT, runs a program and
#      its grandchild; ctest ends the script at the test's TIMEOUT, and the
#      program and its grandchild must be gone within 30 s of ctest
#      returning. (ctest ends a timed-out test's whole tree itself - its
#      TIMEOUT_SIGNAL_NAME documentation says so - and with the leash's own
#      ending taken out this case stays green: it pins the situation, not the
#      leash.)
#   3. **Its parent gone without a word**, as a script killed by its PID goes
#      (CMake's own timeout since its fix, a person's kill, a crash):
#      glideslope_orphan starts a leash on a program and its grandchild and
#      exits once they are running, signalling nobody. The leash must notice
#      and end both, within 30 s - with its parent-gone handling taken out,
#      they are left.
#
# Each program says it is ready before it hangs, and a run in which one did
# not is a failure, never a pass: the situation is built, not hoped for. A
# program left behind does not stay: once this script ends and lets the gate
# go, the last of them takes it and ends, and each above it ends after it.
#
# Its own two calls are plain execute_process, the leash's exemption
# (leash_coverage.cmake): neither ctest nor the orphan may be on a leash of
# their own, or that leash would end what only the inner one's noticing
# should.

include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

set(_hung "${CMAKE_CURRENT_LIST_DIR}/leash_hung.cmake")
set(_gate "${WORK}/gate.lock")

if(DEFINED INNER)
    # Case 2's test, ended by ctest while it waits.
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

# Every lock free within _wait seconds, or which holders are still running.
function(all_gone _case _wait)
    set(_left "")
    set(_count 0)
    foreach(_name IN LISTS ARGN)
        if(NOT EXISTS "${WORK}/${_name}.ready")
            message(FATAL_ERROR "${_case}: hung program ${_name} never said it was ready, so "
                                "this did not test what it is for")
        endif()
        file(LOCK "${WORK}/${_name}.lock" GUARD FUNCTION TIMEOUT ${_wait} RESULT_VARIABLE _rc)
        if(NOT _rc EQUAL 0)
            list(APPEND _left "${_name}")
        endif()
        math(EXPR _count "${_count} + 1")
    endforeach()
    list(LENGTH ARGN _of)
    if(NOT _left STREQUAL "")
        message(FATAL_ERROR "${_case}: hung programs ${_left} are still running "
                            "${_wait} s after the call returned (of ${_of})")
    endif()
    message(STATUS "${_case}: ${_count} of ${_of} hung programs ended")
endfunction()

# 1. Its own timeout - long enough that a slow runner has its programs ready.
glideslope_execute_process(
    COMMAND "${CMAKE_COMMAND}" -DLOCK=${WORK}/a.lock -DREADY=${WORK}/a.ready
            -DCHILD=${WORK}/a2 -DGATE=${_gate} -P "${_hung}"
    COMMAND "${CMAKE_COMMAND}" -DLOCK=${WORK}/b.lock -DREADY=${WORK}/b.ready
            -DGATE=${_gate} -P "${_hung}"
    TIMEOUT 30
    RESULT_VARIABLE _rc RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _rc STREQUAL "Process terminated due to timeout")
    message(FATAL_ERROR "the hung pipeline did not read as timed out: '${_rc}' (${_rcs})\n"
                        "${_out}${_err}")
endif()
all_gone("its own timeout" 0 a a2 b)

# 2. ctest's timeout.
set(_nested "${WORK}/nested")
file(MAKE_DIRECTORY "${_nested}")
file(WRITE "${_nested}/CTestTestfile.cmake"
     "add_test(hung [==[${CMAKE_COMMAND}]==] -DINNER=1 [==[-DWORK=${WORK}]==] -P "
     "[==[${CMAKE_CURRENT_LIST_FILE}]==])\n"
     "set_tests_properties(hung PROPERTIES TIMEOUT 15 "
     "ENVIRONMENT [==[GLIDESLOPE_LEASH=$ENV{GLIDESLOPE_LEASH}]==])\n")
execute_process(
    COMMAND "${CTEST}" --test-dir "${_nested}" --output-on-failure
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 300)
if(NOT _out MATCHES "Timeout")
    message(FATAL_ERROR "ctest did not end the hung test at its timeout ('${_rc}'):\n"
                        "${_out}${_err}")
endif()
all_gone("ctest's timeout" 30 c c2)

# 3. Its parent gone without a word.
execute_process(
    COMMAND "${ORPHAN}" "${WORK}/e2.ready" -- "$ENV{GLIDESLOPE_LEASH}" --
            "${CMAKE_COMMAND}" -DLOCK=${WORK}/e.lock -DREADY=${WORK}/e.ready
            -DCHILD=${WORK}/e2 -DGATE=${_gate} -P "${_hung}"
    RESULT_VARIABLE _rc OUTPUT_FILE "${WORK}/orphan.out" ERROR_FILE "${WORK}/orphan.err"
    TIMEOUT 300)
if(NOT _rc EQUAL 0)
    file(READ "${WORK}/orphan.err" _err)
    message(FATAL_ERROR "the orphan did not leave its leash: '${_rc}'\n${_err}")
endif()
all_gone("its parent gone" 30 e e2)
