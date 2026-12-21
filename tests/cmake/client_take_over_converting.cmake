# client_take_over_converting.cmake - the client with the window, taking over
# an AI's F-35B while her STOVL law flies her, begins its prediction on the law
# told and flies it on to now, on what the server holds her on.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -DSCENE=converting_from_f35b|jet_borne_from_learjet35a
#         -P client_take_over_converting.cmake
#
# **Built, not hoped for.** The server's own AI flies an F-35B on a plan that
# names her `vertical_landing` loading, light enough to hover: 12 km north at
# 1,000 ft and 240 kt, then slowing to a vertical landing. The client joins on
# final ten miles out, its STOVL selector off, through a relay that holds every
# datagram 100 ms each way, rides along in her, and takes her over once she has
# slowed (`--take-over-when-under`, as the updates say her speed: an event, not
# a time): under 104 m/s her law is converting her, and under 102 she is
# jet-borne. It flies her 25 s more.
#
# **Two scenes of the four**: what is flown on does not depend on the aircraft
# left, and which steps are kept does not depend on her law's stage. From a
# Learjet the client builds her flight afresh, the steps gone by taken from the
# flight it replaces; from an F-35B loaded as she is it keeps its own - and that
# one it has handed to the AI, 20 s in, so that the server had applied none of
# its inputs since: it counts from the newest it let go. Its asking is sent 0.3 s
# late, as one lost and sent again, and it sends no input meanwhile: the count is
# how long ago that input was let go, 36 steps and more.
#
# **What must hold**: the server told her law once, at the scene's stage; the
# client began its prediction on it and flew on; its clocks' difference, once
# known, is within half the round trip - 12 steps - of the step the law was told
# at; and her predicted pitch was within half a degree of the server's at every
# one of 300 words and more. **The clocks are the witness of the steps**, as in
# client_take_back_converting.cmake; **the pitch, jet-borne, of what they are
# flown on**: on the aircraft left's selector, off, her law began to convert her
# back and was made again, and her pitch was 2.1 degrees off
# (docs/status, 2026-12-08).
#
# It needs a GPU driver, and the DEM's tiles for the server; without either it
# reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
if(SCENE STREQUAL "converting_from_f35b")
    set(_from f35b)
    set(_first --hand-over-after 20 --test-take-overs-sent-late)
    set(_under 104)
    set(_stage 1)
elseif(SCENE STREQUAL "jet_borne_from_learjet35a")
    set(_from learjet35a)
    set(_first)
    set(_under 102)
    set(_stage 2)
else()
    message(FATAL_ERROR "no scene ${SCENE}")
endif()
set(_store "${WORK}/take_over.sqlite")
set(_shot "${WORK}/take_over.bmp")
set(_plan "${WORK}/hover.plan")
set(_ready "${WORK}/flying")
file(REMOVE "${_store}" "${_shot}" "${_ready}")
file(WRITE "${_plan}" "aircraft f35b\n"
                      "loading vertical_landing\n"
                      "start -34.0780 151.0772 1000 0 240\n"
                      "waypoint W -33.9700 151.0772 1000 240\n"
                      "land_vertically PAD -33.8900 151.0772 600\n")
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
            --players-on-final YSSY/16R@10
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
glideslope_execute_process(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 1200 --until-empty --ai 1 --headless
            --players 1 --data "${DATA}" --timeout 30 --store "${_store}" --plan "${_plan}"
            --ready-file "${_ready}" --players-on-final YSSY/16R@10
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 1500
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft ${_from} --shot "${_shot}" --shot-at 1200
            --view cockpit ${_first} --ride-along --take-over-after 1 --take-over-when-under ${_under}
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

if(NOT _out MATCHES "glideslope: took over aircraft ([0-9]+), the f35b")
    message(FATAL_ERROR "the client did not take the AI's F-35B over:\n${_out}\n${_err}")
endif()

# **Its own handed to the AI first**, where the scene says so.
if(_first AND NOT _err MATCHES "aircraft [0-9]+ handed to the AI\n")
    message(FATAL_ERROR "the client's own was not handed to the AI first:\n${_err}")
endif()

# **Taken over at the scene's stage.**
string(REGEX MATCHALL "aircraft [0-9]+'s STOVL law told to its client[^\n]*" _told "${_err}")
list(LENGTH _told _times)
if(NOT _times EQUAL 1 OR NOT _told MATCHES ": stage ${_stage},")
    message(FATAL_ERROR "the server told her law ${_times} times, not once at stage "
                        "${_stage}: ${_told}\n${_err}")
endif()

# **Begun on it, and flown on to now.**
if(NOT _out MATCHES "taken over, her prediction begun on the server's LAW_STATE at ([0-9.]+) s: stage ${_stage}, ([0-9]+) steps flown on to now\n")
    message(FATAL_ERROR "the client did not begin its prediction on her law at stage ${_stage}:\n${_out}")
endif()
set(_at "${CMAKE_MATCH_1}")
set(_steps "${CMAKE_MATCH_2}")
if(NOT _out MATCHES "stovl: its clocks' difference, first known, (-?[0-9]+) steps from the law's\n")
    message(FATAL_ERROR "the client did not say its clocks' difference from the law's:\n${_out}")
endif()
set(_off "${CMAKE_MATCH_1}")
if(_steps EQUAL 0 OR _off LESS -12 OR _off GREATER 12)
    message(FATAL_ERROR "begun on the law told at ${_at} s, ${_steps} steps were flown on, and its "
                        "clocks' difference was ${_off} steps from the law's, not within 12: "
                        "her law is not flown on to now\n${_out}")
endif()
if(NOT _out MATCHES "stovl: predicted pitch within ([0-9]+)\\.([0-9][0-9][0-9]) degrees of the server's over ([0-9]+) updates compared since begun on its LAW_STATE\n")
    message(FATAL_ERROR "the client did not say her pitch against the server's:\n${_out}")
endif()
math(EXPR _mdeg "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
set(_compared "${CMAKE_MATCH_3}")
if(_compared LESS 300)
    message(FATAL_ERROR "only ${_compared} updates were compared since she was taken over:\n${_out}")
endif()
if(_mdeg GREATER 500)
    message(FATAL_ERROR "her predicted pitch was ${_mdeg} thousandths of a degree off the server's, "
                        "over 500:\n${_out}")
endif()
message(STATUS "taken over from a ${_from}, her law at stage ${_stage}, at ${_at} s, ${_steps} steps flown on, its clocks ${_off} "
               "steps from the law's; her predicted "
               "pitch within ${_mdeg} thousandths of a degree over ${_compared} updates")
