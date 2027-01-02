# Threats

What is defended, from whom and how; what is deliberately not defended, and
why; and the order the work is done in. Every message the server accepts is
named below with its defence, or with why it needs none.

**Last read against the code on 2027-01-02.** It is only as good as that
reading: a change to what the server accepts changes this document with it.

## What the server presently accepts

**Said first, because everything else here is conditional on it.**
`glideslope_server` binds a UDP port and reads what arrives. It parses the
envelope; it answers a `HANDSHAKE_INITIATION` with a `HANDSHAKE_RESPONSE`,
admits the key to a slot and gives it an aircraft; it opens `SEALED` bodies
under the keys that handshake agreed, and refuses one that fails its tag or
falls outside the replay window. **From inside a session it takes a client's
inputs, which fly that client's aircraft, and four reliable requests**: a
`CONTROLLER_SWAP`, a `WATCH`, a `COPILOT_ROUTE` and an `ASK_LESSON`. It lets
go a peer that says it is leaving, in a sealed `LEAVING`, or that it has not heard
from for `--timeout` seconds, giving the slot back. Anything else - anything
malformed, any kind it does not expect, a sealed body it cannot open - is
dropped or refused, and never reaches the simulation.

So the defences described here are in one of three states, and the sections
below say which:

| state | means |
| --- | --- |
| built | the code exists, a named test holds it or the text says none does, and the programs run it |
| unwired | the code exists and nothing calls it outside its test |
| not built | there is nothing, and the section says what would be needed |

**Built**: the envelope reader, the readers of all seventeen reliable
messages, the handshake, the sealing, the replay window, the reliable layer,
the table of connections, a session's two rates, and a full server's budget
of initiations. Nothing described here is **unwired** today.

**Not built**: a limit on how often an address may send before it has a
session, and the cookie reply that would do the same work; silence to a sender
that has not authenticated; refusing an input sequence far ahead of the
server's; a session that follows its client to a new address; and a client
that reads on past an answer or a refusal that is not its server's. Each is
described where it belongs and listed at the end.

## What is deliberately not defended

- **Cheating is not a threat this project has.** It is not a scored or
  competitive game: there is no rollback, no deterministic simulation and no
  server verification of a result (`REQUIREMENTS.md` 6.1). Nothing here
  defends a scoreboard, because there is none.
- **False state is defended by the shape of the thing, not by a check.**
  Clients send inputs, never state (`REQUIREMENTS.md` 6.2), so a client cannot
  claim to be somewhere it is not. **That is not the same as inputs being
  trustworthy** - see "Inputs and state updates" below.
- **Who holds a key is not this transport's business.** It authenticates a
  key, not a person (`docs/TRANSPORT.md`). One person holding four keys is
  four players as far as anything here can tell, and nothing stops them taking
  every slot on a server. An allowlist of keys per server would; none is
  planned. Nor need the keys be proven: an initiation completed from a made-up
  address holds its slot until `--timeout`, so a sender who has the server's
  public key and keeps at it can keep players out of a server with a slot
  free. Give a server's key to people you trust.
- **Traffic analysis is not defended.** The envelope is in the clear, so
  anyone watching sees that two machines are speaking glideslope, which
  version and which kind of datagram. Only a `SEALED` body is secret.
- **Nothing is defended against the machine the client runs on.** A player
  can read their own client's memory and see every other aircraft's position.
  With at most four players there is no interest management to hide anything
  behind (`REQUIREMENTS.md` 6.3).
- **Denial of service by bandwidth is not defended and cannot be here.** A
  flood large enough to fill the link is the network operator's problem. What
  is defended, or listed below as owed, is the far smaller flood that costs
  the server more than it costs the sender.

## Every message the server accepts

### The four datagram types

Every datagram begins with the same six bytes: four of magic (`GLDS`), one of
version (`2A`), one of type. `read_envelope` in `src/net/protocol.cpp` checks
them in that order and returns the reason it refused.

**The magic is checked before the version**, so a gearstick client is told it
is another protocol rather than being told its version is wrong, which would
be true and useless. A datagram shorter than the six-byte envelope is
`TOO_SHORT`; a type outside the four is `UNKNOWN_TYPE`; one of no bytes, or of
more than 1,232, is dropped by the socket's reader unanswered. Held by
`an_envelope_that_is_wrong_is_refused_with_the_reason_it_is_wrong`,
`every_truncation_of_a_datagram_is_refused_without_running_off_the_end`,
`no_single_byte_changed_anywhere_in_a_datagram_can_break_the_reader` and
`a_gearstick_client_is_refused_as_not_this_protocol`. **Built**: `take()` in
`src/frontend/server/main.cpp` calls `read_envelope` on every datagram before
it does anything else, and sends the reason it refused back as a `REFUSAL` -
see "Amplification" below.

**`HANDSHAKE_INITIATION` (`01`) is the one datagram a stranger may legitimately
send, and it is the least defended thing in this document.** The server's
answering of it is built: `Responder::answer` in `src/net/handshake.cpp` reads
it, and the server answers with a `HANDSHAKE_RESPONSE` and admits the key to a
slot. `a_client_and_a_server_complete_a_session_over_a_socket` holds the
exchange through a real socket, and
`a_server_lets_go_a_client_it_has_not_heard_from_for_its_timeout` through a
real server.

**Its payload is the layout of the controls the client sends, and the
aeroplane asked for.** A payload that says another layout than the server's,
or none, is refused `WRONG_LAYOUT` and admitted to nothing, so that inputs
meant for other controls never fly an aircraft; held by
`a_client_of_another_control_layout_is_refused_at_the_handshake_by_name`.
**A stranger's choice of aeroplane sets what its admission costs the
server**: the JSBSim model built and initialised for it - the heaviest in the
catalogue is several times the Cessna's - on the server's one step thread, on
top of the X25519 operations, for anybody a server with a free slot admits.
The id is looked up in the catalogue read once when the fleet is made, and
the loading among those her figures file names, read with it: never on the
disk per initiation and never joined to a path, so the choice is only among
what the server ships. An unreadable ask or an unknown id flies the plan's
aeroplane, and a loading not named flies her model's own; held by
`the_aeroplane_asked_for_reads_back_and_a_malformed_ask_reads_as_none`. What
bounds the cost is what bounds admissions: the slots.

**The suite is `Noise_IK_25519_ChaChaPoly_BLAKE2b`, and not the `..._BLAKE2s`
the brief named.** libsodium, which `REQUIREMENTS.md` 6.7 chooses for the
primitives, provides no BLAKE2s; BLAKE2b is a hash the Noise specification
itself defines, and the alternative was carrying hand-written cryptography
in a project that has none (`REQUIREMENTS.md` section 9).

**What an initiation costs.** The server does an X25519 operation on a
datagram from an address it has never heard of, before it knows whose key is
talking: that is the cost anybody can impose for the price of one small
datagram. IK's first message carries the initiator's static key encrypted to
the server's, so the server does learn which key is talking before it commits
a slot to it, and `a_stranger_on_the_port_cannot_complete_a_session` holds
that a sender using the wrong server key gets no session at all.

**On a full server that cost is bounded, by a budget and by reading no
further than the key.** A full server must still read some initiations, so
that a player whose client was started again from a new port is let back in
at once rather than refused like a stranger until the old session's
`--timeout` runs out (`a_player_started_again_on_a_full_server_flies_again_at_once`).
It reads one as far as the static key, which IK seals under `es`, its first
X25519 operation, and asks `Slots` whether the key is a player's
(`Responder::only_for`). A key that is no player's is refused `SERVER_FULL`
there, at one operation, where answering costs five (`es`, `ss`, the answer's
ephemeral key, `ee`, `se`); a key that is a player's but whose initiation does
not complete - a forger who sealed a player's public key without its secret -
is refused at two. **And a full server does that reading at most 32 times a
second** (`net::Budget`, `full_server_reads_per_second`), with as many at
once: past it an initiation is refused unread. So a flood can make a full
server read **32 initiations a second sustained, and double that in the first
second**, however fast it sends. Each costs one X25519 operation for a
stranger's key, two for a forged claim of a player's, and **up to five for a
player's own key** - an honest restart, or a replay of a player's captured
initiation from a new address, either of which is answered in full and given a
`Connection`. At worst, all replays, that is 160 operations a second sustained
and about 320 in a burst: a few milliseconds of one core. Held by
`a_full_server_reads_a_strangers_initiation_no_further_than_its_key`, which
counts the operations each of the three kinds of initiation cost,
`a_full_server_reads_at_most_its_budget_of_initiations_a_second`, and the
end-to-end
`a_stranger_on_a_full_server_is_refused_after_reading_no_further_than_its_key`.

**What a flood or a forger can make a full server do, besides.**

- **Spend the budget**, so that a player started again during the flood is
  refused `SERVER_FULL` unread and waits out the timeout. That is the price of
  the bound; it cannot take a slot or a session.
- **Learn nothing from which refusal comes back.** A full server refuses
  every initiation that does not complete `SERVER_FULL` - never
  `BAD_HANDSHAKE` - so a forger cannot ask it whether a key is one of its
  players' by the refusal. **The time it takes still differs**: one X25519
  operation for a key that is no player's, two for one that is. A forger on a
  quiet path who can time a refusal to tens of microseconds can tell a
  player's public key from another, if it has the key to ask about; it gains
  nothing that lets it in. Not defended.
- **Replay a captured initiation of a player's** from a new address, and be
  answered as a server with a slot free answers one: a session sharing the
  player's slot and aircraft that cannot take them over, since it cannot seal
  - see "An unproven session holds nothing" below.

**A server with a free slot reads every initiation in full, unbudgeted.** A
cookie reply and a per-address handshake budget are **not built**, and nothing
limits how many initiations one address may send a second. Either would do: a
stateless cookie the sender must echo before the server does any asymmetric
work, or a simple budget of handshakes per address per second.

**A second initiation at a live address is not a second session.** Anyone may
make a valid `IK` initiation to a public key, and anyone may replay a captured
one, so an initiation that replaced the keys at its address would put a player
off the server for the price of one datagram. An address that already has a
session therefore gets no other. The initiation that made the session is kept
beside it, and **the same bytes get the same answer back** - which is what an
honest client whose answer was lost needs - while **different bytes are
dropped in silence**, leaving the live session alone. The address is usable
again once the old session has been let go. Held by
`a_repeated_handshake_initiation_does_not_take_a_live_session_away`, which
runs a real client and a real server at once: the client completes a session,
sends its initiation again, and must still be answering the server's pings
three seconds later.

**A key has one aircraft; a second session takes over only once it has sealed
something.** A client started again from a new port while its old session is
live makes a session that shares the key's aircraft, and **the take-over waits
for proof**: the first datagram sealed under the new session that opens. Only
then are the older sessions on the key told `LEAVING` and let go. Taking over
at the answer would let anybody who captured a player's initiation replay it
from an address of their own and end that player's session, because the
initiation carries no timestamp to show it fresh. Sealing needs the
initiation's ephemeral secret, which a replayer has not got.

**An unproven session holds nothing for long and is sent nothing.**

- **A resent initiation keeps nothing alive.** Only a sealed datagram that
  opens counts as hearing from a session, so an unproven one goes at
  `--timeout` after it was admitted, and when the key's last proven session
  goes - its slot and aircraft with it - any unproven one goes too.
- **No reflection.** An unproven session is sent its handshake answer and
  nothing else - no state at 25 Hz, no reliable messages, no pings - so a
  replayed initiation makes the server send one answer per copy to an address
  of the replayer's choosing. Clients seal something at once to be sent the
  rest.
- **At most two unproven sessions per key**, the oldest let go for a newer,
  so an honest restart is never the one refused.
- **A copy's number is in the clear**: each copy of an initiation is numbered
  after its Noise message, and the answer says, sealed, which copy the server
  heard first. Whoever can change a datagram in flight can change the number,
  and with it only where the client begins counting the steps it owes at its
  join - capped (`sim::most_owed_at_a_join`), put right by the clocks'
  difference measured after, and no more than holding the datagram back would
  do. A copy with another number is the same initiation to the server: it is
  matched on its Noise message alone, so numbering admits no second session.

Held by `a_second_session_for_a_key_takes_over_its_players_slot_and_aircraft`,
`a_replayed_initiation_takes_neither_a_live_players_session_nor_its_aircraft`
and
`a_player_the_operator_drops_is_let_go_from_every_address_their_key_is_at`.

**What the take-over does not defend.** Two copies of one client running at
once with one key take the aircraft from each other, the newer winning and
the older told to leave; that is what a key is.

**The cap of two unproven sessions per key can be used against a restart.**
Any initiation of the key ever seen on the wire, replayed from new addresses,
makes a fresh unproven session each time. A steady flood of two or more such
replays per round trip pushes out an honest restart's session before its
first sealed datagram arrives, every time it tries - locking the restart out
for as long as the flood lasts. The cap is still the right trade: without it
the same flood makes unbounded sessions for the key; with it the damage is
bounded to the one key, is visible, and ends when the flood does. A rate limit
per address, not built, is what would close it. When a player's last proven
session goes while their restart's session is still unproven, the restart's
goes too, and the client, refused, joins again by itself, whichever of this
project's two clients it is.

**A key the operator dropped is refused** `DROPPED` for the rest of the
server's run, whatever its address, after its initiation has completed; held
by `a_player_the_operator_drops_is_told_and_kept_out_for_the_rest_of_the_run`.
It keeps out a key, not a person, who may mint another.

**What the handshake does not claim** is written in its own header and repeated
here because this is the document that says what is defended: it is not
reviewed cryptography. What is proved, in `tests/unit/test_handshake.cpp`, is
that both ends write the Noise community's `cacophony` known-answer vector for
`Noise_IK_25519_ChaChaPoly_BLAKE2b` byte for byte - the handshake and the
transport keys it splits into - so it matches the Noise specification as an
independent implementation reads it; and that two honest ends agree and
nothing else does - a wrong key, a changed byte and a truncated message all
fail, and a replayed initiation makes a session its replayer cannot read.

**`HANDSHAKE_RESPONSE` (`02`) is one a server should never accept at all**,
because a server never initiates: `take()` returns without a word on one, in
the same arm as `REFUSAL`. Built; no test points at that arm on its own.

**The client's side of it is the undefended one, at a first join.**
`ClientSession::join` in `src/net/session.cpp`, by which both clients join,
takes a `HANDSHAKE_RESPONSE` from whatever address it arrives from, and if
`Initiator::finish` cannot open it, gives up. So one forged datagram of type
`02`, from anywhere, arriving before the real answer, ends a connection
attempt. The forgery gains nothing else, because it cannot produce an answer
that opens. **What would defend it: read on until the answer that opens
arrives or the time given runs out, rather than give up on the first that does
not.** That is not built for a first join. It is how a client let go joins
again (`Rejoin::hear`, `src/net/rejoin.cpp`), which ignores an answer that
does not open.

**`SEALED` (`03`) is where every protocol message lives**, and its defence
is the whole of the authenticated encryption: at an address that has a
session, a body that does not authenticate under that session's keys is
dropped in silence, with no reply of any kind, so that a forged datagram is
neither an amplifier nor an oracle. One from an address with no session is
refused `BAD_HANDSHAKE`, which is how a client learns it has been let go.
Built, in the `sealed` arm of `take()`. The cipher is libsodium's
ChaCha20-Poly1305 under the handshake's keys, one key per direction, so a
datagram cannot be reflected back at its sender.

**The sequence number and the replay window `REQUIREMENTS.md` 6.7 requires are
built**, in `src/net/sealing.cpp`. Eight bytes of sequence number ride in the
clear in front of every sealed body; they are the cipher's nonce and the tag's
additional data, so changing one only stops the body opening. The opener keeps
the highest number it has opened and a window of `replay_window` (64) behind
it, and answers `replayed` for a number it has already opened, `too_old` for
one further back than the window, and `not_ours` for one that does not open -
and it checks the window before running the cipher, so a replay is cheaper to
refuse than to open. A body that does not open never moves the window.
`a_sealed_body_that_arrives_twice_opens_once`,
`every_order_of_arrival_opens_every_sealed_body_exactly_once`,
`a_sealed_body_older_than_the_window_is_refused_and_the_limit_is_stated` and
`every_change_to_a_sealed_body_is_refused` hold it, and the limit is stated
rather than implied: a datagram 64 or more behind the newest is
indistinguishable from a replay and is refused.

**Inside the seal, the first byte says which of six kinds the body is**
(`src/net/inside.hpp`), and all six are built:

| kind | what the server does with one from a client |
| --- | --- |
| `reliable` | hands each message up once and in order, and acts on the four kinds named below |
| `inputs` | flies the sender's own aircraft with them, and no other |
| `state` | ignores it: a server's to send, never a client's |
| `ping` | sends a `pong` back with the same token |
| `pong` | believes it only when its token is the one outstanding |
| `leaving` | lets the sender's own session go (see "Ending somebody else's session") |

A first byte the server does not know is ignored rather than refused,
deliberately, so that a later version's client is not dropped for speaking
one.

**A sealed body is matched to a session by its source address**, not by its
key, so the replay window is per address entry rather than per key - see "An
unauthenticated datagram from anywhere" below.

**`REFUSAL` (`04`) is a datagram the server sends and must never act on.** It
is sent in the clear because there may be no session to seal it with, which
means anyone can forge one to anyone. The rule that follows is that a refusal
is advice to a person, never a command to a program: a client must not tear a
session down because an unauthenticated byte told it to, and a server must
never answer a refusal with a refusal, which is how two spoofed endpoints are
made to shout at each other for ever.

**The server's half of that rule is built**: `take()` returns without a word
on a `REFUSAL`. **The client's half is built for a session, and not for a
first join.** Once a session exists (`net::ClientSession`, which both clients
run) it ignores every datagram that is not a `SEALED` one that opens, with one
exception: **a `BAD_HANDSHAKE` from the server's address, heard after nothing
has opened under the session for three seconds** - the server's knocks, and
the client's own `PING`s, all unanswered - ends that session, and the client
joins again with a new initiation (`TRANSPORT.md`, "Refusals"). A forged
refusal therefore moves nothing while the session works
(`a_refusal_lets_a_session_go_only_from_the_server_for_no_session_after_three_quiet_seconds`),
and after three seconds' silence it costs nothing: while the client tries to
join again it knocks on the old session under its keys, with a token of the
attempt's own, and that knock's answer takes it back to that session -
held for each client by
`a_client_refused_by_a_forger_while_its_session_is_quiet_goes_back_to_it` and
`the_client_with_the_window_refused_by_a_forger_while_its_session_is_quiet_goes_back_to_it`.
**A held update is not the answer**: a party on the path who delays the old
session's datagrams and releases them later cannot send the client back to a
session the server has let go, because only the `PONG` to the attempt's own
knock does that (`joining_again_goes_back_only_on_the_old_sessions_answer_to_its_own_knock`,
`a_client_let_go_with_its_last_updates_held_joins_again_without_going_back`).
A forged `SERVER_FULL`, `DROPPED` or `WRONG_LAYOUT` from the server's address
during that attempt does end it.

**A first join is ended by one unauthenticated datagram**, which is the thing
the rule forbids: `ClientSession::join` gives up on any `REFUSAL` that reaches
its socket, whatever its reason and from any address. Not defended.

**Eight of the nine reasons are sent, and two of those leak.** The nine -
`UNKNOWN`, `NOT_THIS_PROTOCOL`, `WRONG_VERSION`, `UNKNOWN_TYPE`, `TOO_SHORT`,
`SERVER_FULL`, `BAD_HANDSHAKE`, `DROPPED`, `WRONG_LAYOUT` - are held against
`docs/TRANSPORT.md` by
`the_transport_document_and_the_code_agree_byte_for_byte`. `UNKNOWN` is sent
by nothing. `DROPPED` and `WRONG_LAYOUT` are sent only after the initiation
has completed, so `DROPPED` is said only for an initiation made with the
dropped key's secret, or a replay of one. `SERVER_FULL` and `BAD_HANDSHAKE`
each tell an unauthenticated sender something: that the session is full, and
that a handshake was attempted and failed or that an address has no session.
**They should be sent only after the far end has authenticated, or not at
all, and the server sends both before.** Nothing in `docs/COMPLETION_PLAN.md`
carries that.

### The seventeen reliable messages, and which way each goes

**Thirteen of the seventeen are only ever sent by the server.** The server
owns the lobby, the session clock, the weather, what each aircraft is and
which terrain dataset everyone agrees on (`REQUIREMENTS.md` 6.3); a client
sends none of them, and a server handed one acknowledges it, so that the
client stops repeating it, and does nothing with it.

| message | who sends it | would a server act on it |
| --- | --- | --- |
| `LOBBY` | server | no |
| `SESSION` | server | no |
| `WEATHER` | server | no |
| `WEATHER_ALOFT` | server | no |
| `RUNWAY_CONDITIONS` | server | no |
| `AIRCRAFT` | server | no |
| `TERRAIN_DATASET` | server | no |
| `CONTROLLER_SWAP` | server, and a client asking | **yes** |
| `COPILOT_ROUTE` | a client | **yes** |
| `WATCH` | a client | **yes** |
| `ASK_LESSON` | a client | **yes** |
| `LESSON` | server | no |
| `TAKE_OVER_REFUSED` | server | no |
| `LEARNT_LANDING_REFUSED` | server | no |
| `TRAFFIC_INSTRUCTION` | server | no |
| `LAW_STATE` | server | no |
| `GIVEN_STATE` | server | no |

**So four have a client-to-server threat surface**, and the readers for the
rest matter in the opposite direction: they are what defends a client against
a server that is hostile, broken or a different version. That direction is not
hypothetical - a client is told a server's host, port and key by whoever ran
the server: on a command line (`glideslope_cli connect HOST:PORT KEY`,
`glideslope --server HOST PORT --server-key KEY`) or in the one-line
`server.txt` of `REQUIREMENTS.md` 6.6.

**Every request is held to a rate** (`src/net/budget.hpp`): a session may make
**8 a second, with 8 at once**, whichever of the four they are. One past that
is acknowledged, as the reliable stream needs, and ignored - a take-over is
answered `TAKE_OVER_REFUSED` - and the server says how many when it lets the
session go. Held by
`a_session_is_held_to_its_stated_rates_on_a_clock_the_test_sets`,
`a_client_sending_faster_than_its_stated_rates_is_held_to_them` and
`a_take_over_past_the_servers_rate_of_requests_is_refused_and_said`.

Common to all seventeen, and all built - in `src/net/messages.cpp`, but for
`LAW_STATE` and `GIVEN_STATE`, which carry a client's own motion as a state
update does and are read in `src/net/state.cpp`:

- **A body is read as the kind its first byte says and never as another.**
  All 289 pairs are tried by `no_message_reads_as_a_kind_it_is_not`, and the
  272 that do not match are refused.
- **Text is printable ASCII (`20` to `7E`) or the message is refused**, since
  a server's words are printed on its player's terminal, where an escape from
  a hostile one could rewrite the screen. Until 2027-01-02 a session's name, a
  METAR, a forecast's time, an aircraft's ids and a dataset's name were not
  held to it. `no_message_with_a_byte_outside_printable_ascii_in_any_of_its_words_is_read`
  puts each of the 161 other bytes into every text of every message.
- **A message with anything trailing is refused**, so nothing can be hidden
  behind one. `every_message_with_anything_trailing_is_refused` appends one
  byte to each of the seventeen.
- **A message that has been cut short is refused.** The `Reader` marks itself
  broken on the first read it cannot satisfy, answers zero from then on and
  never runs off the end of its buffer. `every_truncation_of_every_message_is_refused`
  walks every prefix of each.
- **A count above its limit breaks the reader rather than being trimmed**: a
  sender asking for more than this protocol allows is not one to guess at. A
  reader that trusted a count could be told to hold four billion slots by six
  bytes.
- **A text field longer than the caller will accept breaks the reader rather
  than being cut**, in `Reader::text`.
- **A number that is not a number is refused, in every floating-point field
  of every message** - see "Numbers that are not numbers" below.
- **`out` is untouched unless the read succeeded**, so a caller cannot act on
  half a message it has been told not to trust.
- **Every single-byte change to every message either reads or is refused, and
  never anything else** - each byte against each of the 255 other values it
  could hold, in `every_single_byte_change_to_every_message_is_read_or_refused`.

The main limits, from `src/net/messages.hpp`, which
`the_transport_document_and_the_code_agree_about_the_messages` holds against
`docs/TRANSPORT.md`:

| limit | value |
| --- | --- |
| `most_slots` | 4 |
| `most_levels` | 24 |
| `most_near_ground` | 4 |
| `most_microbursts` | 16 |
| `most_weather_stations` | 32 |
| `most_runway_conditions` | 16 |
| `most_metar_bytes` | 256 |
| `most_name_bytes` | 64 |
| `most_time_bytes` | 32 |
| `sha256_bytes` | 32 |
| `most_tanks` | 32 |
| `most_route_waypoints` | 12 |
| `most_waypoint_name_bytes` | 32 |
| `most_reason_bytes` | 160 |
| `most_lesson_id_bytes` | 64 |
| `most_debrief_lines` | 6 |

**None of those is a generous guess, and that is itself a defence.** Each is
chosen so that its message fits in one datagram: `most_message_bytes` is 1193,
being 1232 less the six-byte envelope, the 24 bytes of sealing (its sequence
number and tag), the inside byte and the reliable layer's eight-byte header,
and `every_message_filled_to_its_limits_fits_in_one_datagram` fills every kind
that has anything to fill and holds it under that. A limit set loosely is not
a harmless limit here - it is a message that cannot be sent at all, because
nothing fragments.

#### `LOBBY`

Server to client. **Its weakest point is that a slot's index is checked for
range and for nothing else**: nothing requires the indices to be distinct, to
be in order, or to match the row's own position, so a lobby of four rows all
claiming slot 0 reads cleanly. `Slots::lobby()` always writes exactly
`players_allowed` rows in slot order, so a correct server never sends such a
thing. What would defend it: refusing a row whose index is not its position.
Until then a client must not use the index to decide which row is which; the
command-line client prints it, and neither client does anything more with it.

What is checked: the slot count against `most_slots`, so at most four rows;
each index against `most_slots`; each row's controller against
`known_controller`, so a value outside `NOBODY`, `PERSON` and `AI` makes the
message unreadable rather than defaulting to something; each name's length
against `most_name_bytes`; and `players_allowed` against 1 to `most_slots`.

#### `SESSION`

Server to client. What is checked: the name's length against
`most_name_bytes`, the clock for being finite, and nothing trailing. A negative
clock, or one of 1e300, reads cleanly, and `began_unix_ms` is any `u64`.
**Neither client flies by either**: the command-line client prints them, and
the session's clock a client keeps is the state updates'.

#### `WEATHER`

Server to client: one station's report, in one of `most_weather_stations`
slots. The client flies it.

What is checked: the station's slot; the METAR's length against
`most_metar_bytes`; the station's latitude and longitude for being on the
Earth; the microbursts against `most_microbursts`; the turbulence flag against
0 or 1 exactly, the severity against 7, and **the severity held to `00` when
the flag says there is none**, so that a byte nobody reads cannot carry
anything; the moment it took over for not being before the session began; the
time it blends in over for being between nought and a day; and still air - an
empty METAR - for saying nothing else. Each refusal is built by
`every_refusal_the_document_names_for_a_weather_is_refused`.

**A METAR that reads as a field and not as a METAR** is refused by the client
before it is flown, and the air before it kept
(`a_weather_whose_metar_cannot_be_read_is_refused_and_the_air_before_it_kept`).
**A microburst's own numbers are not checked for range**, by the reader or by
the code that makes the report of them: a latitude of 1e300 reads, as do a
downdraught of any speed and a radius below nought. One of no radius or no
duration moves no air. What is left is that a hostile server can put any wind
it likes in a client's own prediction, which its state updates then put right.

At its limits the whole message is 1,088 bytes of the 1,193 a datagram leaves.

#### `WEATHER_ALOFT`

Server to client, sent after a `WEATHER` that says one follows, and dropped
without it, or for another station's slot. Until it has come, the `WEATHER` it
completes is not flown.

What is checked: the station's slot; the forecast time's length against
`most_time_bytes`; the pressure levels against `most_levels`; the near-ground
winds against `most_near_ground`; and nothing trailing. **Its numbers are
checked for being numbers and not for range**: a pressure of zero and a height
below the centre of the Earth read, and these feed the wind a client's
prediction flies in.

At its limits it is 1,094 bytes, **the largest message this protocol has**,
against the 1,193 a datagram leaves. It is the message with the least room, so
it is the one to re-measure if any of those limits is ever raised.

#### `RUNWAY_CONDITIONS`

Server to client: the runways the server's weather lays a condition on, and
until when those near its station stay wet. What is checked: the station's
slot; the count of runways against `most_runway_conditions`; each runway for a
place on the Earth, a heading within a full turn, a length above nought and no
more than 20 km, and a condition code of 1 to 5; the times for not being below
nought; and the wet time held to nought when its flag says there is none. Held
by `every_refusal_the_document_names_for_runway_conditions_is_refused`. One for
a weather the client is not flying is dropped. A hostile server can still make
a client's prediction brake as if on ice, which its state updates put right.

#### `AIRCRAFT`

Server to client. **It carries the name of a JSBSim model's directory, which
is a path fragment from the network, and no client opens it.** Its reader
checks that it is no longer than `most_name_bytes` and nothing else, so
`../../..` reads cleanly; what defends it is that both clients look the
catalogue id up among their own catalogue's and fly the model that entry
names. An id not in the catalogue is never flown. A loading is looked up
by name in the aeroplane's own figures, and never joined to a path either.

What is checked: the id, the model and the loading each against
`most_name_bytes`; the tanks against `most_tanks`; and nothing trailing. The
aircraft's number is any byte.

**Her tanks' contents** are numbers a hostile server chooses, and a client
puts them on its own prediction. The reader refuses a NaN, an infinity and a
tank below nought; the client (`Flight::put_tanks` in the one with the window)
refuses a count that is not her model's count of tanks and a tank holding more
than her model's capacity for it, and keeps the tanks she had. Held by
`every_refusal_the_document_names_for_an_aircrafts_tanks_is_refused`. What is
left to a hostile server is any weight between empty tanks and full - her
prediction flown lighter or heavier than the server flies her, which
reconciliation puts right as any drift is. Each one said begins her prediction
again, which a hostile server could repeat as often as it sends reliable
messages.

#### `TERRAIN_DATASET`

Server to client. The reader checks the name's and the version's length
against `most_name_bytes`, requires exactly `sha256_bytes` (32) bytes of hash,
and refuses anything trailing. What a client does with it is under "A wrong or
malicious terrain dataset" below.

#### `CONTROLLER_SWAP`

**A client may ask for its own aircraft, and nothing else.** The message names
an aircraft by number, and a reader cannot tell whose datagram it is, so the
check is the server's: it honours a swap only when the number is the one the
sender's `Connection` flies. A client asking to hand over another player's
aircraft, an AI's, or one that does not exist is acknowledged and nothing
more. What may be asked for is `PERSON`, `AI`, or the learnt landing, which is
given only at its gate and otherwise refused with the reason
(`LEARNT_LANDING_REFUSED`); a controller byte that is none of the four known
makes the message unreadable. A player's aircraft keeps its number and slot,
so a swap cannot move anybody else.

**The one exception is taking over** an aircraft the AI is flying
(`Fleet::take_over`): the sender's slot moves to it, and its own aircraft goes
to the AI under a new number. It is refused for a player's aircraft, one the
AI is not flying, or a wreck, so no client should be able to take another player's aircraft
or be moved by anybody else's request; and a server started with
`--no-take-over` refuses it outright. **Once, in testing, a take-over of
another player's aircraft was not refused, and why is not known.**

**The time in it is not believed.** `at_simulation_time_s` is refused if it is
a NaN or an infinity; from a client it is otherwise ignored, and the time the
server announces is its own clock's.

What one costs the server is a controller changed - for a take-over, an
aircraft renumbered - and its announcement to every client, at most eight
times a second a session.

#### `COPILOT_ROUTE`

**A client sends a route for its own aircraft**, which its copilot - a
language model the client asked with the player's own key - planned. The key
never reaches the server, so a server operator cannot spend a player's key,
and a player's client cannot spend the operator's. The threat is a route that
would hurt: one that flies into the ground, too slow to stay in the air, too
tight to follow, or somewhere absurd. **The server trusts none of it.** The
reader refuses a name that is anything but letters, digits and underscores,
since it becomes a word on a flight plan's line and in the operator's log, and
more than `most_route_waypoints`
(`every_refusal_the_document_names_for_a_copilot_route_is_refused`). The route
is then read as a flight plan (`sim::parse_flight_plan`, which refuses numbers
and orbits it cannot fly) and checked against the aircraft as the server has
it, with the same checks a copilot's answer is held to
(`copilot::change_refusal`); one that fails is refused, printed, and changes
nothing (`a_route_the_server_cannot_fly_is_refused_by_it_though_a_client_sent_it`).
It can be for the sender's own aircraft only, and never a wreck.

**The ground along the route is not checked**: every height must be 500 ft
above the ground beneath the aircraft as the route is read, and nothing
looks at the ground between there and each waypoint, so a route at 3,000 ft
over rising ground is taken and flown into it - as the server's own plans
and a player's hands can be. **A landing** is made only on a runway of the
server's own collision ground that the route's names, and on the server's
numbers for it, so a route cannot put an aircraft down on a made-up runway in
a field or at a made-up elevation
(`a_copilots_route_landing_on_no_runway_the_server_has_is_refused`); finding
those ends walks every runway the server has, once per route read. **A
vertical landing** is flown only by an aircraft with a lift system at a weight
she hovers at, as the server weighs her
(`a_copilots_route_ending_in_a_vertical_landing_is_refused_an_f35b_too_heavy_to_hover`),
and on a point within 200 km; **its point's ground is not checked**: it may be
put down on water, a roof's height of terrain the DEM does not hold, or a
slope, as a player's own STOVL landing may. What the server cannot stop is a
route that is flyable and foolish - over the sea until the fuel runs out, say
- which is no more than a player flying their own aircraft badly.

#### `WATCH`

**A client says which aircraft it is watching**, by number, or none. It
changes only what that client is told: the watched aircraft's controls, in its
own state updates. Any number reads; one that is not flying is told nothing.
It tells a client nothing it could not see already - where every aircraft is -
beyond the positions of one aircraft's controls, which is what riding along is
for. Watching another player's aircraft is allowed: its controls are no more
private than its position. The number a client gives its asking is carried back
to it and to nobody else, and means nothing to the server.

#### `ASK_LESSON` and `LESSON`

**`ASK_LESSON` is a client's**, and asks for its own aircraft only: the server
refuses one naming another's, and looks the lesson's id up among the lessons
it read at start - never joined to a path; the reader refuses an id that is
anything but `a`-`z`, `0`-`9` and `-`. The worst a client can do with it is
move its own aircraft to where a lesson begins, near where she is, and have
the AI fly her; her lesson begun on the runway or the approach is put back
there once at the hand-over.

**It does cost the server work.** Where the lesson is taught, and every figure
it reads, are found on a thread of its own, one at a time, so that the step
loop does not wait for them
(`a_lesson_asked_for_the_flying_boat_flies_none_of_her_steps_on_the_servers_step_loop_and_is_handed_over_unwrecked`);
putting her where the lesson begins, loaded and initialised again, is done on
the step loop. Each time a lesson loads her, her `AIRCRAFT` goes again to
every client. **At most two places are being found for one aircraft**: a third
ask is refused while they are, so a client asking as fast as it may where the
tiles are slow cannot pile up threads, as it could until 2027-01-02
(`a_client_asking_for_eight_lessons_at_once_has_two_looked_for_and_the_rest_refused`).
The rest is bounded by the client's rate of requests: at most eight a second.

**`LESSON` is the server's alone**: a hostile server could tell a client a
stage or a debrief that is not so, which is words the player reads; its reader
refuses any byte outside printable ASCII, any count past the limits, and a
part that says what it has not
(`every_refusal_the_document_names_for_a_lesson_is_refused`).

#### `TAKE_OVER_REFUSED`, `LEARNT_LANDING_REFUSED` and `TRAFFIC_INSTRUCTION`

Server to client, and words to a person, or the number of an aircraft. A
hostile server could refuse what it did not, or tell a person to leave the
circuit for traffic that is not there; the player reads it and may ignore it,
and it moves nothing. The text of the last two is printed on the player's
terminal, so each reader refuses any byte outside printable ASCII
(`every_refusal_the_document_names_for_a_learnt_landing_refusal_is_refused`,
`every_refusal_the_document_names_for_a_traffic_instruction_is_refused`), and
no more than `most_reason_bytes` of it reads.

#### `LAW_STATE` and `GIVEN_STATE`

Server to client: the state of an F-35B's hover law, and an aircraft's engines,
flight controls, tanks and levers, from which a client begins its prediction of
its own aircraft. A hostile or broken server could say what is nonsense - a
stage past hovering, a NaN, a hover law where there is none, a run past its
count, more parts than allowed - and the readers refuse every such one
(`a_law_states_every_number_is_read_exactly_or_refused`,
`every_refusal_the_document_lists_for_a_given_state_is_refused`); parts are
gathered whole or not at all
(`her_engines_and_flight_controls_said_in_parts_are_gathered_whole_and_only_whole`).
One well-formed but wrong misleads only that client's prediction of its own
aircraft, and puts its stick where the server said, which its person moves on
from; the next state updates put it right. It reaches no other client and no
file. A server that lies about where it holds an aircraft can as well fly it
otherwise - it owns every one.

### Inputs and state updates

**A client's inputs fly its own aircraft, and no other.** The server takes the
aircraft from the sender's `Connection`, never from the packet, which names
none. `src/net/inputs.cpp` holds both ends, and both clients and the server run
them.

**The range is answered by the encoding, as far as -1 to 1.** Every control
goes on the wire as a 16-bit fraction of that, so nothing outside it, and no
NaN, can be expressed. **Nothing narrower is checked**: many of the twenty-one
controls use only 0 to 1, and one sent below nought reaches the flight model as
it is (`docs/TRANSPORT.md`, "Inputs"). What that can hurt is the sender's own
aircraft. The receiver also refuses a frame count of nought or more than
`redundancy` (4), a packet whose newest sequence is smaller than its own frame
count, and anything trailing;
`an_input_receiver_refuses_anything_that_is_not_an_input_packet` holds it.

**The rate is held.** A session may send **240 sealed datagrams a second, with
240 at once**; one past that is opened and then dropped unread (see "An
unauthenticated datagram from anywhere"). At most 120 inputs wait to be flown
for a client, the oldest let go past that, and a frame's own step moves only
how far apart inputs read together are flown, never one before the step the
server has reached.

**The rule about a sequence far ahead is not built.**
`InputReceiver::received` takes whatever sequence arrives as the newest it has
seen, so one packet claiming sequence 4,294,967,295 makes it ignore every real
frame for the rest of the session. Only the session's own client can send one,
since the packet is sealed, and it is that client's aircraft alone that stops
listening. What would defend it: refusing a sequence further ahead than the
session's input rate could account for.

**The STOVL mode selector (control 18) is read as a threshold, not a value**:
any frame at or above 0.5 is STOVL mode and any below is conventional flight,
and an aeroplane without a lift system ignores it. A STOVL command above her
cleared airspeed is flown with the fan's doors closed (`sim::apply`), never
thrown out of the server's step.

**State updates go from the server to a client**, 25 a second, and a `state`
body from a client is ignored. Their reader (`read_state`, `src/net/state.cpp`)
refuses a packet cut short or with anything trailing, more than 20 aircraft, a
controller or condition it does not know, and a NaN or an infinity; held by
`every_truncation_of_a_state_packet_is_refused`,
`every_single_byte_change_to_a_state_packet_is_read_or_refused` and
`a_state_packet_refuses_a_nan_and_an_infinity_in_every_field`. What one says
is believed: where every aircraft is, is the server's to say.

## Amplification

**The server replies to addresses that have not authenticated, in two ways**:
a `REFUSAL` and a `HANDSHAKE_RESPONSE`.

The refusal's ratio is small and fixed: a `REFUSAL` is seven bytes, and the
smallest datagram that can provoke one is a single byte, refused as
`TOO_SHORT`. Seven bytes out for one in is not much of a weapon, but it is not
nothing when the source address is forged, and **the fix is not built**: say
nothing at all to a datagram too short to be one of ours, and to one whose
magic is not ours. A sender that got the magic right deserves an answer; a
random byte does not.

**A `HANDSHAKE_RESPONSE` is smaller than what provokes it** - 56 bytes, for an
initiation of 108 at the least - so it does not amplify. It does go to
whatever address the initiation claimed to come from, before that address has
proved it can receive anything, and it costs the server X25519 operations as
well as the bytes. **On a server with a slot free nothing bounds how often**,
which is the gap named under `HANDSHAKE_INITIATION` above.

**The opening burst waits for proof.** What a joining client is told -
`TERRAIN_DATASET`, `SESSION`, `LOBBY`, each station's `WEATHER`,
`WEATHER_ALOFT` and `RUNWAY_CONDITIONS`, and every `AIRCRAFT` - is many
datagrams for one handshake, and is the amplifier that would be worth having.
None of it is sent until something sealed under the session has opened, which
only a client that received the answer can do; nor are state updates and
pings. Held by
`a_replayed_initiation_takes_neither_a_live_players_session_nor_its_aircraft`.

Inside a session a `pong` answers a `ping`, the same size, for a peer that has
authenticated. The 1232-byte cap bounds every single reply.

## Replay

**What is sealed has a replay window, and the handshake does not.** A sealed
body carrying a number already opened, or 64 or more behind the newest that
opened, is refused before the cipher is run (`SEALED`, above).

**The handshake is covered by memory, not by the cipher, and only from the
address that sent it.** The server remembers every initiation that has made a
session by its first 32 bytes, the initiator's ephemeral key, together with
the address it came from. It drops a copy from **that same address** in
silence once that session is gone, and says so on its log (`Taken`, in the
server's `main.cpp`); while the session is live, the copy gets the same answer
again. Held by
`a_copy_of_an_initiation_arriving_after_its_session_was_let_go_makes_no_second_player`.

**What a replayed or forged initiation can do:**

- **Replayed from the address it came from**, it is dropped or answered as
  before, without any X25519 work.
- **Replayed from any other address**, spoofed or not, it is answered. The
  replayer gets a session it cannot read
  (`a_replayed_initiation_makes_a_session_the_replayer_cannot_read`), which
  shares the key's one aircraft and slot, cannot take them over, is sent
  nothing but its answer, and is let go `--timeout` after it was admitted
  however often it is resent.
- **It is not dropped from every address, on purpose.** Anybody who saw a
  player's initiation on the wire could then inject a copy from a spoofed
  address to arrive first, and the player's own would be dropped. Keyed by
  address as well, the copy takes only its own address.
  `a_copy_of_an_initiation_from_another_address_arriving_first_does_not_keep_its_client_out`
  builds that race.
- **A NAT that rebinds the client's port between resends** makes two
  addresses of one client, and each gets a session; they share the key's one
  aircraft. It is not defended. The session the client does not use goes
  quiet and is let go after `--timeout`.
- **A forged initiation carrying somebody else's ephemeral key** but sealed
  by the forger fails `Responder::answer` without the ephemeral's secret, so
  it is never remembered.
- **The memory fills without the attacker's own handshakes.** One captured
  initiation replayed from many spoofed addresses is a new entry for each. The
  memory holds the newest 16,384, about 3 MiB, and forgets the oldest first.
  **Forgetting one only means a copy from that address is answered again**,
  with a session nobody can read; it never locks anybody out. A restarted
  server remembers nothing, with the same result. Refusing an old initiation
  outright would need a timestamp in it, as WireGuard has, and this protocol
  has none. What would bound the flood is the per-address rate limit that is
  not built.

The reliable layer throws away a message whose number is at or below the last
one delivered, and `a_reliable_message_that_arrives_twice_is_handed_up_once`
holds it. **That is duplicate suppression, not a replay defence**: it exists
so that retransmission delivers exactly once, and it believes whatever
datagram it is handed. The window is in front of it: the server and both
clients run their `Reliable` inside the sealed body, and what reaches it has
already opened under the session's keys. A `CONTROLLER_SWAP` captured from one
session opens in no other, and its time is not believed anyway.

**The reliable layer does not believe an acknowledgement it could not have
earned.** It keeps the highest number it has actually put on the wire and
ignores anything above that, so an acknowledgement of `0xFFFFFFFF` lets go of
nothing; `an_acknowledgement_of_a_message_that_was_never_sent_is_not_believed`
holds it. A forged acknowledgement of a message that *was* sent is what the
sealing stops. That is how the server and the clients are written rather than
a type: nothing stops a caller feeding `Reliable::received` raw socket bytes.

## Numbers that are not numbers

**Every message rejects a NaN and an infinity in every one of its
floating-point fields.** In `src/net/messages.cpp` the refusal is in one
wrapping reader that every `f64` passes through, so a field added later is
checked without anyone remembering to, and the message is refused whole rather
than handed up with a hole in it.
`every_floating_point_field_of_every_message_refuses_a_nan_and_an_infinity`
walks forty such fields, putting both infinities and four NaNs in each, and
five extreme but real numbers, which must read but where the field has a range
of its own. An `AIRCRAFT`'s tanks, and the numbers of `LAW_STATE`,
`GIVEN_STATE` and the state update, have tests of their own, named above.
`src/net/state.cpp`, which reads all but the tanks, checks each number where it
reads it.

World positions are double precision and Earth-centred, and a NaN entering
there would spread through the floating origin and the terrain query rather
than stopping at the field it arrived in; a NaN clock poisons every comparison
made against it.

**Range is checked where a range was known, and not everywhere.** A
`WEATHER`'s station, its times and its blend, every number of a
`RUNWAY_CONDITIONS`, and an `AIRCRAFT`'s tanks are held to theirs. **Not
checked**: a microburst's numbers, every number of a `WEATHER_ALOFT`, and the
`SESSION`'s clock. All of those go from the server to a client, where the most
they spoil is that client's own prediction. **From a client to the server**,
the numbers of a `COPILOT_ROUTE` are held by the plan's reader and the
copilot's checks, the time of a `CONTROLLER_SWAP` is ignored, and the input
packet cannot carry either kind of nonsense.

## Ending somebody else's session

**A goodbye is sealed, so only the session's own client can say it.** A client
that is leaving sends `LEAVING` (`06`) inside a `SEALED` datagram, and the
server lets that session go at once, exactly as `--timeout` would - its
aircraft as `--on-leave` says, its slot back. Were the goodbye in the clear, or
matched by address alone, anybody who could write a player's address on a
datagram could take them off the server with one; the silence it replaces
cannot be forged at all, only caused. So the server acts on a goodbye only
once it has opened under the keys of the session its address has. **Built**,
in the `leaving` arm of `take()`. What each forgery gets:

- **Its own session's goodbye from another address** that has a session: it
  does not open under that session's keys, and is dropped without a word.
- **From an address with no session**: refused, `BAD_HANDSHAKE`, like any
  sealed datagram from a stranger. Nobody is let go.
- **Another session's goodbye from a player's address**: it does not open
  under that player's keys. A goodbye replayed into a *later* session from
  the same address is this case - a later session has keys of its own.
- **A copy of a goodbye within its own session** is refused by the replay
  window; and the first one to open has already ended the session, so every
  later copy is from an address with no session.

`a_goodbye_from_another_address_or_session_lets_nobody_go` builds the first
three, waits for the refusal of the second, and holds the server to letting
each session go only by its own goodbye, after its whole stay; it fails when
a datagram that does not open lets its address's session go.
`a_client_that_says_it_is_leaving_is_let_go_at_once` holds the honest case.
The replay window's own tests hold the fourth.

**What a goodbye does not change.** An on-path attacker who can drop a
client's datagrams could always have its session let go by silence, and still
can: a goodbye is not reliable - three copies, each sealed afresh, and the
timeout if all three are lost - so dropping them delays a leaving and does no
more. A goodbye costs the server what any sealed datagram does, one opening,
and a session it ends frees a slot the same way the timeout sweep does.

## An unauthenticated datagram from anywhere

**The socket binds every address the machine has** - `INADDR_ANY` and
`in6addr_any` in `UdpSocket::bound` - so anyone who can route a packet to the
port can send to it, and nothing filters by source. There is no
`--listen-address`.

**UDP source addresses are forgeable, and nothing here can tell a datagram that
came from an address from one that claims to.** Noise does not bind a session
to an address, which is the right answer for a player whose phone hands over
between networks - but the server does the opposite: its connection table is
keyed by the address's text, so **a session is identified by its address and
not by its key**. A client whose address changes therefore loses its session:
nothing it sends from the new one opens, and it must join again, by a
new initiation, which takes its slot and aircraft over from the old session as
any restart does. **A session identified by its key, its address updated only
from a datagram that has already authenticated, is not built.**

An unauthenticated datagram costs the server one `recvfrom`, an envelope read,
and then whatever its type asks for: a `REFUSAL` written and sent; a check of
the replay window and, past it, one AEAD open that fails, for a `SEALED` one
written with a player's address; or, if it says `01`, the X25519 operations
counted under `HANDSHAKE_INITIATION` above - and, for an initiation that
completes at a server with a slot free, an aircraft loaded. **There is no rate
limit before a session**, so a sustained flood keeps a core busy for as long
as it lasts. At most 512 datagrams are read between one look at the
simulation's steps and the next.

**Inside a session, a client is held to 240 sealed datagrams a second** (with
240 at once). One past that is opened first - so that a forger writing its
address on garbage spends nothing of its budget - and dropped unread, so that
what a session's flood costs is an AEAD open a datagram, not an input applied
or a `PONG` sent. A goodbye is never dropped for it. 240 is eight times this
project's clients' input rate of 30 a second, room for their knocks and
acknowledgements. Held by the tests of the rates named above.

## Resource exhaustion through the reliable layer

**The queues are bounded, and so is the number of peers that have one.**

`Reliable::send` refuses once `most_waiting` (4,096) messages are waiting to
be acknowledged, and
`a_reliable_sender_refuses_once_too_many_are_waiting` holds it. At most 4,096
bodies of at most 1,193 bytes is about 4.7 MiB a peer at worst, for one that
never acknowledges; a join's weather, the most a server queues at once, is a
few hundred. Only `most_in_flight` (256) of them are on the wire at once, so a
peer that withholds its acknowledgements gets those 256 repeated every quarter
of a second and nothing more.

The receiving side is the one a client touches. A peer that sends messages
2 upwards while withholding message 1 makes the receiver hold them:
`Reliable::received` keeps at most `most_held_back` (256) out-of-order bodies
and drops the rest. Each is bounded by the datagram it came in, so at most
1,193 bytes, which puts the worst case at roughly 298 KiB per peer before the
map's own overhead.

**With at most four players, that is about 1.2 MiB, and the four is the real
defence.** It comes from `Slots`: `admit` returns nothing once `full()`, and
`players_allowed` is held to 1 to `most_slots` twice over, by `wrong_with()`
in the server's argument parsing and again by `std::clamp` in the `Slots`
constructor. A `Connection`, and the `Reliable` in it, is made only after
`Responder::answer` succeeds and `Slots::admit` returns a slot - never for an
address that has only sent a datagram - and nothing reaches its `Reliable`
before something sealed has opened.

**The entries are per address, and bounded per key.** One key's handshakes
from many addresses make one entry each, with its own pair of cipher states
and its own X25519 work, and one *captured* initiation replayed from many
addresses does the same, on a full server as on one with a slot free (see
"Replay" for why it must be answered). But at most two unproven sessions on a
key are kept, the oldest let go for a newer, and the first to prove itself
lets every other on the key go. So the server holds at most players x (1
proven + 2 unproven) entries - twelve at four players - whatever the flood
rate. The cost of that cap is a restart pushed out by replays, described under
`HANDSHAKE_INITIATION` above.

**A peer that goes quiet is let go; a message is never given up on.** A client
the server has not heard from for longer than `--timeout` (default 10 seconds)
is let go each time round the loop, its queues with it and its slot released
when no other session is on its key, and the server knocks on every proven
connection once a second so that a client which is there answers and stays
(`a_server_lets_go_a_client_it_has_not_heard_from_for_its_timeout`). Within a
session an unacknowledged message is repeated every 0.25 seconds until the
session ends. Message numbers are `u32` with no wrap handling, which a session
would have to send four billion reliable messages to reach.

## A client claiming a slot, or a player count

**A slot cannot be claimed, because it is not handed out.** `Slots::admit`
works out a player's slot as the rank of their key among the keys present, so
connecting the same three people in any of the six orders gives each the same
slot - `slots_are_the_same_whatever_order_the_players_connect_in` and
`a_players_slot_is_their_keys_rank_among_those_in_the_session` hold it. There
is no message in which a client asks for a slot. A client names an aircraft in
`CONTROLLER_SWAP`, `COPILOT_ROUTE` and `ASK_LESSON`, and the server honours it
only for the aircraft the sender's `Connection` flies, or for a take-over of
one the AI flies (above).

A player count cannot be claimed either: `players_allowed` is the server's
`--players`, refused outside 1 to 4 before the server starts
(`a_session_is_never_fewer_than_one_player_or_more_than_four`) and clamped
again in the `Slots` constructor. The fifth player is refused because
`admit` returns nothing when the session is full -
`a_session_is_full_at_its_player_count_and_the_next_is_refused` holds the rule
- and is told `SERVER_FULL` in the clear, which is the leak named under
`REFUSAL` above.

In the other direction, the `LOBBY` reader refusing a `players_allowed`
outside 1 to `most_slots` is what stops a hostile server telling a client it
is in a session of 200.

**What is not defended: one person, four keys, every slot.** Identity is a key,
and nothing counts keys per person, per address or per anything. A private
server's answer is not to give the key out; a public server would need an
allowlist, and there is no plan for one. An address with a session gets no
second one, so four slots want four addresses. That raises the price and does
not defend it.

## A wrong or malicious terrain dataset

**The hash in `TERRAIN_DATASET` defends agreement, not safety.** Its purpose is
that the server and every client's prediction agree where the ground is:
collision terrain is always the open DEM at a pinned version and hash, never
the visual mesh, so a client predicting against a different dataset would
drift from the server for a reason no measurement would explain. **Built**:
each client compares the server's hash with the one it makes of its own data,
and one on other ground says so and leaves; held by
`a_client_told_the_servers_collision_ground_refuses_other_ground_and_leaves`.
It never fetches what a server names, so there is nothing a server can make a
client download with it.

**What the hash covers is what decides the ground**: the list of which tiles
exist, the runway strips, and the number of the rules the ground is made by
(`docs/TRANSPORT.md`). It does not cover the tiles' own bytes. Those each
machine fetches for itself from the open DEM's buckets, and one that arrives
damaged is refused and not kept
(`a_dem_tile_that_arrives_damaged_missing_or_not_at_all_is_refused_and_not_kept`);
what is not defended is the bucket itself serving something else.

**The name and the version are for a person.** They are checked for length
(`most_name_bytes`) and nothing else, so one containing a path separator or a
parent reference reads cleanly; neither is turned into a file path, a cache
key or a URL, and neither may be. Only the hash is compared.

**A tile goes through a GeoTIFF decoder, and that decoder is an attack
surface** larger than anything in `src/net/`, because it is a real file format.
It refuses by name what it does not read
(`a_geotiff_the_reader_does_not_take_is_refused_saying_why`), and the
decompression under it refuses a stream cut short at any length or one that
would grow past its limit (`a_stream_cut_short_at_any_length_is_refused`,
`a_stream_that_would_decompress_past_its_limit_is_refused`). **It is not
fuzzed**: nothing changes a tile a byte at a time and reads it.

**What is fuzzed, under the sanitizers of the sanitized debug builds**: seventeen
parsers against twenty-three seeds, each seed whole, cut to every length,
changed a byte at a time and mutated at random from a fixed start
(`the_seed_corpus_goes_through_every_network_parser_under_sanitizers`). **Not
among the seventeen**: `Responder::answer` and `Unsealer::open`, which their
own tests walk through every single-byte change; the readers of
`COPILOT_ROUTE`, `ASK_LESSON`, `LESSON`, `TAKE_OVER_REFUSED`,
`LEARNT_LANDING_REFUSED`, `TRAFFIC_INSTRUCTION`, `RUNWAY_CONDITIONS` and
`LAW_STATE`, which the tests of every message walk through every truncation
and every single-byte change of a good one; the two short ones that take the
layout and the copy's number off an initiation; and the terrain decoder.

## Where the weather is asked

**`GLIDESLOPE_WEATHER_SERVICE` redirects every weather request, in every
build, and is held to HTTPS or the loopback.** It exists so a test can point
the weather at a port nothing listens on, or at a stub on the loopback. It is
read by the shipped programs too, so whoever can set a player's environment
can choose where their weather comes from - but only an `https://` host, whose
certificate is checked as the real services' are, or `http://127.0.0.1` /
`http://localhost`, with a port or without and nothing after
(`world::weather_service_allowed`, and
`the_weather_may_be_asked_elsewhere_only_over_https_or_of_the_loopback`).
Anything else stops the flight with the variable named, rather than sending
the request over plain HTTP to another machine, where it could be read and
its answer changed. What it cannot defend: someone who sets the environment
can name an HTTPS host of their own, whose weather is theirs to make up. That
is no more than they could do by running the program some other way, and the
weather is not scored.

## Where the buildings are asked

**`GLIDESLOPE_BUILDINGS_SOURCE` redirects the buildings' archive, and is held
to the loopback**, as `GLIDESLOPE_DEM_SOURCE` is (`world::buildings_bucket`,
through `world::dem_source_allowed`): a stand-in on `127.0.0.1`, `[::1]` or
`localhost`, and anything else stops with the variable named. Without it the
archive is Overture's bucket, over HTTPS. **What the archive gives is read as
hostile**: its directories and tiles are decompressed to 64 MiB at most
(`world::pmtiles_decompress`), a directory's count is checked against the
bytes it could hold, its leaves go three deep at most, every protocol buffer
field is bounded by what is left of the tile, and a property naming a key or
value its layer has not is refused - the unit tests cut each at every length.
What it cannot defend: the bucket, or whoever stood in for it over a broken
TLS chain, choosing the buildings - shapes and heights, drawn and never
flown into. Nothing of the archive reaches the simulation.

## The order of the work

**Done**, and described above with what holds each: the handshake and the
sealing; the table of connections, a `Connection` and its `Reliable` made only
for a key that has completed a handshake and been given a slot; `--timeout`;
the replay window; a NaN or an infinity refused in every floating-point field;
a server acting on a client's four requests and on nothing else; a session's
rates; a full server's budget of initiations; and the terrain dataset's hash
compared by every client.

**Left**, in the order the work should take it. None of these is an item in
`docs/COMPLETION_PLAN.md` yet:

1. **A cookie reply or a per-address handshake budget**, so that a flood of
   initiations to a server with a slot free is bounded as it is to a full one.
2. **No refusal sent to an address that has not authenticated**, or none to a
   datagram that is not ours: `SERVER_FULL` and `BAD_HANDSHAKE` before a
   handshake has completed, and seven bytes for every random one.
3. **A first join that reads on** past an answer that does not open and a
   refusal from an address that is not the server's, until the real answer
   comes or the time runs out.
4. **An input sequence far ahead of the server's refused.**
5. **A session identified by its key rather than its address**, so that a
   client that changes address keeps its session instead of joining again.
6. **A `LOBBY` row whose index is not its position refused**, and the numbers
   of a microburst and a `WEATHER_ALOFT` held to a range.
7. **Fuzzing what the corpus misses**, the terrain decoder first.

The truthful summary of this project's network security is this: **the server
authenticates the key of every peer it admits, seals both directions, refuses
a replay, and lets a client fly its own aircraft and nobody else's. What it
does not do is bound what a stranger can make it do before that** - and a
server with a slot free is where that costs most.
