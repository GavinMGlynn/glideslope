# githooks_pre_push_quick.cmake - the pre-push hook runs every quick test,
# however many there are.
#
#   cmake -DHOOKS=<.githooks> -DWORK=<scratch> -P githooks_pre_push_quick.cmake
#
# **Built, not hoped for.** The hook once handed ctest every quick test's name
# in one -R regular expression; after a full suite run there were so many that
# ctest answered "Expression too big" and nobody could push with the quick
# tests (2026-11-28). Here a scratch repository holds a real CMake project of
# 3000 trivial tests with long sentence names - more than that regex can hold -
# a configure of it, a cost file naming them all quick, and one test labelled
# live that fails if it is run. The hook is run as git runs it, and must report
# all 3000 passed, and must not have run the live one. Then the same with no
# cost data of the build's own (the committed figures stand in), and with no
# build at all (refused).

include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

cmake_minimum_required(VERSION 3.28)

# The hook is a bash script run from Linux or WSL, and uses ctest
# --tests-from-file, CMake 3.29's (the project's minimum is 3.28; Rocky 10's own
# CMake and the runners' are newer). Skipped, never passed, where it cannot run.
find_program(_ninja ninja)
if(CMAKE_HOST_WIN32 OR CMAKE_VERSION VERSION_LESS 3.29 OR NOT _ninja)
    message(STATUS "SKIPPED: the pre-push hook runs from Linux or WSL, with CMake 3.29 "
                   "and Ninja (this is ${CMAKE_HOST_SYSTEM_NAME}, CMake ${CMAKE_VERSION})")
    cmake_language(EXIT 77)
endif()
unset(ENV{GLIDESLOPE_PUSH_QUICK})  # a 0 in the environment would skip the hook's tests

foreach(_var GIT_ALTERNATE_OBJECT_DIRECTORIES GIT_CONFIG GIT_CONFIG_PARAMETERS
        GIT_CONFIG_COUNT GIT_OBJECT_DIRECTORY GIT_DIR GIT_WORK_TREE GIT_IMPLICIT_WORK_TREE
        GIT_GRAFT_FILE GIT_INDEX_FILE GIT_NO_REPLACE_OBJECTS GIT_REPLACE_REF_BASE GIT_PREFIX
        GIT_SHALLOW_FILE GIT_COMMON_DIR)
    unset(ENV{${_var}})
endforeach()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

set(_count 3000)
set(_cmakelists "cmake_minimum_required(VERSION 3.28)\nproject(scratch NONE)\nenable_testing()\n")
set(_costs "")
foreach(_i RANGE 1 ${_count})
    set(_name "a_quick_test_with_a_long_sentence_for_its_name_number_${_i}")
    string(APPEND _cmakelists "add_test(NAME ${_name} COMMAND \"${CMAKE_COMMAND}\" -E true)\n")
    string(APPEND _costs "${_name} 1 0.01\n")
endforeach()
string(APPEND _cmakelists
    "add_test(NAME a_live_test_that_must_not_run COMMAND \"${CMAKE_COMMAND}\" -E false)\n"
    "set_tests_properties(a_live_test_that_must_not_run PROPERTIES LABELS live)\n")
string(APPEND _costs "a_live_test_that_must_not_run 1 0.01\n")
file(WRITE "${WORK}/CMakeLists.txt" "${_cmakelists}")
file(WRITE "${WORK}/CMakePresets.json" [[{
  "version": 6,
  "configurePresets": [{"name": "linux-debug", "generator": "Ninja", "binaryDir": "${sourceDir}/build/linux-debug"}],
  "buildPresets": [{"name": "linux-debug", "configurePreset": "linux-debug"}],
  "testPresets": [{"name": "linux-debug", "configurePreset": "linux-debug"}]
}]])

function(run what)
    glideslope_execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${WORK}"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "${what} failed:\n${_out}${_err}")
    endif()
endfunction()
run("git init" git init -q -b main)
run("the scratch configure" ${CMAKE_COMMAND} --preset linux-debug)
file(WRITE "${WORK}/build/linux-debug/Testing/Temporary/CTestCostData.txt"
     "${_costs}---\n")

# As git runs it: no refs to push on its standard input. `fake` is the text a
# stand-in ctest first on PATH prints (empty: the real ctest runs).
function(run_hook fake expect)
    set(_path "$ENV{PATH}")
    if(NOT fake STREQUAL "")
        file(MAKE_DIRECTORY "${WORK}/fake")
        file(WRITE "${WORK}/fake/ctest" "#!/bin/sh\n[ \"$1\" = --version ] && echo 'ctest version 4.5.1' && exit 0\necho '${fake}'\n")
        glideslope_execute_process(COMMAND chmod +x "${WORK}/fake/ctest")
        set(_path "${WORK}/fake:${_path}")
    endif()
    glideslope_execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "GLIDESLOPE_PUSH_LOGS=${WORK}" "PATH=${_path}"
                bash "${HOOKS}/pre-push" origin "https://example.invalid/scratch.git"
        WORKING_DIRECTORY "${WORK}" INPUT_FILE /dev/null
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    set(_logs "")
    foreach(_log build tests)
        if(EXISTS "${WORK}/glideslope-pre-push-${_log}.log")
            file(READ "${WORK}/glideslope-pre-push-${_log}.log" _text)
            string(SUBSTRING "${_text}" 0 3000 _text)
            string(APPEND _logs "\n--- the hook's ${_log} log:\n${_text}")
        endif()
    endforeach()
    if(NOT _rc EQUAL 0 OR NOT _err MATCHES "${expect}")
        message(FATAL_ERROR "the pre-push hook (ctest: '${fake}') did not pass ${_count} quick "
                            "tests and say so (exit ${_rc}):\n${_out}${_err}${_logs}")
    endif()
endfunction()
run_hook("" "tests passed.* out of ${_count}\n")
# ctest 3's and ctest 4's wording of the summary, as stand-ins.
run_hook("100% tests passed, 0 tests failed out of 3000" "out of 3000\n")
run_hook("100% tests passed out of 3000" "out of 3000\n")

# **A build that has run no tests has no cost data of its own**: the quick
# tests come from CI's committed figures, "SECONDS name" under a # header, as
# tests/ci_costs/linux-debug.txt holds them - once, the hook ran none there
# and said nothing (2026-12-01).
file(REMOVE "${WORK}/build/linux-debug/Testing/Temporary/CTestCostData.txt")
set(_committed "# Seconds each test took on CI: a header the hook must pass over\n")
foreach(_i RANGE 1 ${_count})
    string(APPEND _committed "1 a_quick_test_with_a_long_sentence_for_its_name_number_${_i}\n")
endforeach()
string(APPEND _committed "1 a_live_test_that_must_not_run\n")
file(MAKE_DIRECTORY "${WORK}/tests/ci_costs")
file(WRITE "${WORK}/tests/ci_costs/linux-debug.txt" "${_committed}")
run_hook("" "taken from tests/ci_costs/linux-debug.txt.*tests passed.* out of ${_count}\n")

# **A working copy with no build is refused, not passed over**: once the hook
# exited 0 there at once, and every push from a fresh worktree went untested
# without a word (2026-12-01).
file(RENAME "${WORK}/build" "${WORK}/build-away")
glideslope_execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "GLIDESLOPE_PUSH_LOGS=${WORK}"
            bash "${HOOKS}/pre-push" origin "https://example.invalid/scratch.git"
    WORKING_DIRECTORY "${WORK}" INPUT_FILE /dev/null
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
file(RENAME "${WORK}/build-away" "${WORK}/build")
if(_rc EQUAL 0 OR NOT _err MATCHES "no build/linux-debug.*GLIDESLOPE_PUSH_QUICK=0")
    message(FATAL_ERROR "the pre-push hook, with no build/linux-debug, did not refuse "
                        "the push saying why (exit ${_rc}):\n${_out}${_err}")
endif()
message(STATUS "the pre-push hook ran all ${_count} quick tests, and not the live one, from "
               "its own cost data or the committed figures; and refused a copy with no build")
