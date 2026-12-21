# client_swaps_flaps_moving.cmake - the client with the window, taking
# an aircraft over or back while her flaps are moving, begins its
# prediction with them where the server's are: a Short S.23, whose motor
# winds them, and a C172P, whose kinematic runs them in degrees. And the
# same with its prediction let go of, and on joining again.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -DSWAP=back|over|let_go|again -DAIRCRAFT=short_s23|c172p
#         [-DKEEPER=<glideslope_cli>, for again]
#         -P client_swaps_flaps_moving.cmake
#
# **Built, not hoped for.** The client with the window flies her (the
# server running one AI aircraft besides) through a relay holding every
# datagram 100 ms each way. **Back**: it joins her flaps up, lowers her
# flap lever a notch a second in (`--press-after 1 F`), hands her to the AI
# while her flaps run out (`--hand-over-after`), which holds the lever, and
# takes her back eight seconds in (`--take-back-after 8`). While the AI has
# her, this client's own flight is not flown, so its flaps are where she was
# handed over. Taken back, it asks her levers (`WATCH` of its own), begins
# its prediction from the update that says them, and says where its
# prediction's flaps began, where the server said they were, her lever, and
# where they had been. The shot, at twelve seconds, waits until the server
# has said the pilot has her and has flown an input sent since. **Over**:
# the server's own AI flies one (`AIRCRAFT`, below); the client rides along
# in her and takes her over eight seconds in, and says the same, and how
# many steps its prediction flew on from the word that gave her.
#
# **Let go of** (`let_go`): it lowers her flap lever as for `back`, and
# hears the server's words on her as not finite (`--test-nan-words-at`)
# for a while - three seconds from five seconds in for the S.23, a second
# from two and a half for the C172P (`--test-nan-words-for`). Its
# prediction is let go of at the first (Flight::let_go_if_lost) and stands
# where it was lost, flown no further, while the server's flaps run on.
# Begun again, it asks her levers, begins from the first finite word that
# says them, and says where its prediction's flaps began, where told, her
# lever, and where they had been. **Again** (`again`): it lowers her lever
# as for `back`, stalls two seconds in (`--stall-after 2`), is let go by
# the server (`--timeout 30`, the long one every test uses: the stall ends on the let-go, not a clock) and joins again by itself - its aircraft out of
# the sky and a new one given, her flaps where the session's start has
# them - with the flight it kept from the old session, whose flaps its own
# lever ran on. A command-line client keeps the server running across the
# gap, as client_joins_again.cmake's does. Joined again, it asks her levers,
# is not given her until they are said (Online::taken_over), and says the
# same as at a take-over; nothing is flown on.
#
# **Seen red**: the S.23 back with the client not putting her flaps where it
# was told - begun at 0.0545, where she was handed over, the server's at
# 0.1411; the S.23 over with her flaps not put where told in the flown-on
# adopt - begun at 0.0000, her own S.23's, the server's at 0.2691; the C172P
# over with her flaps put on `fcs/flap-pos-norm`, as before protocol 26,
# which her kinematic does not read back - begun at 0.0000, her own
# C172P's, the server's at 0.3305. And the C172P back: see
# docs/status/2026-12-01-a-client-at-a-swap-begins-every-aircrafts-flaps-where-they-are.md.
#
# **Seen red** let go of and joined again, with the fix out: see
# docs/status/2026-12-02-the-window-client-begins-her-flaps-where-they-are-after-a-let-go-and-on-joining-again.md.
#
# **Its handshake tries for up to five minutes**, as every window client's
# with `--after-ready` does: the server builds her S.23 before it admits the
# client, and on CI's Ubuntu debug runner it admitted it after the default
# five seconds had gone ("cannot reach").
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
set(_store "${WORK}/flaps_moving.sqlite")
set(_shot "${WORK}/flaps_moving.bmp")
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

# **SWAP**: `back` (the default), or `over` - the server's own AI flies an
# S.23 (a plan of hers, written below) and, from its start, her flap lever
# full down (`--test-ai-flap-lever 0 1`, a test's hook on an AI's lever,
# never a player's), so her motor is winding her flaps out; the client,
# its own an S.23 too, takes her over eight seconds in.
if(NOT DEFINED SWAP)
    set(SWAP back)
endif()
# **Two aircraft, for the two kinds of flap, and nine left out**: the
# window client's path - her levers asked, her flaps put where they say
# (sim::Aircraft::put_flaps_at) - is one for every aircraft; what differs is
# how her flaps are moved and put, a motor (the S.23's) or a kinematic in
# degrees (the C172P's and the nine others'). The 737-300, 747-400, 787-8,
# A320, A380, C182, Learjet 35A, Mosquito FB.VI and PA-28 are left out of
# the window client for that reason: every one of the eleven is put and
# kept at her flaps in sim's unit tests, and flown across a swap by
# glideslope_cli (cli_swaps_every_aircrafts_flaps.cmake), whose let-go and
# joining again begin a new aeroplane at the flaps told as its swaps do.
# **AIRCRAFT**: `short_s23` (the default), whose motor winds her flaps for
# a minute, at most a sixtieth of their travel a second; or `c172p`, whose
# flaps a kinematic runs in degrees, said over their travel since protocol
# 26 - 0 to 10 of her 30 degrees in two seconds, a sixth of their travel a
# second. Taken over, her AI takes her lever a notch down four seconds in
# (`--test-ai-flap-lever 4 0.3333`), so that her flaps are at 10 degrees
# when she is taken over, and run in on the client's own lever, up, once she
# is. Taken back, the client's own lever is put full down a second in
# (three notches, a tenth of a second apart), four seconds of her
# kinematic, and she is handed over half a second later, her flaps not a
# third of the way out - on linux-debug her hand-over is heard a second or
# so after it is asked - so that where she was handed over is not where
# they stop. With one notch and the hand-over at two seconds, they had
# stopped at it before she was handed over (had 0.3333, told 0.3333).
if(NOT DEFINED AIRCRAFT)
    set(AIRCRAFT short_s23)
endif()
if(AIRCRAFT STREQUAL "short_s23")
    set(_speed 95)
    set(_ai_lever 0 1)
    set(_presses --press-after 1 F)
    set(_hand_over 3)
    set(_rate 167) # ten-thousandths of their travel a second, at most
    set(_nan_words --test-nan-words-at 600 --test-nan-words-for 3)
elseif(AIRCRAFT STREQUAL "c172p")
    set(_speed 80)
    set(_ai_lever 4 0.3333)
    set(_presses --press-after 1 F --press-after 1.1 F --press-after 1.2 F)
    set(_hand_over 1.5)
    set(_rate 1667)
    set(_nan_words --test-nan-words-at 300 --test-nan-words-for 1)
else()
    message(FATAL_ERROR "AIRCRAFT is short_s23 or c172p, not ${AIRCRAFT}")
endif()
set(_ai_plan)
if(SWAP STREQUAL "over")
    file(WRITE "${WORK}/ai.plan"
         "aircraft ${AIRCRAFT}\n"
         "start -33.905 151.290 3000 0 ${_speed}\n"
         "waypoint THE_HEADS -33.832 151.292 3000 ${_speed} flyover\n"
         "waypoint BRIDGE -33.852 151.211 2500 ${_speed} flyover\n")
    set(_ai_plan --plan "${WORK}/ai.plan" --test-ai-flap-lever ${_ai_lever})
elseif(NOT SWAP MATCHES "^(back|let_go|again)$")
    message(FATAL_ERROR "SWAP is back, over, let_go or again, not ${SWAP}")
endif()

if(SWAP STREQUAL "over")
    set(_swap --ride-along --take-over-after 8)
elseif(SWAP STREQUAL "let_go")
    set(_swap ${_presses} ${_nan_words})
elseif(SWAP STREQUAL "again")
    set(_swap ${_presses} --stall-after 2)
else()
    set(_swap ${_presses} --hand-over-after ${_hand_over} --take-back-after 8)
endif()
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
# The client connects once the server is flying (client.cmake says why).
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
set(_client_args --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft ${AIRCRAFT} --shot "${_shot}" --shot-at 1440 --view cockpit
            ${_swap} --after-ready "${_ready}")
if(SWAP STREQUAL "again")
    # **Joining again, a command-line client keeps the server running** across
    # the gap between the window client's two sessions, until its shot exists.
    # The keeper's key's public half begins f661fe1f (see server_slots.cmake).
    glideslope_execute_process(
        COMMAND "${KEEPER}" connect "127.0.0.1:${PORT}" "${_key}" 300
                --after-ready "${_ready}" --until-exists "${_shot}"
                --key e94098d673c95d5361083f2de65d653ab59f17b3141ebca6ee8e6fa488291f26
        COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
                --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
                --seed 1 --until-input-ends --seconds 600
        COMMAND "${CLIENT}" ${_client_args} --server 127.0.0.1 ${_relay} --server-key ${_key}
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
else()
    glideslope_execute_process(
        # The server's standard output goes to the relay, which passes it to
        # standard error and stops when it ends; the client's is what is read.
        COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
                --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
                ${_ai_plan}
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
                --seed 1 --until-input-ends --seconds 600
        COMMAND "${CLIENT}" ${_client_args} --server 127.0.0.1 ${_relay} --server-key ${_key}
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
endif()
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
if(NOT _err MATCHES "asked for ${AIRCRAFT}, and flies it\n")
    message(FATAL_ERROR "the server did not give the ${AIRCRAFT} asked for:\n${_err}")
endif()
if(SWAP STREQUAL "over")
    if(NOT _out MATCHES "glideslope: took over aircraft [0-9]+, the ${AIRCRAFT}")
        message(FATAL_ERROR "the client did not take the AI's ${AIRCRAFT} over:\n${_out}")
    endif()
elseif(SWAP STREQUAL "let_go")
    if(NOT _err MATCHES "the prediction of the ${AIRCRAFT} went to a number not finite at its step [0-9]+ - the server's word's uvw_mps\\[0\\] - and is let go of")
        message(FATAL_ERROR "the client did not let its prediction go:\n${_err}\n${_out}")
    endif()
elseif(SWAP STREQUAL "again")
    if(NOT _out MATCHES "let go by the server: refused BAD_HANDSHAKE after [0-9.]+ s of nothing; joining again\n")
        message(FATAL_ERROR "the client was not let go:\n${_out}\n${_err}")
    endif()
    if(NOT _out MATCHES "glideslope: joined again: the server gave this client aircraft [0-9]+, the ${AIRCRAFT}\n")
        message(FATAL_ERROR "the client did not join again in a ${AIRCRAFT}:\n${_out}\n${_err}")
    endif()
    if(NOT _out MATCHES "the shot drawn [0-9.]+ s past its tick; joined again, and flown by an input sent since")
        message(FATAL_ERROR "the shot was drawn before the client had joined again and "
                            "flown:\n${_out}")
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
# her (Prediction::adopt), her flaps put where it said at its step and then
# flown the steps since on the client's own lever, up: so they are begun
# where told less what her flaps run in over those steps - her rate
# (`_rate`) times the steps flown, which the client says - within a
# hundredth (linux-debug, the C172P: told 0.3291, begun 0.2958, 0.0333 flown
# on). **Taken back**, her prediction is begun from the word that told
# them, and nothing flown on: within a thousandth. **And in both, where they
# had been differs from where told** by more than a hundredth - the
# aircraft left behind's, up, or where she was handed over - so that a
# client that kept them would be told otherwise.
if(SWAP STREQUAL "over")
    if(NOT _out MATCHES "glideslope: taken over, her flaps told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever; her prediction's ([0-9])\\.([0-9][0-9][0-9][0-9]), flown on to now, ([0-9]+) steps; they had been ([0-9])\\.([0-9][0-9][0-9][0-9])")
        message(FATAL_ERROR "taken over, the client did not say where its prediction's flaps "
                            "began:\n${_out}")
    endif()
    math(EXPR _told "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
    math(EXPR _lever "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
    math(EXPR _begun "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
    set(_steps "${CMAKE_MATCH_7}")
    math(EXPR _had "${CMAKE_MATCH_8} * 10000 + 1${CMAKE_MATCH_9} - 10000")
    math(EXPR _expected "${_told} - ${_rate} * ${_steps} / 120")
    if(_expected LESS 0)
        set(_expected 0)
    endif()
    set(_within 100)
elseif(SWAP STREQUAL "again")
    # **Joined again, nothing is flown on**: she is begun from the word that
    # said her levers, within a thousandth.
    if(NOT _out MATCHES "glideslope: joined again, her flaps told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever; her prediction's ([0-9])\\.([0-9][0-9][0-9][0-9]), flown on to now, ([0-9]+) steps; they had been ([0-9])\\.([0-9][0-9][0-9][0-9])")
        message(FATAL_ERROR "joined again, the client did not say where its prediction's "
                            "flaps began:\n${_out}")
    endif()
    math(EXPR _told "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
    math(EXPR _lever "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
    math(EXPR _begun "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
    set(_steps "${CMAKE_MATCH_7}")
    math(EXPR _had "${CMAKE_MATCH_8} * 10000 + 1${CMAKE_MATCH_9} - 10000")
    if(NOT _steps EQUAL 0)
        message(FATAL_ERROR "joined again, her prediction was flown on ${_steps} steps, "
                            "not begun from the word:\n${_out}")
    endif()
    set(_expected ${_told})
    set(_within 10)
else()
    if(SWAP STREQUAL "let_go")
        set(_why "let go of")
    else()
        set(_why "taken back")
    endif()
    if(NOT _out MATCHES "glideslope: ${_why}, her prediction's flaps begun at ([0-9])\\.([0-9][0-9][0-9][0-9]), told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever; they had been ([0-9])\\.([0-9][0-9][0-9][0-9])")
        message(FATAL_ERROR "${_why}, the client did not say where its prediction's flaps "
                            "began:\n${_out}")
    endif()
    # In ten-thousandths, CMake having no floating point.
    math(EXPR _begun "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
    math(EXPR _told "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
    math(EXPR _lever "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
    math(EXPR _had "${CMAKE_MATCH_7} * 10000 + 1${CMAKE_MATCH_8} - 10000")
    set(_steps 0)
    set(_expected ${_told})
    set(_within 10)
endif()
message(STATUS "${SWAP}: the ${AIRCRAFT}'s flaps told at ${_told}/10000, her lever "
               "${_lever}/10000, had been ${_had}/10000; her prediction began them at "
               "${_begun}/10000, ${_steps} steps flown on, ${_expected}/10000 expected")
math(EXPR _moved "${_told} - ${_had}")
if(_moved LESS 0)
    math(EXPR _moved "0 - ${_moved}")
endif()
# Joined again, her new aircraft's flaps are where the session's start has
# them, up, or just begun to run out on this client's lever: it is where
# they had been - the old flight's, run on by that lever - that must differ.
if((_told LESS_EQUAL 50 AND NOT SWAP STREQUAL "again") OR _moved LESS_EQUAL 100)
    message(FATAL_ERROR "the server told her flaps at ${_told}/10000, where they had been "
                        "${_had}/10000: so the test tests nothing:\n${_out}")
endif()
math(EXPR _off "${_begun} - ${_expected}")
if(_off LESS -${_within} OR _off GREATER ${_within})
    message(FATAL_ERROR "her prediction began her flaps at ${_begun}/10000, where the server "
                        "said ${_told}/10000 and ${_steps} steps flown on from it put them at "
                        "${_expected}/10000:\n${_out}")
endif()
