# lesson_pieces_cover.cmake - the pieces client_every_lesson.cmake is run in
# hold, between them, every lesson there is, each in one piece and only one.
#
#   cmake -DCLI=<glideslope_cli> -DDATA=<data dir> "-DPIECES=<FROM/EVERY;...>"
#         -P lesson_pieces_cover.cmake
#
# A piece FROM/EVERY holds lessons FROM, FROM + EVERY, ... of the list the
# command-line client prints, from 0 - as client_every_lesson.cmake walks
# it. **The space is the client's list**, read here, not the pieces': its
# count, and each lesson in it, against the union of the pieces, with
# nothing dropped, nothing twice and no piece outside the list.

include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

cmake_minimum_required(VERSION 3.28)

foreach(_v CLI DATA PIECES)
    if(NOT DEFINED ${_v})
        message(FATAL_ERROR "lesson_pieces_cover.cmake needs -D${_v}")
    endif()
endforeach()

glideslope_execute_process(COMMAND "${CLI}" --data "${DATA}" lessons
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _list ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0 OR NOT _list MATCHES "\n([0-9]+) lessons\n")
    message(FATAL_ERROR "glideslope_cli lessons did not list them (${_rc}):\n${_list}${_err}")
endif()
set(_there ${CMAKE_MATCH_1})
if(_there LESS 42)
    message(FATAL_ERROR "${_there} lessons listed; 42 or more wanted")
endif()

# How many pieces hold each lesson, by its place in the list.
math(EXPR _last "${_there} - 1")
foreach(_i RANGE ${_last})
    set(_held_${_i} 0)
endforeach()
list(LENGTH PIECES _pieces)
foreach(_piece IN LISTS PIECES)
    if(NOT _piece MATCHES "^([0-9]+)/([0-9]+)$")
        message(FATAL_ERROR "the piece '${_piece}' is not FROM/EVERY")
    endif()
    set(_from ${CMAKE_MATCH_1})
    set(_every ${CMAKE_MATCH_2})
    if(_every LESS 1 OR NOT _from LESS _every OR NOT _from LESS _there)
        message(FATAL_ERROR "the piece ${_piece} is not a piece of the ${_there} lessons")
    endif()
    foreach(_i RANGE ${_from} ${_last} ${_every})
        math(EXPR _held_${_i} "${_held_${_i}} + 1")
    endforeach()
endforeach()

set(_once 0)
set(_wrong "")
foreach(_i RANGE ${_last})
    if(_held_${_i} EQUAL 1)
        math(EXPR _once "${_once} + 1")
    else()
        math(EXPR _n "${_i} + 1")
        string(APPEND _wrong " lesson ${_n} in ${_held_${_i}} pieces;")
    endif()
endforeach()
message(STATUS "${_pieces} pieces hold ${_once} of the ${_there} lessons once each")
if(NOT _once EQUAL _there)
    message(FATAL_ERROR "${_once} of the ${_there} lessons in one piece each:${_wrong}")
endif()
