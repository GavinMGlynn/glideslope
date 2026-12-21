# client_take_over_selector.cmake - the client with the window, in a Learjet,
# taking over an AI's F-35B hovering, keeps her in STOVL mode: the server
# holds her on her own selector, and the client puts its own there.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -P client_take_over_selector.cmake
#
# **Built, not hoped for.** The client joins in a Learjet 35A on final ten
# miles out (`--players-on-final YSSY/16R@10`): her stick has no STOVL
# selector, so its selector is off. The server's own AI flies an F-35B on a
# plan that names her `vertical_landing` loading, light enough to hover,
# west of the airport and clear of the Learjet's approach: from 1,000 ft
# heading north at 210 kt, by a waypoint 1.1 km on, to a vertical landing
# 8.9 km beyond it, hovering 600 s over its point first. The client rides
# along in her and takes her over once she has hovered three seconds
# (`--take-over-when-hovering`: under half a metre a second over the ground,
# on the session's clock - an event), and stays until ten seconds of its
# flight after the take-over (the same option holds its shot for them).
#
# **What must hold**: the server says it held her on her own selector, on
# (1), where the player's was off (0) - the situation built; the client says
# its stick's selector was off and put on, hers as her law is told
# (`LAW_STATE`); the server says her person's first input brought it on;
# and as her person goes, that every input of theirs since the take-over
# found her in STOVL mode, for at least ten seconds. And her brakes: her
# hover law holds them full on, the Learjet's in the air are off, and the
# server held her on hers. Before 2026-12-03 the server held her on the
# player's selector and brakes, off, and the client sent its own selector,
# off. Every aircraft's brakes, and the F-35B's selector in both modes, are
# the unit test's,
# every_aircraft_taken_over_is_held_on_her_own_brakes_and_stovl_selector_and_stays_in_her_mode.
#
# **Seen red**: see
# docs/status/2026-12-03-taken-over-she-keeps-her-stovl-selector-and-brakes.md.
#
# It needs a GPU driver, and the DEM's tiles for the server; without either
# it reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/take_over_selector.sqlite")
set(_shot "${WORK}/take_over_selector.bmp")
set(_plan "${WORK}/hover.plan")
file(REMOVE "${_store}" "${_shot}")
file(WRITE "${_plan}" "aircraft f35b\n"
                      "loading vertical_landing\n"
                      "start -33.9800 151.0772 1000 0 210\n"
                      "waypoint W -33.9700 151.0772 1000 210\n"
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
set(_ready "${WORK}/flying")
file(REMOVE "${_ready}")
glideslope_execute_process(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 1800 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
            --players-on-final YSSY/16R@10 --plan "${_plan}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 2100
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft learjet35a --shot "${_shot}" --shot-at 2400 --view cockpit
            --ride-along --take-over-after 1 --take-over-when-hovering
            --after-ready "${_ready}"
            --server 127.0.0.1 ${_relay} --server-key ${_key}
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
list(GET _rcs -1 _rc)
# What each said, kept beside the test for reading after a pass.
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
set(_her "${CMAKE_MATCH_1}")

# **Built**: the server held her on her selector, on, the player's off.
if(NOT _err MATCHES "aircraft ${_her} taken over held on her STOVL selector ([01]) and brakes ([0-9.]+) ([0-9.]+); the player's were ([01]) and ([0-9.]+) ([0-9.]+)\n")
    message(FATAL_ERROR "the server did not say what it held her on:\n${_err}")
endif()
set(_held "${CMAKE_MATCH_1}")
set(_held_brakes "${CMAKE_MATCH_2} ${CMAKE_MATCH_3}")
set(_players "${CMAKE_MATCH_4}")
set(_players_brakes "${CMAKE_MATCH_5} ${CMAKE_MATCH_6}")
message(STATUS "the server held her on selector ${_held} and brakes ${_held_brakes}; the "
               "player's were ${_players} and ${_players_brakes}")
# **Her brakes too**: her hover law holds them full on (sim::Hover), the
# Learjet's in the air are off.
if(NOT _players_brakes STREQUAL "0.0000 0.0000")
    message(FATAL_ERROR "the player's brakes were ${_players_brakes}, not off: the test "
                        "tests nothing of them:\n${_err}")
endif()
if(NOT _held_brakes STREQUAL "1.0000 1.0000")
    message(FATAL_ERROR "the server held her on brakes ${_held_brakes}, not hers, full on as "
                        "her hover law has them:\n${_err}")
endif()
if(NOT _players EQUAL 0)
    message(FATAL_ERROR "the player's selector was ${_players}, not off: the test tests "
                        "nothing:\n${_err}")
endif()
if(NOT _held EQUAL 1)
    message(FATAL_ERROR "taken over hovering, the server held her on selector ${_held}, "
                        "the player's, not hers, on:\n${_err}")
endif()

# **The client's stick put there**, as her law is told.
if(NOT _out MATCHES "glideslope: taken over, the stick's STOVL selector was ([01]), hers as her law is told ([01])\n")
    message(FATAL_ERROR "the client did not say its selector at the take-over:\n${_out}")
endif()
message(STATUS "the stick's selector was ${CMAKE_MATCH_1}, hers told ${CMAKE_MATCH_2}")
if(NOT CMAKE_MATCH_1 EQUAL 0 OR NOT CMAKE_MATCH_2 EQUAL 1)
    message(FATAL_ERROR "the stick's selector was ${CMAKE_MATCH_1} and hers told "
                        "${CMAKE_MATCH_2}, not off and on:\n${_out}")
endif()

# **Her person's first input brought it on.**
if(NOT _err MATCHES "aircraft ${_her}'s first input since the take-over: her STOVL selector ([01]) until it, ([01]) in it")
    message(FATAL_ERROR "the server did not say her first input since the take-over:\n${_err}")
endif()
message(STATUS "on the server, her selector ${CMAKE_MATCH_1} until her first input, "
               "${CMAKE_MATCH_2} in it")
if(NOT CMAKE_MATCH_1 EQUAL 1 OR NOT CMAKE_MATCH_2 EQUAL 1)
    message(FATAL_ERROR "her selector was ${CMAKE_MATCH_1} until her first input and "
                        "${CMAKE_MATCH_2} in it, not on:\n${_err}")
endif()

# **And she stayed in STOVL mode**, ten seconds and more.
if(_err MATCHES "aircraft ${_her}, taken over in STOVL mode 1, left that mode ([0-9.]+) s after")
    message(FATAL_ERROR "she left STOVL mode ${CMAKE_MATCH_1} s after the take-over:\n${_err}")
endif()
if(NOT _err MATCHES "aircraft ${_her}, taken over in STOVL mode 1, stayed in that mode ([0-9]+)\\.[0-9] s, to her person's going")
    message(FATAL_ERROR "the server did not say she stayed in STOVL mode:\n${_err}")
endif()
message(STATUS "she stayed in STOVL mode ${CMAKE_MATCH_1} s, to her person's going")
if(CMAKE_MATCH_1 LESS 10)
    message(FATAL_ERROR "she was flown only ${CMAKE_MATCH_1} s after the take-over, not ten")
endif()
