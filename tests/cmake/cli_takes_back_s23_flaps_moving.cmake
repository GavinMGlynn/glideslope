# cli_takes_back_s23_flaps_moving.cmake - glideslope_cli, taking back a
# Short S.23 the AI flew while her flaps were moving, begins its prediction
# with them where the server's are.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -P cli_takes_back_s23_flaps_moving.cmake
#
# **Built, not hoped for.** The S.23's flaps are wound by a motor, a minute
# end to end. The command-line client joins her as the window client does
# (`--predict --from-held`), her flaps up, through a relay holding every
# datagram 100 ms each way. A second in it puts her flap lever full down
# (`--flap-lever-at 1 1`, the player's own hand), three seconds in hands her
# to the AI (`--hand-over-at 3`), which holds what she is doing, the lever
# with it, and eight seconds in takes her back (`--take-back-at 8`): her
# motor is winding her flaps out the whole time, and they are an eighth of
# the way out when she is taken back. (The server runs one AI aircraft
# besides: run with none, it flew no step in ten minutes.) Taken back, the
# client asks her levers again (`WATCH` of its own) and begins its
# prediction from the update that says them. It says (`--heard`) where its newest prediction began her
# flaps, where the server said they were and her lever, and the session's
# clock at the update it began from and at the one that told her levers.
#
# **What must hold**: the server handed her over and back; the flaps the
# server told were moving - out of the up stop by more than 0.005 and short
# of the lever by more than 0.01, so that a client that kept its own, or
# began them up or at the lever, would be told otherwise; the prediction
# began from the update that told them; and began her flaps within a
# thousandth of them. Seen red with the client not asking her levers again
# at the take-back: her levers told by the update at 4.600 s, at joining,
# her prediction begun from the one at 12.367 s, and her flaps begun at
# 0.0000, up, as told at joining.
#
# **On the session's clock and its events**: the client stays until it has
# heard its own aircraft for twenty simulated seconds (`--until-held 20`),
# the server until its client has gone (`--until-empty`), and the relay
# until the server has (`--until-input-ends`).
#
# It needs the DEM's tiles, so without the network it reports itself skipped
# (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/flaps_moving.sqlite")
file(REMOVE "${_store}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")
execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(_heard "${WORK}/heard.txt")
file(REMOVE "${_heard}")
execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 600 --after 1
            --aircraft short_s23 --predict --from-held --flap-lever-at 1 1
            --hand-over-at 3 --take-back-at 8 --until-held 20 --heard "${_heard}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0
            --loss 0 --seed 1 --until-input-ends --seconds 900
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
if(NOT _rcs STREQUAL "0;0;0")
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
endif()
if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
    message(FATAL_ERROR "the S.23 was a wreck:\n${_out}\n${_err}")
endif()
# The server's stdout reaches standard error through the relay.
if(NOT _err MATCHES "asked for short_s23, and flies it\n")
    message(FATAL_ERROR "the server did not give the S.23 asked for:\n${_err}")
endif()
string(FIND "${_err}" "handed to the AI\n" _to_ai)
string(FIND "${_err}" "handed to its pilot\n" _to_pilot)
if(_to_ai LESS 0 OR _to_pilot LESS _to_ai)
    message(FATAL_ERROR "the server did not hand her to the AI and back:\n${_err}")
endif()

file(READ "${_heard}" _said)
if(NOT _said MATCHES "flaps: the prediction's begun at ([0-9])\\.([0-9][0-9][0-9][0-9]), told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever")
    message(FATAL_ERROR "the client did not say where its prediction's flaps were:\n${_said}")
endif()
# In ten-thousandths, CMake having no floating point.
math(EXPR _begun "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
math(EXPR _told "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
math(EXPR _lever "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
if(NOT _said MATCHES "flaps: the newest prediction begun from the word at ([0-9.]+) s, its levers told by the word at ([0-9.]+) s")
    message(FATAL_ERROR "the client did not say which update it began from:\n${_said}")
endif()
set(_begun_s "${CMAKE_MATCH_1}")
set(_told_s "${CMAKE_MATCH_2}")
message(STATUS "taken back, the S.23's flaps told at ${_told}/10000, her lever ${_lever}/10000, "
               "by the update at ${_told_s} s; her prediction began them at ${_begun}/10000 "
               "from the update at ${_begun_s} s")
if(NOT _begun_s STREQUAL _told_s)
    message(FATAL_ERROR "her prediction was begun from the update at ${_begun_s} s, and her "
                        "levers told by the one at ${_told_s} s:\n${_said}")
endif()
math(EXPR _short "${_lever} - ${_told}")
if(_told LESS_EQUAL 50 OR _short LESS_EQUAL 100)
    message(FATAL_ERROR "the server told her flaps at ${_told}/10000 and her lever at "
                        "${_lever}/10000: not moving, so the test tests nothing:\n${_said}")
endif()
math(EXPR _off "${_begun} - ${_told}")
if(_off LESS -10 OR _off GREATER 10)
    message(FATAL_ERROR "her prediction began her flaps at ${_begun}/10000, where the server "
                        "said ${_told}/10000:\n${_said}")
endif()
