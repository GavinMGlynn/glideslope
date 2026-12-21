# server_first_input.cmake - a player's first input keeps the trim the server
# held her on: through a real server, a predicting client flying an F-35B or a
# C172P from what the server held her on - touching nothing, or with a small
# stick movement as her first input - holds her height and attitude for
# thirty seconds of the session's clock, and her prediction agrees with the
# server.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> [-DAIRCRAFT=f22 -DTOUCHES=untouched]
#         [-DSERVER_HELD=unevenly] -P server_first_input.cmake
#
# **Against a server held up** (`-DSERVER_HELD=unevenly`): every second on
# its clock the server runs nothing for 150, 300, 450 and 600 ms in turn
# (`--test-held-up 1 600`, as server_paced_prediction.cmake's held-up
# test), while the relay and the client run on. It catches up every step it
# owes and flies each input from the step its client sent it at
# (net::HeldInputs), so the bounds below are not loosened: a word placed
# steps off by the hold-ups is what they catch. The plain runs are alone
# (RUN_SERIAL) because CI's shared runners held their servers up unbuilt;
# this builds it.
#
# **The F-22A untouched, alone** (`-DAIRCRAFT=f22 -DTOUCHES=untouched`): the
# server holds her on her held trim, a deflection after her pitch loop that
# no control sets (tools/make_f22.py, "The held trim"), and tells it in her
# `WATCH`; her client puts its prediction's at what it is told
# (sim::Prediction::held_by_server). The same bounds, four steps' travel at
# her 300 kt start speed being 5.144 m. **Those bounds do not see the held
# trim**: untold, her prediction's pitch loop winds its integral up to take
# the held trim's place, and she is predicted alike all the same (linux-debug,
# 2026-10-22: median and 95th percentile 0.000 m either way). So her client
# also says the held trim its prediction was put at, and the most its pitch
# loop's integral reached: the held trim must be the one told, and not
# nought, and the integral within 0.004 - told, 0.0011; untold, the held
# trim nought and the integral 0.0095. Seen red so.
#
# **Built, not hoped for.** Until her first input the server holds a player's
# aircraft on what her trim found - her pitch trim, and the aileron and rudder
# against her engine's torque as her roll and yaw trim, the stick and pedals
# centred (server_untouched.cmake; the project owner, 2026-10-22). Her client sends
# inputs from its first frame, so the first input is not a choice the player
# makes: it is there as she joins. Until 2026-10-21 that input carried the
# client's own pitch trim, aileron and rudder, at nought, and dropped the trim
# the moment she joined. Each client here joins as the windowed client does
# (`--from-held`): it asks for its own aircraft's levers (`WATCH`), sends
# nothing until it has them, begins its prediction on them, and sends them as
# every input (frontend::keep_held) - a player who touches nothing - or, with
# `--nudge`, with the stick moved back and right a fortieth for half a second
# of its steps once the clocks' difference is settled, and then the stick and
# pedals centred. It joins through a relay that holds every datagram 100 ms
# each way, so that the prediction is flown ahead of the server's word.
#
# **The nudge is begun once settled, not with her first input**, and counted
# in steps, not inputs: begun as she joined, a server busy joining her and
# owing steps flew it early (net::HeldInputs), and a loaded machine's nudge
# was flown 110 to 200 steps rather than 60 and banked her up to 8 degrees
# (CI's Windows debug 5.15 and 5.27). Her first input is still the levers
# she was held on. The server says each step her controls change at
# (`--test-say-controls`): untouched, never; nudged, twice - the nudge and
# the stick centred - and the steps between are the steps it flew the
# nudge, in its own count. A nudged run the client says it never nudged
# fails.
#
# **Every case, not a sample**: the two aircraft the item names, each touched
# not at all and nudged - four runs, counted. The figures (linux-debug,
# 2026-10-21) are in the status file; the bounds:
#   - height within 100 ft (30.48 m) of where she was first heard, as an
#     aircraft sent nothing is held (server_untouched.cmake);
#   - untouched, her pitch over no more than 5 degrees and her bank within
#     5; nudged, each within the most it was measured to move a step the
#     server flew the nudge, times those steps, and a margin from the
#     measured spread (the status file) - her flight controls hold the
#     attitude the nudge leaves her at, and a loaded server flies it longer.
#     A nudge flown more than 120 steps, twice its 60, fails, named. Where
#     the aileron and rudder are held as the stick and pedals rather than as
#     trims, a C172P rolls off on her engine's torque once her stick is
#     centred, to 37 degrees in thirty seconds;
#   - **the prediction**: the median under 60 mm and the 95th percentile
#     within four steps' travel at her start speed, server_stovl_landing.
#     cmake's bounds for its reason - on a busy machine some words are
#     placed a step off, or more, and that update is off by those steps'
#     travel: 1.378 m a step for the F-35B here, 0.462 m for the C172P, so
#     5.512 m and 1.848 m. And **every update within 60 mm of the path her
#     prediction flew**: a word whose input reached a server or relay held
#     up is placed whole steps along a path flown alike - CI's Windows clang
#     and debug, neither client stalling a frame over 171 ms, put words 5
#     and 18 of her steps off (6.9 and 24.7 m), and 40 busy loops here 16
#     steps (22.0 m) at 3 mm off the path - where a prediction gone wrong is
#     off it. Seen red with her prediction given 5 m/s down once in 400
#     steps: 0.123 m off the path, where the worst at its step stayed
#     under four steps' travel. And a machine's stalls capped and each
#     recovered from (machine_stalls_check.cmake), as every prediction test.
# Nudged, the F-35B rose 10.1 m (33 ft) and banked 2.6 degrees: her flight
# controls hold the attitude a stick movement leaves her at. A twentieth
# rose her 25 m, too near the 30.48 m bound for a rule tested by its margin.
# Seen red with the client keeping its own pitch trim, aileron and rudder,
# as before 2026-10-21: the F-35B untouched was a wreck; and with the
# aileron and rudder held as the stick and pedals, not as trims: the C172P
# nudged then centred banked 36.8 degrees and fell 90 m.
#
# **On the session's clock and its events**: each client stays until it has
# heard its own aircraft for thirty simulated seconds (`--until-held 30`),
# the server until its client has gone (`--until-empty`), and the relay until
# the server has (`--until-input-ends`).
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
set(_store "${WORK}/first_input.sqlite")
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

include("${CMAKE_CURRENT_LIST_DIR}/machine_stalls_check.cmake")

# A figure in metres or degrees, to two places, as hundredths: CMake has no
# floating point.
function(hundredths value out)
    set(_v "${value}")
    set(_sign "")
    if(_v MATCHES "^-")
        set(_sign "-")
        string(SUBSTRING "${_v}" 1 -1 _v)
    endif()
    if(NOT _v MATCHES "\\.")
        set(_v "${_v}.00")
    endif()
    string(REGEX REPLACE "\\.([0-9])$" ".\\10" _v "${_v}")
    string(REGEX REPLACE "\\.([0-9][0-9])[0-9]*$" "\\1" _v "${_v}")
    string(REGEX REPLACE "^0+([0-9])" "\\1" _v "${_v}")
    set(${out} "${_sign}${_v}" PARENT_SCOPE)
endfunction()

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
if(NOT DEFINED AIRCRAFT)
    set(AIRCRAFT f35b c172p)
endif()
if(NOT DEFINED TOUCHES)
    set(TOUCHES untouched nudged)
endif()
list(LENGTH AIRCRAFT _aircraft_n)
list(LENGTH TOUCHES _touches_n)
math(EXPR _expected "${_aircraft_n} * ${_touches_n}")
set(_cases 0)
foreach(_id IN LISTS AIRCRAFT)
    foreach(_touch IN LISTS TOUCHES)
        set(_heard "${WORK}/${_id}-${_touch}.txt")
        file(REMOVE "${_heard}")
        set(_nudge "")
        if(_touch STREQUAL "nudged")
            set(_nudge "--nudge")
        endif()
        set(_held "")
        if(SERVER_HELD STREQUAL "unevenly")
            set(_held --test-held-up 1 600)
        elseif(DEFINED SERVER_HELD)
            message(FATAL_ERROR "SERVER_HELD is unevenly or not given, not '${SERVER_HELD}'")
        endif()
        glideslope_execute_process(
            COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 600 --after 1
                    --aircraft ${_id} --predict --from-held ${_nudge} --until-held 30
                    --heard "${_heard}"
            COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
                    --test-say-controls ${_held}
                    --data "${DATA}" --timeout 30 --store "${_store}"
            COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0
                    --loss 0 --seed 1 --until-input-ends --seconds 900
            RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
        port_listened("${_out}" "${_err}")
        if(NOT _rcs STREQUAL "0;0;0")
            message(FATAL_ERROR "the ${_id}, ${_touch}: the programs' exit codes were "
                                "${_rcs}:\n${_out}\n${_err}")
        endif()
        if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
            message(FATAL_ERROR "the ${_id}, ${_touch}, was a wreck:\n${_out}\n${_err}")
        endif()
        # The server's stdout reaches standard error through the relay.
        if(NOT _err MATCHES "asked for ${_id}, and flies it\n")
            message(FATAL_ERROR "the server did not give the ${_id} asked for:\n${_err}")
        endif()
        # **The hold-ups counted, not believed**: one a second of the
        # server's clock, and she is heard for thirty of them.
        if(_held)
            string(REGEX MATCHALL "held up [0-9]+ ms at [0-9.]+ s" _holdups "${_err}")
            list(LENGTH _holdups _held_n)
            message(STATUS "the ${_id}, ${_touch}: the server was held up ${_held_n} times")
            if(_held_n LESS 30)
                message(FATAL_ERROR "the ${_id}, ${_touch}: the server was held up ${_held_n} "
                                    "times, not one a second for her thirty")
            endif()
        endif()
        file(READ "${_heard}" _said)
        if(NOT _said MATCHES "my aircraft heard from ([0-9.]+) s to ([0-9.]+) s: ([-0-9.]+) m at first, ([-0-9.]+) m to ([-0-9.]+) m")
            message(FATAL_ERROR "the ${_id}'s client did not say how high it heard her:\n${_said}")
        endif()
        set(_from ${CMAKE_MATCH_1})
        set(_to ${CMAKE_MATCH_2})
        set(_first ${CMAKE_MATCH_3})
        set(_low ${CMAKE_MATCH_4})
        set(_high ${CMAKE_MATCH_5})
        if(NOT _said MATCHES "my aircraft's attitude meanwhile: pitch ([-0-9.]+) to ([-0-9.]+) degrees, bank ([0-9.]+) degrees at most")
            message(FATAL_ERROR "the ${_id}'s client did not say her attitude:\n${_said}")
        endif()
        set(_pitch_low ${CMAKE_MATCH_1})
        set(_pitch_high ${CMAKE_MATCH_2})
        set(_bank ${CMAKE_MATCH_3})
        if(_touch STREQUAL "nudged")
            if(NOT _said MATCHES "nudged: inputs [0-9]+ to [0-9]+, ([0-9]+) steps here")
                message(FATAL_ERROR "the ${_id}, nudged, was never nudged:\n${_said}")
            endif()
            set(_steps_here ${CMAKE_MATCH_1})
        endif()
        # **The server's own count of the steps it flew the nudge**: the
        # steps between the two changes of her controls it says.
        string(REGEX MATCHALL "a player's controls changed with input [0-9]+, flown from step [0-9]+"
               _changes "${_err}")
        list(LENGTH _changes _changed)
        if(_touch STREQUAL "untouched" AND NOT _changed EQUAL 0)
            message(FATAL_ERROR "the ${_id}, untouched: the server says her controls changed "
                                "${_changed} times:\n${_changes}")
        endif()
        if(_touch STREQUAL "nudged")
            if(NOT _changed EQUAL 2)
                message(FATAL_ERROR "the ${_id}, nudged: the server says her controls changed "
                                    "${_changed} times, not the two of a nudge:\n${_changes}")
            endif()
            list(GET _changes 0 _began)
            list(GET _changes 1 _ended)
            string(REGEX REPLACE ".*step ([0-9]+)$" "\\1" _began "${_began}")
            string(REGEX REPLACE ".*step ([0-9]+)$" "\\1" _ended "${_ended}")
            math(EXPR _nudge_steps "${_ended} - ${_began}")
            message(STATUS "the ${_id}, nudged: ${_steps_here} steps here, ${_nudge_steps} on "
                           "the server (from its step ${_began})")
            # **More than twice its 60 steps is not the nudge**: named, not
            # passed.
            if(_nudge_steps GREATER 120)
                message(FATAL_ERROR "the ${_id}, nudged: the server flew the nudge "
                                    "${_nudge_steps} steps, more than twice its 60")
            endif()
        endif()
        if(NOT _said MATCHES "prediction error: ([0-9]+) updates compared, the worst ([0-9.]+) m")
            message(FATAL_ERROR "the ${_id}'s client did not say its prediction error:\n${_said}")
        endif()
        set(_compared ${CMAKE_MATCH_1})
        set(_worst ${CMAKE_MATCH_2})
        if(NOT _said MATCHES "prediction error median: ([0-9.]+) m")
            message(FATAL_ERROR "the ${_id}'s client did not say its median error:\n${_said}")
        endif()
        set(_median ${CMAKE_MATCH_1})
        if(NOT _said MATCHES "prediction error 95th percentile: ([0-9.]+) m")
            message(FATAL_ERROR "the ${_id}'s client did not say its 95th percentile:\n${_said}")
        endif()
        set(_p95 ${CMAKE_MATCH_1})
        foreach(_v IN ITEMS from to first low high pitch_low pitch_high bank worst median p95)
            hundredths("${_${_v}}" _${_v}_c)
        endforeach()
        message(STATUS "the ${_id}, ${_touch}, from ${_from} s to ${_to} s of the session: "
                       "${_first} m at first, ${_low} m to ${_high} m; pitch ${_pitch_low} to "
                       "${_pitch_high} degrees, bank ${_bank} at most; prediction error median "
                       "${_median} m, 95th percentile ${_p95} m, worst ${_worst} m over "
                       "${_compared} updates")
        math(EXPR _heard_c "${_to_c} - ${_from_c}")
        math(EXPR _fell_c "${_first_c} - ${_low_c}")
        math(EXPR _rose_c "${_high_c} - ${_first_c}")
        math(EXPR _pitch_span_c "${_pitch_high_c} - ${_pitch_low_c}")
        if(_heard_c LESS 3000)
            message(FATAL_ERROR "the ${_id}, ${_touch}, was heard from ${_from} s to ${_to} s, "
                                "not thirty")
        endif()
        if(_fell_c GREATER 3048 OR _rose_c GREATER 3048)
            message(FATAL_ERROR "the ${_id}, ${_touch}, went from ${_first} m to between ${_low} m "
                                "and ${_high} m in thirty seconds: more than 100 ft (30.48 m) "
                                "from where she began")
        endif()
        # **Her attitude, for the steps the server flew the nudge**: the
        # server flies an input from when it arrives, so a loaded machine
        # flies a 60-step nudge longer, and her flight controls hold the
        # attitude it leaves her at. Nudged, her bank and her pitch's range
        # are each held to the line fitted to one set of runs - a rate a
        # step, in thousandths of a degree, and where it begins, in
        # hundredths - and a quarter of a degree over it; a second set of
        # twelve, idle to 30 busy loops, came within 0.01 degree of the line
        # (docs/status/2026-10-24-first-input-nudge-steady.md).
        if(_touch STREQUAL "nudged")
            if(_id STREQUAL "f35b")
                set(_bank_rate 41)
                set(_bank_from_c 10)
                set(_pitch_rate 11)
                set(_pitch_from_c -12)
            else()
                set(_bank_rate 12)
                set(_bank_from_c 14)
                set(_pitch_rate 12)
                set(_pitch_from_c 19)
            endif()
            math(EXPR _bank_most_c "(${_bank_rate} * ${_nudge_steps} + 9) / 10 + ${_bank_from_c} + 25")
            math(EXPR _pitch_most_c "(${_pitch_rate} * ${_nudge_steps} + 9) / 10 + ${_pitch_from_c} + 25")
        else()
            set(_bank_most_c 500)
            set(_pitch_most_c 500)
        endif()
        message(STATUS "the ${_id}, ${_touch}: bank ${_bank_c} and pitch range ${_pitch_span_c} "
                       "hundredths of a degree, of at most ${_bank_most_c} and ${_pitch_most_c}")
        if(_pitch_span_c GREATER _pitch_most_c OR _bank_c GREATER _bank_most_c)
            message(FATAL_ERROR "the ${_id}, ${_touch}, pitched from ${_pitch_low} to "
                                "${_pitch_high} degrees and banked ${_bank}: past "
                                "${_pitch_most_c} and ${_bank_most_c} hundredths of a degree")
        endif()
        if(_compared LESS 100)
            message(FATAL_ERROR "the ${_id}, ${_touch}: only ${_compared} updates were compared")
        endif()
        # Four steps' travel at her start speed, in centimetres.
        if(_id STREQUAL "f35b")
            set(_four_steps_c 551)
        elseif(_id STREQUAL "f22")
            set(_four_steps_c 515)
        else()
            set(_four_steps_c 185)
        endif()
        # **Held up, the 95th percentile under 0.1 m**: each word compared
        # at the step flown under the clocks' difference its own step maps to
        # (sim::Prediction::compared_at). Placed by the difference as now
        # known, each move of it put the round trip of words after it a step
        # off, and the 95th percentile was a step's travel - 1.38 m for the
        # F-35B and F-22A - inside four steps' travel
        # (docs/status/2026-11-22-the-first-input-and-f22a-tests-against-a-server-held-up.md).
        if(_held AND _p95_c GREATER 10)
            message(FATAL_ERROR "the ${_id}, ${_touch}, held up: the prediction was off by "
                                "${_p95} m at the 95th percentile, past 0.1 m:\n${_said}")
        endif()
        if(_median_c GREATER 6 OR _p95_c GREATER _four_steps_c)
            message(FATAL_ERROR "the ${_id}, ${_touch}: the prediction was off by ${_median} m "
                                "at the median and ${_p95} m at the 95th percentile, past "
                                "60 mm and four steps' travel (${_four_steps_c} cm):\n${_said}")
        endif()
        # **Off where, apart from off when.** Every update outside the
        # machine's stalls against the path this client flew: a word whose
        # input reached the server late is on that path, whole steps along it
        # from where its input placed it, and its error above is those steps'
        # travel - a relay or server held up, which no client can see, the
        # plan's "On a busy machine the server's word is placed a step off".
        # A prediction gone wrong is off the path.
        if(NOT _said MATCHES "prediction error off the path: the worst ([0-9.]+) m from the path flown over ([0-9]+) updates, ([0-9]+) nearest at an end of the steps kept; placed ([0-9]+) steps")
            message(FATAL_ERROR "the ${_id}'s client did not say its error off the path:\n${_said}")
        endif()
        set(_off_path ${CMAKE_MATCH_1})
        set(_on_path_compared ${CMAKE_MATCH_2})
        set(_at_an_end ${CMAKE_MATCH_3})
        set(_steps_off ${CMAKE_MATCH_4})
        # In millimetres, for a bound of 60 mm.
        string(REGEX REPLACE "^([0-9]+)\\.([0-9][0-9][0-9]).*" "\\1\\2" _off_path_mm "${_off_path}")
        math(EXPR _off_path_mm "${_off_path_mm} + 0")
        message(STATUS "the ${_id}, ${_touch}: off the path flown by ${_off_path} m at worst over "
                       "${_on_path_compared} updates, placed up to ${_steps_off} steps along it, "
                       "${_at_an_end} nearest at an end")
        # A word placed so far along that the nearest step kept is the first
        # or the newest cannot be held against the path - it may lie beyond
        # it - and is judged by its step alone: no more of them than the
        # 95th percentile leaves above it, a twentieth (CI's Ubuntu debug
        # once placed one 13 steps off, at an end, 0.000 m off the path
        # in every other).
        math(EXPR _most_at_an_end "${_compared} / 20")
        if(_on_path_compared LESS 100 OR _at_an_end GREATER _most_at_an_end)
            message(FATAL_ERROR "the ${_id}, ${_touch}: ${_on_path_compared} updates held against "
                                "the path flown, and ${_at_an_end} nearest an end of it - past "
                                "a twentieth (${_most_at_an_end}):\n${_said}")
        endif()
        if(_off_path_mm GREATER 60)
            message(FATAL_ERROR "the ${_id}, ${_touch}: an update was ${_off_path} m off the path "
                                "her prediction flew, past 60 mm:\n${_said}")
        endif()
        check_machine_stalls("${_said}" updates "${_compared}" _stalls)
        message(STATUS "the ${_id}, ${_touch}: ${_stalls}")
        if(_id STREQUAL "f22")
            if(NOT _said MATCHES "held trim: the prediction's ([-0-9.]+), told ([-0-9.]+); its pitch loop's integral ([0-9.]+) at most")
                message(FATAL_ERROR "the f22's client did not say her held trim:\n${_said}")
            endif()
            set(_put "${CMAKE_MATCH_1}")
            set(_told "${CMAKE_MATCH_2}")
            set(_integral "${CMAKE_MATCH_3}")
            message(STATUS "the f22's held trim: her prediction's ${_put}, told ${_told}; her "
                           "pitch loop's integral ${_integral} at most")
            if(NOT _put STREQUAL _told OR _told STREQUAL "0.0000")
                message(FATAL_ERROR "the f22's prediction was put at a held trim of ${_put}, "
                                    "told ${_told}")
            endif()
            string(REGEX REPLACE "^0\\.([0-9][0-9][0-9][0-9])$" "\\1" _integral_e4 "${_integral}")
            if(NOT _integral MATCHES "^0\\.[0-9][0-9][0-9][0-9]$" OR _integral_e4 GREATER 40)
                message(FATAL_ERROR "the f22's prediction's pitch loop integral reached "
                                    "${_integral}, past 0.004")
            endif()
        endif()
        math(EXPR _cases "${_cases} + 1")
    endforeach()
endforeach()
if(NOT _cases EQUAL _expected)
    message(FATAL_ERROR "${_cases} cases were flown, not the ${_expected}: ${AIRCRAFT}, each "
                        "${TOUCHES}")
endif()
