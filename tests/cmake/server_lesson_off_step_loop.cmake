# server_lesson_off_step_loop.cmake - a lesson asked for the Short S.23
# flying boat flies none of her steps and parses no figures file on the
# server's step loop, and is flown to its hand-over unwrecked.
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
# handed over to her. The server runs until its client has gone
# (`--until-empty`).
#
# **What must hold - counted, not timed**: the server says, of the asking
# and of the beginning, how many aircraft steps it flew on its step loop and
# how many figures files it parsed there, and both must be none - the
# settling afloat flown in the server's steps, the figures read with the
# place on a thread of its own; that it flew steps while the place was
# found; that she is taught on water; that her client was told settling,
# demonstrating and handed over, in turn; and that she was never a wreck -
# put back on the water for her own turn, her crash judge begins again
# there. **The clock as a backstop only**: each is under 100 ms, which a
# step loop flying 3,600 of her steps in one (2,989 ms on main) is not, and
# no machine's speed decides; the milliseconds are said, as figures. A cold
# find is the case: the server is new, and its finder's ground has read no
# tile.
#
# It needs the DEM's tiles, so without the network it reports itself skipped
# (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/lesson.sqlite")
set(_ready "${WORK}/ready.txt")
set(_heard "${WORK}/heard.txt")
file(REMOVE "${_store}" "${_ready}" "${_heard}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

glideslope_execute_process(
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
# **Every cost said**: its asking's and its beginning's.
string(REGEX MATCHALL "lesson seaplane-take-off: its [a-z]+ flew [0-9]+ steps and parsed [0-9]+ figures files on the step loop, in [0-9.]+ ms"
       _costs "${_out}")
list(LENGTH _costs _costs_n)
if(NOT _costs_n EQUAL 2)
    message(FATAL_ERROR "the server said ${_costs_n} costs of the lesson, not its asking's "
                        "and its beginning's:\n${_out}")
endif()
foreach(_cost IN LISTS _costs)
    string(REGEX MATCH "its ([a-z]+) flew ([0-9]+) steps and parsed ([0-9]+) figures files on the step loop, in ([0-9]+)\\.[0-9]+ ms"
           _ "${_cost}")
    set(_what "${CMAKE_MATCH_1}")
    set(_steps "${CMAKE_MATCH_2}")
    set(_parsed "${CMAKE_MATCH_3}")
    set(_ms "${CMAKE_MATCH_4}")
    message(STATUS "${_cost}")
    if(_ms GREATER_EQUAL 100)
        message(FATAL_ERROR "the lesson's ${_what} held the step loop 100 ms or more: "
                            "${_cost}\n${_out}")
    endif()
    if(NOT _steps EQUAL 0 OR NOT _parsed EQUAL 0)
        message(FATAL_ERROR "the lesson's ${_what} flew ${_steps} steps and parsed ${_parsed} "
                            "figures files on the step loop, not none: ${_cost}\n${_out}")
    endif()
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
# **Settling afloat, demonstrated, handed over**, as her client was told.
if(NOT _said MATCHES "lesson seaplane-take-off: settling\n(.*\n)?.*lesson seaplane-take-off: demonstrating(.*\n)*.*lesson seaplane-take-off: handed over")
    message(FATAL_ERROR "her client was not told her settling, the demonstration and the "
                        "hand-over in turn:\n${_said}\n${_out}")
endif()
# **Never a wreck**, put back on the water for her turn and all.
if(_out MATCHES "aircraft 0, short_s23, is a wreck[^\n]*")
    message(FATAL_ERROR "the S.23 was wrecked: ${CMAKE_MATCH_0}\n${_out}")
endif()
if(NOT _out MATCHES "lesson seaplane-take-off: handed over at")
    message(FATAL_ERROR "the server did not hand her over:\n${_out}")
endif()
list(GET _rcs 0 _client_rc)
list(GET _rcs 1 _server_rc)
if(NOT _client_rc EQUAL 0 OR NOT _server_rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_client_rc} and the server ${_server_rc}:\n"
                        "${_out}\n${_err}\n${_said}")
endif()
