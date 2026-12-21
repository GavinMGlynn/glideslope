# client_take_over_stick.cmake - the client with the window, taking over an
# AI's aircraft as she retracts her gear, sends her levers first, not its
# own stick's.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -DDRIVER=<gpu driver> -DIMPAIR=<glideslope_impair>
#         -DPILOT=stick|test_pilot|unsaid|asked
#         -P client_take_over_stick.cmake
#
# **Built, not hoped for.** The client joins on final in a Learjet 35A
# (`--players-on-final YSSY/16R`), so its stick is at her levers there: gear
# down, landing flap, approach power. The server's own AI flies another
# Learjet 35A at 3,000 ft, her gear cycled (`--test-ai-gear-cycles`: lever
# down when her gear is up, up when it is down, so that her lever up says
# she is retracting it). The client rides along in her, and once a second
# has passed and her levers have been told down and then up
# (`--take-over-as-her-gear-goes-up`: events, not a clock) it takes her
# over: as the first retraction to begin after her lever is seen down
# begins, up to one 10 s cycle of hers later - before the test pilot's sine
# waves have flown the client's own Learjet into the ground, when the
# take-over would be refused (a wreck cannot hand over). Within that margin
# 10 runs of both tests passed, linux-release; it is measured, not bounded.
# The server says her gear lever and where her gear is at the
# take-over: up, and between up and down - she is retracting it.
#
# **What must hold** (`PILOT=stick`): the client says its stick as it was,
# her levers as told, and the first input it sends after the take-over. The
# space is every lever the stick is put at (frontend::keep_held), twelve:
# aileron, elevator, rudder, pitch, roll and yaw trim, throttle, flaps,
# mixture, propeller, gear and speedbrake. Each told must be what is sent,
# to the wire's rounding (a ten-thousandth); a Learjet says every one of
# them, and the twelve compared are counted. Her gear told up and the stick's
# own down, so that a client keeping its own is caught. **Left out**, not
# levers she is told on: the brakes, supercharger, throttle offsets, cooling
# flaps, reverse and STOVL selector - the server holds her on the player's
# own for those, as before.
#
# **`PILOT=test_pilot`**: the same with `--test-pilot`, whose inputs are its
# own sine waves for everything but her gear, which it flies where the stick
# has it (frontend::test_pilot): only her gear is compared, and must be hers.
#
# **`PILOT=unsaid`**: the same as `stick`, with her levers never said by
# an update (`--test-levers-unsaid`: riding along in her, or asked by a
# `WATCH` of her own, every answer is dropped), so that her given state
# (`GIVEN_STATE`, since protocol 29) is all that says them. Each lever told
# must still be what is sent; and her prediction must fly them: the first
# correction after the take-over within FIRST_M (`stick`'s and `unsaid`'s
# both said, and held to it), where the aircraft left's stick flown put her
# right by tens of millimetres (docs/status, 2026-12-05).
#
# **`PILOT=asked`**: the same as `stick`, with neither: her given state
# taken as none (`--test-given-unsaid`, as from a server that could not
# write or queue hers) and every update's word on her levers dropped until
# she has been asked for them ASKS times (`--test-levers-unsaid-asks`), so
# that they are known only by asking, late. Each lever told must still be
# what is sent, and nothing sent before (the server's own word: her gear
# held up until her first input). The client said a minute's asking given
# up on, and was taken up with the aircraft left's stick (docs/status,
# 2026-12-06); it now asks until they are said. Her first correction is
# held to a looser FIRST_M: begun from a word without her given state, her
# prediction is not flown on from it as `stick`'s and `unsaid`'s are.
#
# **Seen red**: see
# docs/status/2026-12-02-after-a-take-over-the-stick-starts-at-her-levers.md,
# and for `unsaid`
# docs/status/2026-12-06-taken-over-with-her-levers-unsaid-she-flies-them-from-her-given-state.md.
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
if(NOT PILOT MATCHES "^(stick|test_pilot|unsaid|asked)$")
    message(FATAL_ERROR "PILOT is stick, test_pilot, unsaid or asked, not ${PILOT}")
endif()
set(_asks 3)
set(_store "${WORK}/take_over_stick.sqlite")
set(_shot "${WORK}/take_over_stick.bmp")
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
            --players-on-final YSSY/16R
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

file(WRITE "${WORK}/ai.plan"
     "aircraft learjet35a\n"
     "start -33.905 151.290 3000 0 200\n"
     "waypoint THE_HEADS -33.832 151.292 3000 200 flyover\n"
     "waypoint BRIDGE -33.852 151.211 3000 200 flyover\n")

set(_pilot)
if(PILOT STREQUAL "test_pilot")
    set(_pilot --test-pilot)
elseif(PILOT STREQUAL "unsaid")
    set(_pilot --test-levers-unsaid)
elseif(PILOT STREQUAL "asked")
    set(_pilot --test-given-unsaid --test-levers-unsaid-asks ${_asks})
endif()
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(ENV{LSAN_OPTIONS} "exitcode=0")
# **Flown again where the clocks' difference moved** between the take-over
# and the first correction after it: the client places the server's words by
# its estimate of it, in whole steps, and a step of it moved is a step's
# flight in the correction - 0.89 m, where the bound on her prediction is
# half a millimetre (docs/status, 2026-12-08). A clock unmoved is the
# situation the bound is for, so it is built: three flights the most, and
# moved in all three is a failure, said. What the first correction was is
# never a reason to fly again.
set(_flights 3)
foreach(_flight RANGE 1 ${_flights})
    set(_ready "${WORK}/flying")
    file(REMOVE "${_ready}" "${_shot}")
    glideslope_execute_process(
        # The server's standard output goes to the relay, which passes it to
        # standard error and stops when it ends; the client's is what is read.
        COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 1 --headless
                --data "${DATA}" --timeout 30 --store "${_store}" --ready-file "${_ready}"
                --players-on-final YSSY/16R --plan "${WORK}/ai.plan" --test-ai-gear-cycles
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0 --loss 0
                --seed 1 --until-input-ends --seconds 900
        COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
                --aircraft learjet35a --shot "${_shot}" --shot-at 2400 --view cockpit
                --ride-along --take-over-after 1 --take-over-as-her-gear-goes-up ${_pilot}
                --after-ready "${_ready}"
                --server 127.0.0.1 ${_relay} --server-key ${_key}
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
    list(GET _rcs -1 _rc)
    if(NOT _out MATCHES "glideslope: the clocks' difference moved (-?[0-9]+) steps from the take-over to the first correction after it\n"
       OR CMAKE_MATCH_1 EQUAL 0)
        break()
    endif()
    message(STATUS "${PILOT}: flight ${_flight}, the clocks' difference moved ${CMAKE_MATCH_1} "
                   "steps between the take-over and the first correction")
    if(_flight EQUAL _flights)
        message(FATAL_ERROR "the clocks' difference moved across the take-over in each of "
                            "${_flights} flights: the situation was not built\n${_out}\n${_err}")
    endif()
endforeach()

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
if(NOT _out MATCHES "glideslope: took over aircraft [0-9]+, the learjet35a")
    message(FATAL_ERROR "the client did not take the AI's Learjet over:\n${_out}\n${_err}")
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

# **She was retracting her gear**: the server says her lever up and her gear
# between up and down at the take-over.
if(NOT _err MATCHES "aircraft [0-9]+ taken over with her gear lever at ([0-9.]+) and her gear at ([0-9.]+)\n")
    message(FATAL_ERROR "the server did not say her gear at the take-over:\n${_err}")
endif()
_tenths_of_thousandths("${CMAKE_MATCH_1}" _her_lever)
_tenths_of_thousandths("${CMAKE_MATCH_2}" _her_gear)
message(STATUS "taken over with her gear lever at ${_her_lever}/10000, her gear at "
               "${_her_gear}/10000")
if(NOT _her_lever EQUAL 0 OR _her_gear LESS_EQUAL 0 OR _her_gear GREATER_EQUAL 10000)
    message(FATAL_ERROR "she was not retracting her gear when taken over (lever "
                        "${_her_lever}/10000, gear ${_her_gear}/10000): the test tests "
                        "nothing:\n${_err}")
endif()

# **And the server held her there**: her gear command from the take-over to
# her person's first input applied - the hold, not the player's stick - and
# in that input - nothing sent while the take-over was asked, the aircraft
# left's stick - both up.
if(NOT _err MATCHES "aircraft [0-9]+'s first input since the take-over: her gear command ([0-9.]+) until it, ([0-9.]+) in it\n")
    message(FATAL_ERROR "the server did not say her first input since the take-over:\n${_err}")
endif()
_tenths_of_thousandths("${CMAKE_MATCH_1}" _held_gear)
_tenths_of_thousandths("${CMAKE_MATCH_2}" _first_gear)
message(STATUS "on the server, her gear command ${_held_gear}/10000 until her first input, "
               "${_first_gear}/10000 in it")
if(NOT _held_gear EQUAL 0 OR NOT _first_gear EQUAL 0)
    message(FATAL_ERROR "the server held her gear command at ${_held_gear}/10000 until her "
                        "first input and was sent ${_first_gear}/10000 in it, not her lever, "
                        "up:\n${_err}")
endif()

foreach(_what was told first)
    if(_what STREQUAL "was")
        set(_pattern "glideslope: taken over, the stick was: ([^\n]*)\n")
    elseif(_what STREQUAL "told")
        set(_pattern "glideslope: taken over, her levers told: ([^\n]*)\n")
    else()
        set(_pattern "glideslope: the first input after the take-over: ([^\n]*)\n")
    endif()
    if(NOT _out MATCHES "${_pattern}")
        message(FATAL_ERROR "the client did not say '${_pattern}':\n${_out}")
    endif()
    set(_${_what} "${CMAKE_MATCH_1}")
    message(STATUS "${_what}: ${CMAKE_MATCH_1}")
endforeach()

# **The stick's own gear was down**, and hers told up: a client that kept
# its own is caught.
_lever("${_was}" gear _own_gear)
_lever("${_told}" gear _told_gear)
_tenths_of_thousandths("${_own_gear}" _own_gear)
_tenths_of_thousandths("${_told_gear}" _told_gear)
if(NOT _own_gear EQUAL 10000 OR NOT _told_gear EQUAL 0)
    message(FATAL_ERROR "the stick's own gear ${_own_gear}/10000 and hers told "
                        "${_told_gear}/10000: not down and up, so the test tests nothing")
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
        message(FATAL_ERROR "the first input after the take-over sent ${_name} ${_s}/10000, "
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

# **Her levers from her given state**, and in `unsaid` from nothing else:
# no update's word on them was taken (Online::levers_unsaid), so a client
# that waited on one never took her up.
if(PILOT STREQUAL "asked")
    # **In `asked`, from asking alone**, and only after ASKS askings: her
    # given state taken as none, so nothing else could say them.
    if(_out MATCHES "levers said by her given state")
        message(FATAL_ERROR "her given state said her levers, taken as none:\n${_out}")
    endif()
    if(NOT _out MATCHES "glideslope: aircraft [0-9]+'s levers said by a WATCH, asked ([0-9]+) times\n")
        message(FATAL_ERROR "the client did not say her levers were said when asked:\n${_out}")
    endif()
    set(_asked "${CMAKE_MATCH_1}")
    message(STATUS "asked: her levers said once asked ${_asked} times (dropped until ${_asks})")
    if(_asked LESS _asks)
        message(FATAL_ERROR "her levers said after ${_asked} askings, before the ${_asks} the "
                            "test drops: the test tests nothing")
    endif()
elseif(NOT _out MATCHES "glideslope: aircraft [0-9]+'s levers said by her given state at ")
    message(FATAL_ERROR "the client did not take her levers from her given state:\n${_out}")
endif()
# **And her prediction flies them**: its first correction after the
# take-over, in metres, within FIRST_M.
if(NOT _out MATCHES "glideslope: the first correction after the take-over: ([0-9.]+) m(, snapped)?\n")
    message(FATAL_ERROR "the client did not say its first correction after the take-over:\n${_out}")
endif()
set(_first_m "${CMAKE_MATCH_1}")
if(NOT _out MATCHES "glideslope: the clocks' difference moved 0 steps from the take-over to the first correction after it\n")
    message(FATAL_ERROR "the client did not say the clocks' difference unmoved across the "
                        "take-over:\n${_out}")
endif()
message(STATUS "${PILOT}: the first correction after the take-over ${_first_m} m, the bound "
               "${FIRST_M} m")
if(NOT _first_m LESS FIRST_M)
    message(FATAL_ERROR "the first correction after the take-over was ${_first_m} m, the bound "
                        "${FIRST_M} m: her prediction did not fly her levers:\n${_out}")
endif()
