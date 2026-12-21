# server_handed_spiral_kept_apart.cmake - an aircraft its player rolled into
# a spiral over two AI aircraft on layers 1,000 ft apart, handed to the AI in
# it, is rolled level and kept apart from both, over the whole run.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -P server_handed_spiral_kept_apart.cmake
#
# **Built, not hoped for.** As server_handed_kept_apart.cmake - two AI
# aircraft on the plan file's layers, one headless client's aircraft a
# thousand feet over the higher, handed to the AI two seconds in and never
# taken back - but the client flies (`--fly`: full aileron) for those two
# seconds, so the AI is given it rolled past 60 degrees, 50 nose down and
# sinking through the higher layer's height. Before 2026-10-09 the AI pulled
# in that spiral before rolling level, came down between the two layers and
# lost separation from the higher for 67.6 s (0 ft at least within 1.5 nm;
# 69.6 s on 2026-10-08). Coming down between two layers is not left to this
# run: test_separation.cpp builds it exactly.
# **Counted in steps the AI has the aircraft** (`--steps-after-hand-over`),
# two simulated minutes, the client leaving by the server's `--stopped-file`.
# **Stopped behind real time, built**: the server is held up 1 to 4 s every
# 20 simulated seconds (`--test-held-up 20 4000`), and the 4 s hold-up lets
# 60 steps slip - what a Windows debug runner did by chance (CI,
# 2026-10-28). The run must have let some slip, and the handed aircraft is
# still measured over exactly HANDED: a stop forgave what was owed and not
# what slipped, the end of the run flew those, and it was measured over
# 14,460 (seen red so, Linux debug).
#
# **What is checked, over the whole run**: three pairs, each with the handed
# aircraft measured over exactly HANDED steps; the least height between
# every two within 1.5 nm, and the time under the minimum, printed for each.
# Separation lost for no step of any pair - a bound of zero.
#
# Without the DEM's tiles it reports itself skipped (exit 77).

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/handed-spiral-kept-apart.sqlite")
set(_heard "${WORK}/heard.txt")
set(_stopped "${WORK}/stopped.txt")
file(REMOVE "${_store}" "${_heard}" "${_stopped}")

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

# Two simulated minutes of the hand-over - the recovery and long after it;
# the client stays at most ten minutes waiting for them.
set(_handed 14400)
glideslope_execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 600 --after 1 --fly --gear up
            --hand-over-at 2 --heard "${_heard}" --until-exists "${_stopped}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 900 --ai 2 --headless
            --data "${DATA}" --store "${_store}" --steps-after-hand-over ${_handed}
            --stopped-file "${_stopped}" --test-held-up 20 4000
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
# **Its own server first**: a server that could not listen leaves its client
# talking to whatever holds the port, and the client's refusal would name the
# wrong fault (2026-11-04; port_lock.cmake).
port_listened("${_out}" "${_err}")
list(GET _rcs 1 _server_rc)
if(NOT _server_rc EQUAL 0)
    message(FATAL_ERROR "the server ended ${_server_rc}:\n${_out}\n${_err}")
endif()
if(NOT EXISTS "${_heard}")
    message(FATAL_ERROR "the client heard nothing:\n${_out}\n${_err}")
endif()
file(READ "${_heard}" _said)
if(NOT _said MATCHES "aircraft [0-9]+ handed to the AI")
    # With what the server said: "cannot listen on port" is a port another
    # run holds, and the client's "refused, reason 6" that run's server.
    message(FATAL_ERROR "the client never heard its aircraft handed to the AI:\n${_said}\n"
                        "${_out}\n${_err}")
endif()
if(_said MATCHES "handed to its pilot")
    message(FATAL_ERROR "the aircraft was given back, and is to stay the AI's:\n${_said}")
endif()
if(_out MATCHES "is a wreck")
    message(FATAL_ERROR "an aircraft was wrecked:\n${_out}")
endif()

if(NOT _out MATCHES "kept apart: ([0-9]+) pairs of AI aircraft over ([0-9]+) steps, separation lost for ([0-9]+) steps")
    message(FATAL_ERROR "the server did not say how its AI aircraft were kept apart:\n${_out}")
endif()
set(_pairs "${CMAKE_MATCH_1}")
set(_lost "${CMAKE_MATCH_3}")
if(NOT _pairs EQUAL 3)
    message(FATAL_ERROR "${_pairs} pairs were measured, not the three that two AI aircraft "
                        "and one handed to the AI make:\n${_out}")
endif()
string(REGEX MATCHALL "\napart: [^\n]*" _lines "${_out}")
list(TRANSFORM _lines STRIP)
if(NOT _out MATCHES "stopped after ${_handed} steps of a player's aircraft with the AI, [0-9.]+ s in, ([0-9]+) owed and ([0-9]+) let slip")
    message(FATAL_ERROR "the server did not stop ${_handed} steps after the hand-over:\n${_out}")
endif()
if(NOT CMAKE_MATCH_2 GREATER 0)
    message(FATAL_ERROR "the server held up let no step slip, so its stop behind real time "
                        "was not tested:\n${_out}")
endif()
message(STATUS "stopped ${CMAKE_MATCH_1} steps owed and ${CMAKE_MATCH_2} let slip")
set(_with_handed 0)
foreach(_line IN LISTS _lines)
    message(STATUS "${_line}")
    if(_line MATCHES "\\(slot [0-9]+\\)")
        math(EXPR _with_handed "${_with_handed} + 1")
        if(NOT _line MATCHES ", over ([0-9]+) steps, " OR NOT CMAKE_MATCH_1 EQUAL _handed)
            message(FATAL_ERROR "the handed aircraft was measured over other than ${_handed} "
                                "steps: ${_line}")
        endif()
    endif()
    if(NOT _line MATCHES "separation lost for 0\\.00 s$")
        message(FATAL_ERROR "separation was lost: ${_line}\n${_out}")
    endif()
endforeach()
if(NOT _with_handed EQUAL 2)
    message(FATAL_ERROR "the handed aircraft is in ${_with_handed} pairs, not two:\n${_out}")
endif()
if(NOT _lost EQUAL 0)
    message(FATAL_ERROR "separation lost for ${_lost} steps")
endif()
message(STATUS "the aircraft handed to the AI in a spiral was measured against both AI "
               "aircraft over ${_handed} steps each; separation never lost")
