# client_online_window.cmake - the client with the window joins the server
# server.txt names.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DDATA=<data>
#         -DWORK=<scratch> -DPORT=<a port> -DDRIVER=<gpu driver>
#         -P client_online_window.cmake
#
# **Why this is separate from `client_online.cmake`.** That one flies
# `glideslope_cli`, which needs no GPU and runs everywhere. This one is the
# program a person actually flies, and it draws - so it needs a GPU driver and
# reports itself skipped where there is none. Both matter: for most of this
# project's life `--online` worked only in the command-line client, which is
# no use at all to somebody who flies rather than types.
#
# The client is run with `--shot`, so it draws two frames and stops rather
# than waiting for somebody to close a window.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(_store "${WORK}/online-window.sqlite")
set(_txt "${WORK}/window-server.txt")
set(_shot "${WORK}/online-window.bmp")
file(REMOVE "${_store}" "${_txt}" "${_shot}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

file(WRITE "${_txt}" "# the club's server\n\n127.0.0.1 ${PORT} ${_key}\n")
set(ENV{GLIDESLOPE_SERVER_TXT} "${_txt}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port ${PORT} --seconds 30 --ai 0 --test-nothing-to-fly --headless
            --timeout 60 --store "${_store}"
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 320x240
            --shot "${_shot}" --shot-at 2 --online
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")

if(NOT EXISTS "${_shot}")
    if(_err MATCHES "no GPU|could not|device")
        glideslope_cannot_draw("${_err}")
    endif()
    message(FATAL_ERROR "the client drew nothing:\n${_err}\n${_out}")
endif()
glideslope_judge_leaks("${_err}")

if(NOT _out MATCHES "server.txt: 127.0.0.1 port ${PORT}")
    message(FATAL_ERROR "the client did not read server.txt:\n${_out}")
endif()
if(NOT _out MATCHES "session with ([0-9a-f]+)\n")
    message(FATAL_ERROR "the client with the window completed no session:\n${_out}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL _key)
    message(FATAL_ERROR "it joined ${CMAKE_MATCH_1}, and server.txt names ${_key}")
endif()
# A server with nothing to fly (`--test-nothing-to-fly`) gives nobody an aircraft, and the
# client says so and flies alone rather than waiting for ever.
if(NOT _out MATCHES "the server gave this client no aircraft; flying alone")
    message(FATAL_ERROR "the client did not say it was given no aircraft:\n${_out}")
endif()

if(NOT _out MATCHES "glideslope: said goodbye to the server")
    message(FATAL_ERROR "the client with the window left without saying goodbye:\n${_out}")
endif()

# **And the server let it go for its goodbye, at once.** The same again with
# the server last, so that what it said is what is read, and with a timeout
# of two minutes it cannot have been let go by: the server stops when
# everybody who joined has gone, and says when that was on its own clock.
file(REMOVE "${_shot}")
glideslope_execute_process(
    COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 320x240
            --shot "${_shot}" --shot-at 2 --online
    COMMAND "${SERVER}" --port ${PORT} --seconds 600 --until-empty --ai 0 --test-nothing-to-fly --headless
            --timeout 120 --store "${_store}"
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
# The server must finish well. The client must too, but for the leak
# sanitizer's exit, which a sanitized build gives for leaks in libraries
# loaded at run time; those are judged as the first run's are, and any of
# glideslope's fails.
list(GET _rcs 0 _client_rc)
list(GET _rcs 1 _server_rc)
if(NOT _server_rc EQUAL 0)
    message(FATAL_ERROR "the server of the second run exited ${_server_rc}:\n${_out}")
endif()
if(NOT _client_rc EQUAL 0)
    if(NOT _err MATCHES "LeakSanitizer: detected memory leaks")
        message(FATAL_ERROR "the client of the second run exited ${_client_rc}:\n${_err}")
    endif()
    glideslope_judge_leaks("${_err}")
endif()
if(NOT EXISTS "${_shot}")
    message(FATAL_ERROR "the client drew nothing the second time:\n${_err}\n${_out}")
endif()
if(_out MATCHES "of silence")
    message(FATAL_ERROR "the client with the window was let go for its silence, so "
                        "its goodbye was not heard:\n${_out}")
endif()
if(NOT _out MATCHES "let go [0-9.:]+ after it said it was leaving, ([0-9.]+) s after it was admitted")
    message(FATAL_ERROR "the server did not let the client with the window go for "
                        "its goodbye:\n${_out}")
endif()
set(_stayed "${CMAKE_MATCH_1}")
if(NOT _out MATCHES "everybody who joined has gone, ([0-9.]+) s in")
    message(FATAL_ERROR "the server did not stop when the client had gone:\n${_out}")
endif()

message(STATUS "the client with the window joined ${_key} from server.txt, "
               "still drew its frame, and said goodbye: let go ${_stayed} s after "
               "it was admitted, with a timeout of 120")
