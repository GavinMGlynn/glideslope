# client_ends_with_no_fetcher.cmake - a predicting client lets go of its
# air's tile fetcher before it ends, and a client that did not would say so
# and fail.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope_cli>
#         -DDATA=<data dir> -DCACHE=<downloads dir> -DWORK=<scratch> -DPORT=<a port>
#         -P client_ends_with_no_fetcher.cmake
#
# **Why** (CI nightly 47448069037): glideslope_cli kept the ground its
# prediction flies over - and with it the air's tile fetcher,
# world::TilesAhead, and its thread - in a global, destroyed only after
# exit()'s other cleanup. On Ubuntu 24.04 that is after OpenSSL 3.0's own
# atexit cleanup, which deletes its thread-stop key under the live thread:
# everything OpenSSL kept for that thread leaked, and LeakSanitizer failed the
# client whenever the thread had fetched. Rocky's OpenSSL 3.5.8 runs no such
# cleanup at exit, so the leak itself is not seen here.
#
# **So the order is pinned, not the leak**: every program ends through
# frontend::no_fetcher_left (frontend/fetchers_left.hpp), which counts the
# TilesAhead alive (world::TilesAhead::alive) and, with any, says so and ends
# 1. Two cases, each its own server and one client predicting over the
# ground:
#
# - as it is: client and server exit 0 and nothing is said;
# - with `--test-keep-ground`, which keeps the global as it was kept
#   before: the client says one fetcher is still alive and exits 1 -
#   the check seen to fail on the situation it is for, every run, so that a
#   green first half is not a check that never fires.
#
# **Left out**: `--stovl-land` makes the same global through the same
# prepare_stovl_ground and is let go of by the same line; it needs a STOVL
# aircraft's server, and adds no second way to end.
#
# Without the DEM's tiles downloaded it reports itself skipped (exit 77),
# never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)

set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
file(MAKE_DIRECTORY "${WORK}")
set(_store "${WORK}/store.sqlite")
file(REMOVE "${_store}")
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")

set(_said "still alive at the program's end")
foreach(_case IN ITEMS let_go kept)
    if(_case STREQUAL "kept")
        set(_keep --test-keep-ground)
    else()
        set(_keep "")
    endif()
    glideslope_execute_process(
        COMMAND "${CLIENT}" connect "127.0.0.1:${PORT}" "${_key}" 2 --after 1 --predict
                --gear up ${_keep}
        COMMAND "${SERVER}" --port ${PORT} --seconds 300 --until-empty --ai 1 --headless
                --players 1 --data "${DATA}" --timeout 30 --store "${_store}"
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    port_listened("${_out}" "${_err}")
    list(GET _rcs 0 _client_rc)
    list(GET _rcs 1 _server_rc)
    glideslope_skip_when_not_downloaded("${_server_rc}" "${_err}")
    glideslope_skip_when_not_downloaded("${_client_rc}" "${_err}")
    if(NOT _server_rc STREQUAL "0")
        message(FATAL_ERROR "[${_case}] the server exited ${_server_rc}:\n${_out}\n${_err}")
    endif()
    if(_err MATCHES "the collision ground could not be had")
        message(FATAL_ERROR "[${_case}] the client had no ground, so no fetcher to end:\n"
                            "${_err}")
    endif()
    if(_case STREQUAL "let_go")
        if(NOT _client_rc STREQUAL "0" OR _err MATCHES "${_said}")
            message(FATAL_ERROR "the client did not end with its tile fetcher gone "
                                "(exit ${_client_rc}):\n${_out}\n${_err}")
        endif()
    else()
        if(NOT _client_rc STREQUAL "1"
           OR NOT _err MATCHES "glideslope_cli: 1 of the air's tile fetchers ${_said}")
            message(FATAL_ERROR "the client that kept its ground did not say its fetcher "
                                "was alive and end 1 (exit ${_client_rc}):\n${_out}\n${_err}")
        endif()
    endif()
    message(STATUS "[${_case}] client exit ${_client_rc}, server exit ${_server_rc}")
endforeach()
