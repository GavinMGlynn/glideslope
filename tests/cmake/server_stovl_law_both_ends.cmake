# server_stovl_law_both_ends.cmake - a player's F-35B at a named loading,
# her STOVL selector flown through a real server: at every word the client
# puts its prediction right from, a STOVL law flew her on both ends or on
# neither.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DLOADING=<her loading's name>
#         -DFIGURES=<assets/figures/f35b.xml> -P server_stovl_law_both_ends.cmake
#
# **Built, as server_stovl_landing.cmake builds it**: a server with one AI,
# the player started at 2,200 ft over Sydney heading west; the command-line
# client joins asking for the F-35B at `LOADING` and predicts her through a
# relay holding every datagram 100 ms each way. Its pilot (`--stovl-land`)
# flies the power the server holds her on, then selects STOVL mode once its
# prediction has settled and holds the stick full forward: so each run has
# words from before a law flies her and after one does. Light enough to
# hover (combat, vertical_landing) she is converted and let down; heavier
# (full, short_takeoff) she is held wing-borne. The client stays until 1,500
# updates are compared (`--until-compared`), and the server until it has
# gone.
#
# **What must hold**: at every word put right from, the server's word says a
# law flies her (its height asked, net::stovl_height_asked) exactly when the
# prediction held one at the step the word was placed at, as it had flown it
# (sim::Prediction::Correction::law_held_here) - none on one end alone; every
# word put right from placed on a step held there, so that the count is every
# word's and not a sample; and words of both kinds, a law and none, among
# them. Her model's own loading, which a server gives a player who asks for
# none, is held to the same in server_stovl_landing.cmake; with these four
# that is every loading she has. **`LOADING` must be one of her figures'
# loadings**: tests/CMakeLists.txt makes one test of this for each it reads
# there, so a loading added is a test added.
#
# It needs the DEM's tiles, so without the network it reports itself skipped
# (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

file(READ "${FIGURES}" _figures)
string(REGEX MATCHALL "<loading name=\"[a-z_]+\"" _named "${_figures}")
set(_loadings "")
foreach(_l IN LISTS _named)
    string(REGEX REPLACE "<loading name=\"([a-z_]+)\"" "\\1" _l "${_l}")
    list(APPEND _loadings "${_l}")
endforeach()
if(NOT LOADING IN_LIST _loadings)
    message(FATAL_ERROR "${LOADING} is not one of her figures' loadings: ${_loadings}")
endif()

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/law.sqlite")
set(_heard "${WORK}/heard.txt")
set(_plan "${WORK}/law.plan")
file(REMOVE "${_store}" "${_heard}")
file(WRITE "${_plan}" "aircraft c172p\n"
                      "start -33.9461 151.1772 200 270 100\n"
                      "waypoint NORTH -33.5000 151.1772 1500 100\n")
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

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
glideslope_execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 900 --after 1
            --aircraft f35b --loading ${LOADING} --predict --stovl-land
            --until-compared 1500 --heard "${_heard}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 1000 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --plan "${_plan}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0
            --loss 0 --seed 1 --until-input-ends --seconds 1000
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
if(NOT _rcs STREQUAL "0;0;0")
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
endif()
if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
    message(FATAL_ERROR "an aircraft was a wreck:\n${_out}\n${_err}")
endif()
file(READ "${_heard}" _said)
if(NOT _said MATCHES "stovl: selected with input ([0-9]+), its prediction settled")
    message(FATAL_ERROR "the client never selected STOVL mode, its prediction settled:\n${_said}")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/stovl_law_by_step_check.cmake)
stovl_law_by_step_check("${_said}" 1000 "at her ${LOADING} loading")
