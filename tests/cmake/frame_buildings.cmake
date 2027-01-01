# frame_buildings.cmake - a shot of a city shows its buildings.
#
#   cmake -DPROGRAM=<glideslope> -DCHECK=<glideslope_buildings_check> -DDRIVER=<driver>
#         -DWORK=<dir> -DCACHE=<downloads dir> -P frame_buildings.cmake
#
# Shoots the terrain screen headless at 640x360 from 320 m over Sydney
# Harbour, north of the city's centre, looking south-south-west at Sydney
# Tower: once with the world's buildings (the default) and once with
# `--buildings off`, both without imagery. The shot with them must say it
# drew over 10,000 buildings, none of its tiles still pending when it was
# taken - it waits for them - and no roof's ear forced; and
# glideslope_buildings_check holds the two frames to each other: the
# buildings' credit on the first and not the second, and at least 5% of the
# frame above the credits covered by buildings (measured 2027-01-01: see the
# item's status file).
#
# The buildings are Overture's archive, fetched a range at a time into CACHE
# (world::BuildingArchive), the terrain the DEM's tiles there: without the
# network the test is skipped (exit 77) unless GLIDESLOPE_REQUIRE_NETWORK is
# set. A tile the shot could not fetch is counted failed, and the frame
# drawn without it; that is a download that failed, not a pass.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(_eye "-33.852,151.214,320")
set(_tower "-33.8705,151.2085,120")
file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")

set(_with "${WORK}/buildings-${DRIVER}.bmp")
set(_without "${WORK}/buildings-off-${DRIVER}.bmp")
set(_difference "${WORK}/buildings-difference-${DRIVER}.bmp")
foreach(_case with without)
    set(_shot "${_${_case}}")
    file(REMOVE "${_shot}")
    set(_buildings on)
    if(_case STREQUAL "without")
        set(_buildings off)
    endif()
    glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}"
                            --size 640x360 --screen terrain --at "${_eye}" --toward "${_tower}"
                            --imagery off --buildings ${_buildings} --shot "${_shot}"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err
                    TIMEOUT 600)
    message(STATUS "${_out}")
    glideslope_skip_when_not_downloaded("${_rc}" "${_err}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "glideslope exited ${_rc}\n${_out}\n${_err}")
    endif()
    if(NOT EXISTS "${_shot}")
        message(FATAL_ERROR "glideslope exited 0 and drew nothing\n${_out}\n${_err}")
    endif()
    glideslope_judge_leaks("${_err}")
    if(_case STREQUAL "without")
        if(_out MATCHES "buildings:")
            message(FATAL_ERROR "with --buildings off the shot still had buildings:\n${_out}")
        endif()
        continue()
    endif()
    if(NOT _out MATCHES "glideslope: buildings: ([0-9]+) tiles drawn, ([0-9]+) buildings, ([0-9]+) tiles with none, ([0-9]+) pending, ([0-9]+) failed \\(([0-9]+) of them downloading\\), ([0-9]+) ears forced")
        message(FATAL_ERROR "the shot did not say what of the buildings it drew:\n${_out}")
    endif()
    set(_tiles "${CMAKE_MATCH_1}")
    set(_count "${CMAKE_MATCH_2}")
    set(_pending "${CMAKE_MATCH_4}")
    set(_failed "${CMAKE_MATCH_5}")
    set(_downloading "${CMAKE_MATCH_6}")
    set(_forced "${CMAKE_MATCH_7}")
    if(_failed GREATER 0)
        # Skipped only when every one failed downloading: a tile that was
        # fetched and could not be read is a failure here.
        if(_downloading EQUAL _failed AND "$ENV{GLIDESLOPE_REQUIRE_NETWORK}" STREQUAL "")
            message(STATUS "the buildings could not be downloaded, so this is skipped")
            cmake_language(EXIT 77)
        endif()
        message(FATAL_ERROR "${_failed} of the buildings' tiles failed:\n${_out}")
    endif()
    if(_pending GREATER 0)
        message(FATAL_ERROR "the shot was taken with ${_pending} tiles of buildings still "
                            "pending: it waits for them\n${_out}")
    endif()
    if(_count LESS 10000)
        message(FATAL_ERROR "the shot drew ${_count} buildings in ${_tiles} tiles, where Sydney's "
                            "centre has tens of thousands:\n${_out}")
    endif()
    if(NOT _forced EQUAL 0)
        message(FATAL_ERROR "${_forced} roofs had ears forced:\n${_out}")
    endif()
endforeach()

glideslope_execute_process(COMMAND "${CHECK}" "${_with}" "${_without}" "${_difference}" 0.05
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 300)
message(STATUS "${_out}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "glideslope_buildings_check: ${_rc}\n${_out}\n${_err}")
endif()
