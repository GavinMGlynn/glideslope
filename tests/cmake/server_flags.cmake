# server_flags.cmake - every flag the server prints in its usage is one it
# takes.
#
#   cmake -DSERVER=<glideslope_server> -P server_flags.cmake
#
# **Why this exists.** A flag is added in three places: the usage text, the
# parser and the settings block. Adding it to two of the three leaves a flag
# that is documented and silently ignored, which is worse than one that does
# not exist - `--plain` was written that way and nothing noticed until it was
# tried by hand. This walks the usage text itself, so a flag added to it
# without a parser fails here.
#
# **The whole space is the usage text**, and this says how big it is and
# checks that number, so a flag that stopped being listed fails too.
#
# Each flag is run alone, followed by `--dry-run`. A flag that wants a value
# takes `--dry-run` for its value and complains about the value, which is
# still proof the flag is known; a flag that wants none leaves `--dry-run` to
# do its work. The one thing that fails is the parser saying it has never
# heard of it.

include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

cmake_minimum_required(VERSION 3.28)

glideslope_execute_process(COMMAND "${SERVER}" --help
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _usage ERROR_VARIABLE _err)
if(_usage STREQUAL "")
    set(_usage "${_err}")
endif()
if(_usage STREQUAL "")
    message(FATAL_ERROR "the server printed no usage at all")
endif()

# Every --flag in it, in the order they appear, without repeats.
string(REGEX MATCHALL "--[a-z][a-z-]+" _found "${_usage}")
set(_flags "")
foreach(_flag IN LISTS _found)
    if(NOT _flag IN_LIST _flags)
        list(APPEND _flags "${_flag}")
    endif()
endforeach()
list(LENGTH _flags _count)

# The flags REQUIREMENTS.md 6.6 and 8 name, plus the ones the server grew to
# fly aircraft for a test. Written out so that this test fails when the set
# changes, rather than quietly walking a smaller one.
# --window and its three test flags, --window-dump, --window-shot and
# --window-press, draw the dashboard in an SDL window and read it back
# (cmake/server_window.cmake). --until-empty stops a server once its clients
# have gone, for tests that wait on clients rather than on the clock, and
# --ready-file says when it is flying, for a test that joins late, and
# --no-take-over forbids a player taking over an AI's aircraft.
# --test-step-ms makes every step take at least that long, to put a server
# behind real time on any machine (server_behind.cmake), and --test-pace runs
# its clock at a set fraction of real time (server_paced_prediction.cmake), and
# --test-stopped-once runs nothing for a while at a time on its clock, a
# machine's stall built (the same script), and --test-say-controls prints each
# step a player's controls change, so the first-input test counts the steps
# her nudge was flown (server_first_input.cmake), and --test-first-update-lost
# sends no session its first state update, so a client waiting her turn on
# final hears why before any update (server_players_take_turns_on_final.cmake),
# and --test-slow-start makes
# the fleet's first steps slow, a loaded machine's start built
# (starved_f35b_placed.cmake). --test-wreck-waits-for-joins keeps a wreck a
# wreck until that many players have joined, so a join during one is built on
# the event (server_wreck_flown_again_layer.cmake).
# --drop-once-flown
# drops the first player it has flown, as the drop button would, headless
# (server_drop_keeps_out.cmake), and --lose-goodbyes sends it no goodbye, as
# though every copy were lost (client_server_gone.cmake); --stop-once-flown
# stops the server, telling nobody, once a player is flown and that long has
# gone, for a test that starts it again under its client (the same script).
# --ai-planner and --ai-task give an AI aircraft a model to plan its flight and the task it is asked, --ai-playback
# plays that model's answers back from a recording, --ai-spacing sets how
# long apart planned aircraft take off, and --steps flies a number
# of steps as fast as they go (server_planned.cmake). --fail-engine-at stops
# every player's first engine at a time on the simulation's clock, for a
# player's copilot to glide from (server_copilot.cmake). --hand-over-planner
# gives an aircraft the AI is given in the air a model to plan it, and
# --hand-over-playback and --hand-over-record play its answers back or keep
# them (server_hand_over_planner.cmake). --weather flies a station's weather,
# fetched again every --weather-refresh; --metar a METAR given, observed at
# --station, and --metar-then another at a time, each blended in over
# --weather-blend - the weather every client is sent (server_weather.cmake);
# --changed-file is written once --metar-then's has taken over, for a client
# to join while it blends in (server_weather_join.cmake).
# --players-on-final starts every player on final to a runway, at the learnt
# landing's gate (server_learnt_landing.cmake) - the first as many miles out
# as it says after an @ (client_stays_at_gate.cmake) - and --ai-on-final the AI
# aircraft, outside it, to be landed (server_ai_learnt_landing.cmake).
# --ai-route gives the first AI aircraft a route file as a copilot's route
# is, flown in simulated time (server_route_landing.cmake).
# --steps-after-hand-over stops a run that many steps after its first hand-over
# (server_handed_kept_apart.cmake), and --stopped-file is written as it stops.
# --test-move-taken-back moves a player's aircraft up a while after she takes
# it back, once: a large correction built for her prediction
# (client_hands_over.cmake). --test-put-back-fails makes putting her back for
# her own turn at a lesson's hand-over fail, as a trim can
# (client_lesson_put_back_fails.cmake). --test-hold-lesson-places finds
# nowhere to teach a lesson until the server ends, so that many asked at once
# are all asked before one is found (server_lesson_flood.cmake). --test-ai-flap-lever flies the
# server's own AI aircraft with their flap lever where it says, so that an
# S.23 taken over has her motor winding her flaps
# (client_swaps_flaps_moving.cmake, cli_swaps_every_aircrafts_flaps.cmake).
# --test-ai-gear-cycles keeps their gear going up and down, so that one
# taken over is retracting it (client_take_over_stick.cmake).
# --test-converting-file is written once a player's STOVL law has been
# converting her for a while, for a client to take her back then
# (client_take_back_converting.cmake).
# --test-slip-at-join holds one of --test-slip's slips as each player joining
# first asks for her levers, so that her client begins on a word the slip has
# put behind its clock (client_joins_s23_flaps_out.cmake).
# --test-slip-past-joins holds --test-slip's slips while a client is joining,
# so that they fall on clients flying (server_stovl_join.cmake).
# --test-hold-giving holds the giving of a joining player's aircraft up, so
# that her join's giving takes seconds on every build
# (client_joins_s23_flaps_out.cmake, GIVING); --test-say-owed says the steps
# owed as each state update is sent, which that scene subtracts.
# --test-nothing-to-fly flies nothing and gives nobody an aircraft, for the
# tests that mint a key or are of sessions alone and have no data.
set(_expected --headless --players --port --store --key --timeout --plain
              --seconds --dry-run --data --ai --plan --fly --on-leave --version
              --help --window --window-dump --window-shot --window-press
              --until-empty --ready-file --no-take-over --test-step-ms --test-pace
              --test-put-back-fails
              --test-stopped-once --test-say-controls --test-first-update-lost
              --test-slow-start --test-hold-lesson-places
              --test-wreck-waits-for-joins
              --test-held-up --test-slip --test-slip-past-joins --test-slip-at-join --test-hold-giving --test-say-slipped --test-say-owed
              --drop-once-flown --lose-goodbyes --stop-once-flown
              --ai-planner --ai-task --ai-playback --ai-spacing
              --steps --fail-engine-at --hand-over-planner --hand-over-playback
              --hand-over-record --weather --metar --station --metar-then --changed-file
              --weather-blend --weather-refresh --players-on-final --ai-on-final
              --ai-route --steps-after-hand-over --stopped-file --test-say-air
              --test-move-taken-back --test-ai-flap-lever --test-ai-gear-cycles
              --test-converting-file --test-nothing-to-fly)
list(LENGTH _expected _wanted)
foreach(_flag IN LISTS _expected)
    if(NOT _flag IN_LIST _flags)
        message(FATAL_ERROR "the usage no longer lists ${_flag}")
    endif()
endforeach()
foreach(_flag IN LISTS _flags)
    if(NOT _flag IN_LIST _expected)
        message(FATAL_ERROR "the usage lists ${_flag}, which this test does not "
                            "know about: add it here and say what it is for")
    endif()
endforeach()
if(NOT _count EQUAL _wanted)
    message(FATAL_ERROR "the usage lists ${_count} flags and ${_wanted} were "
                        "expected")
endif()

set(_walked 0)
foreach(_flag IN LISTS _flags)
    # Two flags print something and stop, and are only themselves: they take
    # no other argument, so they are run alone.
    if(_flag STREQUAL "--help" OR _flag STREQUAL "--version")
        glideslope_execute_process(COMMAND "${SERVER}" "${_flag}"
                        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
        if(NOT _rc EQUAL 0)
            message(FATAL_ERROR "${_flag} exited ${_rc}:\n${_err}")
        endif()
        if(_flag STREQUAL "--help" AND NOT _out MATCHES "usage")
            message(FATAL_ERROR "--help printed no usage")
        endif()
        if(_flag STREQUAL "--version" AND NOT _out MATCHES "[0-9]")
            message(FATAL_ERROR "--version printed no version: ${_out}")
        endif()
        math(EXPR _walked "${_walked} + 1")
        continue()
    endif()
    # **Dry first, and again after**: a flag that takes a value takes the
    # second as it, and `--store --dry-run` alone was a server run for real,
    # which ended only for want of its data (2026-12-08).
    glideslope_execute_process(COMMAND "${SERVER}" --dry-run "${_flag}" --dry-run
                    TIMEOUT 60
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if(NOT _rc MATCHES "^[0-9]+$")
        message(FATAL_ERROR "${_flag}, tried dry, did not end by itself (${_rc}):\n${_out}\n${_err}")
    endif()
    if(_err MATCHES "there is no option")
        message(FATAL_ERROR "the usage lists ${_flag} and the parser has never "
                            "heard of it:\n${_err}")
    endif()
    math(EXPR _walked "${_walked} + 1")
endforeach()

if(NOT _walked EQUAL _count)
    message(FATAL_ERROR "only ${_walked} of ${_count} flags were tried")
endif()
message(STATUS "all ${_walked} flags in the server's usage are flags it takes")
