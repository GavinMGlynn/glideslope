# terrain_route_flown.cmake - an eye flown from Sydney to Melbourne without
# waiting has terrain where it looks the whole way, and its tiles are let go
# under their bound.
#
#   cmake -DPROGRAM=<glideslope> -DDRIVER=<driver> -DWORK=<dir> -DCACHE=<downloads dir>
#         [-DSPEED=M/S] [-DCACHE_MIB=MIB] -P terrain_route_flown.cmake
#
# The route of terrain_route.cmake - over Sydney's airport to over
# Melbourne's, 705 km at 10,000 m, 320x240, imagery off - but flown at SPEED
# metres a second of the clock, 2,500 (ten times an airliner's) unless given,
# without waiting for anything (`--route-speed`): the eye moves on from its
# first terrain whatever is drawn. The client says how many frames had a tile
# drawn where the middle of its view meets the ground, 30 km ahead, the
# kilometres flown with none, and the longest stretch of them.
#
# **The whole way, every frame**: none flown without terrain where the eye
# looks, and every frame with it. Red at 100,000 m/s (below).
#
# **The bound reached and held**: the tiles are let go past CACHE_MIB, 32
# unless given - an eighth of the default bound, which this route does not
# reach (87 MB at most here) - and the test holds that tiles were let go and
# that what they held stayed under the bound. Cesium Native keeps the view's
# own tiles whatever they come to; at this size they come to less.
#
# **A clock, not events**: how fast tiles arrive is the claim, so it is
# measured against the wall clock, and CI runs it in its release presets
# alone (LABELS timing, tests/CMakeLists.txt says why).
cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")
if(NOT DEFINED SPEED)
    set(SPEED 2500)
endif()
if(NOT DEFINED CACHE_MIB)
    set(CACHE_MIB 32)
endif()
file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")
glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}" --size 320x240
                        --screen terrain --at "-33.9461,151.1772,10000"
                        --route "-37.6690,144.8410,10000" --route-speed ${SPEED}
                        --terrain-cache-mib ${CACHE_MIB} --imagery off
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "without its terrain")
glideslope_judge_leaks("${_err}")
if(_err MATCHES "glideslope: the route is given up [^\n]*")
    message(FATAL_ERROR "${CMAKE_MATCH_0}\n${_out}")
endif()
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "glideslope exited ${_rc}\n${_out}${_err}")
endif()
if(NOT _out MATCHES "glideslope: the route from [^\n]*, ([0-9.]+) km, flown at ([0-9.]+) m/s without waiting, from its first terrain ([0-9.]+) s on: terrain drawn where the eye looks on ([0-9]+) of ([0-9]+) frames; ([0-9.]+) km of the way without it, the longest stretch ([0-9.]+) km, ending ([0-9.]+) km on;")
    message(FATAL_ERROR "the client did not say what it drew along the route:\n${_out}${_err}")
endif()
set(_km "${CMAKE_MATCH_1}")
set(_seen "${CMAKE_MATCH_4}")
set(_frames "${CMAKE_MATCH_5}")
set(_unseen_km "${CMAKE_MATCH_6}")
set(_longest_km "${CMAKE_MATCH_7}")
set(_longest_at "${CMAKE_MATCH_8}")
# CMake keeps nine groups of a match: what was held is a match of its own.
if(NOT _out MATCHES "km on; there ([^;]*); the tiles held ([0-9]+) bytes at most \\(let go past ([0-9]+)\\), ([0-9]+) tiles let go;")
    message(FATAL_ERROR "the client did not say what it held along the route:\n${_out}${_err}")
endif()
set(_levels "${CMAKE_MATCH_1}")
set(_bytes "${CMAKE_MATCH_2}")
set(_bound "${CMAKE_MATCH_3}")
set(_let_go "${CMAKE_MATCH_4}")
string(REGEX MATCH "glideslope: the route from [^\n]*" _said "${_out}")
message(STATUS "${_said}")
math(EXPR _asked_bound "${CACHE_MIB} * 1048576")
if(NOT _bound EQUAL _asked_bound)
    message(FATAL_ERROR "the tiles were let go past ${_bound} bytes, not the ${_asked_bound} asked")
endif()
if(_frames LESS 1)
    message(FATAL_ERROR "no frame was flown")
endif()
if(NOT _seen EQUAL _frames OR NOT _unseen_km STREQUAL "0.0")
    message(FATAL_ERROR "terrain was drawn where the eye looked on ${_seen} of ${_frames} "
                        "frames: ${_unseen_km} km of ${_km} without it, the longest stretch "
                        "${_longest_km} km, ending ${_longest_at} km on")
endif()
if(_let_go LESS 1)
    message(FATAL_ERROR "no tile was let go: the bound of ${_bound} bytes was never reached "
                        "(the tiles held ${_bytes} at most)")
endif()
if(_bytes GREATER _bound)
    message(FATAL_ERROR "the tiles held ${_bytes} bytes, past their bound of ${_bound}")
endif()
message(STATUS "${_seen} of ${_frames} frames over ${_km} km at ${SPEED} m/s with terrain "
               "where the eye looked (${_levels}); ${_let_go} tiles let go, ${_bytes} bytes "
               "held at most of ${_bound}")
