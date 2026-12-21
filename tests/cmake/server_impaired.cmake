# server_impaired.cmake - prediction, interpolation and the player limit,
# through a network made worse on purpose.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DCHECK=<glideslope_interpolation_check>
#         -DDATA=<data dir> -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDELAY=<ms> -DJITTER=<ms> -DLOSS=<percent> -DSEED=<n> -DPREDICT_M=<m>
#         -P server_impaired.cmake
#
# **Built, not hoped for.** A server with one AI aircraft and room for two
# players. Three clients:
#
# - **one that hears everything**, straight to the server, which writes down
#   every update it hears - the truth the others are judged against;
# - **one that predicts**, through `glideslope_impair` (DELAY ms each way, up
#   to JITTER more, LOSS% of datagrams lost, drawn from SEED), flying a pilot
#   whose controls never stop changing, predicting its own aircraft and
#   drawing every other one 100 ms behind, as a real client does;
# - **one too many**, through the same relay, after the other two are in: the
#   server has room for two, so it must be refused as full - through loss and
#   latency, not only on a clean line.
#
# **The bounds.** The predicting client's prediction error - where the server
# said its aircraft was, against where the client had flown it to by the step
# of its own the server's word was about (sim::Prediction) - must stay under
# PREDICT_M - 8 and 10 m, a regression guard, as CI's slow runners fall
# behind real time; the metre is held by test_prediction.cpp, which does not
# depend on the machine keeping time. The server says how far into its newest input it had
# flown, which with its clock places its word on the client's clock; before
# it did, the client replayed whole inputs and was off by the aeroplane's
# speed times the jitter and an input's length - at 50 m/s, 5 m for 60 ms
# (6.5 m at 200 ms, with that ignored; 0.26 to 0.39 m with it, 2026-09-27).
# The inputs flown while it joins, before the server has applied any of them,
# are not compared, and are counted; nor is the first second after, while the
# clocks' difference is still being learnt.
#
# Its corrections - how far its own
# aircraft moved each time the server's word put it right - must none of them
# be too large to hide - 20 m, the bound the design states (sim/prediction.hpp).
# They are metres, not the millimetres the in-process test finds, in the first
# second, while the clocks' difference is being learnt: each time the least
# comes down the client is moved by the steps it changed by, and a step at
# 55 m/s is half a metre.
# Every other aircraft it drew must be within 2 m of where the server said it
# was at that moment: the bound test_interpolation.cpp holds the interpolator
# to in-process, now over a network. And the relay must have lost datagrams
# both ways, or the loss was not tested.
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
set(_store "${WORK}/impaired.sqlite")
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
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(_truth "${WORK}/truth.txt")
set(_shown "${WORK}/shown.txt")
set(_predicting "${WORK}/predicting.txt")
set(_extra "${WORK}/one-too-many.txt")
file(REMOVE "${_truth}" "${_shown}" "${_predicting}" "${_extra}")
glideslope_execute_process(
    # Each program's standard output goes down the pipe to the next, and a
    # write after the next has gone fails without ending the writer
    # (platform/closed_pipes.hpp): the client that leaves last prints what it
    # did after the goodbye that ends the server, and on macOS CI that write
    # killed it, twice, before every program ignored SIGPIPE. A server still
    # running when the relay gives up at 290 s is the relay's exit code of 1.
    # None of them reads its standard input but the relay, so each may write
    # no more than a pipe holds - a few lines, not a trace.
    #
    # Asks after the other two are in: four seconds of resending at a quarter
    # of a second would have to be lost for it to overtake the one that
    # predicts.
    COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 5 --after 6
            --heard "${_extra}"
    COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 20 --after 2
            --predict --gear up --heard "${_predicting}" --track "${_shown}" --long-frame-after-switch
            --hand-over-at 8 --take-back-at 14 --watch-ai --slow-write 10 500
    # Hears everything, and outlasts the one that predicts.
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 30 --after 1
            --track "${_truth}" --watch-ai
    COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
            --players 2 --data "${DATA}" --store "${_store}"
    # Last, so that what it says about what it did is what is read; and it
    # stops when the server does.
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay ${DELAY} --jitter ${JITTER}
            --loss ${LOSS} --seed ${SEED} --until-input-ends --seconds 290
            # A fifth of a second with nothing from the server, every four:
            # twice the 100 ms the others are drawn behind, so the client
            # must carry them past the newest update, every run.
            --gap 200 --every 4
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
message(STATUS "exit codes: ${_rcs}\n${_out}")
# The one too many is refused (1); every other program finished as it should.
if(NOT _rcs STREQUAL "1;0;0;0;0")
    message(FATAL_ERROR "the programs' exit codes were ${_rcs}, not 1;0;0;0;0:\n${_out}\n${_err}")
endif()

# **The relay made it worse**, both ways.
if(NOT _out MATCHES "forwarded ([0-9]+) to the server and ([0-9]+) back; dropped ([0-9]+) and ([0-9]+)")
    message(FATAL_ERROR "the relay did not say what it did:\n${_out}\n${_err}")
endif()
set(_up "${CMAKE_MATCH_1}")
set(_down "${CMAKE_MATCH_2}")
set(_lost_up "${CMAKE_MATCH_3}")
set(_lost_down "${CMAKE_MATCH_4}")
if(_up LESS 100 OR _down LESS 100)
    message(FATAL_ERROR "the relay carried ${_up} and ${_down} datagrams: hardly a session")
endif()
if(NOT _out MATCHES "impair: ([0-9]+) dropped in gaps" OR CMAKE_MATCH_1 EQUAL 0)
    message(FATAL_ERROR "the relay made no gaps in the updates:\n${_out}")
endif()
if(LOSS GREATER 0 AND (_lost_up EQUAL 0 OR _lost_down EQUAL 0))
    message(FATAL_ERROR "the relay lost ${_lost_up} and ${_lost_down}: loss was not tested both ways")
endif()

# **Prediction**: corrections, none too large to hide.
if(NOT EXISTS "${_predicting}")
    message(FATAL_ERROR "the predicting client wrote nothing:\n${_err}")
endif()
file(READ "${_predicting}" _said)
if(NOT _said MATCHES "predicted: ([0-9]+) corrections, the worst ([0-9.]+) m, ([0-9]+) too large to hide")
    message(FATAL_ERROR "the predicting client did not say how it predicted:\n${_said}\n${_err}")
endif()
set(_corrections "${CMAKE_MATCH_1}")
set(_worst "${CMAKE_MATCH_2}")
set(_snapped "${CMAKE_MATCH_3}")
# **Told what every aircraft is** (`AIRCRAFT`, over the reliable layer): the
# AI and both players, each once - its own among them, which it flies as the
# model the server named - and its own once more, as the server gives it
# back at the take-back with her tanks (since protocol 24, TRANSPORT.md):
# four tellings of three aircraft, one of them twice.
string(REGEX MATCHALL "aircraft [0-9]+ is c172p" _introduced "${_said}")
list(LENGTH _introduced _introductions)
set(_distinct ${_introduced})
list(REMOVE_DUPLICATES _distinct)
list(LENGTH _distinct _different)
if(NOT _introductions EQUAL 4 OR NOT _different EQUAL 3)
    message(FATAL_ERROR "the predicting client was told ${_introductions} times, of "
                        "${_different} different aircraft, and there are 3 flying, each "
                        "told once and its own again as it was taken back:\n${_said}")
endif()
# **Its own aircraft flown all through**: every input it sent applied by
# the server, and twenty seconds of them sent at no less than half the 25
# a second its frames send (565 to 587 here, 503 on macOS). The corrections
# are as many as the words heard on its own aircraft that moved it, and
# those are fewer from a server not keeping real time or words lost and
# superseded: 252 to 306 here, 165 on macOS (nightly 43988660972, whose
# floor of 200 failed a run whose every bound held). Two a second over the
# twenty is the floor that says it was put right all through, as the
# updates compared are judged below.
if(NOT _said MATCHES "sent ([0-9]+) input frames, the server applied ([0-9]+)\n")
    message(FATAL_ERROR "the predicting client did not say the inputs it sent:\n${_said}")
endif()
set(_inputs_sent "${CMAKE_MATCH_1}")
set(_inputs_applied "${CMAKE_MATCH_2}")
if(_inputs_sent LESS 250 OR NOT _inputs_applied EQUAL _inputs_sent)
    message(FATAL_ERROR "${_inputs_sent} inputs sent and ${_inputs_applied} applied: its own "
                        "aircraft was hardly flown:\n${_said}")
endif()
if(_corrections LESS 40)
    message(FATAL_ERROR "only ${_corrections} corrections: it was hardly put right")
endif()
# **As many steps flown as the server flew**, from the first update compared
# to the last, outside the machine's stalls, summed across its hand-over
# and take-back: its prediction begun again numbers its steps afresh, and
# subtracted across that it said 18446744073709551541 (nightly
# 43988660972) and 335 to the server's 2011 here. Within a step a hundred,
# as the paced test holds it, and two: 0 to 1 apart here. At least 120 of
# the server's, the steps of the 24 updates compared that are the floor
# below at 25 a second: 984 to 1224 here, and a slow runner's fewer.
if(NOT _said MATCHES "paced in steps: ([0-9]+) flown here while the server flew ([0-9]+),")
    message(FATAL_ERROR "the predicting client did not say the steps it flew:\n${_said}")
endif()
set(_steps_here "${CMAKE_MATCH_1}")
set(_steps_there "${CMAKE_MATCH_2}")
math(EXPR _steps_apart "${_steps_here} - ${_steps_there}")
if(_steps_apart LESS 0)
    math(EXPR _steps_apart "0 - ${_steps_apart}")
endif()
math(EXPR _steps_allowed "${_steps_there} / 100 + 2")
# **And the steps left out while the clocks' difference settled**
# (frontend::StepsCounted): a client paced wrong never settles and is never
# counted, so beyond the 200 words after a stall or a prediction begun at
# most a quarter of the server's steps, counted and left out, may be left
# out - and some must be counted (docs/status, 2026-12-16).
if(NOT _said MATCHES "outside the machine's stalls; ([0-9]+) of the server's while the clocks' difference settled, not counted, ([0-9]+) of them in the")
    message(FATAL_ERROR "the predicting client did not say the steps it left out:\n${_said}")
endif()
math(EXPR _steps_left_out "${CMAKE_MATCH_1} - ${CMAKE_MATCH_2}")
math(EXPR _steps_left_out_most "(${_steps_there} + ${CMAKE_MATCH_1}) / 4")
if(_steps_there EQUAL 0 OR _steps_left_out GREATER _steps_left_out_most)
    message(FATAL_ERROR "${_steps_left_out} of the server's steps left out after the settling "
                        "(${CMAKE_MATCH_1} in all, ${_steps_there} counted), over a quarter: "
                        "its pace did not settle:\n${_said}")
endif()
if(_steps_there LESS 120 OR _steps_apart GREATER _steps_allowed)
    message(FATAL_ERROR "${_steps_here} steps flown here while the server flew "
                        "${_steps_there}:\n${_said}")
endif()
if(NOT _snapped EQUAL 0)
    message(FATAL_ERROR "${_snapped} corrections were too large to hide:\n${_said}")
endif()
if(_worst GREATER_EQUAL 20)
    message(FATAL_ERROR "the worst correction was ${_worst} m, the bound 20 m:\n${_said}")
endif()

if(NOT _said MATCHES "prediction error: ([0-9]+) updates compared, the worst ([0-9.]+) m \\(([0-9]+) inputs")
    message(FATAL_ERROR "the predicting client did not say its prediction error:\n${_said}")
endif()
set(_compared "${CMAKE_MATCH_1}")
set(_error "${CMAKE_MATCH_2}")
set(_joining "${CMAKE_MATCH_3}")
# Updates compared are those after joining and outside the hand-over and the
# take-back: some twelve seconds of the twenty, 25 a second from a server
# keeping real time and fewer from one that is not - 147 from a Windows clang
# runner. Two a second over those is the floor that says it was compared all
# through; how far off each was is the bound.
if(_compared LESS 24)
    message(FATAL_ERROR "only ${_compared} updates were compared:\n${_said}")
endif()
# Joining takes a round trip and a little, and taking back from the AI a
# round trip and the second the controls take to meet the pilot's: three
# seconds of inputs for both is more than they should ever be.
if(_joining GREATER 90)
    message(FATAL_ERROR "${_joining} inputs were flown before the server applied one:\n${_said}")
endif()
if(_error GREATER_EQUAL PREDICT_M)
    message(FATAL_ERROR "the worst prediction error was ${_error} m, the bound ${PREDICT_M} m:\n${_said}")
endif()

# **Handed to the AI and taken back** (Phase 7): 8 s in it asks for its
# aircraft to be handed to the AI pilot, 14 s in for it back, and the server
# must have said both - and what it showed of its own aircraft must not have
# stepped at either: at most 5 m in a frame, where the difference between
# where it was predicted and where it is drawn from the updates is some 20 m
# at 200 ms, and shown without blending that difference is the step.
foreach(_to IN ITEMS "handed to the AI" "handed to its pilot")
    if(NOT _said MATCHES "aircraft [0-9]+ ${_to}")
        message(FATAL_ERROR "the predicting client never heard its aircraft ${_to}:\n${_said}")
    endif()
endforeach()
if(NOT _said MATCHES "own aircraft: handed to the AI 1 times, taken back 1 and another taken over 0; the largest step at a switch ([0-9.]+) m")
    message(FATAL_ERROR "the predicting client did not say how its own aircraft was shown "
                        "across the switches:\n${_said}")
endif()
if(CMAKE_MATCH_1 GREATER_EQUAL 5)
    message(FATAL_ERROR "what it showed of its own aircraft stepped ${CMAKE_MATCH_1} m at a "
                        "switch:\n${_said}")
endif()
set(_switch_step "${CMAKE_MATCH_1}")
# **A long frame just after every switch**, as a runner that stalls draws one:
# the predicting client draws nothing for 0.4 s after its third frame after
# each, while it flies on, where anything carried on wrongly shows as a step
# (macOS CI, 2026-09-26: 23 m). Every switch had one, or was overtaken by
# another within three frames and had that one's - a take-back is two when
# prediction starts again a frame or two after it, so one at most is - and
# there were at least the two asked for. A frame the runner made long enough
# by itself counts as one.
if(NOT _said MATCHES "long frames: one of 0.4 s built after ([0-9]+) of ([0-9]+) switches, and ([0-9]+) overtaken")
    message(FATAL_ERROR "the predicting client did not say its long frames:\n${_said}")
endif()
math(EXPR _had "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3}")
if(NOT _had EQUAL CMAKE_MATCH_2 OR CMAKE_MATCH_3 GREATER 1 OR CMAKE_MATCH_1 LESS 2)
    message(FATAL_ERROR "a long frame was built after ${CMAKE_MATCH_1} of ${CMAKE_MATCH_2} "
                        "switches, ${CMAKE_MATCH_3} overtaken by another:\n${_said}")
endif()

# **Interpolation**: every other aircraft drawn within 2 m of the truth, and
# some of them carried on past the newest update - across the relay's gaps,
# which are made for it, so that the guessing and the blending back were
# drawn and judged, not only the plain interpolating between two updates.
# (Left to random loss, a run at 100 ms on CI had none.)
# Nine groups: CMAKE_MATCH_1 to _9 are all CMake keeps, so a tenth cannot be
# added to this expression.
if(NOT _said MATCHES "interpolated: ([0-9]+) aircraft drawn, ([0-9]+) of them carried on[^;]*; the longest between frames ([0-9]+) ms, ([0-9]+) ms of it the machine's, not running it; the longest of this client's own ([0-9]+) ms, ending at ([0-9.]+) s: ([0-9]+) ms of its thread's CPU time, ([0-9]+) ms asleep as it asked and ([0-9]+) ms waiting on its files' writes")
    message(FATAL_ERROR "the predicting client did not say what it drew:\n${_said}")
endif()
# **A client that kept time**: drawing sixty frames a second, a quarter of a
# second between two of its own - the CPU time its thread used, the sleeps
# it asked for and its waits on its own files' writes
# - is a client that stalled, and anything it drew after is late for that
# reason, not the network's. It built its aircraft in a frame, as it joined
# and at every take-back, and on CI's macOS went 265 to 498 ms (2026-10-21).
# **The machine's share is bounded too**, at a second: twice the longest a
# macOS runner was seen to hold it in this check (498 ms, 2026-10-20). It
# bounds what the client cannot time - a
# blocking call of its own outside its files, which is counted the
# machine's - as well as the machine. Under it, a stall is said, and what
# was drawn after it is judged all the same, below.
set(_longest "${CMAKE_MATCH_3}")
set(_machines "${CMAKE_MATCH_4}")
set(_own "${CMAKE_MATCH_5}")
# What the longest of its own was made of, and where: its thread's CPU time
# counts a virtual machine not running it while it worked (nightly
# 44954156532, macOS: 401 ms, no work of the client's known there), so the
# failure says which part it was and when, for the track to place.
string(CONCAT _own_parts "ending at ${CMAKE_MATCH_6} s: ${CMAKE_MATCH_7} ms of its thread's "
       "CPU time, ${CMAKE_MATCH_8} ms asleep as it asked, ${CMAKE_MATCH_9} ms waiting on "
       "its files' writes")
if(_machines GREATER 1000)
    message(FATAL_ERROR "the predicting client was not run ${_machines} ms of the ${_longest} "
                        "between two frames: more than a second, twice the most a macOS "
                        "runner was seen to take, and which may be a wait of its own it does "
                        "not time\n${_said}")
endif()
if(_own GREATER 250)
    message(FATAL_ERROR "the predicting client went ${_own} ms of its own without "
                        "drawing a frame (${_own_parts}): it could not keep time on this "
                        "machine\n${_said}")
endif()
if(_longest GREATER 250)
    message(STATUS "the machine held the predicting client ${_machines} ms of the ${_longest} "
                   "between two frames, not running it")
endif()
if(CMAKE_MATCH_2 EQUAL 0)
    message(FATAL_ERROR "none of the ${CMAKE_MATCH_1} frames drawn was carried on past the "
                        "newest update: the guessing was never tested\n${_said}")
endif()
# **A slow disk is not a late frame**: its track's first write ten seconds
# in is held half a second (`--slow-write`), as a macOS runner held one for
# 297 ms (2026-11-25, a frame 315 ms late), and the frames go on. Said, so
# that a run whose write was never held is not taken for one that drew
# through it.
if(NOT _said MATCHES "its files' writes: the longest ([0-9]+) ms, ([0-9]+) failed")
    message(FATAL_ERROR "the predicting client did not say its longest write:\n${_said}")
endif()
if(NOT CMAKE_MATCH_2 EQUAL 0)
    message(FATAL_ERROR "${CMAKE_MATCH_2} of the predicting client's writes failed: what it "
                        "wrote down is not whole\n${_said}")
endif()
if(CMAKE_MATCH_1 LESS 500)
    message(FATAL_ERROR "the predicting client's longest write was ${CMAKE_MATCH_1} ms: "
                        "its track's write was never held up\n${_said}")
endif()
# And the AI's controls, which both clients ride along to watch (`--watch-ai`):
# each frame's within half a hundredth of the truth at that moment - the HUD
# shows them to the hundredth, so what it would show is what was true. Shown
# as they were when the update came instead of 100 ms behind, they were out
# by 0.023. **Across a gap** in what the drawing client had - the relay's
# fifth of a second, and its losses about it - no client knows what was true
# between: such a frame is held to the line between the two updates it had,
# to the half-hundredth, and to the truth by what that line can miss by at
# the control's fastest rate (tests/tools/interpolation_check.cpp). Held to
# the half-hundredth, they were 0.0051 to 0.0061 off on CI's macOS, each
# across 0.29 to 0.33 s without an update, the throttle meeting its stop.
glideslope_execute_process(COMMAND "${CHECK}" "${_truth}" "${_shown}" 2 0.005
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _judged)
message(STATUS "${_judged}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "interpolation out of bound:\n${_judged}\n${_said}\n"
                        "what the server said:\n${_err}")
endif()
if(NOT _judged MATCHES "interpolation: ([0-9]+) of")
    message(FATAL_ERROR "the check did not say how many it judged:\n${_judged}")
endif()
# Two others - the AI and the client that hears everything - drawn for most of
# twenty seconds. At 60 frames a second that is over 2,000; a Windows client,
# whose shortest sleep is longer, drew 1,492. The floor is what says the run
# hardly happened - thirty frames a second for ten seconds - and the check
# itself holds the share judged to 95% of those drawn.
if(CMAKE_MATCH_1 LESS 600)
    message(FATAL_ERROR "only ${CMAKE_MATCH_1} frames were judged:\n${_judged}")
endif()
# The gaps are made every four seconds, so frames are drawn across them in
# every run: none is a run where the rule for them was never tested.
if(NOT _judged MATCHES "; ([0-9]+) of them drawn across a gap")
    message(FATAL_ERROR "the check did not say what it drew across a gap:\n${_judged}")
endif()
if(CMAKE_MATCH_1 EQUAL 0)
    message(FATAL_ERROR "no frame of the controls was drawn across a gap:\n${_judged}")
endif()

# **The player limit**: the third was refused as full (TRANSPORT.md, 05).
if(NOT EXISTS "${_extra}")
    message(FATAL_ERROR "the client one too many wrote nothing - it was never answered:\n${_err}")
endif()
file(READ "${_extra}" _refused)
if(NOT _refused MATCHES "refused, reason 5, SERVER_FULL\n")
    message(FATAL_ERROR "the client one too many was not refused as full:\n${_refused}")
endif()
message(STATUS "through ${DELAY} ms, ${JITTER} ms of jitter and ${LOSS}% loss: "
               "prediction error at worst ${_error} m over ${_compared} updates; at a switch "
               "${_switch_step} m; ${_corrections} "
               "corrections, the worst ${_worst} m; the third refused as full")
