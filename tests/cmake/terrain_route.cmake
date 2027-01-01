# terrain_route.cmake - an eye flown from Sydney to Melbourne sees terrain the
# whole way, and what it holds stays under its bounds.
#
#   cmake -DPROGRAM=<glideslope> -DDRIVER=<driver> -DWORK=<dir> -DCACHE=<downloads dir>
#         -P terrain_route.cmake
#
# Flies the terrain screen's eye headless, 320x240, from over Sydney's airport
# to over Melbourne's along the great circle, 705 km at 10,000 m, ROUTE_STEP_M
# metres a frame, looking at the ground 30 km ahead (`--route`), with the open
# imagery off: what is asked is whether terrain is drawn, not its colour. The
# client says, at the end, how many places it flew through, the level of the
# tile drawn where it looked at each, how many frames it waited for one, and
# the most its tiles and the whole process held.
#
# **Every place, counted.** The eye moves on from a place only once a tile is
# drawn where it looks - where the middle of its view meets the ground, 30 km
# ahead - so the places flown through must be the places the route asks - its
# length over the step, and the last at its end. A place with none for 600 s
# is given up, and
# fails the test: the cells around the start, which were all the terrain there
# was before, gave the route up 106.5 km out. Cesium Native's held bytes must
# stay within the bound past which it lets tiles go, gfx::terrain_cached_bytes,
# said by the client - on this route they come to 6 to 16 MB, nowhere near
# it - and the process's memory within MAX_MEMORY_MIB.
#
# **Waits on events, not a clock**: the tiles load on worker threads in the
# machine's own time, and the eye waits for them, so a slow machine flies more
# slowly and passes. How long it waited is said - the frames it waited, and
# its longest wait - not judged: this holds that the terrain is there all the
# way, not how fast it comes.
#
# The terrain is the DEM's, fetched into CACHE: without the network the test
# is skipped (exit 77) unless GLIDESLOPE_REQUIRE_NETWORK is set.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(NOT DEFINED ROUTE_STEP_M)
    set(ROUTE_STEP_M 500)
endif()
if(NOT DEFINED MAX_MEMORY_MIB)
    set(MAX_MEMORY_MIB 2048)
endif()
file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")

glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}" --size 320x240
                        --screen terrain --at "-33.9461,151.1772,10000"
                        --route "-37.6690,144.8410,10000" --route-step ${ROUTE_STEP_M}
                        --imagery off
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "without its terrain")
glideslope_judge_leaks("${_err}")

if(_err MATCHES "glideslope: the route is given up [^\n]*")
    message(FATAL_ERROR "${CMAKE_MATCH_0}\n${_out}")
endif()
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "glideslope exited ${_rc}\n${_out}${_err}")
endif()
# Read in two: CMake keeps nine groups of a match at most.
if(NOT _out MATCHES "glideslope: the route from [^\n]*, ([0-9.]+) km, flown through ([0-9]+) places ([0-9]+) m apart \\(([0-9]+) asked\\), terrain drawn where the eye looks at each; ([0-9]+) frames drawn, ([0-9]+) of them waiting for it or for buildings, the longest wait ([0-9.]+) s, ([0-9.]+) km on;")
    message(FATAL_ERROR "the client did not say what it drew along the route:\n${_out}${_err}")
endif()
set(_km "${CMAKE_MATCH_1}")
set(_places "${CMAKE_MATCH_2}")
set(_asked "${CMAKE_MATCH_4}")
set(_frames "${CMAKE_MATCH_5}")
set(_waited "${CMAKE_MATCH_6}")
set(_longest "${CMAKE_MATCH_7}")
set(_longest_at "${CMAKE_MATCH_8}")
if(NOT _out MATCHES "km on; there ([^;]*); the tiles held ([0-9]+) bytes at most \\(let go past ([0-9]+)\\), ([0-9]+) tiles let go; the process held (-?[0-9]+) bytes at most")
    message(FATAL_ERROR "the client did not say what it held along the route:\n${_out}${_err}")
endif()
set(_levels "${CMAKE_MATCH_1}")
set(_bytes "${CMAKE_MATCH_2}")
set(_bound "${CMAKE_MATCH_3}")
set(_let_go "${CMAKE_MATCH_4}")
set(_memory "${CMAKE_MATCH_5}")
string(REGEX MATCH "glideslope: the route from [^\n]*" _said "${_out}")
message(STATUS "${_said}")

# Coverage, not a check of its own: the eye moves on only once terrain is
# drawn where it looks, so a run that ends has flown them all, and the one
# failure is the give-up above. Said, so that a route cut short is not taken
# for whole.
if(NOT _places EQUAL _asked)
    message(FATAL_ERROR "${_places} places were flown through of the ${_asked} the route asks")
endif()
if(_bytes GREATER _bound)
    message(FATAL_ERROR "the tiles held ${_bytes} bytes, past their bound of ${_bound}")
endif()
if(_memory LESS 0)
    message(FATAL_ERROR "the memory held could not be read")
endif()
math(EXPR _memory_mib "${_memory} / 1048576")
if(_memory_mib GREATER MAX_MEMORY_MIB)
    message(FATAL_ERROR "the process held ${_memory_mib} MiB, past ${MAX_MEMORY_MIB} MiB")
endif()
message(STATUS "${_places} of ${_asked} places over ${_km} km with terrain where the eye looked "
               "(${_levels}), ${_waited} of ${_frames} frames waiting for it or for buildings, the longest "
               "${_longest} s at ${_longest_at} km; the tiles held ${_bytes} bytes of "
               "${_bound}, the process ${_memory_mib} MiB of ${MAX_MEMORY_MIB}")
