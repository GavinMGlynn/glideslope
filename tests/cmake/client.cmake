# client.cmake - runs the client for a test.
#
#   include(client.cmake)
#   glideslope_client(<out-var> <argument>...)
#
# Runs PROGRAM with the arguments, fails the test if it exits non-zero, and
# puts what it printed in <out-var>.
#
# **Leaks, in the sanitized build.** A GPU driver or windowing library that
# the client loads at run time can leak - Xlib keeps its resource database and
# input method, Mesa a worker thread's state - and is unloaded before the
# process exits. What decides whose leak it is is who allocated it: the first
# frame of the stack outside the sanitizer's and the C and C++ runtimes' - a
# frame LeakSanitizer could name, since frames of an unloaded library are
# sometimes mislabelled as the sanitizer's, at offsets far past its end. If
# that frame is in a shared library, or a module LeakSanitizer can no longer
# name, the leak is the library's, reported and ignored, even when glideslope or
# SDL called the library. So is a frame given as the client's with no function
# named: the client is built with its symbols, and its frames are named, but a
# driver unloaded before the report - Mesa's lavapipe, whose threads start
# straight from the sanitizer - is sometimes given as the client, at offsets
# past the end of its image. If the frame is in the client itself -
# glideslope's code, SDL's, Cesium Native's, or a standard container inlined
# into any of them - the test fails.

# **A client joining a test's server connects once it is flying**: the
# server is given `--ready-file`, which it writes once its terrain is built and
# its aircraft fly, and the client `--after-ready` on the same file. A server
# binds its port before it builds its aircraft and answers a handshake only
# after, and the client's handshake gives up five seconds after it begins. On
# CI a debug server sharing a runner with three other tests took longer than
# that: the client said "cannot reach" before the server said "listening", and
# the server admitted it a moment after it had gone (runs 36850131615,
# 36860567602, 36860901932, 36871052866; PROJECT_STATUS.md, 2026-10-02). The
# wait is on the event, not a number of seconds. A relay between them
# (glideslope_impair) ends when the server's output does; its own limit,
# counted from its launch and not from the flying, is 600 s, past the
# server's 300 from the flying, so that a slow build does not cut it short.

# **Each test names its own Cesium cache.** Cesium Native keeps its cache in
# one SQLite file, and `CesiumAsync::SqliteCache` alone refused a second
# writer at once - "database is locked" - and did not store the entry. The
# client now opens it through gfx::open_cesium_cache, which waits for the
# other writer instead, so sharing a file costs nothing but the wait
# (two_programs_writing_one_cesium_cache_at_once_both_store_everything). The
# names were the first fix and are kept, so that each test finds only its own
# fetches: a file per test, named after the script running it and the things
# that tell its runs apart, in CACHE, so each still finds it on the next run.
# The names below are no longer what keeps a run from being refused.
#
# **So does VIEW**, since the view test became one test a view: the seven ran
# at once against one file and three were refused on macOS the first time.
#
# **IMAGERY tells two of them apart too**, and was missing: both Mount
# Taranaki shots run frame_terrain.cmake with the same driver, one with the
# imagery draped and one without, so they shared a file - and when ctest ran
# them at the same moment on macOS, one was refused with "database is locked".
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
if(DEFINED CACHE)
    get_filename_component(_who "${CMAKE_SCRIPT_MODE_FILE}" NAME_WE)
    set(_imagery "")
    if(IMAGERY)
        set(_imagery "imagery")
    endif()
    # A script run for several cases - who is flying, say - has one per case.
    set(_case "")
    if(DEFINED FLYING)
        string(MAKE_C_IDENTIFIER "${FLYING}" _case)
    endif()
    # And a run told to ask the weather of somewhere else - nowhere, or a
    # stub answering WEATHER_ANSWER - runs beside the same case with weather.
    set(_weather "")
    if(DEFINED WEATHER_SERVICE)
        set(_weather "noweather${WEATHER_ANSWER}")
    endif()
    # Riding along, and riding along to take over, are two cases of one script.
    if(TAKE_OVER)
        string(APPEND _case "take_over")
    endif()
    # So are joining again, and being dropped (client_joins_again.cmake).
    if(DROP)
        string(APPEND _case "drop")
    endif()
    set(ENV{GLIDESLOPE_CESIUM_CACHE}
        "${CACHE}/cesium-${_who}${PROVIDER}${DRIVER}${AIRCRAFT}${_imagery}${VIEW}${_case}${_weather}.sqlite")
endif()

# **A run's standard error carries no credential.** Cesium Native names the
# URL of a tile that failed, and a URL to Google carries the key it was asked
# with - the user's own on that way in - and one to Cesium ion its token; the
# client withholds them (platform/credentials.hpp). This fails a run that says
# one: a key or token query parameter whose value is not "(withheld)", or the
# key or token this run was given, anywhere. Neither is repeated in the
# failure - it may be the user's own. glideslope_credentials_said says why, or
# nothing, for a test that must not stop there.
function(glideslope_credentials_said stderr_text out)
    set(${out} "" PARENT_SCOPE)
    # Case aside, as the client withholds them; and a ; made an & - it would
    # split the list of matches, and `&amp;key=` is a parameter all the same.
    string(TOLOWER "${stderr_text}" _text)
    string(REPLACE ";" "&" _text "${_text}")
    # A parameter after ?, & or #, or percent-escaped; its value "(withheld)",
    # or what a key is made of - never the text after it, such as the ": "
    # and the reason HttpError's message goes on with.
    string(REGEX MATCHALL
           "([?&#]|%3f|%26)(key|access_token|token|api_key|apikey|password)(=|%3d)(\\(withheld\\)|[a-z0-9._~%+/=-]*)"
           _said "${_text}")
    foreach(_one IN LISTS _said)
        if(NOT _one MATCHES "(=|%3d)(\\(withheld\\))?$")
            string(REGEX MATCH "[a-z_]+(=|%3d)" _name "${_one}")
            set(${out} "the run's standard error carries a credential, after "
                       "${_name} - it is not repeated here" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    foreach(_variable GLIDESLOPE_GOOGLE_MAPS_KEY GLIDESLOPE_CESIUM_ION_TOKEN)
        set(_secret "$ENV{${_variable}}")
        string(LENGTH "${_secret}" _length)
        if(_length GREATER_EQUAL 8)
            string(FIND "${stderr_text}" "${_secret}" _at)
            if(NOT _at EQUAL -1)
                set(${out} "the run's standard error carries the ${_variable} it was given"
                    PARENT_SCOPE)
                return()
            endif()
        endif()
    endforeach()
endfunction()

function(glideslope_judge_credentials stderr_text)
    glideslope_credentials_said("${stderr_text}" _why)
    if(NOT _why STREQUAL "")
        message(FATAL_ERROR "${_why}")
    endif()
endfunction()

# Judges the leak reports in a run's standard error, as described above: fails
# the test for a leak allocated in the client, and says how many were not.
#
# **It also refuses a locked cache.** Two programs treading on one SQLite file
# lose nothing but the caching, which is why it went unnoticed for so long, so
# this makes it loud: a run that reports one fails.
#
# **And a credential**: every test of the client judges its standard error
# here, so every one of them holds it to glideslope_judge_credentials.
function(glideslope_judge_leaks stderr_text)
    glideslope_judge_credentials("${stderr_text}")
    if(stderr_text MATCHES "database is locked")
        message(FATAL_ERROR
                "the Cesium cache was locked, so this run shared one with "
                "another: GLIDESLOPE_CESIUM_CACHE is $ENV{GLIDESLOPE_CESIUM_CACHE}")
    endif()
    string(REPLACE ";" "," _text "${stderr_text}")
    string(REPLACE "[" "<" _text "${_text}")
    string(REPLACE "]" ">" _text "${_text}")
    string(REPLACE "\n" ";" _lines "${_text}")
    set(_block "")
    set(_ours OFF)
    set(_decided OFF)
    set(_foreign 0)
    set(_report "")
    foreach(_line IN LISTS _lines)
        if(_line MATCHES "(Direct|Indirect) leak of")
            if(_ours)
                string(APPEND _report "${_block}\n")
            elseif(NOT _block STREQUAL "")
                math(EXPR _foreign "${_foreign} + 1")
            endif()
            set(_block "${_line}\n")
            set(_ours OFF)
            set(_decided OFF)
        elseif(NOT _block STREQUAL "" AND _line MATCHES "^ *#([0-9]+) ")
            string(APPEND _block "${_line}\n")
            if(NOT _decided AND NOT CMAKE_MATCH_1 EQUAL 0
               AND NOT (_line MATCHES " in [^ ]"
                        AND _line MATCHES "libsanitizer|libasan|liblsan|libubsan|libstdc\\+\\+|libc\\+\\+|/libc\\.so|libgcc_s"))
                set(_decided ON)
                if(NOT _line MATCHES "\\(<unknown module>\\) *$"
                   AND NOT _line MATCHES "\\(/[^()]*\\.so[.0-9]*\\+0x[0-9a-f]+\\)"
                   AND NOT _line MATCHES "^ *#[0-9]+ 0x[0-9a-f]+ +\\(")
                    set(_ours ON)
                endif()
            endif()
        endif()
    endforeach()
    if(_ours)
        string(APPEND _report "${_block}\n")
    elseif(NOT _block STREQUAL "")
        math(EXPR _foreign "${_foreign} + 1")
    endif()
    if(NOT _report STREQUAL "")
        message(FATAL_ERROR "glideslope leaked, with frames in glideslope:\n${_report}")
    endif()
    if(_foreign GREATER 0)
        message(STATUS "${_foreign} leak reports were allocated by libraries loaded at run time; not glideslope's")
    endif()
endfunction()

# glideslope_skip_when_not_downloaded is in skip_or_fail.cmake, with the
# rule for a warm-up server that builds on it.
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")

# **A test of the imagery itself, whose imagery could not be fetched**, is
# skipped (exit 77) as a download that failed is: unless
# GLIDESLOPE_REQUIRE_NETWORK is set, when it fails. The client says so when
# a tile it drew had its imagery fail, and draws it on the DEM's colours.
function(glideslope_skip_when_imagery_not_fetched err)
    if(NOT err MATCHES "their imagery could not be fetched")
        return()
    endif()
    if("$ENV{GLIDESLOPE_REQUIRE_NETWORK}" STREQUAL "")
        message(STATUS "the imagery could not be fetched, so this is skipped: ${err}")
        cmake_language(EXIT 77)
    endif()
    message(FATAL_ERROR "the imagery could not be fetched:\n${err}")
endfunction()

# **The shot's wait for its terrain, in CI's figures.** A passing test's output
# is not in CI's log, but its figures.txt is ("The figures said"), so the line
# the client says at its shot - where the wait went: fetched, built, meshed,
# uploaded - is appended there under the test's name. A shot that did not say
# it fails: a figure nobody can read is not a figure
# (docs/status/2026-12-05-a-shots-wait-line-is-in-cis-figures.md).
function(glideslope_shot_wait_figure name client_output)
    if(NOT client_output MATCHES "glideslope: the shot's wait for its terrain took [^\n]*")
        message(FATAL_ERROR "${name}: the shot did not say where its wait for its terrain "
                            "went:\n${client_output}")
    endif()
    file(APPEND "${WORK}/figures.txt" "${name}: ${CMAKE_MATCH_0}\n")
endfunction()

function(glideslope_client out)
    # Leaks are judged below rather than by LeakSanitizer's exit code.
    set(ENV{LSAN_OPTIONS} "exitcode=0")
    glideslope_execute_process(COMMAND "${PROGRAM}" ${ARGN}
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "glideslope ${ARGN} exited ${_rc}\n${_out}${_err}")
    endif()
    glideslope_judge_leaks("${_err}")
    set(${out} "${_out}" PARENT_SCOPE)
endfunction()

# **The frame rate a step bound is claimed for.** How far what the client
# with the window shows steps at a switch is a claim about what a player
# sees at a playable frame rate: 20 fps and above, a frame of 50 ms at most
# (the owner's decision, 2026-09-30; docs/REQUIREMENTS.md). Slower, a frame
# carries the aircraft metres and the step measures the machine, not the
# client - a sanitized build on a software renderer draws one in 250 ms and
# more. This is the one place the number is kept.
set(GLIDESLOPE_PLAYABLE_FRAME_MS 50)

# **A bound is believed only at that frame rate**, from what the client says
# of its own frames (frontend/shown.hpp): the longest of those around each
# switch, and with OTHERWISE, the one the largest step away from a switch
# came in, when the test bounds that too. Slower, the test fails - it neither
# passes nor skips, since a green tick then would say nothing, as the "too
# slow" guard on the speed says.
function(glideslope_require_playable_frames out)
    cmake_parse_arguments(PARSE_ARGV 1 _arg "OTHERWISE" "" "")
    if(NOT out MATCHES "own aircraft's frames: the longest within four of a switch ([0-9]+) ms, and the largest step otherwise in one ([0-9]+) ms long")
        message(FATAL_ERROR "the client did not say how long its frames were:\n${out}")
    endif()
    set(_around "${CMAKE_MATCH_1}")
    set(_otherwise "${CMAKE_MATCH_2}")
    # Where the longest pass around a switch spent its time, said first, so
    # that a failure on a machine nobody here has says which part was long.
    set(_parts "")
    if(out MATCHES "(the longest pass around a switch [^\n]*)")
        set(_parts "${CMAKE_MATCH_1}")
    endif()
    if(_around GREATER GLIDESLOPE_PLAYABLE_FRAME_MS)
        message(FATAL_ERROR "frames of ${_around} ms around the switch: slower than the 20 fps "
                            "this bound is claimed for, so the bound tests nothing; "
                            "${_parts}:\n${out}")
    endif()
    if(_arg_OTHERWISE AND _otherwise GREATER GLIDESLOPE_PLAYABLE_FRAME_MS)
        message(FATAL_ERROR "a frame of ${_otherwise} ms where the largest step away from a "
                            "switch came: slower than the 20 fps this bound is claimed for, "
                            "so the bound tests nothing:\n${out}")
    endif()
    message(STATUS "frames of ${_around} ms at most around the switches, and "
                   "${_otherwise} ms where the largest step otherwise came: "
                   "${GLIDESLOPE_PLAYABLE_FRAME_MS} ms at most, 20 fps; ${_parts}")
endfunction()
