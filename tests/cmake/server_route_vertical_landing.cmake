# server_route_vertical_landing.cmake - a copilot's route that ends in a
# vertical landing is flown to a hover over its point and landed there; at a
# weight she cannot hover at, it is refused.
#
#   cmake -DSERVER=<glideslope_server> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DSTEPS=<steps to fly> [-DLOADING=<name>]
#         [-DREFUSED=<regex>] -P server_route_vertical_landing.cmake
#
# **Built, not hoped for.** A server with one AI F-35B, over the sea east of
# Bondi at 2,000 ft heading west at 250 kt on a plan of her own (written to
# WORK) - at LOADING, or her model's own with none - given at once, as a
# player's copilot's route is (`--ai-route`), a route of one waypoint over
# Bondi and then `land_vertically` on Centennial Park, hovering 30 s:
# checked by the same checks and flown by the same code (fly_route_on) as a
# `COPILOT_ROUTE`, flown for STEPS steps as fast as they go - simulated time.
#
# **What is checked**: the server says it flies the route, landing
# vertically on CENTENNIAL_PARK; she hovers over it, and her wheels touch
# within 30 ft (9.144 m) of it, under her hover law's 6 ft/s, at least the
# route's 30 s after her hover over it began; nothing is wrecked. **With
# REFUSED**: the server says the route is refused, why matching REFUSED, and
# she flies her plan on.
#
# Without the DEM's tiles it reports itself skipped (exit 77).

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
file(MAKE_DIRECTORY "${WORK}")

set(_plan "${WORK}/f35b-off-bondi.plan")
set(_loading_line "")
if(DEFINED LOADING)
    set(_loading_line "loading ${LOADING}\n")
endif()
file(WRITE "${_plan}"
     "aircraft f35b\n${_loading_line}"
     "start -33.9000 151.3500 2000 270 250\n"
     "waypoint OUT_TO_SEA -33.9000 151.4500 2000 250\n")
set(_route "${WORK}/route-vertical-landing-on-centennial-park.txt")
file(WRITE "${_route}"
     "waypoint BONDI -33.8950 151.2700 2000 250\n"
     "land_vertically CENTENNIAL_PARK -33.8980 151.2330 30\n")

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

if(DEFINED REFUSED)
    if(NOT _out MATCHES "aircraft [0-9]+, an AI's, is refused the route: ([^\n]*)")
        message(FATAL_ERROR "the server did not refuse the route:\n${_out}")
    endif()
    set(_why "${CMAKE_MATCH_1}")
    if(NOT _why MATCHES "${REFUSED}")
        message(FATAL_ERROR "the route was refused for another reason than '${REFUSED}': "
                            "${_why}")
    endif()
    if(_out MATCHES "hovers over CENTENNIAL_PARK|landed vertically")
        message(FATAL_ERROR "the route was refused and still flown:\n${_out}")
    endif()
    message(STATUS "refused: ${_why}")
    return()
endif()

if(NOT _out MATCHES "aircraft [0-9]+, an AI's, flies the route of 1: BONDI, landing vertically on CENTENNIAL_PARK")
    message(FATAL_ERROR "the server did not fly the route to its vertical landing:\n${_out}")
endif()
if(_out MATCHES "is a wreck|wrecked")
    message(FATAL_ERROR "the aircraft was wrecked:\n${_out}")
endif()
if(NOT _out MATCHES "aircraft ([0-9]+), [^\n]*, hovers over CENTENNIAL_PARK, ([0-9.]+) m from it")
    message(FATAL_ERROR "she never hovered over CENTENNIAL_PARK:\n${_out}")
endif()
set(_n "${CMAKE_MATCH_1}")
if(NOT _out MATCHES "aircraft ${_n}, [^\n]*, landed vertically on CENTENNIAL_PARK, ([0-9.]+) m from it, at ([-0-9.]+) ft/s, ([0-9.]+) s after her hover over it began")
    message(FATAL_ERROR "she was never landed vertically on CENTENNIAL_PARK:\n${_out}")
endif()
set(_from_m "${CMAKE_MATCH_1}")
set(_sink "${CMAKE_MATCH_2}")
set(_hovered "${CMAKE_MATCH_3}")
if(_from_m GREATER 9.144 OR _sink GREATER_EQUAL 6.0 OR _hovered LESS 30)
    message(FATAL_ERROR "the vertical landing was outside its limits: ${_from_m} m from the "
                        "point, at ${_sink} ft/s, ${_hovered} s after her hover over it began "
                        "(30 asked):\n${_out}")
endif()
message(STATUS "flown and landed vertically on CENTENNIAL_PARK, ${_from_m} m from it, at "
               "${_sink} ft/s, ${_hovered} s after her hover over it began")
