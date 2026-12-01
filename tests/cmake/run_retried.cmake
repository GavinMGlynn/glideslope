# run_retried.cmake - a failing command is run again, up to its tries.
#
# glideslope_run_retried (cmake/RunRetried.cmake), which vcpkg's bootstrap is
# run through: a command failing its first two tries succeeds on its third and
# is run no more; one that always fails is run exactly its four tries and its
# failure returned. Both are counted from a file each run of it appends to.
#
#   cmake -DSOURCE=<repo> -DWORK=<scratch dir> -P run_retried.cmake

include("${SOURCE}/cmake/RunRetried.cmake")

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(counter "${WORK}/runs.txt")
# Appends a line, then fails while there are fewer than PASS_AT lines.
file(WRITE "${WORK}/flaky.cmake" [=[
file(APPEND "${COUNTER}" "x\n")
file(STRINGS "${COUNTER}" lines)
list(LENGTH lines n)
if(n LESS PASS_AT)
    message(FATAL_ERROR "refused, run ${n}")
endif()
]=])

function(runs_of pass_at out_rc out_runs)
    file(REMOVE "${counter}")
    glideslope_run_retried(rc TRIES 4 PAUSE_S 0
        COMMAND "${CMAKE_COMMAND}" -DCOUNTER=${counter} -DPASS_AT=${pass_at}
                -P "${WORK}/flaky.cmake")
    file(STRINGS "${counter}" lines)
    list(LENGTH lines n)
    set(${out_rc} "${rc}" PARENT_SCOPE)
    set(${out_runs} "${n}" PARENT_SCOPE)
endfunction()

set(failures 0)
runs_of(3 rc runs)
if(NOT rc EQUAL 0 OR NOT runs EQUAL 3)
    message(SEND_ERROR "failing twice then passing: exit ${rc} after ${runs} runs, not 0 after 3")
endif()
runs_of(1 rc runs)
if(NOT rc EQUAL 0 OR NOT runs EQUAL 1)
    message(SEND_ERROR "passing at once: exit ${rc} after ${runs} runs, not 0 after 1")
endif()
runs_of(99 rc runs)
if(rc EQUAL 0 OR NOT runs EQUAL 4)
    message(SEND_ERROR "always failing: exit ${rc} after ${runs} runs, not a failure after 4")
endif()
message(STATUS "3 cases: fails twice then passes, passes at once, always fails")
