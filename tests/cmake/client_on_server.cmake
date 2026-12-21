# client_on_server.cmake - the client with the window flies the aircraft a
# server gives it, and draws the other aircraft in that server's sky.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -P client_on_server.cmake
#
# **Built, not hoped for.** A server with one AI Cessna, and the client with
# the window joining it and taking a shot ten seconds in (`--shot-at 1200`)
# from behind - asking for an F-15C, which the server gives it (the
# initiation's payload, 2026-10-06). The client must say it was given an
# aircraft - the F-15C, as the
# server's `AIRCRAFT` said - that it drew the AI, a Cessna, under a different
# number, and how its own aircraft's prediction went: put right all through,
# never too far to hide - under the 20 m that is.
#
# **A slow machine joining**, built on purpose: the client stands still five
# seconds after joining (`--slow-start 5`), as one building its flight slowly
# does, while the server flies its aircraft on. What it hears first after
# that is where its aircraft is, not a correction: a Linux debug runner on
# CI, slow to build, was put right too far to hide by the whole way flown
# meanwhile.
#
# **A slow machine's frames**, built on purpose with `-DSLOW_FRAMES=<ms>`:
# every pass of the frame loop held that much longer, a tenth of a second
# apart (`--slow-frames`). CI's software Vulkan drew a frame in 1.7 s and the
# client was put right by 26.8 m; held 0.7 s here it was put right by 33 m,
# twelve times too far to hide, before its words were heard after its ticks
# and once a frame (PROJECT_STATUS.md, 2026-09-30). The same bound holds.
#
# **Every word it reads compared**, with `-DEVERY_WORD=ON` beside
# SLOW_FRAMES: frames that long each read several of the server's words on
# its own aircraft, and every one is held against where it had flown by its
# own step, not only each frame's newest, or named.
#
# **Another player's choice, drawn**, with `-DOTHER_PLAYER=ON -DCLI=<glideslope_cli>`:
# a second player joins with the command-line client asking for the Piper
# PA-28 (`connect --aircraft pa28`), and stays until the shot has been
# written (`--until-exists`): the event, not a time. The client with the
# window must say it drew two others - the AI's Cessna and the other
# player's PA-28, each under a number not its own - and drawn means made
# from that aeroplane's model, since a model is chosen by the id it says.
#
# **Its prediction error, as the command-line client's is held**, with
# `-DPREDICTED=ON -DTEST_PILOT=ON -DSHOT_AT=4800` and, behind real time,
# `-DSERVER_PACE=0.6`: a pilot's controls that keep changing are sent
# (`--test-pilot`, frontend/test_pilot.hpp) - a stick held still makes every
# input the same, and a prediction flown for the wrong number of steps of
# each is still right - for 40 s of the server's time, and the error is held
# to glideslope_cli's paced bounds. `-DUNPACED=ON` flies the client at its
# own machine's pace (`--unpaced`): that is what fails, by metres.
#
# It needs a GPU driver, and the DEM's tiles for the server; without either
# it reports itself skipped (exit 77), never passed.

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
set(_store "${WORK}/on-server.sqlite")
set(_shot "${WORK}/on-server.bmp")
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

# Leaks are judged below (client.cmake), not by LeakSanitizer's exit code -
# which, left to it, ends the client before what it printed is written out.
set(ENV{LSAN_OPTIONS} "exitcode=0")
set(_slow)
if(DEFINED SLOW_FRAMES)
    set(_slow --slow-frames ${SLOW_FRAMES})
endif()
# **Her levers read late at joining**, with `-DLEVERS_READ_LATE=<ms>`: the
# client reads nothing until that long after it first asked for them
# (`--test-levers-read-late`), as a machine busy as it joins does - her
# levers' round trip at joining that much long. On CI's macOS release it was
# 11 steps where the word she was begun on 6.1 s later owed about none, and
# she was put right 23.5 m (run 50525106329). The steps owed are counted
# from the word begun on, so the same bound holds.
if(DEFINED LEVERS_READ_LATE)
    list(APPEND _slow --test-levers-read-late ${LEVERS_READ_LATE})
endif()
# **Words placed past the steps flown, built** for EVERY_WORD: each held
# frame stops twelve ticks - more than two words' 4.8 steps - short of the
# newest word it has placed, plus the lead its prediction has on the
# server's words, and flies the rest on the next (`--ticks-behind`). So the
# newest words it reads are about steps not yet flown, every held frame, on
# a loaded machine too, whose slower server lengthens that lead: twelve
# short of the clock alone held 1 word in 20 passes under 20 busy cores.
if(EVERY_WORD)
    list(APPEND _slow --ticks-behind 12)
endif()
if(TEST_PILOT)
    list(APPEND _slow --test-pilot)
endif()
if(UNPACED)
    list(APPEND _slow --unpaced)
endif()
# The client connects once the server is flying (client.cmake says why).
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
# **A server behind real time by a set factor**, built on purpose with
# `-DSERVER_PACE=<fraction>` (the server's `--test-pace`).
set(_shot_at 1200)
# **The aircraft asked for**: the F-15C, or `-DAIRCRAFT=<id>`.
set(_aircraft f15c)
if(DEFINED AIRCRAFT)
    set(_aircraft ${AIRCRAFT})
endif()
if(DEFINED SHOT_AT)
    set(_shot_at ${SHOT_AT})
endif()
set(_pace)
if(DEFINED SERVER_PACE)
    set(_pace --test-pace ${SERVER_PACE})
endif()
set(_other_player)
if(OTHER_PLAYER)
    # Its words go down the pipe; the window client's are what is read. It
    # joins on the server's own port, not one derived from it.
    list(APPEND _other_player COMMAND "${CLI}" connect "127.0.0.1:${PORT}" "${_key}" 300
        --aircraft pa28 --after-ready "${_ready}" --until-exists "${_shot}"
        --key 9a47cf83f2e50ebb1bb176f4072fa4ad962b89d8cf09527d1ce6abd308f89ba2)
endif()
# How long the client stands still after joining: five seconds, or
# `-DSLOW_START=<s>`.
set(_slow_start 5)
if(DEFINED SLOW_START)
    set(_slow_start ${SLOW_START})
endif()
glideslope_execute_process(
    # Until the client has gone.
    COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}" ${_pace}
    ${_other_player}
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --shot "${_shot}" --shot-at ${_shot_at} --view behind --aircraft ${_aircraft}
            --slow-start ${_slow_start}
            ${_slow} --after-ready "${_ready}" --server 127.0.0.1 ${PORT} --server-key ${_key}
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
# What the client said, kept for reading after a run.
file(WRITE "${WORK}/said.txt" "${_out}")
# The window client's is the last.
list(GET _rcs -1 _rc)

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

if(NOT _out MATCHES "the server gave this client aircraft ([0-9]+), the ${_aircraft}")
    message(FATAL_ERROR "the client was not given the ${_aircraft} it asked for:\n${_out}")
endif()
set(_mine "${CMAKE_MATCH_1}")
# **The server's word is what it flies**: the aircraft the server gave it for
# asking. (A client that took its own `--aircraft` over the server's word
# flew one model and was put right by another's motion.)
if(NOT _out MATCHES "flying the [^\n]* \\(${_aircraft}\\)")
    message(FATAL_ERROR "the client did not fly the server's ${_aircraft}:\n${_out}")
endif()

string(REGEX MATCHALL "drew aircraft [0-9]+, the [a-z0-9_-]+, [0-9]+ m away" _drew "${_out}")
list(LENGTH _drew _drawn)
if(OTHER_PLAYER)
    if(NOT _rcs MATCHES "^0;0;")
        message(FATAL_ERROR "the server and the other player exited ${_rcs}:\n${_err}")
    endif()
    if(NOT _drawn EQUAL 2)
        message(FATAL_ERROR "the client drew ${_drawn} other aircraft, and there are two - "
                            "the AI's and the other player's:\n${_out}")
    endif()
    if(NOT _out MATCHES "drew aircraft ([0-9]+), the pa28, ([0-9]+) m away")
        message(FATAL_ERROR "the client did not draw the other player's PA-28:\n${_out}")
    endif()
    if(CMAKE_MATCH_1 EQUAL _mine)
        message(FATAL_ERROR "it drew its own aircraft as the PA-28:\n${_out}")
    endif()
    set(_pa28 "${CMAKE_MATCH_1}")
    list(FILTER _drew EXCLUDE REGEX "the pa28")
endif()
if(NOT _drawn EQUAL 1 AND NOT OTHER_PLAYER)
    message(FATAL_ERROR "the client drew ${_drawn} other aircraft, and there is one:\n${_out}")
endif()
if(NOT _drew MATCHES "drew aircraft ([0-9]+), the c172p, ([0-9]+) m away")
    message(FATAL_ERROR "what it drew was not the AI's Cessna: ${_drew}")
endif()
if(CMAKE_MATCH_1 EQUAL _mine)
    message(FATAL_ERROR "it drew its own aircraft as another: ${_drew}")
endif()
set(_away "${CMAKE_MATCH_2}")
# **What another player's choice pins is what is drawn**; how its own
# aircraft was predicted is the plain test's to hold, and on CI's slow
# runners it failed this one for that alone (run 37598776651, linux-debug:
# put right 33.7 m with the PA-28 drawn as the PA-28).
if(OTHER_PLAYER)
    message(STATUS "the client drew the other player's PA-28, aircraft ${_pa28}, and the "
                   "AI's Cessna ${_away} m away")
    return()
endif()

# **Every word read is compared**, with `-DEVERY_WORD=ON` and frames held
# long enough that each reads several (SLOW_FRAMES): each word read on its own
# aircraft held against where it had flown by its own step - superseded by a
# newer word in the same frame or not, and if placed past the steps flown,
# once they are - or named (own_words_check.cmake), and only the newest
# compared of a frame put it right (frontend/own_words.hpp). That is all this
# case judges; how far it was put right is the plain slow case's. No switch is
# made, so a word dropped is one held a second and never flown: at most 2.
#
# Seen red comparing only each frame's newest, and with the hold taken out
# (docs/status, 2026-10-23).
if(EVERY_WORD)
    include("${CMAKE_CURRENT_LIST_DIR}/own_words_check.cmake")
    if(NOT _out MATCHES "heard ([0-9]+) words on its own aircraft over")
        message(FATAL_ERROR "the client did not say how many words it heard:\n${_out}")
    endif()
    set(_heard "${CMAKE_MATCH_1}")
    if(NOT _out MATCHES "predicted: ([0-9]+) corrections")
        message(FATAL_ERROR "the client did not say its corrections:\n${_out}")
    endif()
    set(_replays "${CMAKE_MATCH_1}")
    if(NOT _out MATCHES "([0-9]+) passes flown ticks behind")
        message(FATAL_ERROR "the client did not say how many passes flew behind:\n${_out}")
    endif()
    check_own_words("${_out}" ${_heard} ${_replays} 2 ${CMAKE_MATCH_1} _summary)
    message(STATUS "with its frames held ${SLOW_FRAMES} ms: ${_summary}")
    return()
endif()

# **Its prediction error held to the command-line client's bounds**, with
# `-DPREDICTED=ON`: where the server says its aircraft was, against where
# this client had flown it by the same step - under a metre for 95 updates in
# a hundred, 3 m at worst, the median under 5 cm, over 600 updates at least
# (server_paced_prediction.cmake's, for glideslope_cli). And with
# `-DSERVER_PACE`, flown within 2 percent of it.
if(PREDICTED)
    if(NOT _out MATCHES "prediction error: ([0-9]+) updates compared, the median ([0-9]+)\\.([0-9][0-9][0-9]) m, the worst ([0-9]+)\\.([0-9][0-9][0-9]) m, the 95th percentile ([0-9]+)\\.([0-9][0-9][0-9]) m, ([0-9]+) a metre or more")
        message(FATAL_ERROR "the client did not say its prediction error:\n${_out}")
    endif()
    set(_compared ${CMAKE_MATCH_1})
    math(EXPR _median_mm "${CMAKE_MATCH_2} * 1000 + ${CMAKE_MATCH_3}")
    math(EXPR _worst_mm "${CMAKE_MATCH_4} * 1000 + ${CMAKE_MATCH_5}")
    math(EXPR _p95_mm "${CMAKE_MATCH_6} * 1000 + ${CMAKE_MATCH_7}")
    # How many were a metre or more is said, not judged: the 95th
    # percentile is.
    set(_over ${CMAKE_MATCH_8})
    # **Flown, not a wreck**: a wreck's error is nought, and one flown again
    # from its start is put right by the whole way there - 7,064 m on CI's
    # Ubuntu release, the F-15C flown into the ground by the test pilot
    # (docs/status, 2026-11-22).
    if(NOT _out MATCHES "([0-9]+) words on its own aircraft said it was a wreck")
        message(FATAL_ERROR "the client did not say whether its aircraft was a wreck:\n${_out}")
    endif()
    if(NOT CMAKE_MATCH_1 EQUAL 0)
        message(FATAL_ERROR "its aircraft was a wreck in ${CMAKE_MATCH_1} words: what it "
                            "predicted was not flown:\n${_out}")
    endif()
    if(NOT _out MATCHES "paced: flown at ([0-9]+)\\.([0-9][0-9][0-9]) of this machine's clock")
        message(FATAL_ERROR "the client did not say its pace:\n${_out}")
    endif()
    math(EXPR _pace_thousandths "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
    string(CONCAT _line "${_compared} updates compared, the worst error ${_worst_mm} mm, the "
                        "95th percentile ${_p95_mm} mm, the median ${_median_mm} mm, "
                        "${_over} a metre or more; flown at ${_pace_thousandths} thousandths "
                        "of real time")
    if(_p95_mm GREATER 1000 OR _worst_mm GREATER 3000 OR _median_mm GREATER 50)
        message(FATAL_ERROR "its prediction was off by more than its bounds: ${_line}\n${_out}")
    endif()
    if(_compared LESS 600)
        message(FATAL_ERROR "only ${_compared} updates were compared: ${_line}\n${_out}")
    endif()
    if(DEFINED SERVER_PACE)
        if(NOT SERVER_PACE MATCHES "^([0-9])\\.([0-9]?[0-9]?[0-9]?)$")
            message(FATAL_ERROR "SERVER_PACE is a fraction such as 0.6, not '${SERVER_PACE}'")
        endif()
        string(SUBSTRING "${CMAKE_MATCH_2}000" 0 3 _fraction)
        math(EXPR _server_thousandths "${CMAKE_MATCH_1} * 1000 + 1${_fraction} - 1000")
        math(EXPR _apart "${_pace_thousandths} - ${_server_thousandths}")
        if(_apart LESS 0)
            math(EXPR _apart "0 - ${_apart}")
        endif()
        # Two percent of the server's pace.
        math(EXPR _most "${_server_thousandths} * 2 / 100")
        if(_apart GREATER _most)
            message(FATAL_ERROR "it did not fly within 2 percent of the server's pace of "
                                "${SERVER_PACE}: ${_line}\n${_out}")
        endif()
    endif()
    message(STATUS "its prediction: ${_line}")
endif()

if(NOT _out MATCHES "predicted: ([0-9]+) corrections, the worst ([0-9.]+) m, ([0-9]+) too large to hide")
    message(FATAL_ERROR "the client did not say how its prediction went:\n${_out}")
endif()
set(_corrections "${CMAKE_MATCH_1}")
set(_worst "${CMAKE_MATCH_2}")
set(_snapped "${CMAKE_MATCH_3}")
# **Put right all through, whatever the frame rate.** A correction is made
# once a frame that heard a word on its own, from the newest; the client
# counts both, and they must agree - not a count a slow machine's few frames
# miss.
# The words are held to the server's rate: 25 for each second it simulates,
# from the first to the last heard, four in five of them at least; and 20 at
# least in all, the floor that says the prediction was heard all through (75
# came from a Windows debug server that could not keep real time).
if(NOT _out MATCHES "heard ([0-9]+) words on its own aircraft over ([0-9]+)\\.([0-9][0-9]) s of the server's time, in ([0-9]+) frames")
    message(FATAL_ERROR "the client did not say what it heard of its own:\n${_out}")
endif()
set(_words "${CMAKE_MATCH_1}")
math(EXPR _span_cs "${CMAKE_MATCH_2} * 100 + ${CMAKE_MATCH_3}")
set(_frames "${CMAKE_MATCH_4}")
if(NOT _corrections EQUAL _frames)
    message(FATAL_ERROR "${_corrections} corrections, but ${_frames} frames heard a word on "
                        "its own - one each:\n${_out}")
endif()
math(EXPR _least "${_span_cs} * 25 * 4 / 500")
if(_words LESS 20 OR _words LESS _least)
    message(FATAL_ERROR "only ${_words} words heard on its own over ${_span_cs} hundredths "
                        "of a second of the server's time, where at least ${_least} and 20 "
                        "were due:\n${_out}")
endif()
# **Held long, as asked**: a flag read as nought held nothing and passed
# untested, so the frames are checked to have been as long as the holds.
if(DEFINED SLOW_FRAMES)
    if(NOT _out MATCHES "own aircraft's longest frame ([0-9]+) ms")
        message(FATAL_ERROR "the client did not say how long its frames were:\n${_out}")
    endif()
    if(CMAKE_MATCH_1 LESS SLOW_FRAMES)
        message(FATAL_ERROR "its longest frame was ${CMAKE_MATCH_1} ms, shorter than the "
                            "${SLOW_FRAMES} ms every hold was:\n${_out}")
    endif()
endif()
# **A frame the machine mostly took is counted apart**
# (frontend::MachineStalls; server_paced_prediction.cmake pins it): CI's
# Windows release once held this client's frame 3,613 ms against the 700 ms
# asked, and it was put right by 52.6 m (run 39686519535). The corrections
# across each such stall - the server's catching up and the 60 words after -
# are named, not judged; every one after is, and the held frames are this
# client's own sleeps, so they are never counted apart.
include("${CMAKE_CURRENT_LIST_DIR}/machine_stalls_check.cmake")
check_machine_stalls("${_out}" corrections "${_corrections}" _stall_summary)
set(_stalls "; ${_stall_summary}")
if(NOT _snapped EQUAL 0 OR _worst GREATER_EQUAL 20)
    message(FATAL_ERROR "its own aircraft was put right too far to hide:\n${_out}")
endif()
# Which the worst was - while the clocks' difference was learnt, or once it
# was known - said whether or not it passed, for a run worth reading.
set(_which "")
if(_out MATCHES "(the worst while its clocks' difference was learnt [0-9.]+ m, and once it was known [0-9.]+ m)")
    set(_which "; ${CMAKE_MATCH_1}")
endif()
# **The situation asserted built**: away from its session as long as it was
# held, and, read late, her levers' round trip at joining as long as the
# hold - less a step's rounding - with the steps owed counted from the word
# she was begun on, not from it.
if(DEFINED SLOW_START)
    if(NOT _out MATCHES "built its flight; away from its session ([0-9]+)\\.([0-9]) s")
        message(FATAL_ERROR "the client did not say how long it was away:\n${_out}")
    endif()
    math(EXPR _away_ds "${CMAKE_MATCH_1} * 10 + ${CMAKE_MATCH_2}")
    string(REGEX REPLACE "\\..*" "" _held_s "${SLOW_START}")
    math(EXPR _held_ds "${_held_s} * 10")
    if(_away_ds LESS _held_ds)
        message(FATAL_ERROR "away ${_away_ds} tenths of a second, less than the ${SLOW_START} s "
                            "it was held:\n${_out}")
    endif()
    string(APPEND _which "; away ${_away_ds} tenths of a second before joining")
endif()
if(DEFINED LEVERS_READ_LATE)
    if(NOT _out MATCHES "joined: counted from the word begun on, the server reading her asking (-?[0-9]+) steps from it, at [0-9.]+ of this client's pace; her levers' round trip at joining ([0-9]+) steps")
        message(FATAL_ERROR "her steps owed were not counted from the word begun on:\n${_out}")
    endif()
    set(_trip "${CMAKE_MATCH_2}")
    math(EXPR _least_trip "${LEVERS_READ_LATE} * 120 / 1000 - 1")
    if(_trip LESS _least_trip)
        message(FATAL_ERROR "her levers' round trip at joining was ${_trip} steps, under the "
                            "${_least_trip} her levers read ${LEVERS_READ_LATE} ms late make:\n${_out}")
    endif()
    if(NOT _out MATCHES "joined: begun on the word at [0-9.]+ s, ([0-9]+) steps flown on")
        message(FATAL_ERROR "the client did not say what it flew on at joining:\n${_out}")
    endif()
    string(APPEND _which "; her round trip at joining ${_trip} steps, ${CMAKE_MATCH_1} flown on "
           "from the word begun on")
endif()
message(STATUS "the client flew aircraft ${_mine} on the server, and drew the AI "
               "${_away} m away; ${_corrections} corrections in ${_frames} frames from "
               "${_words} words, the worst ${_worst} m${_which}${_stalls}")
