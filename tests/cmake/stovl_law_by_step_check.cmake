# stovl_law_by_step_check.cmake - what a client said of her STOVL law on
# each end, word by word ("stovl law by step: ..."), held to agreement at
# every word put right from.
#
#   stovl_law_by_step_check(SAID LEAST WHAT)
#
# SAID is the client's `--heard` file; LEAST the fewest words it must have
# covered - fewer than the updates a test compares, for on a busy machine a
# word read with a newer one is superseded, not put right from (2,600 of
# 3,000 beside another suite, 2026-12-19); WHAT says which flight, for the messages. **Fails** where the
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
#
# **And named: her selecting input's first steps.** The server makes her
# law on the step it first flies the input that selects STOVL mode, which
# reaches it when it does: an input sent late reaches it that many steps
# later, and one whose trip was slower than the quickest of the window the
# clocks' difference is the least of reaches it as many steps later again.
# So until the server has flown a step of it her prediction may hold her
# law at the step a word is placed at, and the server's word not. Those
# words - the prediction's alone, after her prediction made its law and by
# no more steps after it than the server's first step on her input allows -
# are allowed, two at most: on CI's windows-debug one word was so twice
# (runs 50380953219, 50400214586), on CI's Windows once at each of two
# loadings (run 50482072587), and on Windows and macOS at eight tests, one
# of them twice (run 50507268490). Every other word apart fails. **What the
# server's first step allows**: that step, less the clocks' difference the
# word was placed by, less her law's step - the steps it was sent late plus
# its trip's over that difference - which the client says for each word
# ("at most"), from the first word naming her input or a later one as the
# newest applied (a later one's first step is after hers: a bound). **Not
# the input a word names as applied**: a server names the input due by its
# next step once a pass is done, none of it flown, and run 50507268490's
# words named her input at exactly their bound, her law not yet made. **Nor
# the steps sent late and the paced clock's worst steps off**: that window
# left her input's trip out, and a word four steps after her law fell
# outside a window of three on CI's windows-clang and windows-debug (run
# 50482072587).

function(stovl_law_by_step_check said least what)
    if(NOT said MATCHES "stovl law by step: held alike at ([0-9]+) of ([0-9]+) words put right from \\(both ([0-9]+), neither ([0-9]+)\\); the server's alone ([0-9]+), the prediction's alone ([0-9]+); not placed ([0-9]+) \\(([0-9]+) after a word that was\\), placed off the steps held ([0-9]+)")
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
    if(NOT said MATCHES "stovl law by step, apart: ([0-9]+) words, ([0-9]+) of them after her prediction made its law and no more steps after it than the server's first step on her selecting input ([0-9]+) allows")
        message(FATAL_ERROR "the client did not say her STOVL law's words apart ${what}:\n${said}")
    endif()
    set(_apart ${CMAKE_MATCH_1})
    set(_sent_late ${CMAKE_MATCH_2})
    set(_selecting ${CMAKE_MATCH_3})
    math(EXPR _placed "${_words} - ${_unplaced}")
    message(STATUS "her STOVL law ${what}: held alike at ${_alike} of the ${_placed} words placed, "
                   "of ${_words} (a law on both ${_both}, on neither ${_neither}); the server's "
                   "alone ${_server}, the prediction's alone ${_prediction} (${_sent_late} within "
                   "what the server's first step on her selecting input ${_selecting} allows); ${_unplaced} first "
                   "words not placed, the clocks' difference not yet known")
    math(EXPR _rest "${_apart} - ${_sent_late}")
    if(NOT _rest EQUAL 0)
        message(FATAL_ERROR "${what}, a STOVL law flew her on one end alone: the server's at "
                            "${_server} words, the prediction's at ${_prediction}, ${_rest} of "
                            "them not within what the server's first step on her selecting "
                            "input ${_selecting} allows:\n${said}")
    endif()
    if(_sent_late GREATER 2)
        message(FATAL_ERROR "${what}, ${_sent_late} words had her prediction's law alone "
                            "within what the server's first step on her selecting input "
                            "${_selecting} allows - more than the two words this allows:\n${said}")
    endif()
    # Each word after her law held here to its bound too, so that the
    # client's count is not taken on trust: as many within it as it says.
    if(NOT said MATCHES "the steps the server's first step on hers allows: ([^;]*);")
        message(FATAL_ERROR "the client did not say her STOVL law's words apart's bounds ${what}:\n${said}")
    endif()
    string(REGEX MATCHALL "[0-9]+ \\(input [0-9]+, at most [-0-9a-z]+\\)" _bounded "${CMAKE_MATCH_1}")
    set(_n_within 0)
    foreach(_b IN LISTS _bounded)
        string(REGEX MATCH "^([0-9]+) \\(input [0-9]+, at most ([-0-9a-z]+)\\)" _ "${_b}")
        set(_steps ${CMAKE_MATCH_1})
        set(_most ${CMAKE_MATCH_2})
        if(NOT _most MATCHES "^-?[0-9]+$" OR _steps GREATER _most)
            message(FATAL_ERROR "${what}, a word had her prediction's law alone ${_steps} steps "
                                "after it, past the ${_most} the server's first step on her "
                                "selecting input allows:\n${said}")
        endif()
        math(EXPR _n_within "${_n_within} + 1")
    endforeach()
    if(NOT _n_within EQUAL _sent_late)
        message(FATAL_ERROR "${what}, ${_n_within} words apart were within their bounds as "
                            "said, not the ${_sent_late} the client counted:\n${said}")
    endif()
    math(EXPR _counted "${_alike} + ${_apart}")
    if(NOT _off_held EQUAL 0 OR NOT _unplaced_late EQUAL 0 OR NOT _counted EQUAL _placed)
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
