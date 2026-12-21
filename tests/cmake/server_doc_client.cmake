# server_doc_client.cmake - a client written from docs/TRANSPORT.md alone
# completes a session with the server.
#
#   cmake -DSERVER=<glideslope_server> -DDOC_CLIENT=<glideslope_doc_client>
#         -DSOURCE=<doc_client.cpp> -DDATA=<data dir> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -P server_doc_client.cmake
#
# **The transport item's own verification.** tests/doc_client/doc_client.cpp
# was written by somebody who read docs/TRANSPORT.md and the Noise
# specification and nothing else of this project - not its source, not its
# tests - using libsodium and the operating system's sockets. If it completes
# a session, the document is enough to write a client from; if the document
# drifts from the code, this is where it shows.
#
# **A session, completed**: the handshake, state updates read and the client's
# own aircraft found in them, the server's knocks answered, and inputs flown -
# full left aileron held, which rolls the aeroplane past 90 degrees, which no
# AI pilot on a flight plan would do (see server_fly.cmake for why that bar).
#
# It needs the DEM's tiles, so without the network it reports itself skipped
# (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **Its port held machine-wide** while it runs (port_lock.cmake): another
# build's run of this test on the same port waits for it.
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

# **Nothing of this project in it.** A client that included the project's own
# headers would be written from the code, not the document.
file(STRINGS "${SOURCE}" _includes REGEX "^[ \t]*#[ \t]*include")
set(_counted 0)
foreach(_line IN LISTS _includes)
    math(EXPR _counted "${_counted} + 1")
    if(NOT _line MATCHES "<[^>]+>")
        message(FATAL_ERROR "the document's client includes something of its own "
                            "or of this project's: ${_line}")
    endif()
    if(_line MATCHES "glideslope|<(net|sim|world|gfx|platform|ui|frontend)/")
        message(FATAL_ERROR "the document's client includes this project: ${_line}")
    endif()
endforeach()
if(_counted EQUAL 0)
    message(FATAL_ERROR "no includes read from ${SOURCE}")
endif()

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
set(_store "${WORK}/doc_client.sqlite")
file(REMOVE "${_store}")

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

# The terrain first, alone, so the client is not waiting on a download.
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")

# The server last, so that what it says is what is read; the client says
# what it did on standard error. The server stops when the client has gone,
# with a timeout of two minutes it cannot have been let go by: a client that
# says goodbye as the document says is let go for it.
glideslope_execute_process(
    COMMAND "${DOC_CLIENT}" "127.0.0.1:${PORT}" "${_key}" 8
    COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
            --data "${DATA}" --timeout 120 --store "${_store}"
    RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _served ERROR_VARIABLE _out)
port_listened("${_served}" "${_out}")
if(NOT _rcs STREQUAL "0;0")
    message(FATAL_ERROR "the exit codes were ${_rcs}, the document's client's first:\n"
                        "${_out}\n${_served}")
endif()
set(_err "${_out}")
if(NOT _served MATCHES "let go [0-9.:]+ after it said it was leaving")
    message(FATAL_ERROR "the server did not let the document's client go for its "
                        "goodbye:\n${_served}")
endif()

foreach(_said IN ITEMS "handshake complete" "state updates received: [1-9][0-9]*"
                       "my aircraft is number [0-9]+" "pings answered: [1-9][0-9]*"
                       "said goodbye")
    if(NOT _out MATCHES "${_said}")
        message(FATAL_ERROR "the document's client never said '${_said}':\n${_out}\n${_err}")
    endif()
endforeach()
if(NOT _out MATCHES "sent ([0-9]+) input frames, the server applied ([0-9]+)")
    message(FATAL_ERROR "the document's client said nothing about its inputs:\n${_out}")
endif()
set(_sent ${CMAKE_MATCH_1})
set(_applied ${CMAKE_MATCH_2})
if(_sent LESS 20 OR _applied EQUAL 0)
    message(FATAL_ERROR "the document's client sent ${_sent} input frames and the "
                        "server applied ${_applied}")
endif()
if(NOT _out MATCHES "my aircraft rolled to ([-0-9]+) degrees")
    message(FATAL_ERROR "the document's client never saw its own aircraft roll:\n${_out}")
endif()
set(_roll ${CMAKE_MATCH_1})
if(_roll LESS 0)
    math(EXPR _roll "0 - ${_roll}")
endif()
if(_roll LESS 90)
    message(FATAL_ERROR "the document's client held full aileron and its aircraft "
                        "reached ${_roll} degrees of bank, not past 90")
endif()
message(STATUS "a client written from TRANSPORT.md completed a session: ${_sent} input "
               "frames sent, ${_applied} applied, rolled to ${_roll} degrees")
