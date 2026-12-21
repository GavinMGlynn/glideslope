# server_route_flyover.cmake - a copilot's route whose waypoint is marked
# `flyover` is flown over it by the server's AI; unmarked, it is flown by.
#
#   cmake -DSERVER=<glideslope_server> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DSTEPS=<steps to fly> (-DOVER=ON | -DOVER=OFF)
#         -P server_route_flyover.cmake
#
# **Built, not hoped for.** A server with one AI C172P, off Bondi at 1,500 ft
# heading for the city at 100 kt on a plan of her own (written to WORK), given
# at once, as a player's copilot's route is (`--ai-route`), a route to the
# Sydney Opera House and then to Manly - a turn there of about 100 degrees -
# with the Opera House marked `flyover` (OVER) or not. Manly is a waypoint,
# not an orbit: one an orbit follows is flown over marked or not
# (sim/navigator.cpp). Checked by the same
# checks and flown by the same code (fly_route_on) as a `COPILOT_ROUTE`, for
# STEPS steps as fast as they go: simulated time.
#
# **What is checked**: the server says it flies the route; she passes the
# Opera House, said flown over (OVER) within 100 m of it, or flown by more
# than 300 m off - the corner its turn cuts at 100 kt, which is what a mark
# lost on the way would leave; nothing is wrecked.
#
# Without the DEM's tiles it reports itself skipped (exit 77).

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
file(MAKE_DIRECTORY "${WORK}")

set(_plan "${WORK}/c172p-off-bondi.plan")
file(WRITE "${_plan}"
     "aircraft c172p\n"
     "start -33.8910 151.2850 1500 300 100\n"
     "waypoint OUT_TO_SEA -33.8910 151.3800 1500 100\n")
set(_mark "")
set(_said "by")
if(OVER)
    set(_mark " flyover")
    set(_said "over")
endif()
set(_route "${WORK}/route-over-the-opera-house.txt")
file(WRITE "${_route}"
     "waypoint OPERA_HOUSE -33.8568 151.2153 1500 100${_mark}\n"
     "waypoint MANLY -33.7969 151.2880 1500 100\n")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}" --plan "${_plan}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --ai 1 --headless --data "${DATA}" --plan "${_plan}"
            --ai-route "${_route}" --steps ${STEPS}
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the server exited ${_rc}:\n${_out}\n${_err}")
endif()
if(NOT _out MATCHES "aircraft [0-9]+, an AI's, flies the route of 2: OPERA_HOUSE MANLY")
    message(FATAL_ERROR "the server did not fly the route:\n${_out}")
endif()
if(_out MATCHES "is a wreck|wrecked")
    message(FATAL_ERROR "the aircraft was wrecked:\n${_out}")
endif()
if(NOT _out MATCHES "aircraft [0-9]+, [^\n]*, passed OPERA_HOUSE ([0-9]+) m off, flown ([a-z]+)")
    message(FATAL_ERROR "she never passed OPERA_HOUSE:\n${_out}")
endif()
set(_off "${CMAKE_MATCH_1}")
set(_how "${CMAKE_MATCH_2}")
if(NOT _how STREQUAL _said)
    message(FATAL_ERROR "OPERA_HOUSE was flown ${_how}, not ${_said}:\n${_out}")
endif()
if(OVER AND _off GREATER 100)
    message(FATAL_ERROR "OPERA_HOUSE, marked flyover, was passed ${_off} m off (within 100):\n${_out}")
endif()
if(NOT OVER AND _off LESS_EQUAL 300)
    message(FATAL_ERROR "OPERA_HOUSE, flown by, was passed only ${_off} m off (more than 300): "
                        "the turn cut no corner, so the flown-over case proves nothing:\n${_out}")
endif()
message(STATUS "OPERA_HOUSE flown ${_how}, passed ${_off} m off")
