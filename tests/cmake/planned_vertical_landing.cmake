# planned_vertical_landing.cmake - a model's flight plan from the ground that
# ends in a vertical landing on a named place is checked, flown by the
# server's AI, and landed there.
#
#   cmake -DSERVER=<glideslope_server> -DCLI=<glideslope_cli> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DTASK=<task file>
#         -DPROVIDER=openai|anthropic -DMODEL=<model> -DSTEPS=<steps to fly>
#         -DPLACE_LAT=<degrees> -DPLACE_LON=<degrees> -DPLACE_M=<metres>
#         (-DPLAYBACK=<recording> | -DRECORD=<recording>) -P planned_vertical_landing.cmake
#
# **Built, not hoped for.** The task - an F-35B at Sydney told to "take off,
# fly to Centennial Park and land vertically in the middle of the park" - is
# asked of the model: played back from PLAYBACK, or asked of PROVIDER now by
# `glideslope_cli plan` with RECORD, which keeps what was asked and answered
# there with no header and so no key, and is then played back the same way.
# The server plans its one AI aircraft from it (--ai-planner, --ai-playback,
# --ai-task) and flies STEPS steps as fast as they go: simulated time. It
# must say:
#   - the plan it was given, naming a loading she hovers at and ending in
#     `land_vertically` - the model's answer, checked by the planner
#     (copilot::vertical_landing_refusal) - with its point within PLACE_M of
#     the place asked for (PLACE_LAT, PLACE_LON: where the place is, which a
#     model is asked to know), and nothing refused but by the planner;
#   - the AI flying her at that loading, hovering over the point, and her
#     wheels down within 30 ft (9.144 m) of it, under her hover law's 6 ft/s,
#     after the hover the plan asked; and nothing wrecked.
#
# **Asked of PROVIDER now costs money**, so it is asked only when
# GLIDESLOPE_LIVE_MODEL=1 is set; otherwise it reports itself skipped (exit
# 77), before anything else. So does a model with no key, or one whose
# service will not answer for want of credit - skipped, never passed - and a
# run without the DEM's tiles, unless GLIDESLOPE_REQUIRE_NETWORK is set
# (client.cmake).

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

if(DEFINED RECORD AND NOT "$ENV{GLIDESLOPE_LIVE_MODEL}" STREQUAL "1")
    message(STATUS "${PROVIDER} is not asked: a live model call costs money, and is made only "
                   "with GLIDESLOPE_LIVE_MODEL=1 set")
    cmake_language(EXIT 77)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
file(MAKE_DIRECTORY "${WORK}")

# The task's three lines, for glideslope_cli plan.
file(STRINGS "${TASK}" _lines)
foreach(_line IN LISTS _lines)
    if(_line MATCHES "^aircraft (.+)$")
        set(_aircraft "${CMAKE_MATCH_1}")
    elseif(_line MATCHES "^airport (.+)$")
        set(_airport "${CMAKE_MATCH_1}")
    elseif(_line MATCHES "^task (.+)$")
        set(_task "${CMAKE_MATCH_1}")
    endif()
endforeach()
if(NOT DEFINED _aircraft OR NOT DEFINED _airport OR NOT DEFINED _task)
    message(FATAL_ERROR "${TASK} does not name its aircraft, airport and task")
endif()

if(DEFINED RECORD)
    file(REMOVE "${RECORD}")
    glideslope_execute_process(
        COMMAND "${CLI}" --data "${DATA}" plan ${_aircraft} ${_airport} "${_task}"
                --provider ${PROVIDER} --model ${MODEL} --record "${RECORD}"
                --out "${WORK}/planned.plan"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _planned ERROR_VARIABLE _err)
    if(NOT _rc EQUAL 0)
        if(_err MATCHES "no (OpenAI|Anthropic) key|no credits|credit balance|insufficient_quota")
            message(STATUS "${PROVIDER} cannot be asked here: ${_err}")
            cmake_language(EXIT 77)
        endif()
        glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "cannot download|no network")
        message(FATAL_ERROR "${PROVIDER} made no plan of \"${_task}\":\n${_planned}\n${_err}")
    endif()
    message(STATUS "asked now, and recorded in ${RECORD}:\n${_planned}")
    set(PLAYBACK "${RECORD}")
endif()

glideslope_execute_process(
    COMMAND "${SERVER}" --data "${DATA}" --headless --port 0 --ai 1
            --ai-planner "1=${PROVIDER}:${MODEL}" --ai-playback "1=${PLAYBACK}"
            --ai-task "${TASK}" --steps ${STEPS}
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded("${_rc}" "${_err}" "cannot download|no network")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the server did not fly its planned aircraft (exit ${_rc}):\n${_out}\n${_err}")
endif()
if(_out MATCHES "AI 1[^\n]*(is refused|cannot be planned)")
    message(FATAL_ERROR "the model's plan was not flown:\n${_out}")
endif()
if(NOT _out MATCHES "AI 1 planned by [^\n]*")
    message(FATAL_ERROR "the server did not plan its AI aircraft by the model:\n${_out}")
endif()

# The plan as given: a loading she hovers at, and its last line a vertical
# landing on a point within PLACE_M of the place.
if(NOT _out MATCHES "AI 1 plan: loading ([a-z_]+)")
    message(FATAL_ERROR "the plan names no loading:\n${_out}")
endif()
set(_loading "${CMAKE_MATCH_1}")
if(NOT _out MATCHES "AI 1 flies its plan's ${_loading} loading, ([0-9]+) lb")
    message(FATAL_ERROR "the server did not fly her at the plan's ${_loading} loading:\n${_out}")
endif()
set(_lbs "${CMAKE_MATCH_1}")
string(REGEX MATCHALL "AI 1 plan: [^\n]*" _plan_lines "${_out}")
list(GET _plan_lines -1 _last)
if(NOT _last MATCHES "^AI 1 plan: land_vertically ([A-Za-z0-9_]+) ([-0-9.]+) ([-0-9.]+) ([0-9.]+)$")
    message(FATAL_ERROR "the plan does not end in a vertical landing - its last line is "
                        "\"${_last}\":\n${_out}")
endif()
set(_pad "${CMAKE_MATCH_1}")
set(_pad_lat "${CMAKE_MATCH_2}")
set(_pad_lon "${CMAKE_MATCH_3}")
set(_hover_s "${CMAKE_MATCH_4}")
# **Where the point is from the place**, worked in whole metres, as CMake's
# arithmetic is integer: millionths of a degree apart, times 111,000 m a
# degree of latitude and 92,000 a degree of longitude at Sydney's (cos 34
# degrees of 111,000 is 92,000) - within a few metres of the great circle
# over a few kilometres.
foreach(_axis lat lon)
    if(_axis STREQUAL "lat")
        set(_got "${_pad_lat}")
        set(_want "${PLACE_LAT}")
        set(_per 111000)
    else()
        set(_got "${_pad_lon}")
        set(_want "${PLACE_LON}")
        set(_per 92000)
    endif()
    # Millionths of a degree, as integers.
    string(REGEX REPLACE "^(-?)([0-9]+)\\.([0-9]*)$" "\\1;\\2;\\3" _g "${_got}")
    string(REGEX REPLACE "^(-?)([0-9]+)\\.([0-9]*)$" "\\1;\\2;\\3" _w "${_want}")
    foreach(_v _g _w)
        list(GET ${_v} 0 _sign)
        list(GET ${_v} 1 _int)
        list(GET ${_v} 2 _frac)
        string(SUBSTRING "${_frac}000000" 0 6 _frac)
        math(EXPR _micro "${_int} * 1000000 + ${_frac}")
        if(_sign STREQUAL "-")
            math(EXPR _micro "0 - ${_micro}")
        endif()
        set(${_v}_micro ${_micro})
    endforeach()
    math(EXPR _off_m "(${_g_micro} - ${_w_micro}) * ${_per} / 1000000")
    if(_off_m LESS 0)
        math(EXPR _off_m "0 - ${_off_m}")
    endif()
    set(_off_${_axis}_m ${_off_m})
endforeach()
math(EXPR _off2 "${_off_lat_m} * ${_off_lat_m} + ${_off_lon_m} * ${_off_lon_m}")
math(EXPR _place2 "${PLACE_M} * ${PLACE_M}")
if(_off2 GREATER _place2)
    message(FATAL_ERROR "the plan's point ${_pad} (${_pad_lat} ${_pad_lon}) is ${_off_lat_m} m "
                        "north-south and ${_off_lon_m} m east-west of the place "
                        "(${PLACE_LAT} ${PLACE_LON}), past ${PLACE_M} m:\n${_out}")
endif()

if(_out MATCHES "aircraft [0-9]+[^\n]*wreck")
    message(FATAL_ERROR "the AI's aircraft was wrecked:\n${_out}")
endif()
if(NOT _out MATCHES "aircraft ([0-9]+), [^\n]*, hovers over ${_pad}, ([0-9.]+) m from it")
    message(FATAL_ERROR "the AI never hovered over ${_pad}:\n${_out}")
endif()
set(_n "${CMAKE_MATCH_1}")
if(NOT _out MATCHES "aircraft ${_n}, [^\n]*, landed vertically on ${_pad}, ([0-9.]+) m from it, at ([-0-9.]+) ft/s, ([0-9.]+) s after her hover over it began")
    message(FATAL_ERROR "the AI was never landed vertically on ${_pad}:\n${_out}")
endif()
set(_from_m "${CMAKE_MATCH_1}")
set(_sink "${CMAKE_MATCH_2}")
set(_hovered "${CMAKE_MATCH_3}")
if(_from_m GREATER 9.144 OR _sink GREATER_EQUAL 6.0 OR _hovered LESS _hover_s)
    message(FATAL_ERROR "the vertical landing was outside its limits: ${_from_m} m from "
                        "${_pad}, at ${_sink} ft/s, ${_hovered} s after her hover began (the "
                        "plan asked ${_hover_s}):\n${_out}")
endif()
message(STATUS "the model's plan flew her at its ${_loading} loading, ${_lbs} lb, and ended in "
               "land_vertically ${_pad} (${_pad_lat} ${_pad_lon}), within ${PLACE_M} m of the "
               "place; she landed ${_from_m} m from it at ${_sink} ft/s, ${_hovered} s after her "
               "hover began (${_hover_s} s asked)")
