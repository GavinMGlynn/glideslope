# client_lesson_put_back_fails.cmake - a lesson whose put-back for her own
# turn fails ends, told to her, and the server goes on.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -P client_lesson_put_back_fails.cmake
#
# **Built, not hoped for**: at the hand-over of a take-off lesson the server
# puts her back on the threshold for her own turn, a start that can fail as
# a trim in live wind can. `--test-put-back-fails` makes it fail. A server
# and the window client in a Cessna, the light aeroplane's take-off chosen
# by flag: the instructor demonstrates it, and at its hand-over the client
# must be told the lesson ended - "her own turn could not begin" - and the
# server must say so and go on to its end, exiting 0 once its client has
# gone (`--until-empty`), not taken down by it. Events, not times: the
# client quits once the screen shows the lesson ended.
#
# It needs a GPU driver, and the DEM's tiles for the server; without either
# it reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
file(MAKE_DIRECTORY "${WORK}")
set(_store "${WORK}/put-back.sqlite")
set(_prefix "${WORK}/screen")
set(_said "${WORK}/said.txt")
set(_ready "${WORK}/flying")
file(REMOVE "${_store}" "${_said}" "${_ready}" "${_prefix}-closed.bmp" "${_prefix}-ended.bmp")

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
set(ENV{LSAN_OPTIONS} "exitcode=0")

glideslope_execute_process(
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300 --aircraft c172p
            --lesson light-aircraft-take-off --quit-once-lesson-over --test-lesson-pilot steady
            --shot-lesson "${_prefix}" --stdout "${_said}"
            --after-ready "${_ready}" --server 127.0.0.1 ${PORT} --server-key ${_key}
    COMMAND "${SERVER}" --port ${PORT} --seconds 3600 --until-empty --ai 1 --players 1
            --headless --data "${DATA}" --timeout 30 --store "${_store}"
            --ready-file "${_ready}" --test-pace 8 --test-put-back-fails
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _server ERROR_VARIABLE _err)
port_listened("${_server}" "${_err}")
file(WRITE "${WORK}/server.txt" "${_server}")
set(_out "")
if(EXISTS "${_said}")
    file(READ "${_said}" _out)
endif()
list(GET _rcs 0 _rc)
list(GET _rcs 1 _server_rc)
if(NOT EXISTS "${_prefix}-closed.bmp")
    if(_err MATCHES "no GPU|could not|device")
        glideslope_cannot_draw("${_err}")
    endif()
    message(FATAL_ERROR "the client drew no lessons screen:\n${_err}\n${_out}\nthe server said:\n${_server}")
endif()
glideslope_judge_leaks("${_err}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_rc}:\n${_out}\n${_err}")
endif()
if(NOT _server_rc EQUAL 0)
    message(FATAL_ERROR "the server exited ${_server_rc} when her put-back failed:\n"
                        "${_server}\n${_err}")
endif()
if(NOT _out MATCHES "the server says of the lesson light-aircraft-take-off: demonstrating, stage 3 of 3\n")
    message(FATAL_ERROR "the instructor never flew the take-off's last stage:\n${_out}")
endif()
if(NOT _out MATCHES "the server says of the lesson light-aircraft-take-off: ended; her own turn could not begin: trim failed \\(a test's\\)\n")
    message(FATAL_ERROR "the client was never told her own turn could not begin:\n"
                        "${_out}\n${_server}")
endif()
if(_out MATCHES "light-aircraft-take-off: (handed-over|flying|debriefed)")
    message(FATAL_ERROR "the lesson went on past a put-back that failed:\n${_out}")
endif()
if(NOT _server MATCHES "aircraft [0-9]+'s lesson light-aircraft-take-off ended: her own turn could not begin: trim failed")
    message(FATAL_ERROR "the server did not say the lesson ended:\n${_server}")
endif()
if(NOT EXISTS "${_prefix}-ended.bmp")
    message(FATAL_ERROR "the screen was never drawn with the lesson ended:\n${_out}")
endif()
message(STATUS "her put-back failed at the hand-over: the lesson ended, told her why, and "
               "the server went on and exited 0")
