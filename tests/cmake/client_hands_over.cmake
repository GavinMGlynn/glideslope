# client_hands_over.cmake - the client with the window hands its own aircraft
# to the AI on a server, and takes it back.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair> -P client_hands_over.cmake
#
# **Built, not hoped for.** A server with one AI Cessna, and the client with
# the window joining it and flying its own aircraft, which it asks the server
# to hand to the AI four seconds in (`--hand-over-after 4`, what A does on a
# server) and to give back ten seconds in (`--take-back-after 10`), taking a
# shot sixteen seconds in. It must say, once each and in that order, that the
# server said the AI had its aircraft - its HUD then reading FLYING AI - and
# then that the server said the pilot had it - its HUD then reading FLYING
# PILOT; and at the shot that the server says the pilot has it and has flown
# it by inputs sent since it was taken back: what handing over and taking
# back is. "The server said" is the controller the server's own state updates
# give the aircraft, not what the client asked for.
#
# **The shot waits on the events, not the clock**: it is held, up to a minute
# of the flight past its tick, until the server has said the pilot has it
# again and has flown it by an input sent since, and says how long it waited.
#
# **Handed over, riding along in nothing is riding along in its own
# aircraft**: six seconds in it rides along in the next aircraft, the AI's,
# and seven seconds in in the next again (`--next-aircraft-after`, what W
# does), which wraps past the last back to its own. The view must then be its
# own aircraft's seat as the updates put it - within 5 m of its centre - not
# the flight here, which is not flown while the AI has it and would sit where
# it was handed over while the aircraft flew on.
#
# **What it shows does not step at either switch**: the client says, at the
# shot, how many switches of its own aircraft it measured and the largest step
# what it showed made at one (frontend/shown.hpp) - measured as glideslope_cli
# measures it, worked out sixty times a second whether or not a frame is
# drawn. It must have measured both, the hand-over and the take-back, and the
# largest step must be under 5 m, the bound the network checks hold
# (server_impaired.cmake, server_take_over.cmake).
#
# **And away from a switch, a large correction is taken up without a step**:
# three seconds after the take-back the server moves the aircraft 15 m up,
# once (`--test-move-taken-back`, a test's hook - in play the server moves no
# person's aircraft), so the client's prediction is put right by about that
# much - built, not waited for. The shot waits until a correction of 10 m or
# more has been heard and a second flown since (`--shot-once-corrected`). The
# largest step away from a switch must then be under 5 m, the same bound: a
# correction shown as it came steps its own size, so the test checks the
# correction was at least 10 m and none was too large to hide
# (sim::snap_beyond_m, 20 m) - a run in which taking the blend out would have
# gone red.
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
set(_store "${WORK}/hand.sqlite")
set(_shot "${WORK}/hand.bmp")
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

# The client reaches the server through a relay that holds every datagram
# 100 ms each way (glideslope_impair, at PORT + 1): with the updates drawn
# 100 ms behind the clock as well, what the prediction shows and what the
# updates show are a third of a second of flight apart - a step of well over
# the bound, were nothing blended. On the bare loopback they were a tenth
# apart, and nothing blended stepped 4.2 m: under the bound, so the test
# would not have seen the blend gone.
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
# SLOW_FRAMES holds every pass of the client's frame loop that many
# milliseconds longer (--slow-frames): what shows the frame-rate guard firing.
set(_slow)
# MOVE_M: how far the server moves the aircraft up after the take-back (15 m
# unless said; by hand, to see what a smaller one does).
if(NOT DEFINED MOVE_M)
    set(MOVE_M 15)
endif()
if(DEFINED SLOW_FRAMES)
    set(_slow --slow-frames ${SLOW_FRAMES})
endif()
set(ENV{LSAN_OPTIONS} "exitcode=0")
# The client connects once the server is flying (client.cmake says why).
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
glideslope_execute_process(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
            --test-move-taken-back 3 ${MOVE_M}
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 600
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --shot "${_shot}" --shot-at 1920 --view cockpit
            --hand-over-after 4 --take-back-after 10 --shot-once-corrected 10
            --next-aircraft-after 6 --next-aircraft-after 7 ${_slow}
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

# Once each, and the AI first.
foreach(_who IN ITEMS "the AI" "the pilot")
    string(REGEX MATCHALL "the server says ${_who} has aircraft [0-9]+\n" _said "${_out}")
    list(LENGTH _said _times)
    if(NOT _times EQUAL 1)
        message(FATAL_ERROR "the client said ${_times} times, not once, that the server "
                            "gave its aircraft to ${_who}:\n${_out}")
    endif()
endforeach()
string(REGEX MATCH "the server says the AI has aircraft ([0-9]+)\n" _ignored "${_out}")
set(_own "${CMAKE_MATCH_1}")
string(FIND "${_out}" "the server says the AI has aircraft" _to_ai)
string(FIND "${_out}" "the server says the pilot has aircraft" _to_pilot)
if(_to_pilot LESS _to_ai)
    message(FATAL_ERROR "the server gave the aircraft back before it handed it over:\n${_out}")
endif()
# What the HUD read at each: FLYING AI between them, FLYING PILOT after.
math(EXPR _between "${_to_pilot} - ${_to_ai}")
string(SUBSTRING "${_out}" ${_to_ai} ${_between} _handed)
string(SUBSTRING "${_out}" ${_to_pilot} -1 _back)
if(NOT _handed MATCHES "the HUD reads FLYING AI" OR _handed MATCHES "the HUD reads FLYING PILOT")
    message(FATAL_ERROR "handed over, the HUD did not say the AI has it:\n${_out}")
endif()
if(NOT _back MATCHES "^the server says the pilot has aircraft [0-9]+\n(glideslope: the HUD reads [^\n]*\n)*glideslope: the HUD reads FLYING PILOT")
    message(FATAL_ERROR "taken back, the HUD did not say the pilot has it:\n${_out}")
endif()
# Wrapped back past the last aircraft while the AI had it: its own, in its seat.
if(NOT _handed MATCHES "back in your own aircraft\nglideslope: riding along in aircraft ${_own}, the c172p; the camera ([0-9.]+) m from its centre")
    message(FATAL_ERROR "handed over, W past the last aircraft did not ride along in its "
                        "own aircraft ${_own} as the updates put it:\n${_out}")
endif()
if(CMAKE_MATCH_1 GREATER_EQUAL 5)
    message(FATAL_ERROR "the camera was ${CMAKE_MATCH_1} m from its own aircraft, not in "
                        "its seat:\n${_out}")
endif()
if(NOT _out MATCHES "the shot drawn [0-9.]+ s past its tick; the server says the pilot has it, flown by an input sent since")
    message(FATAL_ERROR "the shot was drawn before the take-back was heard:\n${_out}")
endif()
# And at the shot, six seconds later, flown by this client's inputs again.
if(NOT _out MATCHES "flying aircraft ([0-9]+), the c172p; the server says the pilot has it, and has flown it by inputs sent since it was taken back")
    message(FATAL_ERROR "the server was not flying the client's aircraft by its inputs at "
                        "the shot:\n${_out}")
endif()
set(_flown "${CMAKE_MATCH_1}")
# **Taken back, her prediction begun from the server's word, not on the
# levers she was held on at joining** (client::Flight::held_by_server): the
# levers told at joining are put on a prediction begun again only until
# she is first flown; begun on them at the take-back, a STOVL law made then
# kept the trim of her joining, not the one the AI left her on (2026-10-29).
if(NOT _out MATCHES "her prediction was begun on the levers told at joining: (yes|no)")
    message(FATAL_ERROR "the client did not say what its prediction was begun on:\n${_out}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "no")
    message(FATAL_ERROR "taken back, her prediction was begun again on the levers told at "
                        "joining:\n${_out}")
endif()
if(NOT _out MATCHES "own aircraft: ([0-9]+) switches; the largest step at a switch ([0-9.]+) m, and otherwise ([0-9.]+) m")
    message(FATAL_ERROR "the client did not say how far what it showed stepped:\n${_out}")
endif()
set(_switches "${CMAKE_MATCH_1}")
set(_step "${CMAKE_MATCH_2}")
set(_otherwise "${CMAKE_MATCH_3}")
if(NOT _switches EQUAL 2)
    message(FATAL_ERROR "the client measured ${_switches} switches of its own aircraft, not "
                        "the 2 made - handed over and taken back:\n${_out}")
endif()
# **The rule is tested only if taking the blend out would break it**: without
# a blend the step is the aircraft's speed over the time between the two
# sources - at least the 100 ms the updates are drawn behind, and the
# relay's 100 ms on the way - so the speed it was carried at, which the
# client says of the largest step, must put that past the 5 m bound: faster
# than 25 m/s. Slower, the green tick would say nothing.
if(NOT _out MATCHES "the largest step at a switch: [^\n]* carried at ([0-9.]+) m/s")
    message(FATAL_ERROR "the client did not say how fast its aircraft was at a switch:\n${_out}")
endif()
set(_speed "${CMAKE_MATCH_1}")
if(CMAKE_MATCH_1 LESS_EQUAL 25)
    message(FATAL_ERROR "the aircraft was carried at ${CMAKE_MATCH_1} m/s at a switch: too slow "
                        "for a step without the blend to pass 5 m, so the bound tests "
                        "nothing:\n${_out}")
endif()
# **And only at a playable frame rate**: the bound is claimed at 20 fps and
# above, and a slower machine's frames would measure the machine.
glideslope_require_playable_frames("${_out}")
if(_step GREATER_EQUAL 5)
    message(FATAL_ERROR "what the client showed stepped ${_step} m at a switch, the bound 5 m:\n${_out}")
endif()
# **Away from a switch, the large correction built is taken up without a
# step.** The server moved the aircraft once, and the client was put right by
# at least 10 m - twice the bound, which a correction shown as it came would
# step - and by none too large to hide, which is shown as the jump it is.
string(REGEX MATCHALL "aircraft ${_own} moved [0-9.]+ m up, for a test" _moved "${_err}")
list(LENGTH _moved _moves)
if(NOT _moves EQUAL 1)
    message(FATAL_ERROR "the server moved the aircraft ${_moves} times after the take-back, "
                        "not once:\n${_err}")
endif()
if(NOT _out MATCHES "the shot drawn [0-9.]+ s past its tick; a correction that large heard, and a second flown since")
    message(FATAL_ERROR "the shot was drawn before the correction built was taken up:\n${_out}")
endif()
if(NOT _out MATCHES "glideslope: predicted: ([0-9]+) corrections, the worst ([0-9.]+) m, ([0-9]+) too large to hide")
    message(FATAL_ERROR "the client did not say how its prediction was put right:\n${_out}")
endif()
set(_worst_correction "${CMAKE_MATCH_2}")
if(_worst_correction LESS 10)
    message(FATAL_ERROR "the largest correction was ${_worst_correction} m: under twice the "
                        "bound, so the bound tests nothing:\n${_out}")
endif()
if(NOT CMAKE_MATCH_3 EQUAL 0)
    message(FATAL_ERROR "${CMAKE_MATCH_3} corrections were too large to hide:\n${_out}")
endif()
string(REGEX MATCH "glideslope: the largest step otherwise: [^\n]*" _otherwise_what "${_out}")
# What made the largest step away from a switch, and the corrections, are
# said and kept in figures.txt whether the test passes, which CI prints for
# every run: a step there comes with its cause.
file(WRITE "${WORK}/figures.txt"
     "hand-over: the largest step at a switch ${_step} m, otherwise ${_otherwise} m; "
     "the worst correction ${_worst_correction} m\n${_otherwise_what}\n")
if(_otherwise GREATER_EQUAL 5)
    message(FATAL_ERROR "what the client showed stepped ${_otherwise} m away from a switch, "
                        "the bound 5 m, with a correction of ${_worst_correction} m to take "
                        "up; ${_otherwise_what}\n${_out}")
endif()
# **Taken back, her tanks told** (`AIRCRAFT`, since protocol 24): the server
# says her again as it gives her back, with the fuel the AI burned, and her
# client puts it on her - weighing her as the server did then, within 3 lb.
# Her prediction begun again for it is the take-back's own, held to the 5 m
# step at a switch above.
if(NOT _err MATCHES "aircraft ${_own} given back to a person, taken back from the AI, at ([0-9]+) lb\n")
    message(FATAL_ERROR "the server did not say it gave her back, and at what weight:\n${_err}")
endif()
set(_server_lbs "${CMAKE_MATCH_1}")
# Said after she was handed to the AI: one said as she joined, where the
# server had burned a little before it said her, comes before and is not
# this (seen: it alone passed the check below with the server's resend
# taken out).
if(NOT _out MATCHES "the server says the AI has aircraft ${_own}\n(.*)$")
    message(FATAL_ERROR "the client did not say the AI had her:\n${_out}")
endif()
string(REGEX MATCHALL "glideslope: the server says her tanks: she is predicted at [0-9]+ lb\n"
       _tanks_said "${CMAKE_MATCH_1}")
list(LENGTH _tanks_said _tanks_times)
if(_tanks_times EQUAL 0)
    message(FATAL_ERROR "taken back, her client was not told her tanks:\n${_out}")
endif()
list(GET _tanks_said -1 _last_said)
string(REGEX MATCH "([0-9]+) lb" _ "${_last_said}")
set(_client_lbs "${CMAKE_MATCH_1}")
math(EXPR _tanks_off "${_client_lbs} - ${_server_lbs}")
if(_tanks_off GREATER 3 OR _tanks_off LESS -3)
    message(FATAL_ERROR "taken back, the server weighs her at ${_server_lbs} lb and her client "
                        "at ${_client_lbs} lb, ${_tanks_off} lb off:\n${_out}\n${_err}")
endif()
message(STATUS "taken back, her tanks told: ${_client_lbs} lb on her client, ${_server_lbs} lb "
               "on the server")
message(STATUS "${_otherwise_what}")
string(REGEX MATCH "glideslope: predicted: [^\n]*" _corrections "${_out}")
message(STATUS "${_corrections}")
message(STATUS "handed aircraft ${_flown} to the AI and took it back, "
               "flying it by the pilot's inputs; the largest step at a switch ${_step} m, "
               "carried at ${_speed} m/s, and otherwise ${_otherwise} m")
