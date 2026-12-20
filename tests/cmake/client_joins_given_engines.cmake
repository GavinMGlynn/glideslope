# client_joins_given_engines.cmake - the client with the window, joining in
# an aircraft whose engines and flight controls it is given, begins her on
# them and flies on from them to the word that begins her in its frame loop.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -DFROM_M=<metres>
#         -P client_joins_given_engines.cmake
#
# **Built, not hoped for.** The server starts its player on final at YSSY
# 16R (`--players-on-final`): a Learjet 35A, a person's, so that the server
# says her engines and flight controls as it gives her (`GIVEN_STATE`, with
# their own motion and step). The window's frame loop begins her on the
# first word it hears, a flight's building after that step (440 to 480
# steps in debug): the giving is always a word before the one she is begun
# on. Through a relay of 100 ms each way.
#
# **Covered: a Learjet 35A on final, and nothing else.** Final is the start
# at which the server gives her a person's state at once, steady and
# trimmed, with a pinned approach. **Not covered**: propeller aircraft, whose
# engines move more over a flight's building (governor and manifold
# settling), and any other start.
#
# **Not tested**: either way she is begun on the word instead - flown on to
# it more than 0.1 m from it (the server flew her otherwise: other levers,
# air, ground or an input), or her given state after the word or more than
# a join may owe before it (sim::most_owed_at_a_join, 1,920 steps). No scene
# asserts either's message; every lesson join, 2,956 steps or more on, takes
# the second (client_every_lesson.cmake). This one asserts neither is said.
#
# **What must hold**: the client says she was begun on her given state,
# more than nought steps before the word, and flown on to it on her held
# levers within FROM_M of that word's motion: the server flew the same steps
# on the same levers, so what is left is what she was not given. Her first
# correction after joining is said, not bounded. Today's code began her on
# the word's motion with the engines and flight controls of the step given,
# a flight's building old, and says nothing of being begun on them (red);
# flown on from the given motion without her engines and flight controls
# she was further than FROM_M (docs/status/
# 2026-12-20-the-window-begun-again-keeps-the-engines-of-the-word-she-joined-on.md).
#
# One AI aircraft flies beside her (`--ai 1`), as client_join_levers_late.cmake
# says why.
#
# It needs a GPU driver, and the DEM's tiles for the server; without either
# it reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

foreach(_v SERVER CLIENT DATA WORK PORT DRIVER IMPAIR FROM_M)
    if(NOT DEFINED ${_v})
        message(FATAL_ERROR "client_joins_given_engines.cmake needs -D${_v}")
    endif()
endforeach()
if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/joins_given_engines.sqlite")
set(_shot "${WORK}/joins_given_engines.bmp")
set(_ready "${WORK}/flying")
file(REMOVE "${_store}" "${_shot}" "${_ready}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
            --players-on-final YSSY/16R
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
execute_process(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
            --players-on-final YSSY/16R
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 900
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft learjet35a --shot "${_shot}" --shot-at 600 --view cockpit
            --connect-wait 120 --after-ready "${_ready}"
            --server 127.0.0.1 ${_relay} --server-key ${_key}
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
list(GET _rcs -1 _rc)

if(_err MATCHES "glideslope: no GPU device")
    glideslope_cannot_draw("${_err}")
endif()
if(NOT EXISTS "${_shot}")
    message(FATAL_ERROR "the client drew nothing:\n${_err}\n${_out}")
endif()
glideslope_judge_leaks("${_err}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_rc}:\n${_out}\n${_err}")
endif()
if(NOT _out MATCHES "glideslope: the server gave this client aircraft ([0-9]+), the learjet35a\n")
    message(FATAL_ERROR "the client was not given a Learjet:\n${_out}\n${_err}")
endif()
if(_out MATCHES "could not say aircraft [0-9]+'s engines and flight controls")
    message(FATAL_ERROR "the server could not say her engines and flight controls: the "
                        "situation was not built\n${_out}")
endif()

# **Begun on her given state, and flown on from it to the word**: within
# FROM_M of that word's motion, the server having flown the same steps on
# the same levers.
if(NOT _out MATCHES "glideslope: joined: begun on her given state at ([0-9.]+) s, ([0-9]+) steps before that word, and flown on to it on her held levers: ([0-9.]+) m from it
")
    message(FATAL_ERROR "the client did not begin her on her given state:
${_out}")
endif()
set(_before "${CMAKE_MATCH_2}")
set(_from_m "${CMAKE_MATCH_3}")
message(STATUS "begun on her given state ${_before} steps before the word she was begun on, "
               "flown on to it ${_from_m} m from it, the bound ${FROM_M} m")
if(_before EQUAL 0)
    message(FATAL_ERROR "her given state was at the word she was begun on: the test tests "
                        "nothing
${_out}")
endif()
if(_out MATCHES "glideslope: joined: not the server's flight"
   OR _out MATCHES "glideslope: joined: her given state -?[0-9]+ steps before the word")
    message(FATAL_ERROR "she was begun on the word, not flown on from her given state:\n${_out}")
endif()
if(_from_m GREATER FROM_M)
    message(FATAL_ERROR "flown on from her given state she was ${_from_m} m from the word, the "
                        "bound ${FROM_M} m:
${_out}")
endif()

# **Her first correction after joining, said** and held to no bound: it is
# placed while her clocks' difference is learnt, and a step misplaced is a
# step's flight, 0.6 m on final (the plan item names it).
if(NOT _out MATCHES "glideslope: the first correction after joining: ([0-9.]+) m(, snapped)?
")
    message(FATAL_ERROR "the client did not say its first correction after joining:
${_out}")
endif()
message(STATUS "the first correction after joining ${CMAKE_MATCH_1} m${CMAKE_MATCH_2}")
