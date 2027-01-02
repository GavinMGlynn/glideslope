# server_lesson_flood.cmake - a client asking for eight lessons at once has
# the places of two looked for, and the other six refused.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -P server_lesson_flood.cmake
#
# **Why.** Where a lesson is taught is found on a thread of its own, one find
# at a time, and one dropped for another is found all the same. Nothing
# bounded them until 2027-01-02: a client asking eight times a second, where
# the tiles are slow, piled up threads for as long as it asked. Eight at
# once is what a session may ask (`session_requests_per_second`, src/net/budget.hpp).
#
# **The situation is built**, not hoped for: the server finds nowhere until it
# ends (`--test-hold-lesson-places`), so none of the eight asks can be
# answered before the last is heard, however fast the machine.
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
set(_store "${WORK}/flood.sqlite")
set(_ready "${WORK}/ready.txt")
file(REMOVE "${_store}" "${_ready}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 0 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

glideslope_run_programs(
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 120 --after-ready "${_ready}"
            --aircraft c172p --ask-lesson-at 1 light-aircraft-turns --ask-lesson-times 8
    COMMAND "${SERVER}" --port ${PORT} --seconds 200 --until-empty --ai 0 --headless
            --players 1 --data "${DATA}" --timeout 30 --store "${_store}"
            --ready-file "${_ready}" --test-hold-lesson-places
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")

string(REGEX MATCHALL "lesson light-aircraft-turns asked at step" _looked "${_out}")
string(REGEX MATCHALL "lesson light-aircraft-turns refused: where her last lessons are taught is still being found"
       _refused "${_out}")
list(LENGTH _looked _looked)
list(LENGTH _refused _refused)
message(STATUS "of 8 asks, ${_looked} places looked for and ${_refused} refused")
if(NOT _looked EQUAL 2 OR NOT _refused EQUAL 6)
    message(FATAL_ERROR "of 8 asks, ${_looked} had their places looked for and ${_refused} "
                        "were refused, not 2 and 6:\n${_out}\n${_err}")
endif()
list(GET _rcs 0 _client_rc)
list(GET _rcs 1 _server_rc)
if(NOT _client_rc EQUAL 0 OR NOT _server_rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_client_rc} and the server ${_server_rc}:\n"
                        "${_out}\n${_err}")
endif()
