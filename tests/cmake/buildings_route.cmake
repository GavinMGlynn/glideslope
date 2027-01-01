# buildings_route.cmake - an eye flown low across a city keeps its memory level
# as the city's buildings come and go.
#
#   cmake -DPROGRAM=<glideslope> -DDRIVER=<driver> -DWORK=<dir> -DCACHE=<downloads dir>
#         -P buildings_route.cmake
#
# Flies the terrain screen's eye headless, 160x120, from Sydney's coast at
# Bondi to Penrith, 56 km at 300 m over the city and its suburbs, 400 m a
# frame, its imagery off. At every place the eye waits for its terrain and for
# every tile of buildings within range (--route), so the same tiles are had on
# any machine, however slow: some 158, 716 MB of meshes (2027-01-01).
#
# **What the buildings hold**, counted exactly: of the tiles had, all but
# those within gfx::buildings_kept_m of the eye must have been let go. At
# least 100 tiles had and 300 MB let go, or the flight did not ask the
# question; at most 45 tiles held at once, where 30 were; and no more bytes
# than MOST_HELD_MIB.
#
# **What the process holds** (platform/memory.hpp), sampled every 5 frames:
# the most over the last 16 km at most MAX_GROWTH_MIB above the most from 8 km
# to 24 km. The first 8 km are the city's centre arriving, and the C library
# keeps what the making of its meshes freed. Kept instead of let go, the
# buildings' tiles grew it by hundreds. AddressSanitizer keeps freed memory
# back, 256 MB of it by default, which would be measured as held: 8 MB here.
#
# The terrain is the DEM's and the buildings Overture's, fetched into CACHE:
# without the network the test is skipped (exit 77) unless
# GLIDESLOPE_REQUIRE_NETWORK is set.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(NOT DEFINED MAX_GROWTH_MIB)
    set(MAX_GROWTH_MIB 128)
endif()
set(MOST_HELD_MIB 256)
file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")
set(ENV{ASAN_OPTIONS} "$ENV{ASAN_OPTIONS}:quarantine_size_mb=8")

glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}" --size 160x120
                        --screen terrain --at "-33.89,151.27,300"
                        --route "-33.75,150.69,300" --route-step 400
                        --imagery off --buildings on --memory-every 5
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "without its terrain")
glideslope_judge_leaks("${_err}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "glideslope exited ${_rc}\n${_out}${_err}")
endif()
if(NOT _out MATCHES "flown through ([0-9]+) places [0-9]+ m apart \\(([0-9]+) asked\\)")
    message(FATAL_ERROR "the client did not say what it flew:\n${_out}${_err}")
endif()
if(NOT CMAKE_MATCH_1 EQUAL CMAKE_MATCH_2)
    message(FATAL_ERROR "${CMAKE_MATCH_1} places were flown through of ${CMAKE_MATCH_2}")
endif()
if(NOT _out MATCHES "glideslope: buildings along the route: ([0-9]+) tiles of ([0-9]+) bytes had, ([0-9]+) of ([0-9]+) bytes let go; ([0-9]+) tiles held at once at most, and ([0-9]+) bytes; ([0-9]+) failed \\(([0-9]+) of them downloading\\)")
    message(FATAL_ERROR "the client did not say what its buildings held:\n${_out}${_err}")
endif()
set(_said "${CMAKE_MATCH_0}")
set(_had "${CMAKE_MATCH_1}")
set(_let_go_bytes "${CMAKE_MATCH_4}")
set(_most "${CMAKE_MATCH_5}")
set(_most_bytes "${CMAKE_MATCH_6}")
set(_failed "${CMAKE_MATCH_7}")
set(_downloading "${CMAKE_MATCH_8}")
message(STATUS "${_said}")
if(_failed GREATER 0)
    if(_downloading EQUAL _failed AND "$ENV{GLIDESLOPE_REQUIRE_NETWORK}" STREQUAL "")
        message(STATUS "the buildings could not be downloaded, so this is skipped")
        cmake_language(EXIT 77)
    endif()
    message(FATAL_ERROR "${_failed} of the buildings' tiles failed, ${_downloading} downloading")
endif()
if(_had LESS 100 OR _let_go_bytes LESS 300000000)
    message(FATAL_ERROR "too few buildings came and went to ask anything of: ${_said}")
endif()
math(EXPR _most_mib "${_most_bytes} / 1048576")
if(_most GREATER 45 OR _most_mib GREATER MOST_HELD_MIB)
    message(FATAL_ERROR "the buildings held ${_most} tiles and ${_most_mib} MiB at once, past "
                        "45 and ${MOST_HELD_MIB}: they are not let go behind the eye")
endif()

# The most the process held in each 8 km: the first two judged from 8 km on,
# against the last two.
foreach(_part RANGE 6)
    set(_highest_${_part} -1)
endforeach()
string(REGEX MATCHALL "memory held -?[0-9]+, the view's terrain [0-9.]+% loaded, [0-9]+ m along" _all "${_out}")
foreach(_sample IN LISTS _all)
    string(REGEX MATCH "held (-?[0-9]+),.* ([0-9]+) m along" _ "${_sample}")
    if(CMAKE_MATCH_1 LESS 0)
        message(FATAL_ERROR "the memory held could not be read")
    endif()
    math(EXPR _mib "${CMAKE_MATCH_1} / 1048576")
    math(EXPR _part "${CMAKE_MATCH_2} / 8000")
    if(_mib GREATER _highest_${_part})
        set(_highest_${_part} ${_mib})
    endif()
endforeach()
set(_table "")
foreach(_part RANGE 6)
    if(_highest_${_part} LESS 0)
        message(FATAL_ERROR "no sample of the memory held in part ${_part} of the way")
    endif()
    math(EXPR _from "${_part} * 8")
    string(APPEND _table " ${_from} km: ${_highest_${_part}} MiB;")
endforeach()
message(STATUS "the most held in each 8 km, from:${_table}")
foreach(_pair "early;1;2" "late;5;6")
    list(GET _pair 0 _name)
    list(GET _pair 1 _a)
    list(GET _pair 2 _b)
    set(_${_name} ${_highest_${_a}})
    if(_highest_${_b} GREATER _${_name})
        set(_${_name} ${_highest_${_b}})
    endif()
endforeach()
math(EXPR _growth "${_late} - ${_early}")
if(_growth GREATER MAX_GROWTH_MIB)
    message(FATAL_ERROR "the process held ${_late} MiB over the last of the way, ${_growth} more "
                        "than the ${_early} from 8 to 24 km, past ${MAX_GROWTH_MIB}:${_table}")
endif()
message(STATUS "${_growth} MiB more over the last of the way than from 8 to 24 km, at most "
               "${MAX_GROWTH_MIB}")
