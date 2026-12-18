# stovl_law_by_step_check.cmake - what a client said of her STOVL law on
# each end, word by word ("stovl law by step: ..."), held to agreement at
# every word put right from.
#
#   stovl_law_by_step_check(SAID LEAST WHAT)
#
# SAID is the client's `--heard` file; LEAST the fewest words it must have
# covered; WHAT says which flight, for the messages. **Fails** where the
# server's word and the prediction's own law at the step it was placed at
# differed at any word; where any word was placed on a step her prediction
# did not hold, or not placed after one that was (the count must be every
# word's, not a sample); where fewer than LEAST were covered; and where the
# words were not of both kinds, a law flying her and none, so that each is
# tried.
#
# **Left out, and named: the words before the clocks' difference is known**,
# which no step of hers places - nothing to hold them against. They are her
# first words alone (none after a word placed is allowed), and at most 25, a
# second's: 6 in every run of the five on a local linux-debug (2026-12-19).

function(stovl_law_by_step_check said least what)
    if(NOT said MATCHES "stovl law by step: held alike at ([0-9]+) of ([0-9]+) words put right from \\(both ([0-9]+), neither ([0-9]+)\\); the server's alone ([0-9]+), the prediction's alone ([0-9]+); not placed ([0-9]+) \\(([0-9]+) after a word that was\\), placed off the steps held ([0-9]+); first apart at step (-?[0-9]+)")
        message(FATAL_ERROR "the client did not say her STOVL law by step ${what}:\n${said}")
    endif()
    set(_alike ${CMAKE_MATCH_1})
    set(_words ${CMAKE_MATCH_2})
    set(_both ${CMAKE_MATCH_3})
    set(_neither ${CMAKE_MATCH_4})
    set(_server ${CMAKE_MATCH_5})
    set(_prediction ${CMAKE_MATCH_6})
    set(_unplaced ${CMAKE_MATCH_7})
    set(_unplaced_late ${CMAKE_MATCH_8})
    set(_off_held ${CMAKE_MATCH_9})
    set(_first ${CMAKE_MATCH_10})
    math(EXPR _placed "${_words} - ${_unplaced}")
    message(STATUS "her STOVL law ${what}: held alike at ${_alike} of the ${_placed} words placed, "
                   "of ${_words} (a law on both ${_both}, on neither ${_neither}); the server's "
                   "alone ${_server}, the prediction's alone ${_prediction}; ${_unplaced} first "
                   "words not placed, the clocks' difference not yet known")
    if(NOT _server EQUAL 0 OR NOT _prediction EQUAL 0)
        message(FATAL_ERROR "${what}, a STOVL law flew her on one end alone: the server's at "
                            "${_server} words, the prediction's at ${_prediction}, the first at "
                            "her prediction's step ${_first}:\n${said}")
    endif()
    if(NOT _off_held EQUAL 0 OR NOT _unplaced_late EQUAL 0 OR NOT _alike EQUAL _placed)
        message(FATAL_ERROR "${what}, not every word was compared: ${_off_held} placed on no "
                            "step her prediction held, ${_unplaced_late} not placed after a word "
                            "that was:\n${said}")
    endif()
    if(_unplaced GREATER 25)
        message(FATAL_ERROR "${what}, her first ${_unplaced} words were not placed, over a "
                            "second's 25:\n${said}")
    endif()
    if(_placed LESS least)
        message(FATAL_ERROR "${what}, only ${_placed} words were compared, not ${least}:\n${said}")
    endif()
    if(_both EQUAL 0 OR _neither EQUAL 0)
        message(FATAL_ERROR "${what}, the words were not of both kinds (a law on both at "
                            "${_both}, on neither at ${_neither}):\n${said}")
    endif()
endfunction()
