# cli_swaps_every_aircrafts_flaps.cmake - glideslope_cli, taking an
# aircraft over or back while her flaps are out, begins its prediction with
# them where the server's are, in every aircraft with flaps.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DSWAP=back|over
#         -P cli_swaps_every_aircrafts_flaps.cmake
#
# **Every aircraft with flaps, walked and counted**: the eleven with a flap
# lever (`_aircraft` below, the same eleven the unit tests
# her_flaps_put_where_a_client_is_told_they_are_stay_there_in_every_aircraft_with_a_flap_lever
# and a_starts_flap_lever_puts_her_flaps_there_over_their_travel_in_every_aircraft_with_a_flap_lever
# count from the catalogue), one session each, and the test fails unless all
# eleven were flown and held. The S.23's flaps are wound by a motor, a minute
# end to end; the other ten's are a kinematic, eight of them in degrees
# normalised after, said over their travel since protocol 26.
#
# **Built, not hoped for.** The command-line client flies her as the window
# client does (`--predict --from-held`), through a relay holding every
# datagram 100 ms each way.
#
# - **Back** (`SWAP=back`): the client joins her flaps up, puts her flap
#   lever full down a second in (`--flap-lever-at 1 1`, the player's own
#   hand), hands her to the AI two seconds after the server first had it
#   (`--swaps-since-lever --hand-over-at 2`), which holds the lever, and takes
#   her back at seven (`--take-back-at 7`): simulated seconds since her lever
#   was the server's, so that her flaps have had seven to move. Counted on
#   the client's own clock from its joining, a client held up as it joined did
#   all three at once (Windows debug, run 47619804907: the S.23's 39/10000).
# - **Over** (`SWAP=over`): the server's own AI flies one (a plan of hers,
#   written below) with her flap lever half down from the start
#   (`--test-ai-flap-lever 0 0.5`, a test's hook on an AI's lever, never a
#   player's); the client, its own the same aeroplane with her flaps up,
#   takes her over eight seconds in and flies her on its own lever, up.
#
# At the swap the client asks her levers again (`WATCH` of its own), begins
# her afresh from the update that says them, her flaps on her start's lever
# where they are told (`InitialConditions::flaps`), and says (`--heard`)
# where it began them, where the server said they were and her lever, and
# the session's clock at the update it began from and at the one that told
# her levers.
#
# **What must hold, in each**: the server gave the aeroplane asked for and
# swapped her; her prediction began from the update that told her levers;
# the flaps told were out of the up stop by more than 0.005 - where every
# word before the swap said them up (she joined up, or the client's own was
# up), so that a client begun from a stale word is told otherwise; and the
# prediction began them within a thousandth of where told. Not required:
# that they were still moving - in the C172P they are down in four seconds,
# and stopped at the lever, a client begun at the lever is right.
# **Seen red**: the S.23 with the client not asking her levers again at the
# take-back - her levers told at joining (4.600 s), her prediction begun from
# the update at 12.367 s, her flaps at 0.0000 - and at the take-over (told
# 3.967 s, begun from 11.725 s); a 737-300 taken over with her flaps said and
# put as protocol 25 did, as `fcs/flap-pos-norm`: told 0.2237, her
# normaliser's table of her degrees, and begun at 0.4737.
#
# **On the session's clock and its events**: the client stays until it has
# heard its own aircraft for twenty simulated seconds (`--until-held 20`),
# the server until its client has gone (`--until-empty`), and the relay
# until the server has (`--until-input-ends`).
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
set(_store "${WORK}/flaps.sqlite")
file(REMOVE "${_store}")

if(NOT DEFINED SWAP)
    set(SWAP back)
endif()
if(NOT SWAP STREQUAL "back" AND NOT SWAP STREQUAL "over")
    message(FATAL_ERROR "SWAP is back or over, not ${SWAP}")
endif()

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

# **The eleven with a flap lever**, each with the airspeed her AI's plan
# flies (over), in knots: within the speeds her figures say a plan may fly
# her at (`<plan_speeds>`), which the server holds a plan to.
set(_aircraft
    "737-300 190" "747-400 220" "787-8 200" "a320 180" "a380 210" "c172p 80"
    "c182 85" "learjet35a 170" "mosquito-fb6 150" "pa28 85" "short_s23 95")
list(LENGTH _aircraft _space)
set(_walked 0)

math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
foreach(_entry IN LISTS _aircraft)
    separate_arguments(_pair UNIX_COMMAND "${_entry}")
    list(GET _pair 0 _id)
    list(GET _pair 1 _speed)

    set(_ai_plan)
    if(SWAP STREQUAL "over")
        file(WRITE "${WORK}/ai.plan"
             "aircraft ${_id}\n"
             "start -33.905 151.290 3000 0 ${_speed}\n"
             "waypoint THE_HEADS -33.832 151.292 3000 ${_speed} flyover\n"
             "waypoint BRIDGE -33.852 151.211 2500 ${_speed} flyover\n")
        set(_ai_plan --plan "${WORK}/ai.plan" --test-ai-flap-lever 0 0.5)
        set(_swap --take-over-at 8)
    else()
        set(_swap --flap-lever-at 1 1 --swaps-since-lever --hand-over-at 2
            --take-back-at 7)
    endif()
    set(_heard "${WORK}/heard-${_id}.txt")
    file(REMOVE "${_heard}")
    glideslope_execute_process(
        COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 600 --after 1
                --aircraft ${_id} --predict --from-held ${_swap} --until-held 20
                --heard "${_heard}"
        COMMAND "${SERVER}" --port ${PORT} --seconds 900 --until-empty --ai 1 --headless
                --data "${DATA}" --timeout 30 --store "${_store}" ${_ai_plan}
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 100 --jitter 0
                --loss 0 --seed 1 --until-input-ends --seconds 900
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
    if(NOT _rcs STREQUAL "0;0;0")
        message(FATAL_ERROR "${_id}: the programs' exit codes were ${_rcs}:\n${_out}\n${_err}")
    endif()
    if(_out MATCHES "is a wreck" OR _err MATCHES "is a wreck")
        message(FATAL_ERROR "the ${_id} was a wreck:\n${_out}\n${_err}")
    endif()
    # The server's stdout reaches standard error through the relay.
    if(NOT _err MATCHES "asked for ${_id}, and flies it\n")
        message(FATAL_ERROR "the server did not give the ${_id} asked for:\n${_err}")
    endif()
    if(SWAP STREQUAL "over")
        if(NOT _err MATCHES "taken over; aircraft [0-9]+, left, now the AI's")
            message(FATAL_ERROR "the server did not give the AI's ${_id} over:\n${_err}")
        endif()
    else()
        string(FIND "${_err}" "handed to the AI\n" _to_ai)
        string(FIND "${_err}" "handed to its pilot\n" _to_pilot)
        if(_to_ai LESS 0 OR _to_pilot LESS _to_ai)
            message(FATAL_ERROR "the server did not hand the ${_id} to the AI and back:\n${_err}")
        endif()
    endif()

    file(READ "${_heard}" _said)
    if(NOT _said MATCHES "flaps: the prediction's begun at ([0-9])\\.([0-9][0-9][0-9][0-9]), told ([0-9])\\.([0-9][0-9][0-9][0-9]) where they are and ([0-9])\\.([0-9][0-9][0-9][0-9]) the lever")
        message(FATAL_ERROR "${_id}: the client did not say where its prediction's flaps "
                            "were:\n${_said}")
    endif()
    # In ten-thousandths, CMake having no floating point.
    math(EXPR _begun "${CMAKE_MATCH_1} * 10000 + 1${CMAKE_MATCH_2} - 10000")
    math(EXPR _told "${CMAKE_MATCH_3} * 10000 + 1${CMAKE_MATCH_4} - 10000")
    math(EXPR _lever "${CMAKE_MATCH_5} * 10000 + 1${CMAKE_MATCH_6} - 10000")
    if(NOT _said MATCHES "flaps: the newest prediction begun from the word at ([0-9.]+) s, its levers told by the word at ([0-9.]+) s")
        message(FATAL_ERROR "${_id}: the client did not say which update it began "
                            "from:\n${_said}")
    endif()
    set(_begun_s "${CMAKE_MATCH_1}")
    set(_told_s "${CMAKE_MATCH_2}")
    message(STATUS "${SWAP}: the ${_id}'s flaps told at ${_told}/10000, her lever "
                   "${_lever}/10000, by the update at ${_told_s} s; her prediction began "
                   "them at ${_begun}/10000 from the update at ${_begun_s} s")
    if(NOT _begun_s STREQUAL _told_s)
        message(FATAL_ERROR "${_id}: her prediction was begun from the update at ${_begun_s} "
                            "s, and her levers told by the one at ${_told_s} s:\n${_said}")
    endif()
    if(_told LESS_EQUAL 50)
        message(FATAL_ERROR "${_id}: the server told her flaps at ${_told}/10000: up, as every "
                            "word before the swap said, so the test tests nothing:\n${_said}")
    endif()
    math(EXPR _off "${_begun} - ${_told}")
    if(_off LESS -10 OR _off GREATER 10)
        message(FATAL_ERROR "${_id}: her prediction began her flaps at ${_begun}/10000, where "
                            "the server said ${_told}/10000:\n${_said}")
    endif()
    math(EXPR _walked "${_walked} + 1")
endforeach()

message(STATUS "${SWAP}: ${_walked} of ${_space} aircraft with flaps swapped and begun "
               "where told")
if(NOT _walked EQUAL 11 OR NOT _space EQUAL 11)
    message(FATAL_ERROR "${_walked} of ${_space} aircraft walked, where 11 have flaps")
endif()
