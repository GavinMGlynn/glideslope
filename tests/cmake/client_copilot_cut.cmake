# client_copilot_cut.cmake - the client with the window, cut off from its
# server after it asks its copilot, says its copilot's clock stood still.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DDRIVER=<gpu driver>
#         -DPLAYBACK=<recording> -DCUT=<N> -P client_copilot_cut.cmake
#
# **Built, not hoped for**, as client_copilot.cmake is, but the server's every
# datagram is dropped once the client has sent N sealed ones - its inputs, 30
# a second - by a relay at PORT + 1, and the client asks a second in
# (`--copilot-after 1`): asked, and then nothing more heard of its own
# aircraft, as CI's one client that never answered (job 113139076125). Its
# answer is taken 10 s past the asking on the session's clock, which then
# stands still, so it never is; the client must say so with its shot - the
# question out, its clock short of the 10 s, the model's answer come - where
# before it said nothing of why. The shot waits 20 s of the flight past its
# tick for the route (`--test-copilot-wait 20`), not the five minutes the
# other copilot tests wait: the clock stands still some 4 s past the asking,
# and the answer it waits 10 s for never comes.
#
# It needs a GPU driver, and the DEM's tiles; without either it reports
# itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/copilot.sqlite")
set(_shot "${WORK}/copilot.bmp")
file(REMOVE "${_store}" "${_shot}")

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

set(_asking --copilot "fly to Manly at 3,000 ft, then orbit over Manly beach"
            --copilot-provider anthropic --copilot-model claude-haiku-4-5-20251001
            --copilot-after 1)
set(ENV{LSAN_OPTIONS} "exitcode=0")
# The client connects once the server is flying (client.cmake says why).
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
glideslope_execute_process(
    COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 0 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 900 --cut-after-client-sealed ${CUT}
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --shot "${_shot}" --shot-at 600 --view cockpit --test-copilot-wait 20
            ${_asking} --copilot-playback "${PLAYBACK}"
            --after-ready "${_ready}" --server 127.0.0.1 ${_relay} --server-key ${_key}
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
if(NOT EXISTS "${_shot}")
    if(_err MATCHES "no GPU|could not|device")
        glideslope_cannot_draw("${_err}")
    endif()
    message(FATAL_ERROR "the client drew nothing:\n${_err}\n${_out}")
endif()
glideslope_judge_leaks("${_err}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_rc}:\n${_out}\n${_err}")
endif()
if(NOT _err MATCHES "impair: ([0-9]+) from the server dropped after")
    message(FATAL_ERROR "the relay did not say what it cut:\n${_err}\n${_out}")
endif()
if(CMAKE_MATCH_1 EQUAL 0)
    message(FATAL_ERROR "the relay cut nothing from the server:\n${_out}")
endif()
if(NOT _out MATCHES "glideslope: asked its copilot, the pilot has asked")
    message(FATAL_ERROR "the client's copilot was never asked:\n${_out}")
endif()
if(_out MATCHES "its copilot answered")
    message(FATAL_ERROR "the client's copilot answered: the cut came after its "
                        "answer was due, not between:\n${_out}")
endif()
if(NOT _out MATCHES "the shot drawn 20.0 s past its tick; its copilot's route not yet sent")
    message(FATAL_ERROR "the shot did not say the route was not sent:\n${_out}")
endif()
string(REGEX REPLACE "\n +" " " _joined "${_out}")
if(NOT _joined MATCHES "glideslope: its copilot at the shot: a question out since ([0-9.]+) s of the session's clock, which its own aircraft's newest update heard puts ([0-9.]+) s on, its answer taken from ([0-9.]+) s on; the model's answer has come")
    message(FATAL_ERROR "the client did not say where its copilot's question stood, "
                        "its clock stood still:\n${_out}")
endif()
set(_on "${CMAKE_MATCH_2}")
set(_due "${CMAKE_MATCH_3}")
if(NOT _on LESS _due)
    message(FATAL_ERROR "its copilot's clock went ${_on} s past the asking, not short of "
                        "the ${_due} s its answer waits for:\n${_out}")
endif()
message(STATUS "cut off from its server, the client's copilot was asked and its clock "
               "stood ${_on} s past the asking, short of ${_due}: said")
