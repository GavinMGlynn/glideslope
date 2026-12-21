# test_timeouts_given.cmake - every test is told its own ctest TIMEOUT: the
# GLIDESLOPE_TEST_TIMEOUT tests/CMakeLists.txt gives it is its TIMEOUT
# property, or the presets' when it has none.
#
#   cmake -DTESTFILE=<build>/tests/CTestTestfile.cmake -DPRESETS=<CMakePresets.json>
#         -P test_timeouts_given.cmake
#
# **Why**: glideslope_run_programs (leash.cmake) ends a hung call at what is
# left of that figure, less a margin, so that the test says why before ctest
# ends it. Told a figure longer than its TIMEOUT, a test is ended by ctest
# first and says nothing; told a shorter one, it gives up on a slow machine
# sooner than ctest would. The file read is the one ctest itself reads.

cmake_minimum_required(VERSION 3.28)

file(READ "${PRESETS}" _presets)
string(JSON _count LENGTH "${_presets}" testPresets)
math(EXPR _last "${_count} - 1")
set(_default "")
foreach(_i RANGE 0 ${_last})
    string(JSON _name GET "${_presets}" testPresets ${_i} name)
    if(_name STREQUAL "test-base")
        string(JSON _default GET "${_presets}" testPresets ${_i} execution timeout)
    endif()
endforeach()
if(NOT _default MATCHES "^[0-9]+$")
    message(FATAL_ERROR "CMakePresets.json's test-base has no timeout ('${_default}')")
endif()

file(READ "${TESTFILE}" _text)
# Each test's block, from its add_test to the next: CMake versions differ in
# how they write it - CI's Windows runner's quotes the names ("..."), this
# machine's brackets them ([=[...]=]).
string(REPLACE ";" "<semicolon>" _text "${_text}")
string(REGEX MATCHALL "(^|\n)add_test\\(" _adds "${_text}")
list(LENGTH _adds _tests)
string(REPLACE "\nadd_test(" ";add_test(" _blocks "${_text}")
set(_read 0)
set(_problems "")
set(_own 0)
set(_presets_given 0)
foreach(_block IN LISTS _blocks)
    # The name bracketed, [=[...]=], or quoted, "...", as newer CMake writes it.
    if(_block MATCHES "^add_test\\(\\[=*\\[([^]]+)\\]")
        set(_test "${CMAKE_MATCH_1}")
    elseif(_block MATCHES "^add_test\\(\"([^\"]+)\"")
        set(_test "${CMAKE_MATCH_1}")
    else()
        continue()
    endif()
    string(FIND "${_block}" "set_tests_properties(" _at)
    if(_at EQUAL -1)
        string(APPEND _problems "\n  ${_test}: no properties, so no limit told")
        continue()
    endif()
    math(EXPR _read "${_read} + 1")
    string(SUBSTRING "${_block}" ${_at} -1 _props)
    string(REGEX MATCHALL "GLIDESLOPE_TEST_TIMEOUT=[0-9]+" _given "${_props}")
    list(LENGTH _given _n)
    if(NOT _n EQUAL 1)
        string(APPEND _problems "\n  ${_test}: told its limit ${_n} times, not once")
        continue()
    endif()
    string(REPLACE "GLIDESLOPE_TEST_TIMEOUT=" "" _given "${_given}")
    if(_props MATCHES "[ \t\n]TIMEOUT[ \t\n]+\"?([0-9]+)(\\.[0-9]*)?\"?")
        set(_want "${CMAKE_MATCH_1}")
        math(EXPR _own "${_own} + 1")
    else()
        set(_want "${_default}")
        math(EXPR _presets_given "${_presets_given} + 1")
    endif()
    if(NOT _given EQUAL _want)
        string(APPEND _problems "\n  ${_test}: told ${_given} s, its ctest TIMEOUT is ${_want} s")
    endif()
endforeach()
if(_tests LESS 2000 OR NOT _read EQUAL _tests)
    string(FIND "${_text}" "set_tests_properties(" _sample_at)
    if(_sample_at LESS 0)
        set(_sample_at 0)
    endif()
    string(SUBSTRING "${_text}" ${_sample_at} 400 _sample)
    message(FATAL_ERROR "${_tests} tests are added and ${_read} have their properties read: "
                        "the reading is broken, not the tests. The file has, at its first "
                        "properties:\n${_sample}")
endif()
if(_problems)
    message(FATAL_ERROR "not every test is told its own time limit:${_problems}")
endif()
message(STATUS "${_tests} of ${_tests} tests told their own time limit: ${_own} their TIMEOUT, "
               "${_presets_given} the presets' ${_default} s")
