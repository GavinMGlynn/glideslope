# server_answer_lost.cmake - a client whose first handshake answer is lost
# joins on the answer to its resent copy, and counts from the copy the server
# heard first.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DIMPAIR=<glideslope_impair> -DWORK=<a scratch directory>
#         -DPORT=<a port> -P server_answer_lost.cmake
#
# **Built, not hoped for**: the relay in front of the server drops the
# server's first `HANDSHAKE_RESPONSE` (`--drop-first-responses 1`). The
# client resends its initiation, numbered one more (since protocol 37), and
# the server must take that for the same initiation - matched on its Noise
# message, not the whole body - and answer it with the answer it made for
# the copy it heard first. Matched on the body, the resend is a different
# initiation from an address with a session, dropped without a word, and the
# client never joins. And the copy the client says it counts from is the one
# the server says made its session: the answer says the copy heard first,
# not the copy it answers.
#
# It needs no network and no data, so it never skips.

cmake_minimum_required(VERSION 3.28)

# **Its port held machine-wide** while it runs (port_lock.cmake), and the
# relay's.
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

set(_store "${WORK}/answer_lost.sqlite")
set(_ready "${WORK}/listening")
file(REMOVE "${_store}" "${_ready}")
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")
math(EXPR _relay "${PORT} + 1")
port_lock_hold(${_relay})

# The client waits for the server's ready file, written once it listens, so
# that its first copy is not lost to a server not yet there; the server's
# standard output goes to the relay, which passes it to standard error and
# stops when it ends.
glideslope_execute_process(
    COMMAND "${CLIENT}" connect "127.0.0.1:${_relay}" "${_key}" 2 --after-ready "${_ready}"
    COMMAND "${SERVER}" --port ${PORT} --seconds 120 --until-empty --ai 0 --test-nothing-to-fly
            --headless --timeout 30 --store "${_store}" --ready-file "${_ready}"
    COMMAND "${IMPAIR}" ${_relay} "127.0.0.1:${PORT}" --delay 0 --jitter 0 --loss 0 --seed 1
            --until-input-ends --seconds 300 --drop-first-responses 1
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
port_listened("${_out}" "${_err}")
if(NOT _out MATCHES "impair: 1 of the first 1 handshake answers from the server dropped")
    message(FATAL_ERROR "the relay did not drop the server's first answer:\n${_out}\n${_err}")
endif()
if(NOT _rcs STREQUAL "0;0;0")
    message(FATAL_ERROR "with its first answer lost, the client did not join and stay (exit "
                        "codes ${_rcs}): the server did not answer its resent copy:\n"
                        "${_out}\n${_err}")
endif()
if(NOT _err MATCHES "the initiation from [0-9.:]+ made its session on copy ([0-9]+), the first heard")
    message(FATAL_ERROR "the server did not say which copy made the session:\n${_err}")
endif()
set(_server_copy "${CMAKE_MATCH_1}")
if(NOT _err MATCHES "glideslope_cli: copy ([0-9]+) of its initiation heard first")
    message(FATAL_ERROR "the client did not say which copy it counts from:\n${_err}")
endif()
set(_client_copy "${CMAKE_MATCH_1}")
if(NOT _client_copy EQUAL _server_copy)
    message(FATAL_ERROR "the client counts from copy ${_client_copy}, where the server's "
                        "session was made on copy ${_server_copy}: the answer said the copy it "
                        "answered, not the one heard first:\n${_err}")
endif()
# Its first answer was lost, so it joined on the answer to a later copy.
string(REGEX MATCHALL "made its session" _made "${_err}")
list(LENGTH _made _sessions)
if(NOT _sessions EQUAL 1)
    message(FATAL_ERROR "${_sessions} sessions made for one client:\n${_err}")
endif()
message(STATUS "its first answer lost, the client joined on the answer to its resent copy, "
               "counting from copy ${_client_copy}, the one the server heard first")
