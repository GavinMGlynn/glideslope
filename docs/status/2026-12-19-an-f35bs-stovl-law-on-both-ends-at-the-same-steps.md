### An F-35B's STOVL law flies her on both ends at every word, 2026-12-19

Phase 12a: "A heavy F-35B's server holds a STOVL law from her first step,
her client's prediction only from selection". Closed: logged word by word on
both ends, at every one of her five loadings, a STOVL law flew her on the
server and in her client's prediction alike at every word the prediction
was put right from - none on one end alone but for the named window below,
at most two words of the prediction's alone just after it made its law.

**At every word, not at every step, and why.** The server makes her law on
the step it first flies her selecting input, which is the step that input
reaches it; her prediction makes its own on the step it flew the input
for. The two are the same step only while the input arrives in time: sent
a step late (CI's windows-debug, runs 50380953219 and 50400214586) the
server's is a step later, and nothing the client does makes it otherwise.
So asserting the two law-made steps equal would fail on a slow send, not
on a disagreement of the laws; the words, placed on the prediction's own
steps, are what both ends can be held to. (The server's "STOVL law made at
step" line is also on its standard output, which these tests feed to the
relay, so they cannot read it.)

**What is still not true first.** Nothing of this item. What it leaves out,
named in the test: a client's first words, before its clocks' difference is
known, which no step of hers places (6 in every run); her selecting
input's first steps - the server makes her law on the step it first flies
it, which reaches it when it does, so for as many steps as an input was sent
late plus as many as a word was placed off at worst (Windows' two-step
spread, its own item) a prediction may hold a law alone (one word on CI's
windows-debug in each of runs 50380953219 and 50400214586; two such words
allowed, none other); and the
slipped run of the heavy test, where a word after a slip may be placed a
step or two off.

**Not reproduced on today's code.** The item had the server's controller
holding a law from 5.333 s, her selector off, and the prediction from her
selection at 28.69 s - figures taken on 2026-12-17 while her pitch law's
arming was being changed. Logged now (glideslope_server's "STOVL law made at
step", glideslope_cli's "law made with input"), both ends make her law on the
same input, her selecting one: at her model's own loading, the server at its
step 936 on input 150, the prediction on input 150; the server's arming said
armed at step 68 (her join) and disarmed at 936. Nothing in the code makes a
law with the selector off for a person's aircraft (sim::Controller::
fly_lift_system: a pilot's law is wanted only selected), and the server
gives a person's F-35B a controller only at her selector
(frontend/server/main.cpp). The likeliest source of the old figure is the
one 2026-12-17's review fixed: a person's F-35B with no controller was left
unarmed on the server, which read as a law flying her from her join.

**The check, word by word.** sim::Prediction::reconcile_placed now says
whether the prediction's own controller held a STOVL law at the step the
server's word was placed at, as it had flown it before the word put it right
(Correction::law_held_here: the held step's controller as it began, or the
controller now where the word is about the next step). glideslope_cli holds
that against the word, which carries her law's height asked while one flies
her on the server (net::stovl_height_asked), and says the count: "stovl law
by step: held alike at N of M words put right from (both B, neither E); the
server's alone S, the prediction's alone P; not placed U (L after a word
that was), placed off the steps held O", and the words apart against the
step its law was made on, within as many steps as it sent any input late
plus its paced clock's worst steps off.
tests/cmake/stovl_law_by_step_check.cmake fails on any word apart but the
prediction's alone within those steps after its law was made (more
than two of those fail too), on any O or L, on more than 25 first words not
placed, on fewer words placed than asked, and on words not of both kinds (a
law on both, and on neither). Nothing on the wire changed; the selftest hash
does not move (the client alone counts).

**Every loading.** Her model's own (45,400 lb, what a server gives a player
who asks for none) is held to it in
`a_players_stovl_selector_through_a_server_holds_a_heavy_f35b_wing_borne_and_the_client_agrees`
(the plain run, at least 2,000 words); each loading her figures name
(assets/figures/f35b.xml: combat, full, vertical_landing, short_takeoff) in
`an_f35b_at_her_<loading>_loading_has_a_stovl_law_on_both_ends_of_a_server_at_the_same_steps`
(tests/cmake/server_stovl_law_both_ends.cmake, at least 1,000 words each), one test
made for each loading read from the figures at configure time, the script
refusing a loading they do not name. Five of five.

**Measured** (local linux-debug, 2026-12-19, twice):

| loading | words placed | a law on both | on neither | one end alone | first not placed |
|---|---|---|---|---|---|
| her model's own | 3,029 of 3,035 | 2,906 | 123 | 0 | 6 |
| combat | 1,529 of 1,535 | 1,405 | 124 | 0 | 6 |
| full | 1,529 of 1,535 | 1,408 | 121 | 0 | 6 |
| vertical_landing | 1,529 of 1,535 | 1,405 | 124 | 0 | 6 |
| short_takeoff | 1,529 of 1,535 | 1,403 | 126 | 0 | 6 |

**Seen red**: the server made to give a person's F-35B a controller from her
first step and fly it with her selector on (frontend/server/main.cpp,
planted), the full loading's test failed: "the server's alone 127" (a law on
both 1,402, on neither 0). Taken out, it passed again (1,530 of the 1,530 words
placed alike, of 1,536 - a run apart from the table's). With the late-input allowance added, planted again: red, "the
server's alone 122"; taken out, green.

**Ports**: the four tests' ports are set aside in tests/CMakeLists.txt from
the free pairs in the tests' block (24931, 25005, 25019, 25042, each with the
one after it for the relay); a fifth loading needs one more, and configure
says so. test_server_timeouts.cmake counts their server's 30 s timeout (95
uses, 83 long).

The four tests' CI costs are estimated (tests/ci_costs/*.txt, the heavy
test's figure times 67/127, their local share of it), until a green run
measures them.

**Since changed (2026-12-20).** The window of steps above left out her
selecting input's trip, and on CI's Windows a word four steps after her law
fell outside a window of three (run 50482072587). A word apart is now
allowed only while the server had not yet flown her selecting input; see
2026-12-20-a-stovl-laws-word-four-steps-after-her-selecting-input.md.
