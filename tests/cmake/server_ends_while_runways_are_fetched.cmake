# server_ends_while_runways_are_fetched.cmake - a server told to stop by
# `--seconds` stops, though the world's runways, which its hand-over's model
# is to be told of, are still being fetched.
#
#   cmake -DSERVER=<glideslope_server> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPLAYBACK=<a recording> -P server_ends_while_runways_are_fetched.cmake
#
# **A source that never answers, built.** As server_runways_slow.cmake does,
# the server is given a cache of its own with everything but OurAirports'
# runways, and GLIDESLOPE_RUNWAYS_SOURCE sends their fetch to
# http://127.0.0.1:1, where nothing listens: the fetch's five tries wait
# 2 + 4 + 8 + 16 s between them, about 30 s. A server with a hand-over planner
# starts that fetch on a thread as it starts, and it runs for 3 s of real time.
# The thread's future is waited for when the server's fleet is let go, so
# unless the fetch is given up first (FetchesGivenUp) the server ends 30 s
# after it was told to - and one whose source trickled, minutes: the hand-over
# test on CI that ran out its 900 s with no output (run 47295869748) - not
# shown to be that one's cause, but a way a server could hang, found while
# placing it.
#
# **Seen**: with the fetch not given up the server ended after about 30 s; given
# up, after about 3 s. Ended within 20 s is the rule (the fetch's retries alone take 30 s).
#
# Without the DEM's tiles it reports itself skipped (exit 77), unless
# GLIDESLOPE_REQUIRE_NETWORK is set (client.cmake).

cmake_minimum_required(VERSION 3.28)

include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(_cache "${WORK}/cache")
file(REMOVE_RECURSE "${_cache}")
file(MAKE_DIRECTORY "${_cache}")
file(GLOB _entries RELATIVE "${CACHE}" "${CACHE}/*")
foreach(_entry IN LISTS _entries)
    if(NOT _entry STREQUAL "ourairports-runways.csv")
        file(CREATE_LINK "${CACHE}/${_entry}" "${_cache}/${_entry}" SYMBOLIC RESULT _linked)
        if(NOT _linked EQUAL 0)
            file(COPY "${CACHE}/${_entry}" DESTINATION "${_cache}")
        endif()
    endif()
endforeach()
set(ENV{GLIDESLOPE_CACHE} "${_cache}")
set(ENV{GLIDESLOPE_RUNWAYS_SOURCE} "http://127.0.0.1:1")

string(TIMESTAMP _began "%s")
glideslope_execute_process(
    COMMAND "${SERVER}" --data "${DATA}" --headless --port 0 --ai 1 --seconds 3
            --on-leave ai --hand-over-planner anthropic:claude-haiku-4-5-20251001
            --hand-over-playback "${PLAYBACK}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 120)
string(TIMESTAMP _ended "%s")
glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "cannot download|no network")
if(_rc STREQUAL "Process terminated due to timeout")
    message(FATAL_ERROR "the server, told to stop after 3 s, was still running after 120 s:\n"
                        "${_out}\n${_err}")
endif()
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the server stopped (exit ${_rc}):\n${_out}\n${_err}")
endif()
math(EXPR _took "${_ended} - ${_began}")
message(STATUS "the server, told to stop after 3 s, ended after ${_took} s with its runways' fetch under way")
if(_took GREATER 20)
    message(FATAL_ERROR "the server, told to stop after 3 s, took ${_took} s to end: it waited "
                        "for the runways' fetch it had started:\n${_out}\n${_err}")
endif()
