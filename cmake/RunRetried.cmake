# RunRetried.cmake - a command run again when it fails, a few times.
#
# **For a step that downloads**: vcpkg's bootstrap fetches its tool from
# GitHub's releases, and on 2026-11-30 and 2026-12-01 that download was
# refused three times in a day on CI ("server returned HTTP status: 618"),
# each time failing a whole job that a second try would have passed.
#
# glideslope_run_retried(<result-var> TRIES <n> PAUSE_S <s>
#                        COMMAND <cmd...> [WORKING_DIRECTORY <dir>])
# runs the command up to <n> times, pausing <s> seconds times the attempt's
# number between tries, and sets <result-var> to the last exit code (0 once
# one succeeds). Each failure is said, with its attempt.

function(glideslope_run_retried out)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "TRIES;PAUSE_S;WORKING_DIRECTORY" "COMMAND")
    if(NOT arg_TRIES OR NOT DEFINED arg_COMMAND)
        message(FATAL_ERROR "glideslope_run_retried: TRIES and COMMAND are needed")
    endif()
    if(NOT DEFINED arg_PAUSE_S)
        set(arg_PAUSE_S 0)
    endif()
    set(_dir_args)
    if(arg_WORKING_DIRECTORY)
        set(_dir_args WORKING_DIRECTORY "${arg_WORKING_DIRECTORY}")
    endif()
    set(_rc 1)
    foreach(_attempt RANGE 1 ${arg_TRIES})
        execute_process(COMMAND ${arg_COMMAND} ${_dir_args} RESULT_VARIABLE _rc)
        if(_rc EQUAL 0)
            break()
        endif()
        message(STATUS "attempt ${_attempt} of ${arg_TRIES} failed (${_rc}): ${arg_COMMAND}")
        if(_attempt LESS arg_TRIES AND arg_PAUSE_S GREATER 0)
            math(EXPR _pause "${arg_PAUSE_S} * ${_attempt}")
            execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${_pause})
        endif()
    endforeach()
    set(${out} "${_rc}" PARENT_SCOPE)
endfunction()
