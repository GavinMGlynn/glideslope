# client_gear_taken_back.cmake - taken back from the AI, an aeroplane keeps her
# gear where the AI has it, alone and on a server; and G then moves it.
#
#   cmake -DCLIENT=<glideslope> -DSERVER=<glideslope_server> -DDATA=<data dir>
#         -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port, and the next>
#         -DIMPAIR=<glideslope_impair> -DDRIVER=<its GPU driver> -P client_gear_taken_back.cmake
#
# **Why.** G throws the pilot's lever, and an aircraft taken back goes to where
# the pilot's levers are: a lever the pilot had left up raised a gear the AI
# had put down to land, and one thrown while the AI flew moved it unseen.
#
# **The situation**: a 737-300 in the air with her wheels up, flown by the AI.
# G is pressed while the AI flies, so the pilot's lever, left to itself, would
# be down and hers up; then she is taken back. Her gear must still be up, and
# the pilot flying. And pressed once more after that, it must be down.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")
set(_plain --headless --gpu-driver "${DRIVER}" --size 320x200 --imagery off --buildings off
           --aircraft 737-300)

# The relay passes the server's output on as errors, so the client's is its own.
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})
set(_cases 0)
foreach(_again 0 1)
    set(_g)
    set(_later)
    if(_again)
        set(_g --press-after 5 G)
        set(_later --press-after 14 G)
    endif()
    # Alone.
    glideslope_execute_process(
        COMMAND "${CLIENT}" ${_plain} --autopilot --press-after 1 G --press-after 3 A ${_g}
                --shot-at 840 --shot "${WORK}/alone-${_again}.bmp"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    glideslope_skip_when_not_downloaded("${_rc}" "${_err}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "glideslope exited ${_rc}\n${_out}\n${_err}")
    endif()
    if(NOT _out MATCHES "pressed G, [^\n]*\n(.*\n)?glideslope: pressed A" OR
       NOT _out MATCHES "alone, [^\n]*, pilot, gear lever ${_again}\n")
        message(FATAL_ERROR "alone, with G pressed ${_again} times after she was taken back, "
                            "her lever is not at ${_again}:\n${_out}")
    endif()
    math(EXPR _cases "${_cases} + 1")

    # On a server.
    set(_ready "${WORK}/ready.txt")
    set(_store "${WORK}/gear.sqlite")
    file(REMOVE "${_ready}" "${_store}")
    file(WRITE "${WORK}/air.plan" "aircraft 737-300\nstart -33.98 151.18 5000 0 230\n"
                                  "waypoint NORTH -33.0 151.18 5000 230\n")
    glideslope_execute_process(
        COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly
                --store "${_store}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
        message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
    endif()
    set(_key "${CMAKE_MATCH_1}")
    glideslope_run_programs(
        COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 0 --headless
                --players 1 --data "${DATA}" --timeout 30 --store "${_store}"
                --plan "${WORK}/air.plan" --ready-file "${_ready}"
        COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 0 --jitter 0 --loss 0
                --seed 1 --until-input-ends --seconds 600
        COMMAND "${CLIENT}" ${_plain} --server 127.0.0.1 ${_relay} --server-key "${_key}"
                --after-ready "${_ready}" --press-after 2 A --press-after 6 G
                --press-after 9 A ${_later}
                --shot-at 2160 --shot "${WORK}/server-${_again}.bmp"
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
    list(GET _rcs 0 _first_rc)
    list(GET _rcs 2 _last_rc)
    if(NOT _first_rc EQUAL 0 OR NOT _last_rc EQUAL 0)
        message(FATAL_ERROR "the server exited ${_first_rc} and the client ${_last_rc}:\n"
                            "${_out}\n${_err}")
    endif()
    # **The situation built, or the test says not**: every press on one clock,
    # and G once the AI had her. Handed over on the client's ticks and G
    # pressed on the session's clock, a slow client pressed G first, and put
    # the gear down itself (CI run 53268202888, Windows debug).
    if(NOT _out MATCHES "the server says the AI has aircraft 0\n.*pressed G, [^\n]*\n.*asked for aircraft 0 to be handed to its pilot\n.*the server says the pilot has aircraft 0\n")
        message(FATAL_ERROR "G was not pressed while the AI flew her, and then she taken "
                            "back:\n${_out}\n${_err}")
    endif()
    if(_again)
        set(_gear "DOWN")
    else()
        set(_gear "UP")
    endif()
    # The last thing it read, at the shot: it says what it reads while the AI
    # flies too.
    string(REGEX MATCHALL "the HUD reads GEAR [A-Z]+" _read "${_out}")
    list(POP_BACK _read _last)
    if(NOT _out MATCHES "the server says the pilot has it, and has flown it by inputs sent since it was taken back" OR
       NOT _last STREQUAL "the HUD reads GEAR ${_gear}")
        message(FATAL_ERROR "on a server, with G pressed ${_again} times after she was taken "
                            "back, her gear is not ${_gear}:\n${_out}\n${_err}")
    endif()
    math(EXPR _cases "${_cases} + 1")
endforeach()
if(NOT _cases EQUAL 4)
    message(FATAL_ERROR "${_cases} cases were flown, not four")
endif()
message(STATUS "taken back with her gear up in four cases, alone and on a server: it stayed "
               "up, and went down where G was pressed after")
