# client_joins_s23_flaps_out.cmake - a client joining a Short S.23 whose
# flaps are out begins its prediction with them out, and keeps them there.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> [-DSLIPPING=1] [-DGIVING=<steps>]
#         [-DAFTER=<s>] [-DDELAY=<ms>] [-DPLAIN=1] [-DSHORT_TIMEOUT=ON]
#         -P client_joins_s23_flaps_out.cmake
#
# **With SLIPPING, on a server letting steps slip** (`--test-slip 0.5 200`),
# as a loaded runner's does (nightly 48743418200, run 5 of 5): the steps it
# owes are let go, not flown, so its word is fewer steps on from her joining
# than this client's clock, and her prediction begins by flying the steps
# between - all of them before her first input, which the server flies on the
# levers it holds her on. Flown on this client's own untouched stick, flaps
# up, her motor wound them in for as long: 9973/10000 on that night, and
# 9879 here (136 steps caught up). Built, not hoped for: it fails unless the
# prediction began by catching up at least twelve steps more than the slip
# held at her join - a tenth of a second, more than her motor needs to wind
# her flaps in past the thousandth this allows. **The slip is held at her join** (`--test-slip-at-join`), as her
# client first asks for her levers (`WATCH`) and before any word with them,
# which she begins on - and said once. On the clock alone the slip fell where
# it fell, and a client quick to build her began on the first word, before
# any slip since joining - 9 caught up on macOS release (run 49664532664)
# where a slower build began 1.1 s on with 137. Held at her levers alone,
# the time giving her the aircraft took (her terrain loaded, 2.6 s in a debug
# build) outweighed it and none were, while her client counted from its stay
# and not its initiation; the server let those steps slip, a count no real
# server makes, until it did (2026-12-17). AFTER, the client's wait before
# joining (1 s), is for a run by hand joining later; seen red with the slip
# on the clock alone and a join begun at once.
#
# **With GIVING, a giving that takes seconds** (`--test-hold-giving`): the
# server is held up that many steps more as it gives her the aircraft, on
# every build, and catches up or lets slip what is owed for it as any
# hold-up's (`--test-say-slipped` says which). Her client counts the steps
# owed at her join as the round trip her asking for her levers (`WATCH`)
# took - after the giving - from the word she begins on. The scene says
# where her first words were placed - her clocks' difference, first known,
# against that word - and what the server's clock gained on the wall's
# between the two words (`--test-say-owed`), and holds no bound on them:
# beside 40 busy loops the placement less that gain was out of -12..+7 in
# 6 of 11 runs (-1 to 169). The rule's bound, -12 to +7, is derived and held in the unit
# test of it, on a stated clock (docs/status/
# 2026-12-17-a-joins-steps-owed-count-from-her-levers-asked.md).
# Counted from her stay, as before 2026-12-17, she began 24 steps behind
# (the relay's round trip), giving held or not; counted from her initiation,
# 526 steps too far on, the server having let the held giving slip.

# **With SHORT_TIMEOUT, a giving held past the server's `--timeout`** (4 s,
# where it is 30 otherwise; with GIVING, and one player, `--players 1`, the only way
# the server takes a hold that long): the server reads nothing while it
# gives her the aircraft, so that silence is its own. Counted from her
# initiation, a giving as long as the timeout let her go in the pass that
# admitted her - beside 40 busy loops her terrain took 27 s in a debug build,
# and the giving was held twice in 3 of 12 runs, her client let go and
# joining again. Counted from her answer, she is not let go: the scene
# fails on any client let go for silence, and on the giving held more than
# once (docs/status/
# 2026-12-20-a-joiner-is-not-let-go-for-the-servers-own-giving.md).
#
# **With DELAY, a relay slower than a second's round trip** (`--delay` each
# way, 100 ms unless given): at 600 ms her first asking for her levers is
# answered 1.2 s after it went, after she has asked again (once a second),
# and the levers carry the number of the asking they answer (net::Watch::
# asking, since protocol 38). Counted from the newest asking sent, as
# before, she flew 0.2 s of a 1.2 s trip, 120 steps short; counted from the
# one answered, the whole trip. The scene asserts the situation - asked at
# least twice, begun on the first's answer - and her catch-up at least the
# trip less twelve steps, 132: the client's own count, which beside 40 busy
# loops stayed about a round trip (docs/status/
# 2026-12-17-the-command-line-client-counts-its-joins-from-the-asking-answered.md).
#
# **With PLAIN, a client that asks for no levers** (plain `--predict`, not
# `--from-held`): it sends inputs from its stay's start, and the word it
# begins on, the first with her, comes a round trip after; so the steps it
# flies from that word - its inputs since - are the round trip, giving held
# or not. The scene says where her first words were placed and asserts her
# catch-up at least the relay's trip less six steps, 18 (24 measured, as
# before this was looked at: the plan's "a round trip behind" did not hold
# here). Seen red with none of those inputs flown: none caught up. And it
# holds her first words within 6 steps of the word she began on, counted
# from what the server owed at that word and her round trip (protocol 42,
# below): 0 to +3 in 11 of 12 joins beside 40 busy loops and +12 in one, its
# own machine stalled 292 ms before she was placed; -1 and 0 quiet; seen red
# with 20 steps too many counted, -21. Where a pass of a quarter of a second
# or more came before she was placed - a stall - the late side is +12, the
# measured worst (below). Asking
# for no levers, she begins her flaps where her model has them, so the
# flaps are not held here: that is the levers' scenes' to hold.
#
# **Built, not hoped for.** The server starts its player on final to
# Sydney's 16R (`--players-on-final YSSY/16R`), her landing flap out: the
# S.23's flaps are wound by a motor, a minute end to end, so a prediction
# begun with them up runs a minute behind the server's. The command-line
# client joins as the window client does (`--predict --from-held`): it asks
# for its own aircraft's levers (`WATCH`), begins its prediction when it has
# them, and flies what the server held her on, through a relay holding every
# datagram 100 ms each way, so that every word from the server is put right
# from and the steps since flown again. It says (`--heard`) where its
# prediction's flaps began, where the server said they were and its lever,
# and the least and most they were after.
#
# **What must hold**: the server said her flaps out (0.99 at least); the
# prediction began them within a thousandth of where it said; and never had
# them more than a thousandth less after, put right and flown again over
# twenty seconds of the session's clock and every word in them - at least
# a hundred compared. Seen red with the client beginning her flaps at 0, as
# glideslope_cli did before protocol 19: begun at 0.0000, and the least 0.
#
# **What it does not show**: a replay gone wrong. Her lever and her flaps
# are both out, so a replay that wound her motor on again would leave them
# there; a moving motor put back and replayed is
# a_copy_of_the_short_s23_put_back_from_her_state_has_her_flaps_where_her_motor_left_them's
# and the every-aircraft replay test's, in the unit tests. Nor a join while
# her motor still winds - an AI's S.23 taken over, or her own taken back
# from the AI - which is its own item in the plan.
#
# **On the session's clock and its events**: the client stays until it has
# heard its own aircraft for twenty simulated seconds (`--until-held 20`),
# the server until its client has gone (`--until-empty`), and the relay
# until the server has (`--until-input-ends`).
#
# It needs the DEM's tiles, so without the network it reports itself skipped
# (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/flaps_out.sqlite")
file(REMOVE "${_store}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
            --players-on-final YSSY/16R
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

if(NOT DEFINED AFTER)
    set(AFTER 1)
endif()
if(NOT DEFINED DELAY)
    set(DELAY 100)
endif()
set(_flies --predict --from-held)
# **Her flight held building** (`-DBEGIN_HELD=<s>`, glideslope_cli's
# `--test-begin-held`): as the window's `--slow-start`, her prediction is
# begun that long after her levers were read.
if(DEFINED BEGIN_HELD)
    list(APPEND _flies --test-begin-held ${BEGIN_HELD})
endif()
if(PLAIN)
    # Her test pilot flies her (frontend::test_pilot), which states her
    # gear as every client flying her must: down, on final.
    set(_flies --predict --gear down)
endif()
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(_heard "${WORK}/heard.txt")
file(REMOVE "${_heard}")
# Slipping, the session's clock runs on past the steps let slip, so twenty
# seconds of it hold half the words: forty are stayed for.
set(_slip)
set(_held_s 20)
if(SLIPPING)
    set(_slip --test-slip 0.5 200 --test-slip-at-join)
    set(_held_s 40)
endif()
set(_giving --test-say-owed)
# **A server behind real time by a set factor** (`-DSERVER_PACE=<fraction>`,
# its `--test-pace`): glideslope_cli counts the round trip in the server's
# steps, at its pace, as the window does.
if(DEFINED SERVER_PACE)
    list(APPEND _giving --test-pace ${SERVER_PACE})
endif()
if(DEFINED GIVING)
    list(APPEND _giving --test-hold-giving ${GIVING} --test-say-slipped)
endif()
set(_timeout 30)
if(SHORT_TIMEOUT)
    set(_timeout 4)
    # Built, not hoped for: the hold is past the timeout.
    if(NOT DEFINED GIVING)
        message(FATAL_ERROR "SHORT_TIMEOUT is a giving held past it, and there is none without GIVING")
    endif()
    math(EXPR _held_ms "${GIVING} * 1000 / 120")
    math(EXPR _timeout_ms "${_timeout} * 1000")
    if(NOT _held_ms GREATER _timeout_ms)
        message(FATAL_ERROR "the giving is held ${_held_ms} ms, not past the ${_timeout} s timeout")
    endif()
    list(APPEND _giving --players 1)
endif()
# **WINDOW, the client with the window** (`--headless`, drawing offscreen),
# joined as a person joins: it flies 30 s (its tick 3,600) and says where
# her first words were placed, as glideslope_cli says it.
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
if(WINDOW)
    include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")
    # Its leaks judged by whose they are (client.cmake), not its exit code.
    set(ENV{LSAN_OPTIONS} "exitcode=0")
    unset(ENV{DISPLAY})
    unset(ENV{WAYLAND_DISPLAY})
    set(_shot "${WORK}/window.bmp")
    file(REMOVE "${_shot}")
    # The addresses are written in the commands, where test_ports.cmake
    # reads them: so a command of its own for each client.
    glideslope_run_programs(
        COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 320x240 --screen flight
                --aircraft short_s23 --server 127.0.0.1 ${_relay} --server-key ${_key}
                --connect-wait 120 --after-ready "${_ready}" --shot "${_shot}" --shot-at 3600
                --stdout "${_heard}"
        COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
                --data "${DATA}" --timeout ${_timeout} --store "${_store}" --ready-file "${_ready}"
                --players-on-final YSSY/16R ${_slip} ${_giving}
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay ${DELAY} --jitter 0
                --loss 0 --seed 1 --until-input-ends --seconds 900
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
else()
    glideslope_run_programs(
        COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 600 --after ${AFTER}
                --aircraft short_s23 ${_flies} --until-held ${_held_s}
                --heard "${_heard}"
        COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
                --data "${DATA}" --timeout ${_timeout} --store "${_store}" --ready-file "${_ready}"
                --players-on-final YSSY/16R ${_slip} ${_giving}
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay ${DELAY} --jitter 0
                --loss 0 --seed 1 --until-input-ends --seconds 900
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
endif()
# What the programs said, kept for a run read by hand.
file(WRITE "${WORK}/said.txt" "${_out}\n${_err}")
if(WINDOW)
    glideslope_judge_leaks("${_err}")
endif()
if(NOT _rcs STREQUAL "0;0;0")
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
endif()
if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
    message(FATAL_ERROR "the S.23 was a wreck:\n${_out}\n${_err}")
endif()
# The server's stdout reaches standard error through the relay.
if(NOT _err MATCHES "asked for short_s23, and flies it\n")
    message(FATAL_ERROR "the server did not give the S.23 asked for:\n${_err}")
endif()
if(NOT _err MATCHES "short_s23 starts on final to YSSY 16R")
    message(FATAL_ERROR "the server did not start her on final:\n${_err}")
endif()

file(READ "${_heard}" _said)
if(WINDOW)
    if(NOT EXISTS "${_shot}")
        if(_err MATCHES "no GPU|could not|device")
            glideslope_cannot_draw("${_err}")
        endif()
        message(FATAL_ERROR "the client with the window drew nothing:\n${_said}\n${_err}")
    endif()
    if(NOT _said MATCHES "glideslope: its clocks' difference, first known, (-?[0-9]+) steps from the word it began on, at ([0-9.]+) s")
        message(FATAL_ERROR "the client with the window did not say where her first words "
                            "were placed:\n${_said}")
    endif()
    set(_placed "${CMAKE_MATCH_1}")
    set(_began_at "${CMAKE_MATCH_2}")
    if(DEFINED GIVING)
        string(REGEX MATCHALL "held the giving of a player's aircraft up for ${GIVING} steps"
               _held_givings "${_err}")
        list(LENGTH _held_givings _givings)
        if(NOT _givings EQUAL 1)
            message(FATAL_ERROR "the server said ${_givings} givings held up for ${GIVING} "
                                "steps, not the one for her one join:\n${_err}")
        endif()
    endif()
    message(STATUS "the client with the window: her clocks' difference, first known, "
                   "${_placed} steps from the word she began on (${_began_at} s)")
    # **The round trip flown on from the word that began her again**: begun
    # again on her first word in the loop and flown no further (before
    # 2026-12-17), her first words were a round trip behind, 25 and 28
    # steps quiet. Her levers' round trip through this relay, 100 ms each
    # way, is at least 24 steps less a step of rounding at each end: 22 or
    # more flown, on every machine however loaded. **Where she was placed
    # is said, and held to no bound**: quiet -2 to 3, but beside 40 busy
    # loops the server lets steps slip or catches up after that word, by
    # more than the round trip that tells the two starts apart - -25 with
    # 2,358 let slip, 12 caught up (docs/status/
    # 2026-12-17-the-windows-join-on-her-levers-counts-her-levers-round-trip.md).
    if(NOT _said MATCHES "glideslope: joined: begun on the word at [0-9.]+ s, ([0-9]+) steps flown on from it on her held levers")
        message(FATAL_ERROR "the client with the window did not say how it began her "
                            "again:\n${_said}")
    endif()
    set(_flown "${CMAKE_MATCH_1}")
    message(STATUS "the client with the window flew ${_flown} steps on from the word she began on")
    math(EXPR _trip "2 * ${DELAY} * 120 / 1000 - 2")
    if(_flown LESS _trip)
        message(FATAL_ERROR "the client with the window flew ${_flown} steps on from the word "
                            "she began on, fewer than the ${_trip} of her levers' round trip "
                            "through the relay:\n${_said}")
    endif()
    return()
endif()
if(NOT _said MATCHES "prediction error: ([0-9]+) updates compared")
    message(FATAL_ERROR "the client compared no updates:\n${_said}")
endif()
set(_compared "${CMAKE_MATCH_1}")
if(_compared LESS 100)
    message(FATAL_ERROR "the client compared ${_compared} updates, not a hundred:\n${_said}")
endif()
if(NOT _said MATCHES "prediction begun: at [0-9.]+ s, ([0-9]+) steps caught up")
    message(FATAL_ERROR "the client did not say how its prediction began:\n${_said}")
endif()
set(_caught_up "${CMAKE_MATCH_1}")
if(SLIPPING)
    # One join, so one slip held at it: counted, not believed.
    string(REGEX MATCHALL "held up to slip [0-9]+ steps at a player's join" _at_joins "${_err}")
    list(LENGTH _at_joins _joins_slipped)
    if(NOT _joins_slipped EQUAL 1)
        message(FATAL_ERROR "the server said ${_joins_slipped} slips held at a join, not the "
                            "one for her one join:\n${_err}")
    endif()
    string(REGEX MATCH "held up to slip ([0-9]+) steps at a player's join at ([0-9.]+) s"
           _ "${_err}")
    set(_join_slip "${CMAKE_MATCH_1}")
    message(STATUS "the server held a slip of ${CMAKE_MATCH_1} steps at her join, "
                   "${CMAKE_MATCH_2} s on its clock")
endif()
# **Nobody let go for a silence**: with SHORT_TIMEOUT, the server's own, as it
# gave her the aircraft.
if("${_out}${_err}" MATCHES "let go [^\n]* after [0-9.]+ s of silence")
    message(FATAL_ERROR "a client was let go for silence (${CMAKE_MATCH_0}), the "
                        "${_timeout} s timeout:\n${_err}")
endif()
# **The giving held up, once, for her one join**: counted, not believed.
if(DEFINED GIVING)
    string(REGEX MATCHALL "held the giving of a player's aircraft up for ${GIVING} steps"
           _held_givings "${_err}")
    list(LENGTH _held_givings _givings)
    if(NOT _givings EQUAL 1)
        message(FATAL_ERROR "the server said ${_givings} givings held up for ${GIVING} "
                            "steps, not the one for her one join:\n${_err}")
    endif()
endif()
# **Her first words placed where she began** (see GIVING above): her clocks'
# difference, first known, against the word she began on. Slipping, the
# slips move it, and it is not held.
if(NOT _said MATCHES "prediction begun: its clocks' difference, first known, (-?[0-9]+) steps from the word it began on, known at the word for ([0-9.]+) s")
    message(FATAL_ERROR "the client did not say where her first words were placed:\n${_said}")
endif()
set(_placed "${CMAKE_MATCH_1}")
set(_known_at "${CMAKE_MATCH_2}")
# **What the server's clock gained between the two words**, where her
# levers were asked: a client asking none says no word it began on, and
# its placement is said alone.
if(PLAIN)
    message(STATUS "her clocks' difference, first known, ${_placed} steps from the word she "
                   "began on, ${_caught_up} steps caught up")
else()
if(NOT _said MATCHES "flaps: the newest prediction begun from the word at ([0-9.]+) s")
    message(FATAL_ERROR "the client did not say the word it began on:\n${_said}")
endif()
set(_began_at "${CMAKE_MATCH_1}")
# **Where the word she began on said the server read her asking** (since
# protocol 40, net::Watched::asked_due_on): counted in her catch-up, so that
# what the server owed as it sent that word, and let slip since the asking,
# is in her count.
if(NOT _said MATCHES "her asking read (-?[0-9]+) steps on from the word she began on")
    message(FATAL_ERROR "the client did not say where the server read her asking:\n${_said}")
endif()
message(STATUS "the word she began on said her asking was read ${CMAKE_MATCH_1} steps on from it")
# **Less what the server's clock gained on the wall's between the word she
# began on and the word that made her clocks' difference known**
# (`--test-say-owed`): its catching up, past real time, or its letting slip,
# which no count at her join can see. What is left is her client's own
# count. Both are said and neither is held to a bound here (below); the
# gain belongs to the plan's item on a loaded server.
foreach(_at IN ITEMS began known)
    string(REPLACE "." "\\." _re "${_${_at}_at}")
    if(NOT _err MATCHES "a word for ${_re} s sent with [0-9]+ steps owed, ([0-9]+) let slip in all, its clock (-?[0-9]+) steps on from the wall's")
        message(FATAL_ERROR "the server did not say its clock with its word for "
                            "${_${_at}_at} s:\n${_err}")
    endif()
    set(_slipped_${_at} "${CMAKE_MATCH_1}")
    set(_lead_${_at} "${CMAKE_MATCH_2}")
endforeach()
math(EXPR _gained "${_lead_known} - ${_lead_began}")
math(EXPR _counted "${_placed} - ${_gained}")
message(STATUS "her clocks' difference, first known, ${_placed} steps from the word she "
               "began on (${_began_at} s), ${_caught_up} steps caught up; the server's clock "
               "gained ${_gained} on the wall's by ${_known_at} s, so her own count was "
               "${_counted} off")
endif()
# **On a server behind real time, held to the plan's bound** (SERVER_PACE):
# her first words placed within -12 to +7 steps of the word she began on, the
# round trip counted in the server's steps. Counted on this client's own
# wall's, a server at 0.6 flew 0.6 of the steps and she flew 1 of them on:
# placed by the figure below (docs/status/
# 2026-12-21-glideslope-cli-counts-a-joins-round-trip-at-the-servers-pace.md).
# Not held beside busy loops (below), so this test runs alone.
if(DEFINED SERVER_PACE)
    if(_placed LESS -12 OR _placed GREATER 7)
        message(FATAL_ERROR "her first words were placed ${_placed} steps from the word she "
                            "began on, outside -12 to +7, on a server at ${SERVER_PACE} of "
                            "real time:\n${_said}")
    endif()
endif()
# **Said, not held to a bound**: beside 40 busy loops this was out of
# -12..+7 in 6 of 11 runs even less what the server's clock gained (docs/status/
# 2026-12-17-a-joins-steps-owed-count-from-her-levers-asked.md). Her
# client's rule is held to the bound in the unit test
# a_joins_first_words_are_placed_within_the_bound_counted_from_her_levers_asked_and_not_from_her_stay_or_initiation,
# on a stated clock; a loaded server's part is the plan's item.
# **Where the server read her asking, said right and counted** (every
# command-line join on her levers): the server's word she began on says
# her asking was read X steps on from it, and with it the asking's due
# step D and the S steps let slip since; X is D less S less the word's own
# step, and her client counted that X, and caught up her round trip plus X,
# exactly (net::Watched::asked_due_on, net::AskingRead, since protocol 40).
# Exact arithmetic on what the programs said, so it holds beside 40 busy
# loops as quiet. Seen red with the server's word leaving its own step in,
# and with her client counting her round trip alone (docs/status/
# 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
# **Her placement is said, not bounded**: a loose bound on it was tried, and
# beside 40 busy loops the server letting up to 306 steps slip after the
# word she began on moved it past any bound a wrong word would cross, with
# the slips after taken back or not (-240, -229, 69, 77 in 19 runs).
#
# **The slip at her join, not flown** (SLIPPING): the server holds it after
# reading her asking and lets it slip before any word saying her levers
# (since 2026-12-18), so the word she begins on says at least that slip as
# let slip since her asking. Seen red with the hold put back before the
# asking's stamp, as it was: none let slip since, and her catch-up the slip
# and the round trip (351 quiet). Its catch-up's size is not bounded: the
# session's own slips every half second hold the server up 0.4 to 1.7 s at
# a time, and one falling while her asking waits to be read puts its time
# in her round trip (147 and 151 caught up quiet), which nothing at her join
# can see - the plan's loaded-server item names a server reading late.
if(NOT PLAIN)
    # The most she flies at a join (sim::most_owed_at_a_join), as her
    # client says it.
    if(NOT _said MATCHES "her asking read (-?[0-9]+) steps on from the word she began on, its round trip (-?[0-9]+) steps, flown to at most ([0-9]+)")
        message(FATAL_ERROR "the client did not say her round trip and where her asking was "
                            "read:\n${_said}")
    endif()
    set(_due_on "${CMAKE_MATCH_1}")
    set(_trip "${CMAKE_MATCH_2}")
    set(_most_owed "${CMAKE_MATCH_3}")
    string(REPLACE "." "\\." _re "${_began_at}")
    if(NOT _err MATCHES "a word for ${_re} s says asking [0-9]+ read (-?[0-9]+) steps on from it: due at (-?[0-9]+), ([0-9]+) let slip since")
        message(FATAL_ERROR "the server did not say where it read her asking with its word "
                            "for ${_began_at} s:\n${_err}")
    endif()
    set(_said_on "${CMAKE_MATCH_1}")
    set(_asked_due "${CMAKE_MATCH_2}")
    set(_slipped_since "${CMAKE_MATCH_3}")
    # The word's step from its time, said to the millisecond: 120 a second.
    string(REPLACE "." "" _began_ms "${_began_at}")
    math(EXPR _began_step "(${_began_ms} * 120 + 500) / 1000")
    math(EXPR _right_on "${_asked_due} - ${_slipped_since} - ${_began_step}")
    if(NOT _said_on EQUAL _right_on)
        message(FATAL_ERROR "the server's word for ${_began_at} s (step ${_began_step}) said "
                            "her asking read ${_said_on} steps on from it, not its due step "
                            "${_asked_due} less the ${_slipped_since} let slip since less its "
                            "own step, ${_right_on}")
    endif()
    if(NOT _said_on EQUAL _due_on)
        message(FATAL_ERROR "the server's word said her asking read ${_said_on} steps on, the "
                            "client counted ${_due_on}")
    endif()
    math(EXPR _counted "${_trip} + ${_due_on}")
    if(_counted LESS 0)
        set(_counted 0)
    endif()
    if(_counted GREATER _most_owed)
        set(_counted ${_most_owed})
    endif()
    if(NOT _caught_up EQUAL _counted)
        message(FATAL_ERROR "her prediction caught up ${_caught_up} steps, not her round trip "
                            "of ${_trip} and the ${_due_on} the word said, ${_counted}:\n${_said}")
    endif()
    message(STATUS "her round trip ${_trip} steps, the word ${_due_on} on from it "
                   "(due ${_asked_due}, ${_slipped_since} let slip since), ${_caught_up} caught up")
endif()
if(SLIPPING)
    math(EXPR _need "${DELAY} * 2 * 120 / 1000 - 2")
    if(_caught_up LESS _need)
        message(FATAL_ERROR "her prediction began catching up ${_caught_up} steps, not the "
                            "${_need} of her round trip through the relay:\n${_said}")
    endif()
    if(_slipped_since LESS _join_slip)
        message(FATAL_ERROR "the word she began on said ${_slipped_since} steps let slip since "
                            "her asking, fewer than the ${_join_slip} held at her join: the "
                            "slip was before her asking's stamp, and flown")
    endif()
endif()
# **Her levers answered after she asked again, counted from the asking
# answered** (DELAY, above): the situation asserted, then her catch-up.
if(DELAY GREATER_EQUAL 500)
    if(NOT _said MATCHES "levers: asked ([0-9]+) times, the levers it began on answering asking ([0-9]+)")
        message(FATAL_ERROR "the client did not say which asking its levers answered:\n${_said}")
    endif()
    if(CMAKE_MATCH_1 LESS 2 OR NOT CMAKE_MATCH_2 EQUAL 1)
        message(FATAL_ERROR "the levers were not the first asking's answer after she asked "
                            "again: asked ${CMAKE_MATCH_1} times, began on asking "
                            "${CMAKE_MATCH_2}:\n${_said}")
    endif()
    # The trip each way twice, in steps, less twelve.
    math(EXPR _need "${DELAY} * 2 * 120 / 1000 - 12")
    if(_caught_up LESS _need)
        message(FATAL_ERROR "her prediction began catching up ${_caught_up} steps, not the "
                            "${_need} her levers' round trip less twelve makes: counted from "
                            "the newest asking, not the one answered:\n${_said}")
    endif()
endif()
# **A client asking no levers counts her join as a round trip** (PLAIN,
# above): her catch-up, the client's own count.
if(PLAIN)
    math(EXPR _need "${DELAY} * 2 * 120 / 1000 - 6")
    if(_caught_up LESS _need)
        message(FATAL_ERROR "her prediction began catching up ${_caught_up} steps, not the "
                            "${_need} its round trip less six makes:\n${_said}")
    endif()
    # **Counted from what the server owed at her word and her round trip**
    # (since protocol 42): she begins on a word seconds after her first
    # beside a loaded machine, and the server says what it owed as it sent
    # it and her round trip as its pings measured it. Every join here is
    # counted so - the client says the word's two figures - and her first
    # words are held to -6..+6 steps from the word she began
    # on, the bound as measured beside 40 busy loops (docs/status/
    # 2026-12-21-a-plain-predict-join-counts-what-the-server-owes-at-her-word.md).
    # Before, counted as every input since her stay began, she was placed
    # -306 to +182 steps off under that load.
    # Where the server owed nothing at her word and her own count - her inputs
    # since the input the word says
    # applied - is within 12 steps of the server's figures, hers is flown:
    # begun on her first word it is her round trip exactly, and the server's
    # ping, one sample a second, was 7 steps long on a Windows runner.
    # Either way the client says which.
    if(_said MATCHES "begun on a word owing ([0-9]+) steps, her round trip ([0-9]+) steps")
        message(STATUS "plain: the server's count, on a word owing ${CMAKE_MATCH_1} steps, her round "
                       "trip ${CMAKE_MATCH_2}; her first words placed ${_placed} steps from it")
    elseif(_said MATCHES "her own count, ([0-9]+) steps, within 12 of the server's ([0-9]+)")
        message(STATUS "plain: her own count, ${CMAKE_MATCH_1} steps, within 12 of the "
                       "server's ${CMAKE_MATCH_2}; her first words placed ${_placed} steps "
                       "from it")
    elseif(_said MATCHES "her own count, ([0-9]+) steps, her round trip not yet measured")
        # Begun before the server's first ping (once a second): a release
        # build's first word, 0.3 s in.
        message(STATUS "plain: her own count, ${CMAKE_MATCH_1} steps, her round trip not yet "
                       "measured; her first words placed ${_placed} steps from it")
    else()
        message(FATAL_ERROR "the client did not say how it counted her join:\n${_said}")
    endif()
    # **Held to +12 where a stall came before she was placed**: a pass of a
    # quarter of a second or more (frontend::MachineStalls::from_s, the
    # server's net::most_steps_held) between the word she began on and the
    # word that first placed her, as the client says it ("a stall", from
    # the threshold it uses, so the two cannot part). All three joins placed
    # past +6 so far had one, and all three were exactly +12, the measured
    # worst - why 12 is not known: a 517 ms pass on a CI runner (job
    # 157158456619, this scene's only failure on CI since protocol 42), 516
    # ms of it counted the client's CPU time - which on a virtual machine
    # counts the machine not running it - a 292 ms stall of the machine's
    # beside 40 busy loops, and a 1,010 ms pass beside 20. A late error of
    # +7 to +12 under a stall passes here; only a coarse one is shown red at
    # both bounds. A stall of the client's alone does not
    # move her: built, 300 and 500 ms, she was placed -1 (her inputs are
    # sampled from the step each was flown from, the newest on time). So
    # the likelier cause is the machine stopping the server and relay with
    # her, which neither figure in the word can see, and the pass is the
    # client's sign of it. Without one,
    # -6..+6 as before; the early side is never widened. Seen red under a
    # built 500 ms stall with her flying 20 steps late: +20 (docs/status/
    # 2026-12-22-a-plain-join-says-the-longest-pass-before-she-is-placed.md).
    if(NOT _said MATCHES "known at the word for [0-9.]+ s; the longest pass between them ([0-9]+) ms, (a stall|no stall) \\(a stall from ([0-9]+) ms\\)")
        message(FATAL_ERROR "the client did not say its longest pass before she was "
                            "placed:\n${_said}")
    endif()
    set(_pass_ms "${CMAKE_MATCH_1}")
    set(_stall "${CMAKE_MATCH_2}")
    set(_stall_from "${CMAKE_MATCH_3}")
    set(_late 6)
    set(_why "")
    if(_stall STREQUAL "a stall")
        set(_late 12)
        set(_why ", a stall: her client's longest pass before she was placed ${_pass_ms} ms, "
                 "a stall from ${_stall_from} ms")
    endif()
    message(STATUS "plain: placed ${_placed}, held to -6..+${_late}; the longest pass before "
                   "she was placed ${_pass_ms} ms")
    if(_placed LESS -6 OR _placed GREATER _late)
        message(FATAL_ERROR "her first words were placed ${_placed} steps from the word she "
                            "began on, outside -6..+${_late}${_why}:\n${_said}")
    endif()
    # Her flaps are the levers' scenes' to hold (above).
    return()
endif()
if(NOT _said MATCHES "flaps: the prediction's begun at ([0-9])\\.([0-9][0-9][0-9][0-9]), told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9.]+) the lever; flown and put right, ([0-9])\\.([0-9][0-9][0-9][0-9]) to ([0-9.]+)")
    message(FATAL_ERROR "the client did not say where its prediction's flaps were:\n${_said}")
endif()
# In ten-thousandths, CMake having no floating point.
math(EXPR _begun "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
math(EXPR _told "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
set(_lever "${CMAKE_MATCH_5}")
math(EXPR _least "${CMAKE_MATCH_6} * 10000 + 1${CMAKE_MATCH_7} - 10000")
set(_most "${CMAKE_MATCH_8}")
message(STATUS "the S.23 joined with her flaps told at ${_told}/10000, the lever ${_lever}; "
               "her prediction began them at ${_begun}/10000 and kept them ${_least}/10000 "
               "to ${_most}, over ${_compared} updates compared, begun catching up "
               "${_caught_up} steps")
if(_told LESS 9900)
    message(FATAL_ERROR "the server said her flaps were at ${_told}/10000, not out")
endif()
math(EXPR _off "${_begun} - ${_told}")
if(_off LESS -10 OR _off GREATER 10)
    message(FATAL_ERROR "her prediction began her flaps at ${_begun}/10000, where the server "
                        "said ${_told}/10000")
endif()
math(EXPR _fell "${_told} - ${_least}")
if(_fell GREATER 10)
    message(FATAL_ERROR "her prediction's flaps fell to ${_least}/10000, from the server's "
                        "${_told}/10000, put right and flown again")
endif()
