# release_files.cmake - a release is gathered whole or refused
# (tools/release_files.sh).
#
#   cmake -DBASH=<bash> -DSCRIPT=<tools/release_files.sh> -DWORK=<scratch dir>
#         -P release_files.cmake
#
# Made packages of a few bytes, laid out as package.yml's artifacts download.
# Whole, they gather into five files, SHA256SUMS naming the four packages with
# their sums. Then, for each of the four packages in turn: missing, its
# .sha256 missing, changed after its sum was taken, and there twice - sixteen
# faults, each refused naming that package, with nothing left behind. And
# packages of another version than the tag's are refused.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

if(NOT BASH)
    message(STATUS "no bash here, so this is skipped")
    cmake_language(EXIT 77)
endif()

set(_packages
    "package-linux/glideslope-1.2.3-linux-x86_64.tar.gz"
    "package-linux-appimage/glideslope-1.2.3-x86_64.AppImage"
    "package-macos/glideslope-1.2.3-macos-arm64.tar.gz"
    "package-windows/glideslope-1.2.3-windows-x64.zip")
set(_in "${WORK}/downloaded")
set(_to "${WORK}/release")

function(lay_out)
    file(REMOVE_RECURSE "${WORK}")
    foreach(_package IN LISTS _packages)
        get_filename_component(_name "${_package}" NAME)
        file(WRITE "${_in}/${_package}" "what ${_name} holds\n")
        file(SHA256 "${_in}/${_package}" _sum)
        file(WRITE "${_in}/${_package}.sha256" "${_sum}  ${_name}\n")
    endforeach()
endfunction()

function(gather version rc_var said_var)
    glideslope_execute_process(COMMAND "${BASH}" "${SCRIPT}" "${_in}" "${version}" "${_to}"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    set(${rc_var} "${_rc}" PARENT_SCOPE)
    set(${said_var} "${_out}${_err}" PARENT_SCOPE)
endfunction()

lay_out()
gather(1.2.3 _rc _said)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "four whole packages were refused: ${_said}")
endif()
file(GLOB _made RELATIVE "${_to}" "${_to}/*")
list(LENGTH _made _count)
if(NOT _count EQUAL 5)
    message(FATAL_ERROR "the release holds ${_count} files, not five: ${_made}")
endif()
file(READ "${_to}/SHA256SUMS" _sums)
foreach(_package IN LISTS _packages)
    get_filename_component(_name "${_package}" NAME)
    file(SHA256 "${_to}/${_name}" _sum)
    string(FIND "${_sums}" "${_sum}  ${_name}\n" _at)
    if(_at EQUAL -1)
        message(FATAL_ERROR "SHA256SUMS does not give ${_name}'s sum:\n${_sums}")
    endif()
endforeach()

set(_refused 0)
foreach(_package IN LISTS _packages)
    get_filename_component(_name "${_package}" NAME)
    foreach(_fault missing unsummed changed twice)
        lay_out()
        if(_fault STREQUAL "missing")
            file(REMOVE "${_in}/${_package}")
            set(_why "no ${_name} among the packages")
        elseif(_fault STREQUAL "unsummed")
            file(REMOVE "${_in}/${_package}.sha256")
            set(_why "${_name} has no .sha256 beside it")
        elseif(_fault STREQUAL "changed")
            file(APPEND "${_in}/${_package}" "and more")
            set(_why "and its .sha256 says")
        else()
            file(COPY "${_in}/${_package}" DESTINATION "${_in}/another")
            set(_why "${_name} is there more than once")
        endif()
        gather(1.2.3 _rc _said)
        string(FIND "${_said}" "${_why}" _at)
        string(FIND "${_said}" "${_name}" _named)
        if(NOT _rc EQUAL 1 OR _at EQUAL -1 OR _named EQUAL -1 OR EXISTS "${_to}")
            message(FATAL_ERROR "${_name} ${_fault}: expected to be refused (${_why}) and "
                                "nothing left, got ${_rc}: ${_said}")
        endif()
        math(EXPR _refused "${_refused} + 1")
    endforeach()
endforeach()
if(NOT _refused EQUAL 16)
    message(FATAL_ERROR "${_refused} faults refused, not sixteen")
endif()

lay_out()
gather(1.2.4 _rc _said)
if(NOT _rc EQUAL 1)
    message(FATAL_ERROR "packages of 1.2.3 were taken for 1.2.4's: ${_rc}: ${_said}")
endif()
message(STATUS "five files gathered; ${_refused} faults and another version's packages refused")
