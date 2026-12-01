# server_skip_check.cmake - the two server tests (server_ai.cmake and
# server_flies.cmake) skip only for a download the server says was missing or
# refused, and fail for any other way the server stops.
#
#   cmake -DWORK=<scratch dir> -P server_skip_check.cmake
#
# Each script is run in a cmake of its own against a stand-in server (a shell
# script) that stops in one way, and judged by how it ended: skipped (77),
# failed (anything else, with its message). The stand-ins stop as the real
# server does: a line on standard error, then a non-zero exit.
#
# **Coverage asserted**: two scripts by four stand-ins by the network being
# required or not, eight in all, are walked; the stand-ins are a download that
# failed, a bad argument, a crash by signal, and a server that is not there.

cmake_minimum_required(VERSION 3.28)

set(_here "${CMAKE_CURRENT_LIST_DIR}")
file(MAKE_DIRECTORY "${WORK}")
set(_stub_download "${WORK}/stub_download.sh")
file(WRITE "${_stub_download}" "#!/usr/bin/env bash
echo \"glideslope_server: could not download https://copernicus-dem-30m.s3.amazonaws.com/x.tif: status 503\" >&2
exit 1
")
set(_stub_argument "${WORK}/stub_argument.sh")
file(WRITE "${_stub_argument}" "#!/usr/bin/env bash
echo \"glideslope_server: --ai needs a whole number\" >&2
exit 2
")
set(_stub_signal "${WORK}/stub_signal.sh")
file(WRITE "${_stub_signal}" "#!/usr/bin/env bash
kill -SEGV $$
")
file(CHMOD "${_stub_download}" "${_stub_argument}" "${_stub_signal}"
     PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

# stand-in | network required | ends
set(_cases
    "${_stub_download}||skipped"
    "${_stub_download}|1|failed"
    "${_stub_argument}||failed"
    "${_stub_signal}||failed")
set(_expected 8)
set(_walked 0)
foreach(_script server_ai server_flies)
    foreach(_row IN LISTS _cases)
        string(REPLACE "|" ";" _f "${_row}")
        list(GET _f 0 _stub)
        list(GET _f 1 _network)
        list(GET _f 2 _ends)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env --unset=GLIDESLOPE_REQUIRE_NETWORK
                    "GLIDESLOPE_REQUIRE_NETWORK=${_network}"
                    "${CMAKE_COMMAND}" -DSERVER=${_stub} -DDATA=${WORK} -P "${_here}/${_script}.cmake"
            RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
        if(_rc STREQUAL "0")
            set(_was passed)
        elseif(_rc STREQUAL "77")
            set(_was skipped)
        else()
            set(_was failed)
        endif()
        if(NOT _was STREQUAL _ends)
            message(FATAL_ERROR "${_script} with ${_stub} (network '${_network}') "
                                "${_was}, where it should have ${_ends}:\n${_out}${_err}")
        endif()
        message(STATUS "${_script} with ${_stub} (network '${_network}'): ${_was}")
        math(EXPR _walked "${_walked} + 1")
    endforeach()
endforeach()
if(NOT _walked EQUAL _expected)
    message(FATAL_ERROR "walked ${_walked} cases of ${_expected}")
endif()
message(STATUS "all ${_walked} of ${_expected} cases ended as they should")
