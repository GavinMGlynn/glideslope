# hung_coverage.cmake - every call in a test's script that runs programs
# together has the test's own time limit, and fails saying what each one said
# when one hangs: every such call is glideslope_run_programs (leash.cmake),
# and none sets a TIMEOUT of its own, but for the exemptions named below.
#
#   cmake -DSCRIPTS=<tests/cmake> -P hung_coverage.cmake
#
# **Why**: a call with no time limit that hangs runs into ctest's, and ctest
# keeps nothing a killed test printed - a run on CI sat out its 900 s with an
# empty log (docs/status/2026-12-04-...). glideslope_run_programs fails it
# first, with every program's output.
#
# **Programs run together** is a call with more than one COMMAND (a
# pipeline: a client and its server, a stub and the script it serves), or one
# that names `--until-empty` (a server that waits for clients). A call that
# runs one program and ends is not one; it keeps glideslope_execute_process.
#
# **How a call is read**: from its first word, glideslope_execute_process( or
# glideslope_run_programs( at the start of a line, to its closing
# parenthesis, a parenthesis inside it at most one deep; COMMAND counted as a
# word of its own. A script whose calls are not all read that way fails
# this, as unread.

cmake_minimum_required(VERSION 3.28)

# The exemptions: script, and why its programs run together keep
# glideslope_execute_process.
set(_exempt leash_check.cmake)
set(_why_leash_check.cmake
    "its pipeline is the leash's own timeout under test, with a TIMEOUT it must reach")

# And the one call that sets a TIMEOUT of its own, to be refused.
set(_timeout_exempt hung_report_check.cmake)
set(_why_timeout_hung_report_check.cmake
    "its timeout case shows a call's own TIMEOUT refused")
set(_timeout_exempt_seen "")

file(GLOB _scripts "${SCRIPTS}/*.cmake")
list(LENGTH _scripts _script_count)
set(_problems "")
set(_together 0)
set(_scripts_together 0)
set(_alone 0)
set(_exempt_calls 0)
set(_exempt_seen "")
set(_call "(^|\n)[ \t]*(glideslope_execute_process|glideslope_run_programs)[ \t]*\\(")
foreach(_path IN LISTS _scripts)
    get_filename_component(_name "${_path}" NAME)
    if(_name STREQUAL "leash.cmake")
        continue()  # their definitions, not calls
    endif()
    file(READ "${_path}" _text)
    string(REGEX MATCHALL "${_call}" _starts "${_text}")
    list(LENGTH _starts _start_count)
    if(_start_count EQUAL 0)
        continue()
    endif()
    # Each call whole. A ";" in a call would split the list MATCHALL makes,
    # so they are read as another character first.
    string(REPLACE ";" "<semicolon>" _text "${_text}")
    string(REGEX MATCHALL "${_call}([^()]|\\([^()]*\\))*\\)" _calls "${_text}")
    list(LENGTH _calls _call_count)
    if(NOT _call_count EQUAL _start_count)
        string(APPEND _problems "\n  ${_name}: ${_start_count} calls begin, ${_call_count} "
                                "read whole - unread")
        continue()
    endif()
    set(_here 0)
    foreach(_c IN LISTS _calls)
        # Its words, comments aside.
        string(REGEX REPLACE "#[^\n]*" "" _words "${_c}")
        string(REGEX MATCHALL "(^|[ \t\n(])COMMAND[ \t\n]" _commands "${_words}")
        list(LENGTH _commands _command_count)
        set(_is_together FALSE)
        if(_command_count GREATER 1 OR _words MATCHES "--until-empty")
            set(_is_together TRUE)
        endif()
        set(_is_run_programs FALSE)
        if(_words MATCHES "glideslope_run_programs[ \t]*\\(")
            set(_is_run_programs TRUE)
        endif()
        if(_is_run_programs AND _words MATCHES "[ \t\n(]TIMEOUT[ \t\n)]"
           AND _name IN_LIST _timeout_exempt AND NOT _name IN_LIST _timeout_exempt_seen)
            list(APPEND _timeout_exempt_seen "${_name}")
        elseif(_is_run_programs AND _words MATCHES "[ \t\n(]TIMEOUT[ \t\n)]")
            string(APPEND _problems "\n  ${_name}: a glideslope_run_programs call sets a "
                                    "TIMEOUT: its limit is the test's own")
        endif()
        if(_is_run_programs)
            math(EXPR _here "${_here} + 1")
        endif()
        if(_is_together)
            if(_name IN_LIST _exempt)
                math(EXPR _exempt_calls "${_exempt_calls} + 1")
                list(APPEND _exempt_seen "${_name}")
            elseif(NOT _is_run_programs)
                string(APPEND _problems "\n  ${_name}: a call that runs programs together "
                                        "(${_command_count} COMMAND) is "
                                        "glideslope_execute_process, with no time limit "
                                        "that says what they said - make it "
                                        "glideslope_run_programs, or exempt it here with "
                                        "its reason")
            else()
                math(EXPR _together "${_together} + 1")
            endif()
        elseif(_is_run_programs)
            math(EXPR _together "${_together} + 1")
        else()
            math(EXPR _alone "${_alone} + 1")
        endif()
    endforeach()
    if(_here GREATER 0)
        math(EXPR _scripts_together "${_scripts_together} + 1")
    endif()
endforeach()
foreach(_name IN LISTS _exempt)
    if(NOT _name IN_LIST _exempt_seen)
        string(APPEND _problems "\n  ${_name} is exempt but runs no programs together: take "
                                "it out")
    endif()
endforeach()
foreach(_name IN LISTS _timeout_exempt)
    if(NOT _name IN_LIST _timeout_exempt_seen)
        string(APPEND _problems "\n  ${_name} may set one TIMEOUT but sets none: take it out")
    endif()
endforeach()
# **The figures, exactly**: the calls of glideslope_run_programs are the
# tests' 132, in 117 scripts, and hung_report_check.cmake's own 7 (its
# cases, each a child script of its own). A call added or taken away moves
# these, and they are moved here with it, so that a reading that finds too
# little or too much is never taken for clean.
# 403 calls that run one program since client_start_trimmed.cmake (2),
# server_lesson_flood.cmake (2) and client_gear_taken_back.cmake (2), the
# last two of which run programs together as well;
# 397 calls that run one program since release_files.cmake runs the
# release's script; 396 since buildings_route.cmake flies its eye;
# 395 since cli_lakes.cmake asks the CLI of two
# lakes; 394 since frame_buildings.cmake shoots its city
# (its two shots, in a loop, counted once) and checks the frames; 392 since
# frame_weather.cmake's blend judges
# each frame between its two skies (glideslope_sky_check between);
# 391 since frame_weather.cmake's cumulonimbus
# asks glideslope_cli sky for its places under the anvil and clear of it;
# 390 since frame_weather.cmake's side asks
# glideslope_cli sky for its gap 3,000 s on; 389 since ci_shards.cmake lists every test of
# its build, to read a per-driver nightly entry; 388 (the drift's, in a loop,
# counted once) since frame_weather.cmake's drift asks glideslope_cli sky for
# its places 600 s on.
# 229 scripts since those three; 226 since release_files.cmake; 225 since buildings_route.cmake, which runs one program; 224 since cli_lakes.cmake, which runs one program; 223 since frame_buildings.cmake, which runs one program at a time;
# 222 since terrain_route_flown.cmake, which runs one program; 221
# since terrain_route.cmake, which runs one too; 220 since
# partial_builds_build_the_leash.cmake (#586), which runs none.
set(_want_scripts 229)
set(_want_calls 141)
set(_want_call_scripts 120)
set(_want_exempt 1)
set(_want_alone 403)
if(NOT _script_count EQUAL _want_scripts OR NOT _together EQUAL _want_calls
   OR NOT _scripts_together EQUAL _want_call_scripts OR NOT _exempt_calls EQUAL _want_exempt
   OR NOT _alone EQUAL _want_alone)
    string(APPEND _problems
           "\n  read ${_script_count} scripts, ${_together} calls of glideslope_run_programs in "
           "${_scripts_together} of them, ${_exempt_calls} exempt and ${_alone} that run one "
           "program; the figures here are ${_want_scripts}, ${_want_calls} in "
           "${_want_call_scripts}, ${_want_exempt} and ${_want_alone} - a call added or taken "
           "away moves them, and they move with it")
endif()
if(_problems)
    message(FATAL_ERROR "not every call that runs programs together fails saying what they "
                        "said when one hangs:${_problems}")
endif()
foreach(_name IN LISTS _exempt)
    message(STATUS "exempt: ${_name}, because ${_why_${_name}}")
endforeach()
foreach(_name IN LISTS _timeout_exempt)
    message(STATUS "one TIMEOUT exempt: ${_name}, because ${_why_timeout_${_name}}")
endforeach()
math(EXPR _tests_calls "${_together} - 7")
math(EXPR _tests_scripts "${_scripts_together} - 1")
message(STATUS "${_script_count} of ${_want_scripts} scripts read: ${_together} calls of "
               "glideslope_run_programs in ${_scripts_together} scripts - the tests' "
               "${_tests_calls} in ${_tests_scripts} and hung_report_check.cmake's own 7 - and "
               "${_exempt_calls} exempt above; ${_alone} calls run one program each")
