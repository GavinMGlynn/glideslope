# leash_hung.cmake - a hung program for leash_check.cmake: it holds LOCK for
# as long as it lives, says READY, and then waits - on the program it runs
# itself (with CHILD, the same again one level down: a grandchild of the
# test, started by plain execute_process), or on GATE, which the test holds.
#
# A lock a process holds is let go when it ends, however it ends, so the test
# can tell whether each is still running without a PID or a name. And one
# left behind does not stay: once the test has ended and let GATE go, the
# last of them takes it and ends, and each above it ends after it.

file(LOCK "${LOCK}" GUARD PROCESS RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "leash_hung: could not take ${LOCK}: ${_rc}")
endif()
file(WRITE "${READY}" "")
if(DEFINED CHILD)
    execute_process(COMMAND "${CMAKE_COMMAND}" -DLOCK=${CHILD}.lock -DREADY=${CHILD}.ready
                            -DGATE=${GATE} -P "${CMAKE_CURRENT_LIST_FILE}")
else()
    file(LOCK "${GATE}" GUARD PROCESS)
endif()
