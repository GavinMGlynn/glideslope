# client_join_levers_late.cmake - the client with the window, joining in an
# aircraft started on final whose levers are said only late, sends them
# first, and nothing before.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -P client_join_levers_late.cmake
#
# **Built, not hoped for.** The server starts its player on final at YSSY
# 16R (`--players-on-final`): a Learjet 35A, gear down and landing flap. The
# client's own stick, started in the air, has her gear up. Every update's
# word on her levers is dropped until it has asked for them ASKS times
# (`--test-levers-unsaid-asks`), so that they are known only late. A first
# join once gave up asking after a minute and flew this client's own
# levers; now it asks while the server is heard, and nothing is sent until
# they are said (docs/status, 2026-12-06).
#
# One AI aircraft flies beside her (`--ai 1`): when this was written a server
# with none took no step and sent no update (since mended, server_no_ai.cmake).
#
# **What must hold**: the client says her levers said once asked ASKS times
# or more, and keeps them (not "did not say its levers"); the server held
# her gear command down until her first input and was sent it down in it -
# nothing of the client's own stick sent before.
#
# **Seen red**: see
# docs/status/2026-12-06-joining-her-levers-said-late-the-client-sends-them-or-nothing.md.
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
set(_asks 3)
set(_store "${WORK}/join_levers_late.sqlite")
set(_shot "${WORK}/join_levers_late.bmp")
set(_ready "${WORK}/flying")
file(REMOVE "${_store}" "${_shot}" "${_ready}")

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

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
glideslope_execute_process(
    # The server's standard output goes to the relay, which passes it to
    # standard error and stops when it ends; the client's is what is read.
    COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
            --players-on-final YSSY/16R
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
            --seed 1 --until-input-ends --seconds 900
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft learjet35a --shot "${_shot}" --shot-at 600 --view cockpit
            --test-levers-unsaid-asks ${_asks} --connect-wait 120 --after-ready "${_ready}"
            --server 127.0.0.1 ${_relay} --server-key ${_key}
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
list(GET _rcs -1 _rc)

if(_err MATCHES "glideslope: no GPU device")
    glideslope_cannot_draw("${_err}")
endif()
if(NOT EXISTS "${_shot}")
    message(FATAL_ERROR "the client drew nothing:\n${_err}\n${_out}")
endif()
glideslope_judge_leaks("${_err}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the client exited ${_rc}:\n${_out}\n${_err}")
endif()
if(NOT _out MATCHES "glideslope: the server gave this client aircraft ([0-9]+), the learjet35a\n")
    message(FATAL_ERROR "the client was not given a Learjet:\n${_out}\n${_err}")
endif()
set(_mine "${CMAKE_MATCH_1}")

# **The server held her gear down and was sent it down.**
if(NOT _err MATCHES "aircraft ${_mine}'s first input since she was given: her gear command ([0-9.]+) until it, ([0-9.]+) in it\n")
    message(FATAL_ERROR "the server did not say her first input:\n${_err}")
endif()
set(_held "${CMAKE_MATCH_1}")
set(_first "${CMAKE_MATCH_2}")
message(STATUS "on the server, her gear command ${_held} until her first input, ${_first} in it")
if(NOT _held MATCHES "^1\\.0+$" OR NOT _first MATCHES "^1\\.0+$")
    message(FATAL_ERROR "the server held her gear command at ${_held} until her first input "
                        "and was sent ${_first} in it, not her lever, down:\n${_err}")
endif()

# **Her levers said late, and kept.**
if(NOT _out MATCHES "glideslope: aircraft ${_mine}'s levers said by a WATCH, asked ([0-9]+) times\n")
    message(FATAL_ERROR "the client did not say her levers were said when asked:\n${_out}")
endif()
set(_asked "${CMAKE_MATCH_1}")
message(STATUS "her levers said once asked ${_asked} times (dropped until ${_asks})")
if(_asked LESS _asks)
    message(FATAL_ERROR "her levers said after ${_asked} askings, before the ${_asks} the test "
                        "drops: the test tests nothing")
endif()
if(_out MATCHES "did not say its levers" OR NOT _out MATCHES "glideslope: the server's levers kept: ")
    message(FATAL_ERROR "the client did not keep her levers:\n${_out}")
endif()
