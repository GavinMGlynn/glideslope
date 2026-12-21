# client_stovl_join.cmake - the client with the window, given an F-35B whose
# STOVL law is already flying her, joins and begins on the law the server
# told it (`LAW_STATE`).
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DAIRCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DDRIVER=<gpu driver>
#         -P client_stovl_join.cmake
#
# **Built, not hoped for**, as server_stovl_join.cmake builds it: A, the
# command-line client, flies an F-35B at her vertical-landing loading to 20
# degrees of bank held jet-borne, and leaves once her law holds it and the
# server has the input (`--leave-once-bank-held`); B, **the window's
# program, with no display** (`--headless`, drawing offscreen, so DISPLAY and
# WAYLAND_DISPLAY are not read), joins on A's key (`--player-key`) through a
# relay that holds every datagram 100 ms each way, and is given her. The
# client's joining (Online::join) waits for the law (it is not given her
# until the server has said the whole of it), and says what it began on.
#
# **What must hold**: the server said her law to its client once, and B
# joined on exactly that - the same stage and bank held, to the digit - and
# drew its frames. Without a GPU driver it reports itself skipped (exit 77),
# never passed; so it does without the network.
#
# **And joining with the first sealed datagrams from the server lost**
# (`-DSCENE=lost`, impair's `--drop-first-sealed 6`), as
# server_stovl_join.cmake's lost scene: B's first updates and the law told
# with them are gone, the law sent again, and B joins on it all the same.
# **And B's first initiation lost too** (`--drop-first-initiations 1`): the
# server hears the copy resent 0.25 s later, and counts from that, as B must
# (docs/status/2026-12-16-the-steps-owed-at-a-join-count-from-the-copy-heard.md).
# B flies on to its tick 3,600 (30 s), and then also must hold: the first
# input B sent after joining - which its prediction flies her on while the
# server flies her on what it holds her on, until that input arrives - is
# every one of the twelve levers the server says it held her on, and her
# STOVL selector the one the server holds; B flew the steps the server had
# flown her on them before its flight was built on those same levers, and
# on her held brakes and selector, as it says it flew them, and some were
# owed; and B's predicted pitch within half a degree of the server's at
# every update compared since it began on her law, as the command-line
# client's is held. **Under load**, beside 14 busy loops: main's window flew
# her law's own levers, and, given the server's, flew none of the 700 to
# 1,000 steps owed and threw her law away - her pitch up to 2 degrees off.
# docs/status/2026-12-14-the-f35b-window-join-measured.md has the figures.
#
# **And joined on her key with her brakes on**, as server_stovl_join.cmake's
# scenes of the same names build it, where her brakes and selector held
# (`GIVEN_STATE`, since protocol 36) are what B must fly:
#
#   braked    A, once her law has slowed her jet-borne under 55 KCAS,
#              puts her selector off and her brakes on, the left at 0.8
#              and the right at 0.6 (`--stovl-off-braked-at 0
#              --stovl-off-braked-below 55`), and leaves without a word
#              once the server has applied that input, her law still
#              flying her (`--leave-once-braked`). The window's own brakes
#              were off. **Under 60 KCAS, an event, not 2,100 inputs**:
#              her law gathers her back to her conversion speed, 200
#              KCAS, at 3 kt a second, so she is jet-borne some 45 s, past
#              B's 30 s. Put off 2,100 inputs after selecting, she was at
#              199 KCAS: she converted back within seconds - given in
#              stage 1 on CI's release runs - wing-borne her law let go,
#              the window's hands-off stick flew her into the ground, and
#              the server began her again 12.5 km off. So B is given her
#              jet-borne, and no word of a wreck is heard
#              (docs/status/2026-12-16-the-windowed-braked-join-scene-
#              keeps-her-off-the-ground.md).
#   heavy      A flies her at her model's own loading, too heavy to hover:
#              her law holds her wing-borne and asks no hover, her
#              selector held on. 600 inputs after selecting A puts her
#              brakes on as above, the selector left on
#              (`--stovl-braked-at 600`), and leaves once the server has
#              that input. B joins at the same loading. Her selector worked
#              out from `LAW_STATE` is off; the server holds it on.
#
# **And with B's giving held 600 steps** (`-DGIVING=600`), as
# server_stovl_join.cmake builds it: the server lets at least 180 slip as it
# gives B her aircraft on A's key, and B takes off what it says it let slip
# while it held her (since protocol 41). Its clocks' difference, first
# known, within 12 steps of her law's, as the lost scene's; -179 not taking
# them off (docs/status/
# 2026-12-20-the-server-says-what-it-let-slip-and-a-join-counts-it.md).
#
# In both, as in the lost scene, B's first input and the steps owed it
# flew must be the server's held line whole - levers, brakes and selector
# - and her pitch within half a degree over at least 600 updates.
# docs/status/2026-12-15-the-window-joining-an-f35b-flies-her-held-brakes-
# and-selector.md has the figures, red and green.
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
unset(ENV{DISPLAY})
unset(ENV{WAYLAND_DISPLAY})
set(_store "${WORK}/stovl.sqlite")
set(_heard_a "${WORK}/a.txt")
set(_gone "${WORK}/a-gone.txt")
set(_plan "${WORK}/stovl.plan")
set(_shot "${WORK}/b.bmp")
set(_said_b "${WORK}/b.txt")
file(REMOVE "${_store}" "${_heard_a}" "${_gone}" "${_shot}" "${_said_b}" "${WORK}/figures.txt")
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
set(_lose)
set(_b_extra)
set(_giving)
if(DEFINED GIVING)
    set(_giving --test-hold-giving ${GIVING} --test-say-slipped)
endif()
set(_shot_at 120)
set(_loading --loading vertical_landing)
set(_a_does --stovl-bank-at 2100 --leave-once-bank-held)
if(SCENE STREQUAL "lost")
    set(_lose --drop-first-sealed 6 --drop-first-initiations 1)
    set(_shot_at 3600)
elseif(SCENE STREQUAL "braked")
    set(_shot_at 3600)
    set(_a_does --stovl-off-braked-at 0 --stovl-off-braked-below 55 --leave-once-braked)
elseif(SCENE STREQUAL "heavy")
    set(_shot_at 3600)
    set(_loading)
    set(_a_does --stovl-braked-at 600 --leave-once-braked)
elseif(SCENE STREQUAL "unsaid")
    # **Her held levers unsaid** (`--test-given-unsaid`): B takes no
    # `GIVEN_STATE`, so has nothing to fly the steps owed on, and must say
    # it flew none - not fly nothing silently.
    set(_b_extra --test-given-unsaid)
elseif(DEFINED SCENE AND NOT SCENE STREQUAL "join")
    message(FATAL_ERROR "SCENE is join, lost, braked, heavy or unsaid, not '${SCENE}'")
endif()
# The addresses are written in the commands, where test_ports.cmake reads them.
glideslope_execute_process(
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 320x240 --screen flight
            --aircraft f35b ${_loading} --after-ready "${_gone}"
            --server 127.0.0.1 ${_relay} --server-key ${_key} --player-key ${_player}
            --shot "${_shot}" --shot-at ${_shot_at} --stdout "${_said_b}" ${_b_extra}
    COMMAND "${AIRCLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 600 --after 1 --key "${_player}"
            --aircraft f35b ${_loading} --predict --stovl-land --stovl-level
            ${_a_does} --no-goodbye --done "${_gone}"
            --heard "${_heard_a}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
            --players 2 --data "${DATA}" --timeout 30 --store "${_store}" --plan "${_plan}" ${_giving}
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0
            --loss 0 --seed 1 --until-input-ends --seconds 900 ${_lose}
    RESULT_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
# **The giving held up, for A's join and for B's on her key**: counted, not
# believed.
if(DEFINED GIVING)
    string(REGEX MATCHALL "held the giving of a player's aircraft up for ${GIVING} steps"
           _held_givings "${_out}${_err}")
    list(LENGTH _held_givings _givings)
    if(NOT _givings EQUAL 2)
        message(FATAL_ERROR "the server said ${_givings} givings held up for ${GIVING} steps, "
                            "not A's and B's:\n${_err}")
    endif()
endif()
if(NOT EXISTS "${_shot}")
    if(_err MATCHES "no GPU|could not|device")
        glideslope_cannot_draw("${_err}")
    endif()
    message(FATAL_ERROR "the client drew nothing (exit codes ${_rcs}):\n${_err}\n${_out}")
endif()
glideslope_judge_leaks("${_err}")
list(REMOVE_ITEM _rcs 0)
if(_rcs)
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
endif()
string(REGEX MATCHALL "aircraft [0-9]+'s STOVL law told to its client" _told "${_err}")
list(LENGTH _told _times)
if(NOT _times EQUAL 1)
    message(FATAL_ERROR "the server told her law ${_times} times, not once:\n${_err}")
endif()
if(NOT _err MATCHES "STOVL law told to its client at [0-9.]+ s: stage ([0-9]+), bank held ([-0-9.]+) degrees")
    message(FATAL_ERROR "the server did not say what it told:\n${_err}")
endif()
set(_stage "${CMAKE_MATCH_1}")
set(_bank "${CMAKE_MATCH_2}")
file(READ "${_said_b}" _said)
if(NOT _said MATCHES "glideslope: joined aircraft [0-9]+ with her STOVL law told: stage ([0-9]+), bank held ([-0-9.]+) degrees")
    message(FATAL_ERROR "the client with the window never joined on her law:\n${_said}\n${_err}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL _stage OR NOT CMAKE_MATCH_2 STREQUAL _bank)
    message(FATAL_ERROR "the client joined on stage ${CMAKE_MATCH_1}, ${CMAKE_MATCH_2} degrees; the "
                        "server told stage ${_stage}, ${_bank}:\n${_err}")
endif()
if(SCENE STREQUAL "braked" OR SCENE STREQUAL "heavy")
    # **The situation built**, as server_stovl_join.cmake's scenes: A left
    # braked, the server held her on that, and her law still flew her -
    # converting her back, or holding her wing-borne too heavy to hover.
    file(READ "${_heard_a}" _a_said)
    if(SCENE STREQUAL "braked")
        # Put on jet-borne, under 60 KCAS (checked below).
        set(_a_left "stovl: left once her selector was off and her brakes on, and the server had that input, her law still flying her in stage 2; put on at ([0-9]+)\\.[0-9]+ KCAS")
        set(_held_line "left_brake 0.8000 right_brake 0.6000 selector 0.0000")
    else()
        set(_a_left "stovl: left once her selector was on and her brakes on, and the server had that input, her law still flying her in stage 0")
        set(_held_line "left_brake 0.8000 right_brake 0.6000 selector 1.0000")
    endif()
    if(NOT _a_said MATCHES "${_a_left}")
        message(FATAL_ERROR "A did not leave as the ${SCENE} scene needs:\n${_a_said}")
    endif()
    # **Under 60 by construction**: braked at the first input under 55 KCAS
    # (server_stovl_join.cmake says why).
    if(SCENE STREQUAL "braked" AND CMAKE_MATCH_1 GREATER_EQUAL 60)
        message(FATAL_ERROR "A put her brakes on at ${CMAKE_MATCH_1} KCAS, not under 60:\n${_a_said}")
    endif()
    if(NOT _err MATCHES "held until its client's first input on [^\n]* ${_held_line}\n")
        message(FATAL_ERROR "the server did not hold her on ${_held_line}:\n${_err}")
    endif()
    if(SCENE STREQUAL "braked" AND NOT _stage EQUAL 2)
        message(FATAL_ERROR "B was given her in stage ${_stage}, not jet-borne: the scene "
                            "needs her law to fly her jet-borne past B's flight:\n${_a_said}\n${_err}")
    endif()
    if(SCENE STREQUAL "heavy" AND NOT _stage EQUAL 0)
        message(FATAL_ERROR "B was given her in stage ${_stage}, not held wing-borne:\n${_err}")
    endif()
elseif(NOT _stage EQUAL 2 OR NOT _bank STREQUAL "20.000")
    message(FATAL_ERROR "she was not given jet-borne with 20 degrees held (stage ${_stage}, "
                        "${_bank}):\n${_err}")
endif()
if(SCENE STREQUAL "unsaid")
    if(NOT _said MATCHES "glideslope: the server could not say aircraft [0-9]+'s engines")
        message(FATAL_ERROR "B did not take her given state as unsaid:\n${_said}")
    endif()
    if(NOT _said MATCHES "glideslope: stovl: flown no steps on her law before its first input: the server did not say what it holds her on\n")
        message(FATAL_ERROR "B, told nothing of what the server holds her on, did not say it "
                            "flew no steps owed:\n${_said}")
    endif()
    message(STATUS "unsaid: B joined on her law and said it flew no steps owed")
    return()
endif()
if(SCENE STREQUAL "join" OR NOT DEFINED SCENE)
    message(STATUS "the client with the window joined on her law: stage ${_stage}, ${_bank} "
                   "degrees of bank held")
    return()
endif()
# **No word of a wreck**: wrecked, she is begun again elsewhere, and the
# prediction compared across that is the server's restart, not her law.
if(NOT _said MATCHES "glideslope: 0 words on its own aircraft said it was a wreck\n")
    message(FATAL_ERROR "B heard her said to be a wreck, or did not say:\n${_said}")
endif()
if(SCENE STREQUAL "lost" AND NOT "${_out}${_err}" MATCHES "impair: 6 of the first 6 sealed datagrams from the server dropped")
    message(FATAL_ERROR "the relay did not drop the first six sealed datagrams:\n${_out}\n${_err}")
endif()
# **Her first initiation lost, and the next heard**: the situation built,
# B's session made on its second copy, sent a quarter of a second after.
if(SCENE STREQUAL "lost" AND NOT "${_out}${_err}" MATCHES "impair: 1 of the first 1 initiations from the clients dropped")
    message(FATAL_ERROR "the relay did not drop B's first initiation:\n${_out}\n${_err}")
endif()
if(SCENE STREQUAL "lost" AND NOT _said MATCHES "glideslope: its session made [0-9]+ ms after the copy of its initiation the server heard first was sent, copy 1, [0-9]+ ms after the first\n")
    message(FATAL_ERROR "B's session was not made on its second copy:\n${_said}")
endif()
if(NOT _said MATCHES "glideslope: stovl: predicted pitch within ([0-9]+)\\.([0-9][0-9][0-9]) degrees of the server's over ([0-9]+) updates compared")
    message(FATAL_ERROR "B did not say its pitch error since begun on her law:\n${_said}")
endif()
set(_pitch "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
math(EXPR _pitch_mdeg "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
set(_compared "${CMAKE_MATCH_3}")
if(NOT _said MATCHES "glideslope: prediction error: [0-9]+ updates compared, the median ([0-9.]+) m, the worst ([0-9.]+) m, the 95th percentile ([0-9.]+) m")
    message(FATAL_ERROR "B did not say its prediction error:\n${_said}")
endif()
# **Every figure said, passed or not**, as server_stovl_join.cmake writes
# them, for CI's "The figures said" step to print.
get_filename_component(_which "${WORK}" NAME)
file(WRITE "${WORK}/figures.txt"
     "figure (${_which}): pitch within ${_pitch} degrees over ${_compared} updates, the median "
     "${CMAKE_MATCH_1} m, the 95th percentile ${CMAKE_MATCH_3} m, the worst ${CMAKE_MATCH_2} m\n")
# **Flown, until the server applies it, on what the server holds her on**,
# lever by lever, and her brakes and selector: the first input after
# joining is what B's prediction flies the steps the server flies her on
# her held levers. Its brakes and selector were the window's own - brakes
# off, the selector worked out from `LAW_STATE` - until 2026-12-15.
if(NOT _said MATCHES "glideslope: the first input after joining: ([^\n;]*) (left_brake [^\n]*)\n")
    message(FATAL_ERROR "B did not say the first input it sent after joining:\n${_said}")
endif()
set(_flown_whole "${CMAKE_MATCH_1} ${CMAKE_MATCH_2}")
# The server says her twelve levers, then her brakes and selector (since
# protocol 36): the first input and the steps owed, below, are held to the
# whole.
if(NOT _err MATCHES "held until its client's first input on ([^\n]*) (left_brake [^\n]*)")
    message(FATAL_ERROR "the server did not say what it held her on:\n${_err}")
endif()
set(_held_whole "${CMAKE_MATCH_1} ${CMAKE_MATCH_2}")
if(SCENE STREQUAL "lost" AND NOT CMAKE_MATCH_2 MATCHES "selector 1\\.0000$")
    message(FATAL_ERROR "the server did not hold her selected in her law's mode:\n${_err}")
endif()
if(NOT _flown_whole STREQUAL _held_whole)
    message(FATAL_ERROR "B's first input after joining, which it flew her on until the server "
                        "applied it, was\n  ${_flown_whole}\nwhere the server held her on\n  "
                        "${_held_whole}")
endif()
# **And the steps the server flew her on them before B's flight was built,
# flown on them too**: begun at her law's step and flown no further, B's
# law ran 700 to 1,000 steps behind the server's under load, and her pitch
# 1.2 to 1.5 degrees off (2026-12-14). None flown is the situation not
# built: B ready before the server's law had flown on.
# Those steps' levers, brakes and selector, as B flew them, held one by one
# to the server's (`GIVEN_STATE`'s, since protocol 36).
if(NOT _said MATCHES "glideslope: stovl: flown ([0-9]+) steps on her law before its first input, on the levers the server holds her on: ([^\n;]*); in [0-9]+ ms\n")
    message(FATAL_ERROR "B did not fly her law to now on the levers the server holds her "
                        "on:\n${_said}")
endif()
set(_owed_flown "${CMAKE_MATCH_1}")
set(_owed_on "${CMAKE_MATCH_2}")
if(_owed_flown EQUAL 0)
    message(FATAL_ERROR "B flew no steps on her law before its first input: nothing was owed, "
                        "and the scene does not test flying them:\n${_said}")
endif()
if(NOT _owed_on STREQUAL _held_whole)
    message(FATAL_ERROR "B flew the ${_owed_flown} steps owed on\n  ${_owed_on}\nwhere the "
                        "server held her on\n  ${_held_whole}")
endif()
if(_compared LESS 600)
    message(FATAL_ERROR "only ${_compared} updates were compared since B began on her law:\n${_said}")
endif()
# **The steps owed counted from where the server counts them**: her
# prediction's steps then number as the server's from her law's step, and
# the clocks' difference, first known, is the law's step to within 12
# steps, the relay's 100 ms one way: under load it was 1. Counted from when
# its session was made - its answer heard, the relay's round trip of 24
# steps after the server began counting - and once, not again for the 400
# to 1,200 ms the flying took, it was 61 to 149 steps from it
# (docs/status/2026-12-15-the-window-counts-the-steps-owed-at-a-join-from-its-initiation.md).
# Counted from its first copy, lost, not the copy the server heard, it was
# some 30 steps from it (2026-12-16).
# **And what B was told the server let slip while it held her**: at least
# the 180 a giving held 600 steps, past the 420 caught up, lets slip.
if(DEFINED GIVING)
    if(NOT _said MATCHES "glideslope: stovl: joined under her law, the server said ([0-9]+) steps let slip while it held her")
        message(FATAL_ERROR "B did not say what the server let slip while it held her:\n${_said}")
    endif()
    set(_told_slipped "${CMAKE_MATCH_1}")
    message(STATUS "the giving held ${GIVING} steps twice; B was told ${_told_slipped} let slip")
    if(_told_slipped LESS 180)
        message(FATAL_ERROR "B was told ${_told_slipped} steps let slip while the server held "
                            "her, not the 180 or more a hold of ${GIVING} lets slip: the scene "
                            "does not test counting them:\n${_said}")
    endif()
endif()
if(SCENE STREQUAL "lost")
    if(NOT _said MATCHES "glideslope: stovl: its clocks' difference, first known, (-?[0-9]+) steps from the law's")
        message(FATAL_ERROR "B did not say its clocks' difference from her law's step:\n${_said}")
    endif()
    set(_clocks_off "${CMAKE_MATCH_1}")
    set(_clocks_within 12)
    if(_clocks_off GREATER _clocks_within OR _clocks_off LESS -${_clocks_within})
        message(FATAL_ERROR "B's clocks' difference, first known, was ${_clocks_off} steps from "
                            "her law's, more than ${_clocks_within}: the steps owed at its join "
                            "were not counted from where the server counts them:\n${_said}")
    endif()
endif()
if(_pitch_mdeg GREATER 500)
    message(FATAL_ERROR "her predicted pitch was ${_pitch} degrees off the server's, over half "
                        "a degree:\n${_said}")
endif()
message(STATUS "${SCENE}: the client with the window joined on her law, stage ${_stage}, ${_bank} "
               "degrees of bank held, flew her on the server's held levers until its first "
               "input, and over ${_compared} updates her pitch within ${_pitch} degrees")
