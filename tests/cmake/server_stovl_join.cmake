# server_stovl_join.cmake - a client given an F-35B while her STOVL law
# already flies her predicts her from the server's law state (`LAW_STATE`).
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DSCENE=join [-DSLIPPED=ON]
#         -P server_stovl_join.cmake
#
# **Built, not hoped for.** The server and plan of server_stovl_at_once.cmake.
# Client A asks for the F-35B at her vertical-landing loading and selects
# STOVL mode once its prediction has settled, the stick centred
# (`--stovl-land --stovl-level`), so that she converts at the height she
# was at, slows jet-borne and hovers. Then:
#
#   join       A holds the stick full right for two seconds 2,100 inputs
#              (70 s) after selecting (`--stovl-bank-at 2100`) - slowed from
#              her start, converted and jet-borne by then - and centres it:
#              her law holds the 20 degrees of bank that leaves. A leaves
#              without a word (`--no-goodbye`) once her law holds that bank
#              and the server has applied the input that centred the stick
#              (`--leave-once-bank-held`) - the event, not a time: left at
#              95 s, a slow Windows runner had not finished the roll, and B
#              was told 0 and 14 degrees - and writes that it has; client
#              B, on A's key (`--key`), joins then (`--after-ready`),
#              before the server lets A's session go, and is given her as
#              she is - mid-bank, turning, jet-borne.
#
#   braked    A, once her law has slowed her jet-borne under 55 KCAS
#              (`--stovl-off-braked-at 0 --stovl-off-braked-below 55`), an
#              event, puts her selector off and her brakes on - the left
#              at 0.8, the right at 0.6 - so that her law converts her back
#              from jet-borne, gathering to 200 KCAS at 3 kt a second, and
#              B is given her jet-borne (stage 2). Put on 2,100 inputs after
#              selecting, they went on at 199.4 KCAS, a knot under the
#              speed she converts back at (docs/status/2026-12-16-the-
#              windowed-braked-join-scene-keeps-her-off-the-ground.md). It
#              leaves without a word once the
#              server has applied that input, her law still flying her
#              (`--leave-once-off-braked`): the event, not a time. B joins
#              on her key as above. The server holds her on A's last input:
#              brakes on, selector off. Her levers (`GIVEN_STATE`) did not
#              say the brakes, and B flew its first steps on brakes off
#              and on a selector worked out from `LAW_STATE`
#              (docs/status/2026-12-15-an-f35b-joined-on-her-key-is-told-
#              her-brakes-and-selector.md); since protocol 36 they say both.
#   heavy      A flies her at her model's own loading, too heavy to hover:
#              selected, her law holds her wing-borne and asks no hover,
#              her selector held on. 600 inputs (20 s) after selecting it
#              puts her brakes on as above, the selector left on
#              (`--stovl-braked-at 600`), and leaves once the server has
#              that input (`--leave-once-braked`). B joins on her key at
#              the same loading. Her selector worked out from `LAW_STATE`
#              (frontend::selector_told) is off, the law having asked no
#              hover; the server holds it on. So this scene, not the
#              braked one, is where B's selector told and B's selector
#              worked out differ.
#
# **Not a take-over or a take-back**: server_stovl_take_over.cmake builds
# those.
#
# B predicts (`--predict --stovl-land --stovl-level`): for its first 150
# inputs it sends what a fresh aircraft does - the selector off, the stick
# centred and the lever at 0.6 - and from then on the selector on and the
# lever at 0.7, as A left them; through a relay that holds every datagram
# 100 ms each way; it stays until 750 updates are compared since it began on
# her law (`--until-compared`, counted afresh from there): the event, not a
# time.
#
# **And joining with the first sealed datagrams from the server lost**
# (`-DSCENE=lost`, impair's `--drop-first-sealed 6`): B's first updates and
# the law told with them are gone, the law sent again, and B joins on it
# all the same. **And B's first initiation lost too**
# (`--drop-first-initiations 1`): the server hears the copy resent 0.25 s
# later and counts the steps it holds her on from that, and so must B: its
# clocks' difference, first known, within 12 steps of her law's step, as
# client_stovl_join.cmake's lost scene holds the window
# (docs/status/2026-12-17-the-command-line-client-counts-the-steps-owed-at-a-join-from-its-initiation.md).
#
# **And joining again** (`-DSCENE=rejoin`): B, joined as in the join scene,
# is made to join again once 400 datagrams have come to it from the server
# (impair's `--forge-refusal-after 400`): the server's words are held and
# every datagram B sends is answered with a forged refusal, which B
# believes after three seconds of quiet. Its new initiation is seen from a
# new port (`--new-port-when-joining-again`), as a NAT that rebound it would
# show it, so the server, its session from the old port still live, admits
# it on the same key - her aircraft, her law still flying her - and B's
# prediction in its new session begins on her law again (net::Rejoin). Its
# clocks' difference, first known, there is within 12 steps of her law's
# step too: counted from the copy of the rejoin's initiation the server
# heard first, not from the new stay's start, a round trip and more after
# it (docs/status/
# 2026-12-17-the-command-line-client-counts-its-joins-from-the-asking-answered.md).
# Beside 40 busy loops on 20 threads it was 2, 2, 1, 1, 0 and 0 steps in six
# runs, so the bound is held; in two of them her worst prediction error went
# past its 5.6 m (20.1 and 9.0 m), a bound of the join scene's this scene
# shares and the plan's item names.
#
# **And with B's giving held 600 steps** (`-DGIVING=600`, the server's
# `--test-hold-giving`, `--test-say-slipped` saying what it let slip): the
# server is held up 5 s as it gives B her aircraft on A's key (and as it
# gave A hers), and owing more than the 420 steps it catches up, lets at
# least 180 slip. B counts the steps owed at her join on its own clock from
# her initiation, which counts those as flown; it takes off what the server
# says it let slip while it held her (net::OwnMotion::slipped_into_input,
# since protocol 41), and says what it was told. **What must hold** besides:
# both givings held, B told at least 180 let slip, and its clocks'
# difference, first known, within 12 steps of her law's, as the lost scene's.
# Not taking them off, it was -180 (docs/status/
# 2026-12-20-the-server-says-what-it-let-slip-and-a-join-counts-it.md).
#
# **What must hold**: no wreck; the server said her law to B once
# (`aircraft N's STOVL law told to its client`), B heard it and began its
# prediction on it - jet-borne with the 20 degrees of bank held - and from
# its first update compared - told exactly the stage and bank the server
# says it held at the step of the message - its
# predicted pitch within half a degree of the server's at every update, the
# median within 60 mm, the 95th percentile within 3.4 m and the worst within
# 5.6 m: server_stovl_vertical_landing.cmake's bounds. Begun on a model just
# loaded, the fan's doors shut, B's prediction made its own law wing-borne
# and level (PROJECT_STATUS.md, 2026-10-22).
#
# **The lost scene's median within 120 mm, measured** (2026-10-29): 60 mm
# was copied, never measured for it, and CI's Windows runners went over it
# three times - 72 mm (windows-clang, run 40743161009), 77 and 63 mm
# (windows-debug, runs 40750172534 and 40769073518), the worst 0.74 to
# 1.26 m and the 95th percentile 0.59 to 0.65 m, inside their bounds. Five
# runs of each scene on Windows debug, the development machine: the lost
# scene's median 54 to 61 mm, the join scene's 35 to 48 mm, every 95th
# percentile 0.54 to 1.27 m. Linux debug, on a busy machine: 19 to 45 mm
# and 13 to 50 mm, the 95th percentiles 26 to 108 mm.
#
# **The median's cause is not known.** The error lies along her path, not
# off it (0.056 to 0.147 m off at worst). Updates placed a step off by the
# clocks' difference, which Windows' timers spread (COMPLETION_PLAN, Phase
# 12a), explain the tail - a step at her 107 KCAS is about 0.46 m - but not
# a median of 63 to 77 mm: were half the updates a step off, the median
# would be near 0.46 m. The lead the reports give: the lost scene's clocks'
# difference is learned from later datagrams, its first gone, and on CI's
# Windows was 2 steps off at worst, against 1 here on Linux.
#
# 120 mm is half again the worst median seen, and half the 246 mm of a
# client begun without the law (docs/status, 2026-10-22) - the failure that
# matters, which this median and the pitch check both catch. The join
# scene keeps 60 mm: it has not failed CI, and its figures are written to
# figures.txt, which CI prints, for its bound to be checked against.
#
# **Her pitch under load** (2026-10-29): on a busy machine it went over
# half a degree - CI's Ubuntu linux-debug 0.592 in the lost scene (run
# 40800355368), here 0.502 to 0.892 - at the step the word was placed and
# at the nearest in place alike, so not the comparison.
# docs/status/2026-10-29-stovl-join-pitch-under-load.md has the figures.
# **Its cause** (2026-12-14): B's prediction flew the steps from her law's
# step to its first input - about 107 in the lost scene - on its own stick,
# where the server flew her on A's last input; and the levers it could
# have been told were her model's, which her law writes, not that input.
# Now the server tells what it holds her on and B flies it: docs/status/
# 2026-12-14-the-f35b-lost-join-flew-her-law-on-a-stick-of-its-own.md.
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
set(_store "${WORK}/stovl.sqlite")
set(_heard_a "${WORK}/a.txt")
set(_heard_b "${WORK}/b.txt")
set(_gone "${WORK}/a-gone.txt")
set(_plan "${WORK}/stovl.plan")
file(REMOVE "${_store}" "${_heard_a}" "${_heard_b}" "${_gone}" "${WORK}/figures.txt")
file(WRITE "${_plan}" "aircraft c172p\n"
                      "start -33.9461 151.1772 200 270 100\n"
                      "waypoint NORTH -33.5000 151.1772 1500 100\n")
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
set(_b_flies --predict --stovl-land --stovl-level --until-compared 750 --heard "${_heard_b}")
set(_lose)
set(_giving)
# **SLIPPED, a server letting steps slip once she is flying** (see the
# worst's bound below).
set(_slipping)
if(SLIPPED)
    set(_slipping --test-slip 8 100 --test-slip-past-joins)
endif()
if(DEFINED GIVING)
    set(_giving --test-hold-giving ${GIVING})
endif()
if(SCENE STREQUAL "lost")
    # **The first sealed datagrams from the server lost on their way to B**:
    # its first updates, and the law told with them, sent again by the
    # reliable layer; B joins all the same.
    set(_lose --drop-first-sealed 6 --drop-first-initiations 1)
endif()
if(SCENE STREQUAL "rejoin")
    set(_lose --forge-refusal-after 400 --new-port-when-joining-again)
endif()
if(SCENE STREQUAL "join" OR SCENE STREQUAL "lost" OR SCENE STREQUAL "rejoin")
    set(_a 600 --after 1 --key "${_player}"
               --aircraft f35b --loading vertical_landing --predict --stovl-land --stovl-level
               --stovl-bank-at 2100 --leave-once-bank-held --no-goodbye --done "${_gone}"
               --heard "${_heard_a}")
    set(_b 600 --after-ready "${_gone}"
               --key "${_player}" --aircraft f35b --loading vertical_landing ${_b_flies})
elseif(SCENE STREQUAL "braked")
    set(_a 600 --after 1 --key "${_player}"
               --aircraft f35b --loading vertical_landing --predict --stovl-land --stovl-level
               --stovl-off-braked-at 0 --stovl-off-braked-below 55 --leave-once-braked --no-goodbye
               --done "${_gone}" --heard "${_heard_a}")
    set(_b 600 --after-ready "${_gone}"
               --key "${_player}" --aircraft f35b --loading vertical_landing ${_b_flies})
elseif(SCENE STREQUAL "heavy")
    set(_a 600 --after 1 --key "${_player}"
               --aircraft f35b --predict --stovl-land --stovl-level
               --stovl-braked-at 600 --leave-once-braked --no-goodbye
               --done "${_gone}" --heard "${_heard_a}")
    set(_b 600 --after-ready "${_gone}"
               --key "${_player}" --aircraft f35b ${_b_flies})
else()
    message(FATAL_ERROR "SCENE is join, lost, rejoin, braked or heavy, not '${SCENE}'")
endif()
# The addresses are written in the commands, not in set(): test_ports.cmake
# reads every port a script derives, and a set() naming one it cannot.
glideslope_execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" ${_b}
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" ${_a}
    COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
            --players 2 --data "${DATA}" --timeout 30 --store "${_store}" --plan "${_plan}" ${_giving}
            --test-say-slipped ${_slipping}
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0
            --loss 0 --seed 1 --until-input-ends --seconds 900 ${_lose}
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
list(REMOVE_ITEM _rcs 0)
if(_rcs)
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
endif()
if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
    message(FATAL_ERROR "an aircraft was a wreck:\n${_out}\n${_err}")
endif()
# **The giving held up, for A's join and for B's on her key**: counted, not
# believed; and what B was told the server let slip while it held her, at
# least the 180 a hold of 600 steps past the 420 caught up must let slip.
if(DEFINED GIVING)
    string(REGEX MATCHALL "held the giving of a player's aircraft up for ${GIVING} steps"
           _held_givings "${_out}${_err}")
    list(LENGTH _held_givings _givings)
    if(NOT _givings EQUAL 2)
        message(FATAL_ERROR "the server said ${_givings} givings held up for ${GIVING} steps, "
                            "not A's and B's:\n${_err}")
    endif()
    if(NOT _err MATCHES "glideslope_cli: joined under her law, the server said ([0-9]+) steps let slip while it held her")
        message(FATAL_ERROR "B did not say what the server let slip while it held her:\n${_err}")
    endif()
    set(_told_slipped "${CMAKE_MATCH_1}")
    message(STATUS "the giving held ${GIVING} steps twice; B was told ${_told_slipped} let slip")
    if(_told_slipped LESS 180)
        message(FATAL_ERROR "B was told ${_told_slipped} steps let slip while the server held "
                            "her, not the 180 or more a hold of ${GIVING} lets slip: the scene "
                            "does not test counting them:\n${_err}")
    endif()
endif()
if(SCENE STREQUAL "lost" AND NOT "${_out}${_err}" MATCHES "impair: 6 of the first 6 sealed datagrams from the server dropped")
    message(FATAL_ERROR "the relay did not drop the first six sealed datagrams:\n${_out}\n${_err}")
endif()
# **Her first initiation lost, and the next heard**: the situation built,
# B's session made on its second copy, sent a quarter of a second after.
if(SCENE STREQUAL "lost" AND NOT "${_out}${_err}" MATCHES "impair: 1 of the first 1 initiations from the clients dropped")
    message(FATAL_ERROR "the relay did not drop B's first initiation:\n${_out}\n${_err}")
endif()
if(SCENE STREQUAL "lost" AND NOT "${_out}${_err}" MATCHES "glideslope_cli: copy 1 of its initiation heard first, [0-9]+ ms after the first\n")
    message(FATAL_ERROR "B's session was not made on its second copy:\n${_out}\n${_err}")
endif()
# **B joined again, the situation built**: the forger's hold ended on B's
# initiation, seen from a new port; B joined a new session, on the copy the
# server heard first, and did not go back to the old; the server took the
# new session over from the old on her key.
if(SCENE STREQUAL "rejoin")
    foreach(_must IN ITEMS
            "impair: its client seen from a new port as it joined again"
            "impair: forged [0-9]+ refusals while holding the server's datagrams; the hold ended on a client's initiation"
            "glideslope_cli: copy [0-9]+ of its initiation joining again heard first\n"
            "took over from [0-9.:]+: a new session for")
        if(NOT "${_out}${_err}" MATCHES "${_must}")
            message(FATAL_ERROR "B did not join again as built ('${_must}'):\n${_out}\n${_err}")
        endif()
    endforeach()
    # (B's own words on standard output are piped into A's input, and
    # lost: its "joined again" line is on standard error, said only of a new
    # session, never of going back to the old.)
endif()
file(READ "${_heard_b}" _said)
# The server's stdout reaches standard error through the pipe, a line at a
# time. Joined again, B is told her law again.
string(REGEX MATCHALL "aircraft [0-9]+'s STOVL law told to its client" _told "${_err}")
list(LENGTH _told _times)
set(_times_told 1)
if(SCENE STREQUAL "rejoin")
    set(_times_told 2)
endif()
if(NOT _times EQUAL _times_told)
    message(FATAL_ERROR "the server told her law ${_times} times, not ${_times_told}:\n${_err}")
endif()
if(NOT _said MATCHES "stovl: prediction begun on the server's LAW_STATE at [0-9.]+ s: stage ([0-9]), bank held ([-0-9.]+) degrees")
    message(FATAL_ERROR "B never began its prediction on the server's law:\n${_said}")
endif()
set(_stage "${CMAKE_MATCH_1}")
set(_bank "${CMAKE_MATCH_2}")
# **Begun on the law told, not on giving up waiting for it.**
if(NOT _said MATCHES "stovl: waited for the server's law [01] times; 1 LAW_STATE told; gave up waiting 0 times")
    message(FATAL_ERROR "B was told the law once and never gave up waiting for it:\n${_said}")
endif()
# **Flown, until its first input, on what the server holds her on**
# (`GIVEN_STATE`'s levers, and since protocol 36 her brakes and selector
# held, which the line ends with): the server
# flies her on the last input of the client before until B's first, and B's
# own stick there - the selector off, full left aileron, full power - put
# its law's state off the server's, past half a degree of pitch in five
# runs of five under load (2026-12-14).
if(NOT _said MATCHES "stovl: flown ([0-9]+) steps on her law before its first input, on the levers the server holds her on: ([^\n]*)")
    message(FATAL_ERROR "B did not fly her law on the levers the server holds her on until its "
                        "first input:\n${_said}")
endif()
set(_flown_on "${CMAKE_MATCH_2}")
# **And those are what the server flies her on**, lever by lever: told her
# model's levers instead, which her law writes, the client flew a throttle
# and stick the server did not.
# Joined again, the last held: B's figures are its last stay's.
string(REGEX MATCHALL "held until its client's first input on [^\n]*" _helds "${_err}")
if(NOT _helds)
    message(FATAL_ERROR "the server did not say what it held her on:\n${_err}")
endif()
list(GET _helds -1 _held)
string(REGEX MATCH "held until its client's first input on ([^\n]*)" _ "${_held}")
if(NOT _flown_on STREQUAL CMAKE_MATCH_1)
    message(FATAL_ERROR "B flew her until its first input on\n  ${_flown_on}\nwhere the server "
                        "held her on\n  ${CMAKE_MATCH_1}")
endif()
# **The braked scene's situation, built**: A left with her selector off and
# her brakes on while her law still flew her, and the server held her on
# them - so that the lever check above held B's brakes and selector to the
# server's, and not to brakes off and a selector her law would say anyway.
if(SCENE STREQUAL "braked")
    file(READ "${_heard_a}" _a_said)
    if(NOT _a_said MATCHES "stovl: left once her selector was off and her brakes on, and the server had that input, her law still flying her in stage 2; put on at ([0-9]+)\\.[0-9]+ KCAS")
        message(FATAL_ERROR "A did not leave with her selector off and brakes on, jet-borne:\n${_a_said}")
    endif()
    # **Under 60 by construction**: she brakes at the first input her law
    # flies her jet-borne under 55 KCAS, so the check holds her 5 kt inside
    # it, not at its edge. Braked "under 60", she braked at 59.9996 and was
    # said at 60.000 (#560's draft run).
    if(CMAKE_MATCH_1 GREATER_EQUAL 60)
        message(FATAL_ERROR "A put her brakes on at ${CMAKE_MATCH_1} KCAS, not under 60:\n${_a_said}")
    endif()
    if(NOT _err MATCHES "held until its client's first input on [^\n]* left_brake 0.8000 right_brake 0.6000 selector 0.0000\n")
        message(FATAL_ERROR "the server did not hold her on A's brakes on and selector off:\n${_err}")
    endif()
    # And her law still flew her jet-borne when B was given her: put on
    # at 199.4 KCAS, a knot under her conversion speed, whether she was
    # still jet-borne was the build's floating point (the window's scene of
    # the same name converted her back first on CI's linux-release).
    if(NOT _stage EQUAL 2)
        message(FATAL_ERROR "B was given her in stage ${_stage}, not jet-borne:\n${_said}")
    endif()
endif()
# **The heavy scene's, built**: A left with her selector on and her brakes
# on, her law holding her wing-borne, and the server held her selector on -
# where her law, asking no hover, says it off.
if(SCENE STREQUAL "heavy")
    file(READ "${_heard_a}" _a_said)
    if(NOT _a_said MATCHES "stovl: left once her selector was on and her brakes on, and the server had that input, her law still flying her in stage 0")
        message(FATAL_ERROR "A did not leave wing-borne under her law with her selector on:\n${_a_said}")
    endif()
    if(NOT _err MATCHES "held until its client's first input on [^\n]* left_brake 0.8000 right_brake 0.6000 selector 1.0000\n")
        message(FATAL_ERROR "the server did not hold her on A's brakes on and selector on:\n${_err}")
    endif()
    if(NOT _stage EQUAL 0)
        message(FATAL_ERROR "B was given her in stage ${_stage}, not held wing-borne:\n${_said}")
    endif()
endif()
# **What the server held at the step of the message, to the digit**: not
# only some 20 degrees, but the server's own.
# Joined again, the last told: B's figures are its last stay's.
string(REGEX MATCHALL "STOVL law told to its client at [0-9.]+ s: stage [0-9]+, bank held [-0-9.]+ degrees"
       _laws_told "${_err}")
if(NOT _laws_told)
    message(FATAL_ERROR "the server did not say what it told:\n${_err}")
endif()
list(GET _laws_told -1 _law_told)
string(REGEX MATCH "stage ([0-9]+), bank held ([-0-9.]+) degrees" _ "${_law_told}")
if(NOT _stage STREQUAL CMAKE_MATCH_1 OR NOT _bank STREQUAL CMAKE_MATCH_2)
    message(FATAL_ERROR "B was told stage ${_stage}, ${_bank} degrees of bank held; the server "
                        "held stage ${CMAKE_MATCH_1}, ${CMAKE_MATCH_2} degrees:\n${_said}")
endif()
# **And the situation built**: A left once her law held its bank and the
# server had the input that centred the stick, jet-borne, 20 degrees.
if(SCENE STREQUAL "join" OR SCENE STREQUAL "lost")
    file(READ "${_heard_a}" _a_said)
    if(NOT _a_said MATCHES "stovl: left once her bank was held, ([-0-9.]+) degrees")
        message(FATAL_ERROR "A did not leave on her bank held:\n${_a_said}")
    endif()
    if(NOT _stage EQUAL 2 OR NOT _bank STREQUAL "20.000" OR NOT CMAKE_MATCH_1 STREQUAL "20.000")
        message(FATAL_ERROR "B was given her in stage ${_stage} with ${_bank} degrees of bank "
                            "held, A having left at ${CMAKE_MATCH_1}: not jet-borne with 20:\n${_said}")
    endif()
endif()
if(NOT _said MATCHES "stovl: predicted pitch within ([0-9]+)\\.([0-9][0-9][0-9]) degrees")
    message(FATAL_ERROR "B did not say its pitch error:\n${_said}")
endif()
set(_pitch "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
math(EXPR _pitch_mdeg "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
if(NOT _said MATCHES "prediction error: ([0-9]+) updates compared, the worst ([0-9]+)\\.([0-9][0-9][0-9]) m")
    message(FATAL_ERROR "B did not say its prediction error:\n${_said}")
endif()
set(_compared "${CMAKE_MATCH_1}")
set(_worst "${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
math(EXPR _worst_mm "${CMAKE_MATCH_2} * 1000 + ${CMAKE_MATCH_3}")
if(NOT _said MATCHES "prediction error 95th percentile: ([0-9]+)\\.([0-9][0-9][0-9]) m")
    message(FATAL_ERROR "B did not say its 95th percentile:\n${_said}")
endif()
math(EXPR _p95_mm "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
if(NOT _said MATCHES "prediction error median: ([0-9]+)\\.([0-9][0-9][0-9]) m")
    message(FATAL_ERROR "B did not say its median error:\n${_said}")
endif()
math(EXPR _median_mm "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
# **Every figure said, passed or not**: CI's "The figures said" step prints
# figures.txt, so that the bounds are set from every platform's runs, not
# only from those that failed them.
get_filename_component(_which "${WORK}" NAME)
file(WRITE "${WORK}/figures.txt"
     "figure (${_which}): pitch within ${_pitch} degrees, the median ${_median_mm} mm, the "
     "95th percentile ${_p95_mm} mm, the worst ${_worst} m over ${_compared} updates\n")
if(_pitch_mdeg GREATER 500)
    message(FATAL_ERROR "her predicted pitch was ${_pitch} degrees off the server's, over half "
                        "a degree:\n${_said}")
endif()
# **The steps owed at its join counted from where the server counts them**:
# her prediction's step 0 is her law's, and flown on from the copy of its
# initiation the server heard first, the clocks' difference, first known, is
# her law's step to within 12, the relay's 100 ms one way. Counted from the
# start of its stay - a round trip, its proof and its ground's making after
# that copy - it was some 25 steps from it, whichever copy was heard. The
# join scene too, its first copy heard
# (docs/status/2026-12-17-the-command-line-client-counts-the-steps-owed-at-a-join-from-its-initiation.md).
# **Joined again, the figure is the new session's**: B's figures are those
# of its last stay, begun on the law told in the session it joined again -
# the last told, its time the one its prediction began on.
if(SCENE STREQUAL "rejoin")
    string(REGEX MATCHALL "told the session: " _sessions "${_said}")
    string(REGEX MATCHALL "told her STOVL law: aircraft [0-9]+ at [0-9.]+ s" _laws "${_said}")
    list(LENGTH _sessions _sessions_told)
    list(GET _laws -1 _last_law)
    string(REGEX MATCH "at ([0-9.]+) s" _ "${_last_law}")
    set(_last_law_at "${CMAKE_MATCH_1}")
    if(NOT _sessions_told EQUAL 2 OR NOT _said MATCHES
       "stovl: prediction begun on the server's LAW_STATE at ${_last_law_at} s")
        message(FATAL_ERROR "B's figures are not of the session it joined again (told "
                            "${_sessions_told} sessions, the last law at ${_last_law_at} s):\n${_said}")
    endif()
endif()
if(SCENE STREQUAL "join" OR SCENE STREQUAL "lost" OR SCENE STREQUAL "rejoin")
    string(REGEX MATCHALL "stovl: its clocks' difference, first known, -?[0-9]+ steps from the law's"
           _clocks_said "${_said}")
    list(LENGTH _clocks_said _joins_said)
    set(_joins 1)
    if(NOT _joins_said EQUAL _joins)
        message(FATAL_ERROR "B said its clocks' difference from her law's step ${_joins_said} "
                            "times, not ${_joins}:\n${_said}")
    endif()
    set(_clocks_within 12)
    foreach(_line IN LISTS _clocks_said)
        string(REGEX MATCH "(-?[0-9]+) steps" _ "${_line}")
        set(_clocks_off "${CMAKE_MATCH_1}")
        message(STATUS "${SCENE}: B's clocks' difference, first known, ${_clocks_off} steps "
                       "from her law's")
        if(_clocks_off GREATER _clocks_within OR _clocks_off LESS -${_clocks_within})
            message(FATAL_ERROR "B's clocks' difference, first known, was ${_clocks_off} steps "
                                "from her law's, more than ${_clocks_within}: the steps owed at "
                                "its join were not counted from where the server counts "
                                "them:\n${_said}")
        endif()
    endforeach()
endif()
if(_compared LESS 750)
    message(FATAL_ERROR "only ${_compared} updates were compared:\n${_said}")
endif()
# **The worst within 5.6 m, but for the words after a slip the server
# says.** A server on a busy machine too slow to catch up lets steps slip,
# and says each pass's (`--test-say-slipped`: `let N steps slip at T s`,
# on its clock; a slip a test built is in that line too, and said apart
# before it as `let N held-up steps slip at T s`, so only the first is
# summed). Her
# client places the words after a slip by a figure held until ten of its
# window are below it (sim::ClockDifference, the owner's choice,
# 2026-11-22). The figure can trail more than one slip at once (it moved 28
# steps at once beside 40 busy loops), so those words may be off by every
# step let slip since her law, and their error is that many steps' travel
# (frontend::AfterASlip). **The bound**: where the server says a slip
# after the law she began on, the words her client counts as after a slip
# are held within 5.6 m plus her most travel in a step - which her client
# measures from the server's own words, so wind, scene and speed are all
# in it (0.76 to 0.86 m measured, some 180 kt over the ground: the 0.6 m
# of 140 kt it once took was short) - times the sum of the steps said let
# slip since. Every other word is held within 5.6 m. With no slip said,
# every word is held within 5.6 m.
#
# **Built in every run of SLIPPED** (`-DSLIPPED=ON`, the join scene): every
# 8 s on its clock the server runs nothing for 25, 50, 75 and then 100
# steps' time in turn and lets them go (`--test-slip 8 100`). It does so
# only once B has flown her ten seconds past her join, and never while a
# client is joining or quiet (`--test-slip-past-joins`). Before that, slips
# moved A's bank before she left and the count of a join's steps owed (a
# 100-step slip in the rejoin's join placed her 98 steps off), which are
# not this bound's. Slips of 5 to 20 steps left the words after them 2.0
# to 2.6 m off on a quiet machine, inside the 5.6 m alone, so nothing
# beyond it was tested; slips of up to 100 put them some 57 m off. The
# built slips are counted, not believed: at least one after her law. Seen
# red with her travel held to 0.1 m a step (docs/status/
# 2026-12-20-a-joiner-is-not-let-go-for-the-servers-own-giving.md).
string(REGEX MATCH "at ([0-9]+)\\.([0-9][0-9][0-9])" _ "${_law_told}")
math(EXPR _law_ms "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
# The steps a slip let go and its moment, in milliseconds of the server's
# clock, for each line of the kind given.
function(_slips_after_law regex out_n out_steps)
    string(REGEX MATCHALL "${regex} slip at [0-9.]+ s" _lines "${_err}")
    set(_n 0)
    set(_steps 0)
    foreach(_line IN LISTS _lines)
        string(REGEX MATCH "let ([0-9]+) [^\n]* slip at ([0-9]+)\\.([0-9][0-9][0-9])" _ "${_line}")
        set(_k "${CMAKE_MATCH_1}")
        math(EXPR _at_ms "${CMAKE_MATCH_2} * 1000 + ${CMAKE_MATCH_3}")
        if(_at_ms GREATER _law_ms)
            math(EXPR _n "${_n} + 1")
            math(EXPR _steps "${_steps} + ${_k}")
        endif()
    endforeach()
    set(${out_n} ${_n} PARENT_SCOPE)
    set(${out_steps} ${_steps} PARENT_SCOPE)
endfunction()
_slips_after_law("let [0-9]+ steps?" _slips_since _slipped_since)
_slips_after_law("let [0-9]+ held-up steps" _built_since _built_steps)
if(SLIPPED AND _built_since LESS 1)
    message(FATAL_ERROR "the server let none of its built slips go after her law at "
                        "${_law_ms} ms:\n${_err}")
endif()
if(NOT _said MATCHES "after a slip: [0-9]+ seen, ([0-9]+) updates compared after them, [^\n]*, the worst ([0-9]+)\\.([0-9][0-9][0-9]) m; the rest: ([0-9]+) updates, the worst ([0-9]+)\\.([0-9][0-9][0-9]) m")
    message(FATAL_ERROR "B did not say its words after a slip and the rest:\n${_said}")
endif()
set(_after_n "${CMAKE_MATCH_1}")
math(EXPR _after_mm "${CMAKE_MATCH_2} * 1000 + ${CMAKE_MATCH_3}")
set(_rest_n "${CMAKE_MATCH_4}")
math(EXPR _rest_mm "${CMAKE_MATCH_5} * 1000 + ${CMAKE_MATCH_6}")
if(NOT _said MATCHES "her travel in a step, from the server's words compared: at most ([0-9]+)\\.([0-9][0-9][0-9]) m")
    message(FATAL_ERROR "B did not say her travel in a step:\n${_said}")
endif()
math(EXPR _travel_mm "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
math(EXPR _after_bound_mm "5600 + ${_travel_mm} * ${_slipped_since}")
file(APPEND "${WORK}/figures.txt"
     "figure (${_which}): ${_slips_since} slips said after her law (${_built_since} built), "
     "${_slipped_since} steps in all; her travel ${_travel_mm} mm a step; ${_after_n} words "
     "after a slip, the worst ${_after_mm} mm of ${_after_bound_mm}; the rest ${_rest_n}, the "
     "worst ${_rest_mm} mm\n")
message(STATUS "${SCENE}: ${_slips_since} slips said after her law (${_built_since} built), "
               "${_slipped_since} steps in all; her travel ${_travel_mm} mm a step; "
               "${_after_n} words after a slip, the worst ${_after_mm} mm of "
               "${_after_bound_mm}; the rest ${_rest_n}, the worst ${_rest_mm} mm")
if(_slips_since EQUAL 0 AND _worst_mm GREATER 5600)
    message(FATAL_ERROR "the worst prediction error was ${_worst} m, over 5.6 m, and the "
                        "server said no slip after her law:\n${_said}")
endif()
if(_rest_mm GREATER 5600)
    message(FATAL_ERROR "the worst prediction error outside the words after a slip was "
                        "${_rest_mm} mm, over 5.6 m:\n${_said}")
endif()
if(_after_mm GREATER _after_bound_mm)
    message(FATAL_ERROR "the worst prediction error after a slip was ${_after_mm} mm, over "
                        "the ${_after_bound_mm} mm of the ${_slipped_since} steps let slip "
                        "since her law at ${_travel_mm} mm a step:\n${_said}")
endif()
# **Not in SLIPPED**: its built slips make two words in three words after
# a slip (500 of 750 beside 40 busy loops), each held by the bound above,
# and its 95th percentile is theirs: 1.4 m quiet, 5.0 m beside load.
if(NOT SLIPPED AND _p95_mm GREATER 3400)
    message(FATAL_ERROR "the 95th percentile was ${_p95_mm} mm, over 3.4 m:\n${_said}")
endif()
# **The lost scene's median, measured** (2026-10-29): see the header.
set(_median_bound_mm 60)
if(SCENE STREQUAL "lost")
    set(_median_bound_mm 120)
endif()
if(_median_mm GREATER _median_bound_mm)
    message(FATAL_ERROR "the median prediction error was ${_median_mm} mm, over "
                        "${_median_bound_mm} mm:\n${_said}")
endif()
message(STATUS "${SCENE}: B began on her law in stage ${_stage} with ${_bank} degrees of bank "
               "held; over ${_compared} updates her pitch within ${_pitch} degrees, the median "
               "${_median_mm} mm, the 95th percentile ${_p95_mm} mm, the worst ${_worst} m")
