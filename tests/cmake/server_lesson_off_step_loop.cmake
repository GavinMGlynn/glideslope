# server_lesson_off_step_loop.cmake - a lesson asked for the Short S.23
# flying boat costs the server's step loop less than one step.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -P server_lesson_off_step_loop.cmake
#
# **Why.** A lesson asked was begun on the step thread: where it is taught
# found there - a flying boat's water lane reads the ground eight miles each
# way, 91 to 205 ms with its tiles cold - and the flying boat settled afloat
# there for half a minute of her flight, 3,600 steps in one: the loop stood
# 1.6 s in a debug build, every other aircraft with it.
#
# **The situation is built.** A server with one player and one AI; the
# player joins in the S.23, over the water off Sydney where the server starts
# its players, and asks for the seaplane take-off lesson two seconds in
# (`glideslope_cli connect --ask-lesson-at`), leaving once told it is
# demonstrated - after her settling afloat, told as settling first. The
# server runs until its client has gone (`--until-empty`).
#
# **What must hold**: the server says what the asking cost its step loop,
# and what the beginning did, each under one step's time, 1/120 s - and,
# what does not depend on the machine's clock, that it flew steps while the
# lesson's place was found, and that the lesson was settling, then
# demonstrated. A cold find is the case: the server is new, and its finder's
# ground has read no tile.
#
# It needs the DEM's tiles, so without the network it reports itself skipped
# (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/lesson.sqlite")
set(_ready "${WORK}/ready.txt")
set(_heard "${WORK}/heard.txt")
file(REMOVE "${_store}" "${_ready}" "${_heard}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 600 --after-ready "${_ready}"
            --aircraft short_s23 --ask-lesson-at 2 seaplane-take-off --heard "${_heard}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
            --players 1 --data "${DATA}" --timeout 30 --store "${_store}"
            --ready-file "${_ready}" --test-pace 8
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
file(WRITE "${WORK}/server.txt" "${_out}")
if(EXISTS "${_heard}")
    file(READ "${_heard}" _said)
else()
    set(_said "")
endif()

if(NOT _out MATCHES "lesson seaplane-take-off asked at step")
    message(FATAL_ERROR "the server was asked no lesson:\n${_out}\n${_err}\n${_said}")
endif()
# **Every cost said, under a step**: one step is 8.333 ms.
string(REGEX MATCHALL "lesson seaplane-take-off: its [a-z]+ cost the step loop [0-9.]+ ms"
       _costs "${_out}")
list(LENGTH _costs _costs_n)
if(NOT _costs_n EQUAL 2)
    message(FATAL_ERROR "the server said ${_costs_n} costs of the lesson, not its asking's "
                        "and its beginning's:\n${_out}")
endif()
foreach(_cost IN LISTS _costs)
    string(REGEX MATCH "its ([a-z]+) cost the step loop ([0-9]+)\\.([0-9]+) ms" _ "${_cost}")
    set(_what "${CMAKE_MATCH_1}")
    set(_whole "${CMAKE_MATCH_2}")
    if(_whole GREATER_EQUAL 9 OR (_whole EQUAL 8 AND CMAKE_MATCH_3 GREATER_EQUAL 334))
        message(FATAL_ERROR "the lesson's ${_what} cost the step loop more than a step "
                            "(8.333 ms): ${_cost}\n${_out}")
    endif()
    message(STATUS "${_cost}")
endforeach()
# **Steps flown while it was found**, whatever the machine's clock says.
if(NOT _out MATCHES "lesson seaplane-take-off: where it is taught found off the step loop in ([0-9.]+) s, ([0-9]+) steps flown meanwhile\n")
    message(FATAL_ERROR "the server did not say it found where the lesson is taught off its "
                        "step loop:\n${_out}")
endif()
message(STATUS "found in ${CMAKE_MATCH_1} s, ${CMAKE_MATCH_2} steps flown meanwhile")
if(CMAKE_MATCH_2 LESS 1)
    message(FATAL_ERROR "no step was flown while the lesson's place was found:\n${_out}")
endif()
if(NOT _out MATCHES "aircraft [0-9]+ is taught seaplane-take-off at water [0-9]+")
    message(FATAL_ERROR "the S.23 was not taught on water:\n${_out}")
endif()
# **Settling afloat, then demonstrated**, as her client was told.
if(NOT _said MATCHES "lesson seaplane-take-off: settling\n(.*\n)?.*lesson seaplane-take-off: demonstrating")
    message(FATAL_ERROR "her client was not told her settling, then the demonstration:\n"
                        "${_said}\n${_out}")
endif()
list(GET _rcs 0 _client_rc)
list(GET _rcs 1 _server_rc)
if(NOT _client_rc EQUAL 0 OR NOT _server_rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_client_rc} and the server ${_server_rc}:\n"
                        "${_out}\n${_err}\n${_said}")
endif()
