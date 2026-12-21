# server_pitch_law_armed.cmake - a person's F-35B joined wing-borne through a
# real server has her pitch law armed on both ends: the server's and her
# client's prediction's.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -P server_pitch_law_armed.cmake
#
# **Built**: the command-line client joins asking for the F-35B, predicts her
# (`--predict`) and flies from what the server holds her on (`--from-held`),
# her STOVL selector never touched, so the server gives her no controller
# (frontend/server/main.cpp, a person's aircraft with none). It stays until
# it has heard her for thirty simulated seconds (`--until-held 30`), and the
# server until it has gone (`--until-empty`).
#
# **What must hold**: the server says her pitch law armed (and never
# disarmed); her client says its prediction was armed at every word it was
# put right from - the server's arming, told (sim::Aircraft::told) - over at
# least 500 words, and her law's weight 1 at the last (faded in, 3 s). Before
# 2026-12-17's fix the server armed her only through a controller, and a
# person's F-35B with none was never armed on either end: neither said.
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
set(_store "${WORK}/armed.sqlite")
set(_ready "${WORK}/ready.txt")
set(_heard "${WORK}/f35b.txt")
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
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 600 --aircraft f35b --predict
            --from-held --until-held 30 --after-ready "${_ready}" --heard "${_heard}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
            --data "${DATA}" --store "${_store}" --ready-file "${_ready}"
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
if(NOT _rcs STREQUAL "0;0")
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
endif()
if(NOT _out MATCHES "asked for f35b, and flies it\n")
    message(FATAL_ERROR "the server did not give the F-35B asked for:\n${_out}")
endif()
if(_out MATCHES "is a wreck")
    message(FATAL_ERROR "she was a wreck:\n${_out}")
endif()
# The AI's C172P has no pitch law, so every arming said is hers.
if(NOT _out MATCHES "aircraft ([0-9]+)'s pitch law armed at step ([0-9]+)\n")
    message(FATAL_ERROR "the server never armed her pitch law:\n${_out}")
endif()
message(STATUS "the server armed her pitch law at step ${CMAKE_MATCH_2}")
if(_out MATCHES "pitch law disarmed")
    message(FATAL_ERROR "the server disarmed her pitch law:\n${_out}")
endif()
file(READ "${_heard}" _said)
if(NOT _said MATCHES "pitch law: armed at ([0-9]+) of ([0-9]+) words put right from, its weight ([0-9.]+) at the last")
    message(FATAL_ERROR "her client did not say its prediction's pitch law:\n${_said}")
endif()
set(_armed ${CMAKE_MATCH_1})
set(_words ${CMAKE_MATCH_2})
set(_weight ${CMAKE_MATCH_3})
message(STATUS "her prediction armed at ${_armed} of ${_words} words, its weight ${_weight} at the last")
if(NOT _armed EQUAL _words OR _words LESS 500)
    message(FATAL_ERROR "her prediction was armed at ${_armed} of ${_words} words, not every "
                        "one of at least 500")
endif()
if(NOT _weight STREQUAL "1.000")
    message(FATAL_ERROR "her prediction's law weighed ${_weight} at the last, not 1")
endif()
