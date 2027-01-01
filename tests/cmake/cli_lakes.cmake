# cli_lakes.cmake - `glideslope_cli lakes` counts real lakes by the server's
# own rule (sim::water_lane, sim::lake_places).
#
#   cmake -DPROGRAM=<glideslope_cli> -DWORK=<dir> -DCACHE=<downloads dir> -P cli_lakes.cmake
#
# Three lines: Brienz, a narrow lake between mountains, where every place is
# refused for the ground past the ends of every lane; Annecy, where some are
# refused and some taught; and a place on dry land between them, which must be
# named, leave the others counted, and fail the run. Each lake's places must
# be its taught and its refused. The DEM's ranges come from the network into
# CACHE: without it the test is skipped unless GLIDESLOPE_REQUIRE_NETWORK is set.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/lakes.txt" "# region name latitude longitude
alps brienz 46.73 7.97
alps dry-land 46.90 7.90
alps annecy 45.86 6.17
low-country michigan 43.00 -87.00
")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
glideslope_execute_process(COMMAND "${PROGRAM}" lakes "${WORK}/lakes.txt" alps
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 840)
message(STATUS "${_out}${_err}")
# Asked first: the place on land is named before a later lake's download fails.
glideslope_skip_when_not_downloaded("${_rc}" "${_err}")
if(NOT _err MATCHES "dry-land is not on water")
    message(FATAL_ERROR "the place on dry land was not named:\n${_out}\n${_err}")
endif()
if(NOT _rc EQUAL 1)
    message(FATAL_ERROR "with a place on dry land the run ended ${_rc}, not 1")
endif()
if(_out MATCHES "michigan")
    message(FATAL_ERROR "a lake outside the region asked for was counted:\n${_out}")
endif()
foreach(_lake brienz annecy)
    if(NOT _out MATCHES "alps ${_lake} +([0-9]+) places, +([0-9]+) taught; refused +([0-9]+) \\([0-9]+%\\): ([0-9]+) too short of water, ([0-9]+) with ground past the ends")
        message(FATAL_ERROR "${_lake} was not counted:\n${_out}")
    endif()
    set(_places "${CMAKE_MATCH_1}")
    set(_taught "${CMAKE_MATCH_2}")
    set(_refused "${CMAKE_MATCH_3}")
    math(EXPR _why "${CMAKE_MATCH_4} + ${CMAKE_MATCH_5}")
    math(EXPR _sum "${_taught} + ${_refused}")
    if(NOT _sum EQUAL _places OR NOT _why EQUAL _refused OR _places LESS 15)
        message(FATAL_ERROR "${_lake}'s ${_places} places are not its ${_taught} taught and "
                            "${_refused} refused, ${_why} of them with a reason")
    endif()
    if(_lake STREQUAL "brienz" AND NOT _taught EQUAL 0)
        message(FATAL_ERROR "she would be taught at ${_taught} places on Brienz, among mountains")
    endif()
    if(_lake STREQUAL "annecy" AND (_taught EQUAL 0 OR _refused EQUAL 0))
        message(FATAL_ERROR "Annecy has ${_taught} taught and ${_refused} refused, not some of each")
    endif()
endforeach()
