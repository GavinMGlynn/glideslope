# client_quits_mid_refresh.cmake - the flight quit while its weather refresh
# is turned away, or while it is part way through a transfer, ends as soon as
# a flight quit with no refresh under way does.
#
#   cmake -DPROGRAM=<glideslope> -DSTUB=<glideslope_http_stub>
#         -DTIMER=<glideslope_exit_timer> -DDRIVER=<driver> -DWORK=<dir>
#         -DCACHE=<downloads dir> -DMETAR_FILE=<aviationweather json>
#         -DFORECAST_FILE=<open-meteo json> -DCASE=429|stalled
#         -P client_quits_mid_refresh.cmake
#
# The flight screen is flown headless in the weather at Sydney, with the
# weather services' requests sent to glideslope_http_stub
# (GLIDESLOPE_WEATHER_SERVICE), twice:
#
#   - **The control**, quit at tick 400, before the refresh is due: what
#     quitting costs on this machine, with nothing to give up.
#   - **The quit**, at tick 610, the refresh having begun at tick 600, five
#     frames of two ticks before - and held there, flying on, until the stub
#     has turned the refresh away (below).
#
# Both are told `--weather-refresh 5`: the weather is fetched again after 5 s
# of flight, not the 15 minutes a flight waits (weather_refresh_seconds),
# which were 108000 ticks - minutes of a debug build. And both **quit with
# `--quit-at`**, at the tick, straight after its steps, drawing nothing more:
# a shot waits for every terrain tile its view needs, and on Windows debug that
# wait was 55 s after the refresh began - longer than a refused refresh's 40 s
# - so a quit by the shot came with the refresh over. A person quitting waits
# for no tiles either. (Each has a --shot, at tick 700, which is never
# reached: it paces the flight by ticks, two a frame, and not the clock.)
#
# The stub answers each flight's first fetch - the METAR, and Open-Meteo's
# forecast - from files (`--files-for 4`: two for each flight), and the
# refresh not at all. With CASE 429 it is answered 429 asking for ten
# seconds' wait, the most that is waited, so that a refresh not given up sits
# through 40 s of waits; with CASE stalled its answer begins and never ends,
# which only the 60 s stall timeout would end, and then again for each retry.
#
# **The refresh is turned away before the quit, by an event.** Five frames
# were 37 ms on a Rocky 9 runner (job 125180276633), and the refresh's first
# request had not reached the stub when the client quit: the test failed as
# not having built its situation. So the stub writes a file once it has
# answered its first request with the status (`--answered`), or begun the
# stalled transfer, and the quit's client holds its quit until the file is
# there (`--quit-once`), flying on. The 2 s are timed from the quit, as before.
#
# **The situation is built, not hoped for.** As it quits the client says
# whether a weather refresh is under way; the quit must say it is, and the
# control that it is not. A machine slow enough to let the refresh end by
# itself before the quit - as Windows debug did while quits came by the shot -
# fails the test, as not having tested its rule; it never passes. Imagery is
# off, as nothing here is drawn to be looked at.
#
# glideslope_exit_timer, reading the client's standard output through a pipe,
# says how long after "quitting at tick" it ended, and after the refresh
# began. That depends on the client flushing those lines as it says them
# (frontend/client/main.cpp and flight.cpp). The quit must
# end within 2 s of the control's time, and within 10 s whatever the control
# took; a refresh not given up costs 30 s or more.
#
# **Whether the stalled transfer was given up is shown by the time alone.**
# The stub says it held a transfer under way, but cannot say the client let it
# go: the stub is stopped after the client has ended, when the system has
# closed the client's end of the connection either way.
#
# The forecast file is of 2026-09-17; it is given three days of the same
# hours - yesterday's, today's and tomorrow's, UTC - so that a run crossing
# midnight still finds its hour. Without the DEM (fetched before the weather)
# the test is skipped, unless the network is required here.
#
# With STUB_PORT_FILE, this is the inner half, started beside the stub: it
# waits for the stub's port, flies both, keeps what they did in RESULT_FILE,
# and stops the stub.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(_said "glideslope: quitting at tick")
set(_began "glideslope: fetching the weather again")

# The inner half: the stub is listening, or about to be.
if(DEFINED STUB_PORT_FILE)
    while(NOT EXISTS "${STUB_PORT_FILE}")
        glideslope_execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
    endwhile()
    file(STRINGS "${STUB_PORT_FILE}" _port LIMIT_COUNT 1)
    if(NOT DEFINED ANSWERED_FILE)
        message(FATAL_ERROR "the inner half needs ANSWERED_FILE")
    endif()
    set(ENV{GLIDESLOPE_WEATHER_SERVICE} "http://127.0.0.1:${_port}")
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
    set(ENV{LSAN_OPTIONS} "exitcode=0")
    file(WRITE "${RESULT_FILE}" "")
    foreach(_run IN ITEMS control quit)
        if(_run STREQUAL "control")
            set(_quit_at 400)
            set(_held "")
        else()
            set(_quit_at 610)
            set(_held --quit-once "${ANSWERED_FILE}")
        endif()
        glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}"
                                --size 320x240 --screen flight --weather YSSY --weather-refresh 5
                                --autopilot --imagery off
                                --shot-at 700 --quit-at ${_quit_at} ${_held}
                                --shot "${WORK}/quit-${DRIVER}-${CASE}-${_run}.bmp"
                        COMMAND "${TIMER}" "${_said}" "${_began}"
                        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
        list(GET _rcs 0 _rc)
        file(APPEND "${RESULT_FILE}" "=== ${_run} exited ${_rc}\n${_out}${_err}\n")
        if(NOT _rc EQUAL 0)
            break()
        endif()
    endforeach()
    file(DOWNLOAD "http://127.0.0.1:${_port}/stop" "${RESULT_FILE}.stop")
    return()
endif()

foreach(_needed PROGRAM STUB TIMER DRIVER WORK CACHE METAR_FILE FORECAST_FILE CASE)
    if(NOT DEFINED ${_needed})
        message(FATAL_ERROR "client_quits_mid_refresh.cmake needs ${_needed}")
    endif()
endforeach()
if(CASE STREQUAL "429")
    set(_stub_case --retry-after 10 429)
elseif(CASE STREQUAL "stalled")
    set(_stub_case --stall 200)
else()
    message(FATAL_ERROR "CASE is 429 or stalled, not ${CASE}")
endif()

set(_dir "${WORK}/quit-mid-refresh")
file(MAKE_DIRECTORY "${_dir}")
set(_port_file "${_dir}/stub-${DRIVER}-${CASE}.port")
set(_result_file "${_dir}/stub-${DRIVER}-${CASE}.result")
set(_answered_file "${_dir}/stub-${DRIVER}-${CASE}.answered")
set(_forecast "${_dir}/forecast-${DRIVER}-${CASE}.json")
file(REMOVE "${_port_file}" "${_result_file}" "${_answered_file}")

# **The forecast's hours, three days of them.** Each series is given three
# times over, and the times yesterday's, today's and tomorrow's: string
# (TIMESTAMP) reads SOURCE_DATE_EPOCH, if set, for the moment it formats - so
# any the environment brought is put aside first, and put back after.
set(_had_epoch "")
if(DEFINED ENV{SOURCE_DATE_EPOCH})
    set(_had_epoch "$ENV{SOURCE_DATE_EPOCH}")
    unset(ENV{SOURCE_DATE_EPOCH})
endif()
string(TIMESTAMP _now "%s" UTC)
set(_days "")
foreach(_offset -86400 0 86400)
    math(EXPR _at "${_now} + ${_offset}")
    set(ENV{SOURCE_DATE_EPOCH} "${_at}")
    string(TIMESTAMP _day "%Y-%m-%d" UTC)
    list(APPEND _days "${_day}")
endforeach()
unset(ENV{SOURCE_DATE_EPOCH})
if(NOT _had_epoch STREQUAL "")
    set(ENV{SOURCE_DATE_EPOCH} "${_had_epoch}")
endif()
file(READ "${FORECAST_FILE}" _text)
if(NOT _text MATCHES "\"time\":\\[([^]]*)\\]")
    message(FATAL_ERROR "${FORECAST_FILE} has no hourly times")
endif()
set(_hours "${CMAKE_MATCH_1}")
set(_times "")
foreach(_day IN LISTS _days)
    string(REPLACE "\"2026-09-17T" "\"${_day}T" _these "${_hours}")
    list(APPEND _times "${_these}")
endforeach()
list(JOIN _times "," _times)
string(REPLACE "\"time\":[${_hours}]" "\"time\":@TIMES@" _text "${_text}")
string(REGEX REPLACE "\\[([^]]*)\\]" "[\\1,\\1,\\1]" _text "${_text}")
string(REPLACE "@TIMES@" "[${_times}]" _text "${_text}")
file(WRITE "${_forecast}" "${_text}")

# Both at once: the stub, and this script's inner half beside it.
glideslope_execute_process(COMMAND "${STUB}" --files-for 4 --answered "${_answered_file}"
                        ${_stub_case} "${_port_file}"
                        /api/data/metar "${METAR_FILE}" /v1/forecast "${_forecast}"
                COMMAND "${CMAKE_COMMAND}"
                        "-DPROGRAM=${PROGRAM}" "-DTIMER=${TIMER}" "-DDRIVER=${DRIVER}"
                        "-DWORK=${_dir}" "-DCACHE=${CACHE}" "-DCASE=${CASE}"
                        "-DSTUB_PORT_FILE=${_port_file}" "-DRESULT_FILE=${_result_file}"
                        "-DANSWERED_FILE=${_answered_file}"
                        -P "${CMAKE_CURRENT_LIST_FILE}"
                RESULTS_VARIABLE _stub_rcs ERROR_VARIABLE _stub_said)
if(NOT EXISTS "${_result_file}")
    message(FATAL_ERROR "the client was not run against the stub (${_stub_rcs}):\n"
                        "${_stub_said}")
endif()
file(READ "${_result_file}" _ran)

foreach(_run IN ITEMS control quit)
    if(NOT _ran MATCHES "=== ${_run} exited ([0-9]+|[^\n]*)\n")
        message(FATAL_ERROR "the ${_run} was not flown:\n${_ran}\n${_stub_said}")
    endif()
    if(NOT CMAKE_MATCH_1 STREQUAL "0")
        if(_ran MATCHES "could not download" AND NOT _ran MATCHES "127\\.0\\.0\\.1" AND
           "$ENV{GLIDESLOPE_REQUIRE_NETWORK}" STREQUAL "")
            message(STATUS "the DEM could not be had here, so this is skipped: ${_ran}")
            cmake_language(EXIT 77)
        endif()
        message(FATAL_ERROR "the ${_run}'s glideslope exited ${CMAKE_MATCH_1}:\n"
                            "${_ran}\n${_stub_said}")
    endif()
endforeach()
glideslope_judge_leaks("${_ran}")
string(FIND "${_ran}" "=== quit" _split)
string(SUBSTRING "${_ran}" 0 ${_split} _control)
string(SUBSTRING "${_ran}" ${_split} -1 _quit)

if(NOT _stub_said MATCHES "and 4 with FILE")
    message(FATAL_ERROR "each flight's first fetch was not answered from the files:\n"
                        "${_stub_said}\n${_ran}")
endif()
# **The refresh was under way when the quit came, and not in the control.**
if(NOT _control MATCHES "glideslope: a weather refresh is not under way")
    message(FATAL_ERROR "the control did not say it had no weather refresh under "
                        "way:\n${_control}")
endif()
if(NOT _quit MATCHES "glideslope: a weather refresh is under way")
    message(FATAL_ERROR "no weather refresh was under way at the quit, so this did "
                        "not test quitting mid-refresh:\n${_quit}\n${_stub_said}")
endif()
if(CASE STREQUAL "429" AND NOT _stub_said MATCHES "answered ([1-9][0-9]*) requests 429")
    message(FATAL_ERROR "the refresh was never turned away:\n${_stub_said}\n${_ran}")
endif()
if(CASE STREQUAL "stalled" AND NOT _stub_said MATCHES "holding a transfer under way")
    message(FATAL_ERROR "no transfer of the refresh's was held:\n${_stub_said}\n${_ran}")
endif()

# Seconds to thousandths, as whole milliseconds.
function(ended_ms text out)
    if(NOT text MATCHES "glideslope_exit_timer: ended ([0-9]+)\\.([0-9][0-9][0-9]) s after")
        message(FATAL_ERROR "the quit was never said:\n${text}")
    endif()
    math(EXPR _ms "${CMAKE_MATCH_1} * 1000 + 1${CMAKE_MATCH_2} - 1000")
    set(${out} ${_ms} PARENT_SCOPE)
endfunction()
ended_ms("${_control}" _control_ms)
ended_ms("${_quit}" _quit_ms)
math(EXPR _limit_ms "${_control_ms} + 2000")
set(_said_times "the control ended ${_control_ms} ms after it quit, the quit ${_quit_ms} ms")
if(_quit_ms GREATER _limit_ms OR _quit_ms GREATER 10000)
    message(FATAL_ERROR "quit during a weather refresh (${CASE}): ${_said_times}; more "
                        "than 2 s past the control's, or past 10 s:\n${_stub_said}")
endif()
message(STATUS "quit during a weather refresh (${CASE}): ${_said_times}")
if(_quit MATCHES "ended ([0-9]+\\.[0-9]+) s after \"glideslope: fetching the weather again\"")
    message(STATUS "the quit's refresh had begun ${CMAKE_MATCH_1} s before it ended")
endif()
