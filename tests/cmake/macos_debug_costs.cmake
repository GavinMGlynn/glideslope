# Every test macOS debug runs is in its cost table, measured.
#
#   -DROOT=<source> -DBUILD=<a configured build> [-DTABLE=<file>] [-DEXEMPT=<file>] -P macos_debug_costs.cmake
#
# tools/ci_shard.cmake costs a test its table does not name at 60 s and only
# warns of it. 110 such tests held a night's macOS debug shards at 33.7 of
# their 33.75 minutes until they went from nine to ten. So here, of every
# test of BUILD: it is in tests/ci_costs/macos-debug.txt (measured), or
# tests/ci_costs/macos-debug.exempt names it as one macOS debug never runs or
# one too new to be measured, with the reason. Anything else fails. The file
# is held to the build as well: a line that names no test, or one the table
# measures, fails, so an exemption does not outlive its reason.
#
# The build's list is not macOS's: a test macOS alone registers is in the
# table and not here, and costs nothing to check.

cmake_minimum_required(VERSION 3.28)
foreach(_v ROOT BUILD)
    if(NOT DEFINED ${_v})
        message(FATAL_ERROR "-D${_v}= is needed")
    endif()
endforeach()
if(NOT DEFINED TABLE)
    set(TABLE ${ROOT}/tests/ci_costs/macos-debug.txt)
endif()
if(NOT DEFINED EXEMPT)
    set(EXEMPT ${ROOT}/tests/ci_costs/macos-debug.exempt)
endif()

execute_process(COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${BUILD} -N
    OUTPUT_VARIABLE _listing RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ctest -N of ${BUILD} failed (${_rc})")
endif()
string(REGEX MATCHALL "Test +#[0-9]+: [^\n]+" _lines "${_listing}")
set(_names "")
foreach(_l IN LISTS _lines)
    string(REGEX REPLACE "^Test +#[0-9]+: +" "" _l "${_l}")
    string(STRIP "${_l}" _l)
    list(APPEND _names ${_l})
endforeach()
list(LENGTH _names _count)
if(_count LESS 1000)
    message(FATAL_ERROR "macos_debug_costs: only ${_count} tests in ${BUILD}: is it configured?")
endif()

file(STRINGS ${TABLE} _table_lines REGEX "^[0-9]+ ")
set(_table "")
foreach(_l IN LISTS _table_lines)
    if(_l MATCHES "^[0-9]+ ([^ ]+)$")
        list(APPEND _table ${CMAKE_MATCH_1})
    endif()
endforeach()
list(LENGTH _table _table_n)

set(_never "")      # regexes
set(_estimated "")  # names
file(STRINGS ${EXEMPT} _ex_lines REGEX "^(never|estimated) ")
foreach(_l IN LISTS _ex_lines)
    if(_l MATCHES "^never ([^ ]+) (.+)$")
        list(APPEND _never ${CMAKE_MATCH_1})
    elseif(_l MATCHES "^estimated ([^ ]+) (.+)$")
        list(APPEND _estimated ${CMAKE_MATCH_1})
    else()
        message(FATAL_ERROR "macos_debug_costs: '${_l}' in ${EXEMPT} has no reason")
    endif()
endforeach()

set(_problems "")
set(_measured 0)
set(_never_n 0)
set(_estimated_n 0)
set(_unmeasured "")
set(_never_hit "")
foreach(_n IN LISTS _names)
    if(_n IN_LIST _table)
        math(EXPR _measured "${_measured} + 1")
        continue()
    endif()
    set(_done FALSE)
    set(_i 0)
    foreach(_re IN LISTS _never)
        if(_n MATCHES "${_re}")
            list(APPEND _never_hit ${_i})
            math(EXPR _never_n "${_never_n} + 1")
            set(_done TRUE)
            break()
        endif()
        math(EXPR _i "${_i} + 1")
    endforeach()
    if(NOT _done AND _n IN_LIST _estimated)
        math(EXPR _estimated_n "${_estimated_n} + 1")
        set(_done TRUE)
    endif()
    if(NOT _done)
        list(APPEND _unmeasured ${_n})
    endif()
endforeach()

if(_unmeasured)
    list(LENGTH _unmeasured _un)
    list(JOIN _unmeasured "\n  " _list)
    string(APPEND _problems "${_un} tests are unmeasured, in neither ${TABLE} nor ${EXEMPT}:\n  ${_list}\n")
endif()
# The file is held to the build and the table.
set(_i 0)
foreach(_re IN LISTS _never)
    if(NOT _i IN_LIST _never_hit)
        # A pattern may only match tests the table measures (a test it names is
        # measured, whatever this says): that is a pattern for nothing.
        string(APPEND _problems "'never ${_re}' matches no unmeasured test of the build\n")
    endif()
    math(EXPR _i "${_i} + 1")
endforeach()
foreach(_e IN LISTS _estimated)
    if(_e IN_LIST _table)
        string(APPEND _problems "'estimated ${_e}' is measured in the table now: remove it from ${EXEMPT}\n")
    elseif(NOT _e IN_LIST _names)
        string(APPEND _problems "'estimated ${_e}' is not a test of the build\n")
    endif()
endforeach()
if(_problems)
    message(FATAL_ERROR "macos_debug_costs:\n${_problems}")
endif()
math(EXPR _sum "${_measured} + ${_never_n} + ${_estimated_n}")
if(NOT _sum EQUAL _count)
    message(FATAL_ERROR "macos_debug_costs: ${_count} tests, but ${_sum} accounted for")
endif()
message(STATUS "macos_debug_costs: all ${_count} tests of the build: ${_measured} measured, ${_never_n} never run on macOS debug, ${_estimated_n} too new to be measured")
