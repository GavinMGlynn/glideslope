# client_every_lesson.cmake - every lesson there is, chosen in the window
# client, flown first by the server's instructor, handed over and debriefed.
#
#   cmake -DSERVER=<glideslope_server> -DCLIENT=<glideslope> -DCLI=<glideslope_cli>
#         -DCHECK=<glideslope_lesson_check> -DDATA=<data> -DCACHE=<downloads dir>
#         -DWORK=<scratch> -DPORT=<a port> -DDRIVER=<gpu driver> [-DPACE=<factor>]
#         [-DFROM=<n> -DEVERY=<k>] -P client_every_lesson.cmake
#
# **Every lesson, not a sample**: the lessons are those `glideslope_cli
# lessons` lists, each with the aeroplane that teaches it - the first of its
# class able to be taught it - and for each a server with one AI aircraft flying its plan and
# the client with the window joining it in that aeroplane, the lesson chosen
# by flag (`--lesson`). The client must be told the instructor settling her,
# where the lesson begins in the air, and flying every stage of it in turn;
# then the hand-over, 'N of N stages flown'; and it must draw the screen
# handed over with the debrief, read back off its frame
# (glideslope_lesson_check), and the debrief must be "flown to the book".
# The server must say it handed her over, and at what loading - the weight
# the lesson's figures were measured at - and her client must say it
# predicts her at the same and at the server's weight, within 3 lb: told
# it as the lesson began, weighing her as that loading weighs. The count of
# lessons flown is asserted against the count there are, and so is the
# count handed over so.
#
# **Then she flies it herself**: a scripted player (`--test-lesson-pilot`)
# flies her from her own prediction, her inputs and nothing else, and the
# client must be told her first stage and then her own debrief, drawn and
# read back off its frame, with every stage the server told as hers below
# the count. Every lesson but two is flown with a steady hand - wings level,
# the height held - for 20 s of her flight before she is handed to the AI,
# and debriefed on what she flew. Two turns lessons are flown to the end:
# the light aeroplane's well (30 degrees of bank), which must be debriefed
# with every stage flown and nothing to do differently; and the airliner's
# badly (60 degrees), which must be debriefed with every stage flown and
# "Hold the bank steady through the turn" - a fault the demonstration's
# debrief did not name, so the debrief is hers.
#
# **Events, not times**: the client quits once its screen shows the lesson
# handed over (`--quit-once-lesson-over`), and the server once its client
# has gone (`--until-empty`). **The server runs ahead of real time**
# (`--test-pace PACE`, 8 unless told): a circuit is minutes of flying, and
# nothing here is predicted - the instructor flies her, and the client
# draws her from the server's word until the hand-over, when it quits.
#
# **In pieces**, with FROM and EVERY: lessons FROM, FROM + EVERY, ... of the
# list, from 0, so that ctest runs the pieces side by side; each says how
# many it flew of how many it was given, and lesson_pieces_cover.cmake that
# the pieces tests/CMakeLists.txt runs - of more than one EVERY - hold every
# lesson between them, each once.
#
# It needs a GPU driver, and the DEM's tiles for the server; without either
# it reports itself skipped (exit 77), never passed.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/skip_or_fail.cmake")
include(${CMAKE_CURRENT_LIST_DIR}/port_lock.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

if(DEFINED CACHE)
    set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
endif()
if(NOT DEFINED PACE)
    set(PACE 8)
endif()
if(NOT DEFINED FROM)
    set(FROM 0)
endif()
if(NOT DEFINED EVERY)
    set(EVERY 1)
endif()
# The pieces FROM 0 to EVERY - 1 are the whole list between them, each
# lesson in one: a FROM past that would be a piece of another split.
if(FROM LESS 0 OR NOT FROM LESS EVERY)
    message(FATAL_ERROR "FROM ${FROM} is not a piece of ${EVERY}: 0 to ${EVERY} - 1")
endif()
file(MAKE_DIRECTORY "${WORK}")
set(_store "${WORK}/every-lesson.sqlite")
file(REMOVE "${_store}")

# The lessons, and who teaches each.
glideslope_execute_process(COMMAND "${CLI}" --data "${DATA}" lessons
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _list ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0 OR NOT _list MATCHES "\n([0-9]+) lessons\n")
    message(FATAL_ERROR "glideslope_cli lessons did not list them (${_rc}):\n${_list}${_err}")
endif()
set(_there ${CMAKE_MATCH_1})
# A row a line - an id, the aeroplane, the name - whose id is a lesson's
# file; JSBSim's words on loading a model are among them, and are not rows.
string(REPLACE ";" "," _list_lines "${_list}")
string(REPLACE "\n" ";" _list_lines "${_list_lines}")
set(_rows "")
foreach(_line IN LISTS _list_lines)
    # Two ifs: a match's groups are read after it, not in the same if().
    if(_line MATCHES "^([a-z0-9-]+) +([a-z0-9_-]+|\\(none\\)) +")
        set(_id "${CMAKE_MATCH_1}")
        set(_by "${CMAKE_MATCH_2}")
        if(EXISTS "${DATA}/lessons/${_id}.lesson")
            list(APPEND _rows "${_id} ${_by}")
        endif()
    endif()
endforeach()
list(LENGTH _rows _rows_n)
if(NOT _rows_n EQUAL _there)
    message(FATAL_ERROR "${_rows_n} rows read of the ${_there} lessons listed:\n${_list}")
endif()

# **The two flown to the end**, well and badly, by name: both must be in the
# list, so that a lesson renamed cannot turn them silently steady.
set(_well_lesson light-aircraft-turns)
set(_badly_lesson airliner-turns)
if(NOT _rows MATCHES "(^|;)${_well_lesson} " OR NOT _rows MATCHES "(^|;)${_badly_lesson} ")
    message(FATAL_ERROR "the lessons flown well and badly, ${_well_lesson} and "
                        "${_badly_lesson}, are not both in the list:\n${_rows}")
endif()

glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 0.05 --ai 0 --test-nothing-to-fly --store "${_store}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _out MATCHES "server key ([0-9a-f][0-9a-f]+)\n")
    message(FATAL_ERROR "the server did not print a key:\n${_out}${_err}")
endif()
set(_key "${CMAKE_MATCH_1}")
glideslope_execute_process(
    COMMAND "${SERVER}" --port 0 --seconds 1 --ai 1 --data "${DATA}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _warm ERROR_VARIABLE _err TIMEOUT 300)
glideslope_warmed_up("${_rc}" "${_err}")
set(ENV{LSAN_OPTIONS} "exitcode=0")

set(_given 0)
set(_flown 0)
set(_well 0)
set(_badly 0)
set(_well_given 0)
set(_badly_given 0)
set(_loading_told 0)
set(_index 0)
foreach(_row IN LISTS _rows)
    math(EXPR _mine "(${_index} - ${FROM}) % ${EVERY}")
    math(EXPR _index "${_index} + 1")
    if(_index LESS_EQUAL FROM OR NOT _mine EQUAL 0)
        continue()
    endif()
    math(EXPR _given "${_given} + 1")
    string(REGEX MATCH "^([a-z0-9-]+) (.+)$" _ "${_row}")
    set(_lesson "${CMAKE_MATCH_1}")
    set(_aircraft "${CMAKE_MATCH_2}")
    if(_aircraft STREQUAL "(none)")
        message(FATAL_ERROR "no aeroplane teaches ${_lesson}")
    endif()
    # How many stages it has: its file's `stage` lines.
    file(STRINGS "${DATA}/lessons/${_lesson}.lesson" _stage_lines REGEX "^stage ")
    list(LENGTH _stage_lines _stages)

    set(_prefix "${WORK}/${_lesson}")
    set(_said "${WORK}/${_lesson}-client.txt")
    set(_ready "${WORK}/flying")
    file(REMOVE "${_ready}" "${_said}" "${_prefix}-handed-over.bmp" "${_prefix}-handed-over.txt"
         "${_prefix}-debriefed.bmp" "${_prefix}-debriefed.txt")
    # Her hand: well and badly for the two turns lessons flown to the end,
    # steady for the rest.
    if(_lesson STREQUAL _well_lesson)
        set(_hand well)
        math(EXPR _well_given "${_well_given} + 1")
    elseif(_lesson STREQUAL _badly_lesson)
        set(_hand badly)
        math(EXPR _badly_given "${_badly_given} + 1")
    else()
        set(_hand steady)
    endif()
    glideslope_execute_process(
        COMMAND "${CLIENT}" --headless --gpu-driver "${DRIVER}" --size 480x300
                --aircraft ${_aircraft} --lesson ${_lesson} --quit-once-lesson-over
                --test-lesson-pilot ${_hand}
                --shot-lesson "${_prefix}" --stdout "${_said}"
                --after-ready "${_ready}" --server 127.0.0.1 ${PORT} --server-key ${_key}
        COMMAND "${SERVER}" --port ${PORT} --seconds 3600 --until-empty --ai 1 --players 1
                --headless --data "${DATA}" --timeout 30 --store "${_store}"
                --ready-file "${_ready}" --test-pace ${PACE}
        RESULTS_VARIABLE _rcs OUTPUT_VARIABLE _server ERROR_VARIABLE _err)
    port_listened("${_server}" "${_err}")
    file(WRITE "${WORK}/${_lesson}-server.txt" "${_server}")
    if(EXISTS "${_said}")
        file(READ "${_said}" _out)
    else()
        set(_out "")
    endif()
    list(GET _rcs 0 _rc)
    if(NOT EXISTS "${_prefix}-closed.bmp")
        if(_err MATCHES "no GPU|could not|device")
            glideslope_cannot_draw("${_err}")
        endif()
        message(FATAL_ERROR "${_lesson}: the client drew no lessons screen:\n${_err}\n${_out}\nthe server said:\n${_server}")
    endif()
    glideslope_judge_leaks("${_err}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "${_lesson}: the client exited ${_rc}:\n${_out}\n${_err}")
    endif()
    if(NOT _out MATCHES "the server gave this client aircraft [0-9]+, the ${_aircraft}\n")
        message(FATAL_ERROR "${_lesson}: the client was not given the ${_aircraft}:\n${_out}")
    endif()
    # **The instructor seen flying it**, every stage in turn.
    foreach(_k RANGE 1 ${_stages})
        if(NOT _out MATCHES "the server says of the lesson ${_lesson}: demonstrating, stage ${_k} of ${_stages}\n")
            message(FATAL_ERROR "${_lesson}: the client was never told the instructor flies "
                                "stage ${_k} of ${_stages}:\n${_out}\n${_server}")
        endif()
    endforeach()
    # **The hand-over**, all of it flown, and the debrief drawn.
    if(NOT _out MATCHES "the server says of the lesson ${_lesson}: handed-over, ${_stages} of ${_stages} stages flown([^\n]*)\n")
        message(FATAL_ERROR "${_lesson}: the client was never told it was handed over with "
                            "every stage flown:\n${_out}\n${_server}")
    endif()
    string(REGEX REPLACE "^; " "" _debrief "${CMAKE_MATCH_1}")
    # **Nothing sent that a reader refuses**: every stage told as flown is
    # below the count (TRANSPORT.md, `LESSON`) - one past it is dropped by
    # the client, and nothing above would notice.
    string(REGEX MATCHALL "client told of ${_lesson}: part 2, stage [0-9]+, stages [0-9]+"
           _demonstrated "${_server}")
    list(LENGTH _demonstrated _told_n)
    if(NOT _told_n EQUAL _stages)
        message(FATAL_ERROR "${_lesson}: the server told ${_told_n} stages flown of the "
                            "${_stages} there are:\n${_demonstrated}")
    endif()
    foreach(_told IN LISTS _demonstrated)
        string(REGEX MATCH "stage ([0-9]+), stages ([0-9]+)" _ "${_told}")
        if(NOT CMAKE_MATCH_1 LESS CMAKE_MATCH_2)
            message(FATAL_ERROR "${_lesson}: the server told a stage past the count: ${_told}")
        endif()
    endforeach()
    if(NOT _server MATCHES "aircraft [0-9]+'s lesson ${_lesson}: handed over at ([0-9.]+) s")
        message(FATAL_ERROR "${_lesson}: the server did not say it handed her over:\n${_server}")
    endif()
    set(_at "${CMAKE_MATCH_1}")
    if(NOT EXISTS "${_prefix}-handed-over.bmp")
        message(FATAL_ERROR "${_lesson}: the screen was never drawn handed over:\n${_out}")
    endif()
    glideslope_execute_process(COMMAND "${CHECK}" "${_prefix}-handed-over.bmp" "${_prefix}-handed-over.txt"
                    RESULT_VARIABLE _check_rc OUTPUT_VARIABLE _check_out ERROR_VARIABLE _check_err)
    if(NOT _check_rc EQUAL 0)
        message(FATAL_ERROR "${_lesson}: the screen handed over on the frame is not the one "
                            "drawn:\n${_check_out}${_check_err}")
    endif()
    file(READ "${_prefix}-handed-over.txt" _screen)
    if(NOT _screen MATCHES "HANDED OVER: YOU HAVE CONTROL\nTHE INSTRUCTOR FLEW ${_stages} OF ${_stages} STAGES\n")
        message(FATAL_ERROR "${_lesson}: the screen does not show the hand-over and the "
                            "debrief:\n${_screen}")
    endif()
    # **Handed over at the loading the server flies her at**: her client was
    # told the lesson's loading as it began, and weighed her then as her
    # figures say that loading weighs, with the fuel she burned from the
    # tanks it does not name added back - within the pound the figures' own
    # check allows and a pound for rounding; and at the hand-over her
    # client's prediction names the server's loading, and **weighs her as
    # the server does**, within 3 lb: the fuel the instructor burned since
    # the lesson last loaded her - up to 1,120 lb, a lesson begun in the air
    # - told her client with her tanks (`AIRCRAFT`, since version 24), and
    # nothing added back here. What the server burned is still said, and
    # reported, but not subtracted.
    if(NOT _server MATCHES "aircraft [0-9]+'s lesson ${_lesson}: handed over at (the ([^ \n]+) loading|her model's own loading), ([0-9]+) lb, (-?[0-9]+) lb burned since the lesson loaded her\n")
        message(FATAL_ERROR "${_lesson}: the server did not say at what loading she was "
                            "handed over:\n${_server}")
    endif()
    set(_server_loading "${CMAKE_MATCH_2}")
    set(_server_handed_lbs "${CMAKE_MATCH_3}")
    set(_server_burned_lbs "${CMAKE_MATCH_4}")
    if(NOT _out MATCHES "handed the lesson ${_lesson}, she is predicted (at the ([^ \n]+) loading|as her model is), ([0-9]+) lb\n")
        message(FATAL_ERROR "${_lesson}: the client did not say at what loading it predicts "
                            "her, handed over:\n${_out}")
    endif()
    set(_client_loading "${CMAKE_MATCH_2}")
    set(_client_handed_lbs "${CMAKE_MATCH_3}")
    if(NOT _client_loading STREQUAL _server_loading)
        message(FATAL_ERROR "${_lesson} in the ${_aircraft}: handed over, the server flies her "
                            "at the loading '${_server_loading}' and her client predicts her "
                            "at '${_client_loading}'\n${_out}\n${_server}")
    endif()
    math(EXPR _handed_off "${_client_handed_lbs} - ${_server_handed_lbs}")
    if(_handed_off GREATER 3 OR _handed_off LESS -3)
        message(FATAL_ERROR "${_lesson} in the ${_aircraft}: handed over, the server weighs her "
                            "at ${_server_handed_lbs} lb (${_server_burned_lbs} lb burned since "
                            "the lesson loaded her), and her client at ${_client_handed_lbs} lb, "
                            "${_handed_off} lb off"
                            "\n${_out}\n${_server}")
    endif()
    # **Loaded once, as the name changed once**: joined at her model's own,
    # she is put at the lesson's loading as it begins, and not again - not
    # at a put-back of the same name, nor as she is given back to a person,
    # when only her tanks are said. A load there would fill her tanks again
    # and say a loading the server did not just put on her.
    string(REGEX MATCHALL "glideslope: the server loads her at the [^\n]*\n" _loads "${_out}")
    list(LENGTH _loads _load_count)
    if(NOT _load_count EQUAL 1)
        message(FATAL_ERROR "${_lesson}: her client put a loading on her ${_load_count} times, "
                            "not once:\n${_out}")
    endif()
    if(_server_loading STREQUAL "")
        set(_loaded "her model's own loading")
    else()
        set(_loaded "the ${_server_loading} loading")
    endif()
    if(_out MATCHES "the server loads her at the ${_server_loading} loading: she is predicted at ([0-9]+) lb, (-?[0-9]+) lb of fuel burned from tanks it does not name\n")
        set(_client_lbs ${CMAKE_MATCH_1})
        set(_burned_lbs ${CMAKE_MATCH_2})
        if(NOT _server MATCHES "lesson ${_lesson} loads her at the ${_server_loading} loading, ([0-9]+) lb\n")
            message(FATAL_ERROR "${_lesson}: the client was told a loading the server did not "
                                "say it loaded her at:\n${_out}\n${_server}")
        endif()
        # A loading naming no tank leaves her fuel as she burned it, since her
        # flight began - which no message tells - so that is added back,
        # and the rounding of the two figures allowed.
        math(EXPR _off "${_client_lbs} + ${_burned_lbs} - ${CMAKE_MATCH_1}")
        if(_off GREATER 2 OR _off LESS -2)
            message(FATAL_ERROR "${_lesson}: her client weighs her at ${_client_lbs} lb at "
                                "${_loaded}, with ${_burned_lbs} lb of fuel burned from tanks "
                                "it does not name, and the loading weighs ${CMAKE_MATCH_1} lb")
        endif()
        string(APPEND _loaded ", told at the lesson's start, ${_client_lbs} lb "
                              "(${_burned_lbs} lb burned), ${_client_handed_lbs} lb handed over "
                              "against the server's ${_server_handed_lbs} (${_server_burned_lbs} lb "
                              "burned, told)")
        math(EXPR _loading_told "${_loading_told} + 1")
    else()
        message(FATAL_ERROR "${_lesson}: the client was never told the lesson's loading:\n"
                            "${_out}")
    endif()
    if(_debrief STREQUAL "")
        set(_debrief "flown to the book")
    endif()
    # **The instructor flies every lesson to the book**, the circuits too:
    # her debrief is empty, here on the DEM's ground at the server's runway
    # as on the unit tests' level ground. Its text, not only that there is
    # one: a demonstration debriefed with a fault is a demonstration of it.
    if(NOT _debrief STREQUAL "flown to the book")
        message(FATAL_ERROR "${_lesson} in the ${_aircraft}: the instructor's demonstration "
                            "is debriefed \"${_debrief}\", not flown to the book:\n${_server}")
    endif()

    # **Her own flying**: her first stage told, then her own debrief.
    if(NOT _out MATCHES "the server says of the lesson ${_lesson}: flying, stage 1 of ${_stages}\n")
        message(FATAL_ERROR "${_lesson}: the client was never told she flies stage 1 of "
                            "${_stages} herself:\n${_out}\n${_server}")
    endif()
    if(NOT _out MATCHES "the server says of the lesson ${_lesson}: debriefed, ([0-9]+) of ${_stages} stages flown([^\n]*)\n")
        message(FATAL_ERROR "${_lesson}: the client was never told her own debrief:\n"
                            "${_out}\n${_server}")
    endif()
    set(_hers ${CMAKE_MATCH_1})
    string(REGEX REPLACE "^; " "" _own "${CMAKE_MATCH_2}")
    if(NOT _server MATCHES "aircraft [0-9]+'s lesson ${_lesson}: her own flying debriefed at [0-9.]+ s, ${_hers} of ${_stages} stages flown")
        message(FATAL_ERROR "${_lesson}: the server did not say it debriefed her own flying:\n"
                            "${_server}")
    endif()
    # Every stage told as hers below the count, and as many as she began.
    string(REGEX MATCHALL "client told of ${_lesson}: part 5, stage [0-9]+, stages [0-9]+"
           _own_told "${_server}")
    list(LENGTH _own_told _own_n)
    if(_hers EQUAL _stages)
        set(_began ${_stages})
    else()
        math(EXPR _began "${_hers} + 1")
    endif()
    if(NOT _own_n EQUAL _began)
        message(FATAL_ERROR "${_lesson}: the server told ${_own_n} of her own stages, of the "
                            "${_began} she began:\n${_own_told}")
    endif()
    foreach(_told IN LISTS _own_told)
        string(REGEX MATCH "stage ([0-9]+), stages ([0-9]+)" _ "${_told}")
        if(NOT CMAKE_MATCH_1 LESS CMAKE_MATCH_2)
            message(FATAL_ERROR "${_lesson}: the server told a stage of hers past the count: "
                                "${_told}")
        endif()
    endforeach()
    if(NOT EXISTS "${_prefix}-debriefed.bmp")
        message(FATAL_ERROR "${_lesson}: the screen was never drawn with her debrief:\n${_out}")
    endif()
    glideslope_execute_process(COMMAND "${CHECK}" "${_prefix}-debriefed.bmp" "${_prefix}-debriefed.txt"
                    RESULT_VARIABLE _check_rc OUTPUT_VARIABLE _check_out ERROR_VARIABLE _check_err)
    if(NOT _check_rc EQUAL 0)
        message(FATAL_ERROR "${_lesson}: the screen debriefed on the frame is not the one "
                            "drawn:\n${_check_out}${_check_err}")
    endif()
    file(READ "${_prefix}-debriefed.txt" _own_screen)
    if(NOT _own_screen MATCHES "\nYOUR FLYING: ${_hers} OF ${_stages} STAGES FLOWN\n")
        message(FATAL_ERROR "${_lesson}: the screen does not show her own debrief:\n"
                            "${_own_screen}")
    endif()
    # **Flown well, and badly**: to the end, and judged on her flying.
    if(_hand STREQUAL "well")
        if(NOT _hers EQUAL _stages OR NOT _own STREQUAL "")
            message(FATAL_ERROR "${_lesson}: flown well, she was debriefed ${_hers} of "
                                "${_stages} stages flown: '${_own}'\n${_out}")
        endif()
        math(EXPR _well "${_well} + 1")
    elseif(_hand STREQUAL "badly")
        if(NOT _hers EQUAL _stages OR NOT _own MATCHES "Hold the bank steady through the turn" OR
           _debrief MATCHES "Hold the bank steady through the turn")
            message(FATAL_ERROR "${_lesson}: flown badly, she was debriefed ${_hers} of "
                                "${_stages} stages flown: '${_own}' (the demonstration's: "
                                "'${_debrief}')\n${_out}")
        endif()
        string(REPLACE "\n" " " _flat_own "${_own_screen}")
        string(REGEX REPLACE " +" " " _flat_own "${_flat_own}")
        if(NOT _flat_own MATCHES "HOLD THE BANK STEADY THROUGH THE TURN")
            message(FATAL_ERROR "${_lesson}: flown badly, the screen does not name the fault:\n"
                                "${_own_screen}")
        endif()
        math(EXPR _badly "${_badly} + 1")
    endif()
    if(_own STREQUAL "")
        set(_own "nothing to do differently")
    endif()
    message(STATUS "${_lesson} in the ${_aircraft}: ${_stages} stages flown by the "
                   "instructor, handed over at ${_at} s at ${_loaded}; debrief: "
                   "${_debrief}; she flew ${_hers} of ${_stages} herself (${_hand}): ${_own}")
    math(EXPR _flown "${_flown} + 1")
endforeach()

# **Coverage, asserted**: every lesson this piece was given was flown, and
# it was given every lesson its FROM and EVERY hold (that the pieces are the
# whole list is lesson_pieces_cover.cmake's). The flights well and badly
# are in whichever pieces hold those two lessons: a piece holding either
# must have flown it so - so that a lesson renamed cannot turn them
# silently steady - and the two must be in the list at all.
math(EXPR _whole "(${_there} - ${FROM} + ${EVERY} - 1) / ${EVERY}")
if(NOT _well EQUAL _well_given OR NOT _badly EQUAL _badly_given)
    message(FATAL_ERROR "${_well} of ${_well_given} flown well and ${_badly} of "
                        "${_badly_given} flown badly")
endif()
if(NOT _flown EQUAL _given OR NOT _given EQUAL _whole OR _there LESS 42)
    message(FATAL_ERROR "${_flown} of the ${_given} lessons given flown, of the ${_whole} this "
                        "piece holds of ${_there}")
endif()
# Every lesson flown told her loading, and handed over at the server's
# loading and weight.
if(NOT _loading_told EQUAL _flown)
    message(FATAL_ERROR "${_loading_told} of the ${_flown} lessons flown were handed over at "
                        "the server's loading and weight")
endif()
message(STATUS "${_loading_told} of ${_flown} lessons told her loading and handed over with "
               "her client predicting her at the server's loading and weight")
message(STATUS "${_flown} of ${_given} lessons flown by the instructor, handed over and "
               "debriefed, and flown by her and debriefed (${_well} well, ${_badly} badly): "
               "lessons ${FROM}, +${EVERY}, of ${_there}")
