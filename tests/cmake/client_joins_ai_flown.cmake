# client_joins_ai_flown.cmake - the client with the window, joining on a key
# whose aircraft the AI flies, is given her.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DAIRCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DDRIVER=<gpu driver>
#         -P client_joins_ai_flown.cmake
#
# **What was wrong** (the review of #489): a client given an aircraft waited
# for her engines and flight controls (`GIVEN_STATE`), which the server says
# only when it gives her to a person to fly. Joined on a key whose aircraft
# the AI flies - another session of the key handed her over, or joining
# again in her - it waited for ever, and flew alone.
#
# **Built, not hoped for**: A, the command-line client, joins on a key,
# hands its aircraft to the AI two seconds in (`--hand-over-at 2`) and
# leaves six seconds in without a goodbye, so that the server keeps its
# session, and the AI flies her on. B, **the window's program, with no
# display**, waits for A to have gone (`--after-ready`), joins on A's key
# (`--player-key`), and shares her: the AI flying her.
#
# **What must hold**: B was given her, the AI flying her, and drew its shot.
# Without a GPU driver it reports itself skipped (exit 77), never passed.
cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")
if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
unset(ENV{DISPLAY})
unset(ENV{WAYLAND_DISPLAY})
set(_store "${WORK}/ai_flown.sqlite")
set(_gone "${WORK}/a-gone.txt")
set(_shot "${WORK}/b.bmp")
set(_said_b "${WORK}/b.txt")
set(_heard_a "${WORK}/a.txt")
set(_plan "${WORK}/ai_flown.plan")
file(REMOVE "${_store}" "${_gone}" "${_shot}" "${_said_b}" "${_heard_a}")
file(WRITE "${_plan}" "aircraft c172p\n"
                      "start -33.9461 151.1772 2000 270 100\n"
                      "waypoint NORTH -33.5000 151.1772 2000 100\n")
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
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(_player "e94098d673c95d5361083f2de65d653ab59f17b3141ebca6ee8e6fa488291f26")
glideslope_execute_process(
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 320x240 --screen flight
            --after-ready "${_gone}"
            --server 127.0.0.1 ${_relay} --server-key ${_key} --player-key ${_player}
            --shot "${_shot}" --shot-at 120 --stdout "${_said_b}"
    COMMAND "${AIRCLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 6 --after 1 --key "${_player}"
            --hand-over-at 2 --no-goodbye --done "${_gone}" --heard "${_heard_a}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --plan "${_plan}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 50 --jitter 0
            --loss 0 --seed 1 --until-input-ends --seconds 600
    RESULT_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
file(READ "${_said_b}" _said)
if(NOT EXISTS "${_shot}")
    if(_err MATCHES "no GPU|could not|device" OR _said MATCHES "no GPU device")
        glideslope_cannot_draw("${_err}${_said}")
    endif()
    message(FATAL_ERROR "the client drew nothing (exit codes ${_rcs}):\n${_said}\n${_err}")
endif()
glideslope_judge_leaks("${_err}")
if(EXISTS "${_heard_a}")
    file(READ "${_heard_a}" _heard)
endif()
if(NOT _err MATCHES "aircraft [0-9]+ handed to the AI\n")
    message(FATAL_ERROR "A's aircraft was not handed to the AI:\n${_heard}\n${_err}")
endif()
if(NOT _said MATCHES "the server gave this client aircraft [0-9]+")
    message(FATAL_ERROR "the client with the window was not given the aircraft the AI flies:\n"
                        "${_said}\n${_err}")
endif()
message(STATUS "joined on a key whose aircraft the AI flies, and given her")
