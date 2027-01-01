# client_take_back_converting.cmake - the client with the window, taking its
# F-35B back from the AI while her STOVL law converts her, begins its
# prediction on the law the server tells and flies it to now.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -DDELAY=<ms each way> [-DTOGETHER=<updates>]
#         -P client_take_back_converting.cmake
#
# **Built, not hoped for.** The server's plan names an F-35B at her
# `vertical_landing` loading, light enough to hover, and the player asking for
# an F-35B is given that loading. The client, through a relay that holds every
# datagram DELAY ms each way, selects STOVL mode with its first input and hands
# her to the AI 8 s in (`--hand-over-after`), which slows her on to the hover.
# The server writes a file once her law has been converting her for 1.5 s of its
# clock (`--test-converting-file`), of the 8 s it takes, and the client takes
# her back on it (`--take-back-once`). It flies her 25 s more.
#
# **Not by her speed**: how slow she gets while converting depends on when her
# law was made, and so on how fast the machine starts. Taken back under 107 m/s,
# she was jet-borne on CI (docs/status, 2026-12-09).
#
# **What must hold**: the server told her law once, converting (stage 1); the
# client began its prediction on it and flew on; its clocks' difference, once
# known, is within half the round trip - 12 steps, or 30 - of the step the law was
# told at, which her prediction began at; and her predicted pitch was within
# a quarter of a degree of the server's at every one of 300 words and more.
#
# **The clocks are the witness, not the pitch.** Flown on to now, an input sent
# now is flown on the server at the step it is here: 0 to 4 steps apart. With
# none flown on it is the round trip, 24, however slow the machine.
#
# **Across 500 ms the pitch is a witness too**, of her wing-borne autopilot told
# whole: without the rest told, 0.51 to 0.90 degree off, however late her law
# was made; with it, 0.04 to 0.10 (docs/status, 2026-12-09). One flight in 75,
# taken back 0.5 s into converting, was 1.95 off with it too, its cause not found
# (COMPLETION_PLAN.md): a red here so far off may be that, and is evidence.
#
# **TOGETHER: that many updates heard in one pass once her law is told**
# (`--test-law-words-together`), as a slow frame hears them. The first begins
# her on the law; the second found it used and let her beginning go, and she
# was predicted 42 s behind, kilometres off, until put right (main's run
# 53181987928, macOS debug, where two happened to come together).
#
# It needs a GPU driver, and the DEM's tiles for the server; without either it
# reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(NOT DELAY)
    message(FATAL_ERROR "no DELAY given")
endif()
# Half the round trip, in steps of 1/120 s: DELAY ms.
math(EXPR _half "${DELAY} * 120 / 1000")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/take_back.sqlite")
set(_shot "${WORK}/take_back.bmp")
set(_plan "${WORK}/hover.plan")
set(_ready "${WORK}/flying")
set(_converting "${WORK}/converting")
file(REMOVE "${_store}" "${_shot}" "${_ready}" "${_converting}")
file(WRITE "${_plan}" "aircraft f35b\n"
                      "loading vertical_landing\n"
                      "start -33.9800 151.1772 1000 0 210\n"
                      "waypoint W -33.9700 151.1772 1000 210\n"
                      "land_vertically PAD -33.8900 151.1772 600\n")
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

set(_together "")
if(TOGETHER)
    set(_together --test-law-words-together ${TOGETHER})
endif()
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
glideslope_run_programs(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 1200 --until-empty --ai 1 --headless
            --players 1 --data "${DATA}" --timeout 30 --store "${_store}" --plan "${_plan}"
            --ready-file "${_ready}" --test-converting-file 1.5 "${_converting}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay ${DELAY} --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 1500
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft f35b --test-stovl-at-once --shot "${_shot}" --shot-at 1200
            --view cockpit --hand-over-after 8 --take-back-once "${_converting}"
            ${_together}
            --after-ready "${_ready}" --server 127.0.0.1 ${_relay} --server-key ${_key}
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
list(GET _rcs -1 _rc)
file(WRITE "${WORK}/client.txt" "${_out}")
file(WRITE "${WORK}/server.txt" "${_err}")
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
if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
    message(FATAL_ERROR "an aircraft was a wreck:\n${_out}\n${_err}")
endif()

# **Taken back converting.**
string(REGEX MATCHALL "aircraft [0-9]+'s STOVL law told to its client[^\n]*" _told "${_err}")
list(LENGTH _told _times)
if(NOT _times EQUAL 1 OR NOT _told MATCHES ": stage 1,")
    message(FATAL_ERROR "the server told her law ${_times} times, not once and converting (stage "
                        "1): ${_told}\n${_err}")
endif()

if(TOGETHER)
    if(NOT _out MATCHES "glideslope: ([0-9]+) updates of hers heard in one pass, her law told\n")
        message(FATAL_ERROR "no updates of hers were heard together: this run shows nothing\n${_out}")
    endif()
    if(CMAKE_MATCH_1 LESS TOGETHER)
        message(FATAL_ERROR "only ${CMAKE_MATCH_1} updates of hers were heard together, not "
                            "${TOGETHER}: this run shows nothing\n${_out}")
    endif()
endif()

# **Begun on it, and flown on to now.**
if(NOT _out MATCHES "her prediction begun on the server's LAW_STATE at ([0-9.]+) s: stage 1, ([0-9]+) steps flown on to now\n")
    message(FATAL_ERROR "the client did not begin its prediction on her law, converting:\n${_out}")
endif()
set(_at "${CMAKE_MATCH_1}")
set(_steps "${CMAKE_MATCH_2}")
if(NOT _out MATCHES "stovl: its clocks' difference, first known, (-?[0-9]+) steps from the law's\n")
    message(FATAL_ERROR "the client did not say its clocks' difference from the law's:\n${_out}")
endif()
set(_off "${CMAKE_MATCH_1}")
if(_steps EQUAL 0 OR _off LESS -${_half} OR _off GREATER ${_half})
    message(FATAL_ERROR "begun on the law told at ${_at} s, ${_steps} steps were flown on, and its "
                        "clocks' difference was ${_off} steps from the law's, not within ${_half}: "
                        "her law is not flown on to now\n${_out}")
endif()
if(NOT _out MATCHES "stovl: predicted pitch within ([0-9]+)\\.([0-9][0-9][0-9]) degrees of the server's over ([0-9]+) updates compared since begun on its LAW_STATE\n")
    message(FATAL_ERROR "the client did not say her pitch against the server's:\n${_out}")
endif()
math(EXPR _mdeg "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
set(_compared "${CMAKE_MATCH_3}")
if(_compared LESS 300)
    message(FATAL_ERROR "only ${_compared} updates were compared since she was taken back:\n${_out}")
endif()
if(_mdeg GREATER 250)
    message(FATAL_ERROR "her predicted pitch was ${_mdeg} thousandths of a degree off the server's, "
                        "over 250:\n${_out}")
endif()
message(STATUS "taken back converting at ${_at} s, ${_steps} steps flown on, its clocks ${_off} "
               "steps from the law's; her predicted "
               "pitch within ${_mdeg} thousandths of a degree over ${_compared} updates")
