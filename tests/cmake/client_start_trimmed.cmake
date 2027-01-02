# client_start_trimmed.cmake - the window client flown alone, no server and no
# hand on her, starts every aircraft in the air level and keeps her there.
#
#   cmake -DCLIENT=<glideslope> -DCLI=<glideslope_cli> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DDRIVER=<its GPU driver> -P client_start_trimmed.cmake
#
# **Why.** A server trims a player's aircraft and holds the trim until her
# first input; until 2027-01-02 the client flying alone did not trim her at
# all, so the first thing a player saw was a Cessna that, left alone, pitched
# up past 25 degrees in five seconds. Every aircraft the program lists is
# flown ten seconds untouched: within 100 ft of where she started, and no
# more than 5 degrees of bank; and her nose within 15 degrees of level, since
# each flies at some angle of attack. The trims themselves are held for
# thirty seconds by every_aircraft_a_player_is_given_and_leaves_untouched_
# holds_her_start_height; this is that the client flies them.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")
glideslope_execute_process(COMMAND "${CLI}" aircraft RESULT_VARIABLE _rc
                           OUTPUT_VARIABLE _list ERROR_VARIABLE _err)
string(REGEX REPLACE "\n$" "" _list "${_list}")
string(REPLACE "\n" ";" _list "${_list}")
set(_flown 0)
foreach(_line IN LISTS _list)
    string(REGEX MATCH "^[^ ]+" _id "${_line}")
    glideslope_execute_process(
        COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 320x200
                --imagery off --buildings off --aircraft ${_id}
                --shot-at 1200 --shot "${WORK}/${_id}.bmp"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    glideslope_skip_when_not_downloaded("${_rc}" "${_err}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "glideslope exited ${_rc} flying the ${_id}\n${_err}")
    endif()
    glideslope_judge_leaks("${_err}")
    if(NOT _out MATCHES "alone, [+]?(-?[0-9]+) ft from her start, pitch (-?[0-9]+)\\.[0-9], bank (-?[0-9]+)\\.")
        message(FATAL_ERROR "the client did not say where the ${_id} was:\n${_out}")
    endif()
    set(_rose ${CMAKE_MATCH_1})
    set(_pitch ${CMAKE_MATCH_2})
    set(_bank ${CMAKE_MATCH_3})
    message(STATUS "${_id}: ${_rose} ft in ten seconds, pitch ${_pitch}, bank ${_bank}")
    if(_rose GREATER 100 OR _rose LESS -100 OR _pitch GREATER 14 OR _pitch LESS -14
       OR _bank GREATER 4 OR _bank LESS -4)
        message(FATAL_ERROR "the ${_id}, started alone and not touched, went ${_rose} ft in "
                            "ten seconds, to pitch ${_pitch} and bank ${_bank}:\n${_out}")
    endif()
    math(EXPR _flown "${_flown} + 1")
endforeach()
if(NOT _flown EQUAL 16)
    message(FATAL_ERROR "${_flown} aircraft were flown, not the sixteen there are")
endif()
