# server_no_ai.cmake - a server with no AI aircraft flies its players.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -P server_no_ai.cmake
#
# `--ai 0` once built no fleet: a player was admitted, given no aircraft, and
# the server took no step (2026-12-06). One player joins such a server and
# holds full aileron until the server has her rolled past 90 degrees
# (`--until-rolled 1 0`), five minutes the most. The server must have flown one
# player's aircraft past 90 degrees, and no AI's.
#
# **Its data found beside the program, not given**: this server is run with
# no `--data`, from a directory with none, as CI's container image check runs
# it. The fleet once looked for it where the server was run.
#
# **And a METAR with no `--station` is where the plan starts**, not at 0, 0:
# there is no aircraft yet to say where.
#
# It needs the DEM's tiles; without the network it reports itself skipped.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/no_ai.sqlite")
set(_ready "${WORK}/flying")
file(REMOVE "${_store}" "${_ready}")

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

glideslope_execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 300 --fly --until-rolled 1 0
            --gear up --after-ready "${_ready}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 0 --headless
            --metar "YSSY 170930Z 18015KT 9999 RA FEW020 18/12 Q1015"
            --timeout 30 --store "${_store}" --ready-file "${_ready}"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")

string(REGEX MATCHALL "number [0-9]+, a player's, banked as far as [0-9]+ degrees"
       _players "${_out}")
list(LENGTH _players _count)
if(NOT _count EQUAL 1)
    message(FATAL_ERROR "the server flew ${_count} players' aircraft, not one:\n${_out}\n${_err}")
endif()
string(REGEX MATCH "as far as ([0-9]+)" _ "${_players}")
set(_bank ${CMAKE_MATCH_1})
if(_bank LESS 90)
    message(FATAL_ERROR "the player's aircraft banked only ${_bank} degrees: her client's full "
                        "aileron did not fly her\n${_out}\n${_err}")
endif()
if(NOT _out MATCHES "ran 0 AI aircraft")
    message(FATAL_ERROR "the server did not run no AI aircraft:\n${_out}")
endif()
# plans/sydney-harbour.plan's start, the default plan's.
file(STRINGS "${DATA}/plans/sydney-harbour.plan" _start REGEX "^start ")
if(NOT _start MATCHES "^start +(-?[0-9]+\\.[0-9]+) +(-?[0-9]+\\.[0-9]+) ")
    message(FATAL_ERROR "the plan says no start: ${_start}")
endif()
set(_lat "${CMAKE_MATCH_1}")
set(_lon "${CMAKE_MATCH_2}")
string(FIND "${_out}" "no --station: the METAR's is at ${_lat}" _at)
string(FIND "${_out}" ", ${_lon}" _at_lon)
if(_at LESS 0 OR _at_lon LESS 0)
    message(FATAL_ERROR "the METAR's station is not where the plan starts, ${_lat}, ${_lon}:\n${_out}")
endif()
message(STATUS "a server with no AI aircraft flew its player past ${_bank} degrees")
