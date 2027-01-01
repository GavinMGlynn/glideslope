# client_memory.cmake - a headless client drawing ten thousand frames keeps its
# memory level.
#
#   cmake -DPROGRAM=<glideslope> -DDRIVER=<driver> -DWORK=<dir> -DCACHE=<downloads dir>
#         -P client_memory.cmake
#
# Draws the terrain screen headless, 160x120 - Sydney from 1,500 m over Botany
# Bay, looking up the harbour, with its imagery and its credits over it - until
# ten thousand frames after the view's terrain has all loaded, counted in
# frames and not in seconds, printing the memory the process holds (the
# resident set on Linux, private bytes on Windows, the physical footprint on
# macOS: platform/memory.hpp) at frame 1 and every 500th frame after; then
# shoots that frame.
#
# **Why the terrain screen, and why small.** What grew was the renderer's
# queue of frames submitted and not yet drawn, and every frame of every screen
# goes through it: a command buffer, its uniforms, and the overlay's upload.
# The flight screen put it through the same, but flying the aeroplane and
# building the HUD were most of each frame's time in the sanitized build -
# 283 s for the test there, against 69 s for this - and none of it is the
# GPU's. The frame's size is not what costs: 64x48 was no quicker than
# 320x240 by more than a tenth.
#
# **Without the world's buildings** (`--buildings off`). What this pins is
# the renderer's queue, which a building's mesh goes through as the
# terrain's does. Over Sydney's buildings the sanitized client on lavapipe
# took 619 s for the ten thousand frames against 197 s without - past the
# ten minutes a pull request's test may take - and its memory climbed 76 MiB
# from frame 4,000, of which AddressSanitizer's quarantine of freed memory
# was the most: with quarantine_size_mb=8 the range was 52 MiB (2027-01-01,
# docs/status/2027-01-01-free-buildings-for-the-default-scenery.md). The
# buildings' own tiles are let go past gfx::buildings_kept_m.
#
# **Why the frame after.** The frame shot waits for every terrain tile its
# view needs, which by itself takes the client up by hundreds of MiB, the
# first frame or the ten-thousandth alike. That is the shot, not the frames,
# so the frames sampled are those before it.
#
# **The bound.** The terrain, Cesium Native's caches and the driver's pools
# grow while the view settles in: until its terrain has all arrived, which the
# client says ("the view's terrain all loaded"), and frame 1,000 at the
# earliest. Since 2026-12-24 the frames take their tiles up as they arrive -
# before, none arrived outside the shot's wait - and the view's took until
# frame 3,000 or so here; a fixed frame would judge growth that is the
# terrain arriving on a slow machine. And a fixed last frame cut a slow one
# short: macOS's debug build, sanitized, on 2026-12-25 had not loaded the view
# by frame 10,000. So the shot is ten thousand frames after the view loaded,
# whenever that is (--shot-frames-after-terrain), and a view that never loads
# is this test's timeout. From the first sample after both on, the
# highest sample may be at most MAX_GROWTH_MIB, 64 MiB, above the lowest - the
# lowest, not the one at frame 1,000, so a sample that happened to catch a
# peak cannot hide growth after it. Without the renderer's wait on the frame
# two before (gfx/renderer.hpp), lavapipe's queue grew about 0.8 MiB a frame
# and the client died before frame 2,000. Every sample must have been read: a
# platform that will not say fails the test rather than passing it.
#
# The terrain is the DEM's, so it needs the tiles and the geoid, fetched into
# CACHE, and the imagery draped on it is EOX's, streamed: without the network,
# or with the imagery's host down - the shot is then drawn on the DEM's
# colours, and says its imagery could not be fetched, which is not the memory
# this measures - the test is skipped (exit 77) unless
# GLIDESLOPE_REQUIRE_NETWORK is set, as frame_terrain.cmake is.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(_after 10000)
set(_every 500)
set(_settled 1000)
if(NOT DEFINED MAX_GROWTH_MIB)
    set(MAX_GROWTH_MIB 64)
endif()

file(MAKE_DIRECTORY "${WORK}")
set(_shot "${WORK}/memory-${DRIVER}.bmp")
file(REMOVE "${_shot}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")

glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}" --size 160x120
                        --screen terrain --at "-33.95,151.18,1500" --toward "-33.87,151.21,0"
                        --shot-frames-after-terrain ${_after} --memory-every ${_every} --buildings off
                        --shot "${_shot}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "without their imagery")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "glideslope exited ${_rc}\n${_out}${_err}")
endif()
glideslope_skip_when_imagery_not_fetched("${_err}")
glideslope_judge_leaks("${_err}")

# Settled from the frame the view's terrain all loaded, if after frame 1,000.
if(NOT _out MATCHES "glideslope: frame ([0-9]+), the view's terrain all loaded")
    message(FATAL_ERROR "the view's terrain never all loaded:\n${_out}")
endif()
set(_loaded ${CMAKE_MATCH_1})
if(_loaded GREATER _settled)
    math(EXPR _settled "(${_loaded} + ${_every} - 1) / ${_every} * ${_every}")
endif()
math(EXPR _shot_frame "${_loaded} + ${_after}")
if(NOT _out MATCHES "glideslope: wrote tick ([0-9]+), frame ([0-9]+),")
    message(FATAL_ERROR "no shot was written:\n${_out}")
endif()
if(NOT CMAKE_MATCH_2 EQUAL _shot_frame)
    message(FATAL_ERROR "the shot was of frame ${CMAKE_MATCH_2}, not ${_shot_frame}, "
                        "${_after} after the view's terrain loaded at ${_loaded}")
endif()
# The last sample before the shot: the shot's own frame waits for every tile,
# so a sample there is the shot's and not the frames'.
math(EXPR _frames "(${_shot_frame} - 1) / ${_every} * ${_every}")
message(STATUS "the view's terrain all loaded at frame ${_loaded}; settled from "
               "frame ${_settled} to ${_frames}, the shot frame ${_shot_frame}")
# Nine thousand frames judged at the fewest: from 1,000 to 10,000 when the view
# loads by frame 1,000, and more when later. With 10,000 frames after the load
# this cannot fail; it guards against fewer, and was seen to fail with 8,000.
math(EXPR _span "${_frames} - ${_settled}")
if(_span LESS 9000)
    message(FATAL_ERROR "only ${_span} frames to judge, from ${_settled} to ${_frames}")
endif()

# Every sample before the shot, frame 1 and each 500th: each read.
math(EXPR _expected "${_frames} / ${_every} + 1")
string(REGEX MATCHALL "glideslope: frame [0-9]+, memory held -?[0-9]+" _all "${_out}")
set(_samples "")
foreach(_sample IN LISTS _all)
    string(REGEX MATCH "frame ([0-9]+)," _ "${_sample}")
    if(CMAKE_MATCH_1 LESS _shot_frame)
        list(APPEND _samples "${_sample}")
    endif()
endforeach()
list(LENGTH _samples _count)
if(NOT _count EQUAL _expected)
    message(FATAL_ERROR "${_count} memory samples before the shot, not ${_expected}:\n${_out}")
endif()
set(_lowest_mib "")
set(_highest_mib "")
set(_settled_count 0)
set(_last_frame 0)
set(_table "")
foreach(_sample IN LISTS _samples)
    string(REGEX MATCH "frame ([0-9]+), memory held (-?[0-9]+)" _ "${_sample}")
    set(_frame "${CMAKE_MATCH_1}")
    set(_bytes "${CMAKE_MATCH_2}")
    if(_bytes LESS 0)
        message(FATAL_ERROR "the memory held could not be read at frame ${_frame}")
    endif()
    # In MiB. CMake's arithmetic is 64-bit, so the bytes fit.
    math(EXPR _mib "${_bytes} / 1048576")
    string(APPEND _table "  frame ${_frame}: ${_mib} MiB\n")
    if(_frame GREATER_EQUAL _settled)
        math(EXPR _settled_count "${_settled_count} + 1")
        if(_lowest_mib STREQUAL "" OR _mib LESS _lowest_mib)
            set(_lowest_mib ${_mib})
        endif()
        if(_highest_mib STREQUAL "" OR _mib GREATER _highest_mib)
            set(_highest_mib ${_mib})
        endif()
    endif()
    set(_last_frame ${_frame})
endforeach()
message(STATUS "the memory held, every ${_every} frames:\n${_table}")
# From the settled frame to the last before the shot, in 500s.
math(EXPR _settled_expected "(${_frames} - ${_settled}) / ${_every} + 1")
if(NOT _settled_count EQUAL _settled_expected OR NOT _last_frame EQUAL _frames)
    message(FATAL_ERROR "${_settled_count} samples from frame ${_settled} to "
                        "${_last_frame}, not ${_settled_expected} to ${_frames}")
endif()
math(EXPR _growth "${_highest_mib} - ${_lowest_mib}")
if(_growth GREATER MAX_GROWTH_MIB)
    message(FATAL_ERROR "from frame ${_settled} to frame ${_frames} the memory held "
                        "ranged ${_growth} MiB, from ${_lowest_mib} to ${_highest_mib}: "
                        "more than ${MAX_GROWTH_MIB} MiB:\n${_table}")
endif()
message(STATUS "from frame ${_settled} to frame ${_frames} the memory held ranged "
               "${_growth} MiB, from ${_lowest_mib} to ${_highest_mib}; at most "
               "${MAX_GROWTH_MIB} MiB")
