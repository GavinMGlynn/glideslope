# client_swaps_s23_flaps_moving.cmake - the client with the window,
# taking back a Short S.23 the AI flew while her flaps were moving, begins
# its prediction with them where the server's are.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -P client_swaps_s23_flaps_moving.cmake
#
# **Built, not hoped for.** The S.23's flaps are wound by a motor, a minute
# end to end. The client with the window joins her, her flaps up (the
# server running one AI aircraft besides), through a relay holding every
# datagram 100 ms each way. A second in it lowers her
# flap lever a notch (`--press-after 1 F`, a third of the way), three
# seconds in hands her to the AI (`--hand-over-after 3`), which holds what
# she is doing, the lever with it, and eight seconds in takes her back
# (`--take-back-after 8`): her motor is winding her flaps out the whole
# time. While the AI has her, this client's own flight is not flown, so its
# flaps are where she was handed over. Taken back, it asks her levers
# (`WATCH` of its own) and begins its prediction from the update that says
# them, and says where its prediction's flaps began, where the server said
# they were and her lever. The shot, at twelve seconds, waits until the
# server has said the pilot has her and has flown an input sent since.
#
# **What must hold**: the flaps the server told were moving - out of the up
# stop by more than 0.005 and more than 0.01 from the lever, so that
# a client that kept its own would be told otherwise - and the prediction
# began them within a thousandth of them. Seen red with the client not
# putting her flaps where it was told: begun at 0.0545, where she was handed
# over, the server's at 0.1411. Taken over (`SWAP=over`), red with her flaps
# not put where told in the flown-on adopt: begun at 0.0000, her own S.23's,
# the server's at 0.2691.
#
# **Its handshake tries for two minutes** (`--connect-wait 120`): the server
# builds her S.23 before it admits the client, and on CI's Ubuntu debug runner
# it admitted it after the default five seconds had gone ("cannot reach").
#
# It needs a GPU driver, and the DEM's tiles for the server; without either
# it reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/flaps_moving.sqlite")
set(_shot "${WORK}/flaps_moving.bmp")
file(REMOVE "${_store}" "${_shot}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

# **SWAP**: `back` (the default), or `over` - the server's own AI flies an
# S.23 (a plan of hers, written below) and, from its start, her flap lever
# full down (`--test-ai-flap-lever 0 1`, a test's hook on an AI's lever,
# never a player's), so her motor is winding her flaps out; the client,
# its own an S.23 too, takes her over eight seconds in.
if(NOT DEFINED SWAP)
    set(SWAP back)
endif()
set(_ai_plan)
if(SWAP STREQUAL "over")
    file(WRITE "${WORK}/s23.plan"
         "aircraft short_s23\n"
         "start -33.905 151.290 3000 0 95\n"
         "waypoint THE_HEADS -33.832 151.292 3000 95 flyover\n"
         "waypoint BRIDGE -33.852 151.211 2500 95 flyover\n")
    set(_ai_plan --plan "${WORK}/s23.plan" --test-ai-flap-lever 0 1)
elseif(NOT SWAP STREQUAL "back")
    message(FATAL_ERROR "SWAP is back or over, not ${SWAP}")
endif()

if(SWAP STREQUAL "over")
    set(_swap --ride-along --take-over-after 8)
else()
    set(_swap --press-after 1 F --hand-over-after 3 --take-back-after 8)
endif()
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
# The client connects once the server is flying (client.cmake says why).
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
execute_process(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
            ${_ai_plan}
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 600
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft short_s23 --shot "${_shot}" --shot-at 1440 --view cockpit
            ${_swap}
            --connect-wait 120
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
if(NOT _err MATCHES "asked for short_s23, and flies it\n")
    message(FATAL_ERROR "the server did not give the S.23 asked for:\n${_err}")
endif()
if(SWAP STREQUAL "over")
    if(NOT _out MATCHES "glideslope: took over aircraft [0-9]+, the short_s23")
        message(FATAL_ERROR "the client did not take the AI's S.23 over:\n${_out}")
    endif()
else()
    string(FIND "${_out}" "the server says the AI has aircraft" _to_ai)
    string(FIND "${_out}" "the server says the pilot has aircraft" _to_pilot)
    if(_to_ai LESS 0 OR _to_pilot LESS _to_ai)
        message(FATAL_ERROR "the server did not hand her to the AI and back:\n${_out}")
    endif()
    if(NOT _out MATCHES "the shot drawn [0-9.]+ s past its tick; the server says the pilot has it, flown by an input sent since")
        message(FATAL_ERROR "the shot was drawn before the take-back was heard:\n${_out}")
    endif()
endif()

# **Taken over, her prediction is flown on to now** from the word that gave
# her (Prediction::adopt), her flaps put where it said at its step: so they
# are begun within a hundredth of it - the steps since, a few tenths of a
# second, wind them on by under 0.01 - where a client that kept its own
# aircraft's, up, is a tenth or more away.
set(_within 10)
if(SWAP STREQUAL "over")
    set(_within 100)
    if(NOT _out MATCHES "glideslope: taken over, her flaps told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever; her prediction's ([0-9])\\.([0-9][0-9][0-9][0-9]), flown on to now")
        message(FATAL_ERROR "taken over, the client did not say where its prediction's flaps "
                            "began:\n${_out}")
    endif()
    math(EXPR _told "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
    math(EXPR _lever "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
    math(EXPR _begun "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
else()
    if(NOT _out MATCHES "glideslope: taken back, her prediction's flaps begun at ([0-9])\\.([0-9][0-9][0-9][0-9]), told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever")
        message(FATAL_ERROR "taken back, the client did not say where its prediction's flaps "
                            "began:\n${_out}")
    endif()
    # In ten-thousandths, CMake having no floating point.
    math(EXPR _begun "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
    math(EXPR _told "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
    math(EXPR _lever "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
endif()
message(STATUS "${SWAP}: the S.23's flaps told at ${_told}/10000, her lever ${_lever}/10000; "
               "her prediction began them at ${_begun}/10000")
# Moving: her motor runs her flaps toward her lever - out, or, taken over
# and flown on the client's own lever, in again.
math(EXPR _short "${_lever} - ${_told}")
if(_short LESS 0)
    math(EXPR _short "0 - ${_short}")
endif()
if(_told LESS_EQUAL 50 OR _short LESS_EQUAL 100)
    message(FATAL_ERROR "the server told her flaps at ${_told}/10000 and her lever at "
                        "${_lever}/10000: not moving, so the test tests nothing:\n${_out}")
endif()
math(EXPR _off "${_begun} - ${_told}")
if(_off LESS -${_within} OR _off GREATER ${_within})
    message(FATAL_ERROR "her prediction began her flaps at ${_begun}/10000, where the server "
                        "said ${_told}/10000:\n${_out}")
endif()
