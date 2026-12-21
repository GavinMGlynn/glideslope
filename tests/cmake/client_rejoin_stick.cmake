# client_rejoin_stick.cmake - the client with the window, joining again in
# an aircraft started on final with her gear down, sends her levers first,
# not the stick of the aircraft it had.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DPILOT=stick|test_pilot
#         -P client_rejoin_stick.cmake
#
# **Built, not hoped for.** The client joins a server in a Learjet 35A,
# started in the air (gear up, flaps up, her start's throttle), and its
# stick is put at her levers there. That server stops once it has flown her
# by an input and twenty seconds of its clock have gone, telling nobody, and
# is started again on the same port with its key (server_started_again.cmake,
# `ON_FINAL`) - starting its players on final at YSSY 16R, gear down and
# landing flap. The client notices it was let go, joins the new server, and
# is given a Learjet 35A on final: her gear down, the stick's own up. Events,
# not times: the shot waits until it has joined again and been flown
# (`--shot-once-joined-again`).
#
# **What must hold** (`PILOT=stick`): the client says its stick as it was,
# her levers as told, and the first input it sends after joining again. The
# space is every lever the stick is put at (frontend::keep_held), twelve:
# aileron, elevator, rudder, pitch, roll and yaw trim, throttle, flaps,
# mixture, propeller, gear and speedbrake. Each told must be what is sent,
# to the wire's rounding (a ten-thousandth); a Learjet says every one of
# them, and the twelve compared are counted. Her gear told down and the
# stick's own up, so that a client keeping its own is caught. **Left out**,
# not levers she is told on: the brakes, supercharger, throttle offsets,
# cooling flaps, reverse and STOVL selector. **And on the server**: her gear
# command until her first input, and in it, both down - nothing of the old
# stick sent while she was being given.
#
# **`PILOT=test_pilot`**: the same with `--test-pilot`, whose inputs are its
# own sine waves for everything but her gear, which it flies where the stick
# has it (frontend::test_pilot): only her gear is compared, and must be hers.
#
# **Seen red**: see
# docs/status/2026-12-03-joining-again-the-stick-starts-at-her-levers.md.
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
if(NOT DEFINED PILOT)
    set(PILOT stick)
endif()
if(NOT PILOT MATCHES "^(stick|test_pilot)$")
    message(FATAL_ERROR "PILOT is stick or test_pilot, not ${PILOT}")
endif()
set(_store "${WORK}/rejoin_stick.sqlite")
set(_shot "${WORK}/rejoin_stick.bmp")
set(_ready "${WORK}/ready.txt")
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

set(_pilot)
if(PILOT STREQUAL "test_pilot")
    set(_pilot --test-pilot)
endif()
set(ENV{LSAN_OPTIONS} "exitcode=0")
glideslope_execute_process(
    COMMAND "${CMAKE_COMMAND}" -DSERVER=${SERVER} -DPORT=${PORT} -DDATA=${DATA}
            -DSTORE=${_store} -DREADY=${_ready} -DMODE=restart -DON_FINAL=YSSY/16R
            -P "${CMAKE_CURRENT_LIST_DIR}/server_started_again.cmake"
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
            --aircraft learjet35a --shot "${_shot}" --view cockpit --shot-at 600
            --shot-once-joined-again ${_pilot} --connect-wait 120
            --after-ready "${_ready}" --server 127.0.0.1 ${PORT} --server-key ${_key}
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
if(NOT _err MATCHES "stopped once a player was flown, telling nobody")
    message(FATAL_ERROR "the first server did not stop under the client:\n${_err}")
endif()
if(NOT _out MATCHES "glideslope: joined again: the server gave this client aircraft ([0-9]+), the learjet35a\n")
    message(FATAL_ERROR "the client did not join the server started again:\n${_out}\n${_err}")
endif()
set(_again "${CMAKE_MATCH_1}")
if(NOT _out MATCHES "the shot drawn [0-9.]+ s past its tick; joined again, and flown by an input sent since")
    message(FATAL_ERROR "the shot was drawn before the client had joined again and "
                        "flown:\n${_out}")
endif()

# A value said as -?D.DDDD, in ten-thousandths (CMake has no floating point).
function(_tenths_of_thousandths text out)
    if(NOT text MATCHES "^(-?)([0-9]+)\\.([0-9][0-9][0-9][0-9])$")
        message(FATAL_ERROR "'${text}' is not a value said to four places")
    endif()
    math(EXPR _v "${CMAKE_MATCH_2} * 10000 + 1${CMAKE_MATCH_3} - 10000")
    if(CMAKE_MATCH_1 STREQUAL "-")
        math(EXPR _v "0 - ${_v}")
    endif()
    set(${out} ${_v} PARENT_SCOPE)
endfunction()
# The value of lever `name` in a line said by frontend::levers_said.
function(_lever line name out)
    if(NOT line MATCHES "(^| )${name} (-?[0-9]+\\.[0-9]+|none)( |$)")
        message(FATAL_ERROR "'${line}' does not say ${name}")
    endif()
    set(${out} "${CMAKE_MATCH_2}" PARENT_SCOPE)
endfunction()

# **The server held her gear down and was sent it down**: her gear command
# from her start to her first input, and in it. Each server gives its one
# player one aircraft and says her first input once: two said, the first
# server's first (its words are heard once it has gone), whatever number
# hers had - and the second's is this aircraft's. Fewer is a server that
# never said it, and not read as the other's.
string(REGEX MATCHALL "aircraft [0-9]+'s first input since she was given: her gear command [0-9.]+ until it, [0-9.]+ in it\n" _firsts "${_err}")
list(LENGTH _firsts _said_firsts)
if(NOT _said_firsts EQUAL 2)
    message(FATAL_ERROR "the two servers said ${_said_firsts} first inputs since an aircraft "
                        "was given, not one each:\n${_err}")
endif()
list(GET _firsts -1 _second_first)
if(NOT _second_first MATCHES "^aircraft ${_again}'s ")
    message(FATAL_ERROR "the server started again said a first input for '${_second_first}', "
                        "not aircraft ${_again}:\n${_err}")
endif()
string(REGEX MATCH "her gear command ([0-9.]+) until it, ([0-9.]+) in it" _m "${_second_first}")
_tenths_of_thousandths("${CMAKE_MATCH_1}" _held_gear)
_tenths_of_thousandths("${CMAKE_MATCH_2}" _first_gear)
message(STATUS "on the server started again, her gear command ${_held_gear}/10000 until her "
               "first input, ${_first_gear}/10000 in it")
if(NOT _held_gear EQUAL 10000 OR NOT _first_gear EQUAL 10000)
    message(FATAL_ERROR "the server held her gear command at ${_held_gear}/10000 until her "
                        "first input and was sent ${_first_gear}/10000 in it, not her lever, "
                        "down:\n${_err}")
endif()

# **The first input since joining again flown at once**, as a session's
# first is: its number carries on from the old session's, and flown after
# the ticks owed, her prediction flew the old aircraft's stick for them
# where the server held her on her start (docs/status, 2026-12-05).
if(NOT _out MATCHES "glideslope: the first input since joining again, [0-9]+, flown at once\n")
    message(FATAL_ERROR "the client did not fly its first input since joining again at "
                        "once:\n${_out}")
endif()

foreach(_what was told first)
    if(_what STREQUAL "was")
        set(_pattern "glideslope: joined again, the stick was: ([^\n]*)\n")
    elseif(_what STREQUAL "told")
        set(_pattern "glideslope: joined again, her levers told: ([^\n]*)\n")
    else()
        set(_pattern "glideslope: the first input after joining again: ([^\n]*)\n")
    endif()
    if(NOT _out MATCHES "${_pattern}")
        message(FATAL_ERROR "the client did not say '${_pattern}':\n${_out}")
    endif()
    set(_${_what} "${CMAKE_MATCH_1}")
    message(STATUS "${_what}: ${CMAKE_MATCH_1}")
endforeach()

# **The stick's own gear was up**, and hers told down: a client that kept
# its own is caught.
_lever("${_was}" gear _own_gear)
_lever("${_told}" gear _told_gear)
_tenths_of_thousandths("${_own_gear}" _own_gear)
_tenths_of_thousandths("${_told_gear}" _told_gear)
if(NOT _own_gear EQUAL 0 OR NOT _told_gear EQUAL 10000)
    message(FATAL_ERROR "the stick's own gear ${_own_gear}/10000 and hers told "
                        "${_told_gear}/10000: not up and down, so the test tests nothing")
endif()

set(_levers aileron elevator rudder pitch_trim roll_trim yaw_trim throttle flaps mixture
            propeller gear speedbrake)
list(LENGTH _levers _space)
if(PILOT STREQUAL "test_pilot")
    # Its own sine waves for the rest (frontend::test_pilot): named, not compared.
    set(_compared_levers gear)
    set(_left_out aileron elevator rudder pitch_trim roll_trim yaw_trim throttle flaps
                  mixture propeller speedbrake)
else()
    set(_compared_levers ${_levers})
    set(_left_out)
endif()
set(_compared 0)
set(_differing 0)
foreach(_name IN LISTS _compared_levers)
    _lever("${_told}" ${_name} _t)
    _lever("${_first}" ${_name} _s)
    if(_t STREQUAL "none")
        message(FATAL_ERROR "a Learjet 35A's levers did not say her ${_name}:\n${_told}")
    endif()
    _tenths_of_thousandths("${_t}" _t)
    _tenths_of_thousandths("${_s}" _s)
    math(EXPR _off "${_s} - ${_t}")
    if(_off LESS -1 OR _off GREATER 1)
        message(FATAL_ERROR "the first input after joining again sent ${_name} ${_s}/10000, "
                            "her lever told ${_t}/10000:\nwas:   ${_was}\ntold:  ${_told}\n"
                            "first: ${_first}")
    endif()
    _lever("${_was}" ${_name} _w)
    _tenths_of_thousandths("${_w}" _w)
    math(EXPR _moved "${_w} - ${_t}")
    if(_moved LESS -1 OR _moved GREATER 1)
        math(EXPR _differing "${_differing} + 1")
    endif()
    math(EXPR _compared "${_compared} + 1")
endforeach()
list(LENGTH _compared_levers _want)
list(LENGTH _left_out _out_n)
math(EXPR _accounted "${_compared} + ${_out_n}")
if(NOT _compared EQUAL _want OR NOT _accounted EQUAL _space)
    message(FATAL_ERROR "${_compared} of ${_want} levers compared and ${_out_n} named left "
                        "out, of ${_space}")
endif()
message(STATUS "${PILOT}: ${_compared} of ${_space} levers compared, each sent as told; "
               "${_differing} of them differed from the stick's own; left out: "
               "${_left_out}")
