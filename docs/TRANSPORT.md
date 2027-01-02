# Transport

How a glideslope client and a glideslope server speak to each other, byte for
byte, so that a third party could write a working client from this document
alone.

**This describes what exists.** The envelope, the handshake, the sealing,
inputs, state updates, the keepalive and the goodbye are built and tested,
and a client written from this document alone - `tests/doc_client/doc_client.cpp`, by
somebody who read it and the Noise specification and nothing else of this
project - completes a session with the server in `ctest`. The
section "What is not here yet" at the end says exactly what is missing, so
that nothing in this document is mistaken for something a client could talk to
today.

## What the transport does not claim

Said first, because a transport's limits matter more than its features.

- **It does not deliver.** Datagrams are UDP. One may be lost, may arrive
  twice, and may arrive out of order. Inputs and state updates are sent
  expecting that: the latest wins, and losing one costs a frame. Anything that
  must arrive - the lobby, the session, the weather, an aircraft definition,
  the terrain dataset, a controller swap - needs the reliable layer above,
  which is a separate thing and is not described here.
- **It does not order.** Sequence numbers say what came before what; they do
  not hold a datagram back until its predecessor arrives.
- **It does not verify what anyone says about a flight.** There is no
  rollback, no deterministic replay and no server-side proof of a result. The
  server owns every aircraft, and that is the whole of the authority model.
- **It does not hide who is talking.** The envelope is in the clear, so
  anyone watching sees that two machines are speaking glideslope, which
  version, and which kind of datagram. Only the body of a `SEALED` datagram is
  secret.
- **It does not negotiate.** One suite, one version. A datagram of another
  version is refused rather than downgraded to.
- **It keeps the version with the layout by rule, and not by a check.** From
  release 1.0.0 a message whose layout changes is a new protocol version, so
  two releases either understand each other or refuse each other by name.
  Nothing in the build notices a layout changed without it, and a build made
  between releases may be of either. Before 1.0.0 layouts changed without the
  version. **The one layout said by name is the
  controls'** (since `14`): the initiation's payload begins with a
  fingerprint of the controls the client sends - their names and wire types,
  in order - and a server whose own is another refuses it `WRONG_LAYOUT`
  (below, "Starting a session"), rather than let it in to have every input
  dropped as the wrong length, or flown as another control. A control's
  range or meaning changed under the same name is not told apart, and
  nothing says the layout of any other message.
- **It does keep the version with the ground.** The collision ground is the
  DEM with every runway made its own surface, from the runway strips the
  build carries (`assets/runways/strips.csv`) by rules that are numbered
  (`world::collision_ground_rules`). A client predicting on other ground than
  its server's would drift for no reason it could see, so either changing
  moves the version, and builds on different ground refuse each other at the
  envelope as `WRONG_VERSION`. A test holds the version, the rules' number
  and the strips' SHA-256 together. Version `02` is the first with runways
  flattened: rules 1, strips SHA-256
  `6c1ba3c3e6dc3bf19a6b0a402a00734b4d886b95e40c1097f1c69a301576898f`.
  Version `03` is on the same ground, and is the first whose server tells
  every client the session, the lobby, the ground it collides on and the
  weather it flies (below, "What a client is told on joining"); its
  `WEATHER` carries three fields more than `02`'s. Version `04` is on the
  same ground, and is the first whose initiation's payload is read: the
  aeroplane a player asks for (below, "Starting a session"); and the first
  whose state update names the engine stopped (below, "State updates").
  Version `05` is on the same strips by rules 2: where runways overlap, the
  nearest runway's surface wins, so one runway's shoulder no longer pulls
  another's pavement. Version `06` is on the same ground, and is the first
  whose state update carries the watched aircraft's speedbrake lever (below,
  "State updates"). Version `07` is on the same ground, and is the first
  whose server says when it refuses a take-over (`TAKE_OVER_REFUSED`, below).
  Version `08` is on the same ground, and is the first whose
  `CONTROLLER_SWAP` may ask for, and announce, the learnt landing (below).
  Version `09` is on the same ground, and is the first whose server says to
  the client that asked when it refuses the learnt landing, and why
  (`LEARNT_LANDING_REFUSED`, below).
  Version `0A` is on the same ground, and is the first whose
  `COPILOT_ROUTE` may end in a landing (below).
  Version `0B` is on the same ground, and is the first whose server tells
  every client the runways its weather lays a condition on, and until when
  the runways near its station stay wet (`RUNWAY_CONDITIONS`, below).
  Version `0C` is on the same ground, and is the first whose input frame
  carries nineteen controls, the STOVL mode selector last (below, "Inputs").
  Version `0D` is on the same ground, and is the first whose state update
  carries, in a client's own motion, the height her STOVL law is asked to
  hold and its wing-borne autopilot's pitch integral (below, "State
  updates").
  Version `0E` is on the same ground, and is the first whose initiation's
  payload may ask for a loading after the aeroplane (below, "Starting a
  session"), and whose `AIRCRAFT` says what each aircraft is loaded as
  (below).
  Version `0F` is on the same ground, and is the first whose state update
  carries the watched aircraft's pitch, roll and yaw trim (below, "State
  updates"), and whose input frame carries twenty-one controls, the roll
  and yaw trim last (below, "Inputs"), so that a player's client keeps the
  trim the server held her on - and her held trim, which no control sets,
  where her model has one, and the mixture and propeller levers she is
  held on until her first input (below, "State updates").
  Version `10` is on the same ground, and is the first whose server tells
  a client given an aircraft while her STOVL law flies her the whole of
  that law (`LAW_STATE`, below).
  Version `11` is on the same ground, and is the first whose server tells
  a person what to do for other traffic, as a tower would
  (`TRAFFIC_INSTRUCTION`, below).
  Version `12` is on the same ground, and is the first whose server flies
  the weather of several stations, each in a numbered slot: `WEATHER`,
  `WEATHER_ALOFT` and `RUNWAY_CONDITIONS` each begin with the slot, and
  `WEATHER` says when the stations last changed (below).
  Version `13` is on the same ground, and is the first whose input frame
  names the step of the client's it was sent at (below, "Inputs"), so that a
  server held up flies the inputs that came in meanwhile as far apart as
  they were sent.
  Version `14` is on the same ground, and is the first whose initiation's
  payload begins with the fingerprint of the client's controls' layout, and
  whose server refuses another by name (`WRONG_LAYOUT`, below, "Starting a
  session").
  Version `15` is on the same ground, and is the first whose state update
  carries every aircraft's control surfaces - its ailerons, elevator and
  rudder, a byte each - and its velocity in sixteenths of a metre a second
  to make room for them (below, "State updates").
  Version `16` is on the same ground, and is the first whose client may ask
  for a lesson for its own aircraft (`ASK_LESSON`, below), and whose server
  tells it how the lesson goes - refused, settling, each stage the
  instructor flies, the hand-over with the debrief, or ended (`LESSON`).
  Version `17` is on the same ground, and is the first whose server tells
  her client of her own flying of the lesson after the hand-over - each
  stage as she flies it, and her own debrief, apart from the
  demonstration's (`LESSON`'s `FLYING` and `DEBRIEFED`).
  Version `18` is on the same ground, and is the first whose `AIRCRAFT`
  says what each of her fuel tanks holds, and whose server sends it again
  when she is given back to a person (`AIRCRAFT`, below), so that her client
  predicts her as heavy as the server flies her.
  Version `19` is on the same ground, and is the first whose watched
  controls end with where her flaps are ("State update", below), so that a
  client joining her begins her flaps there and not at her lever.
  Version `1A` is on the same ground, with the same bytes, and is the first
  whose watched controls say where her flaps are over their travel - where
  a kinematic moves them, its own position from its first setting to its
  last - and not as her model's normalised flap position, which a client
  cannot put such flaps back at ("State update", below).
  Version `1B` is on the same ground, and is the first whose `LAW_STATE`
  says, with its flag `80`, whether she is held in STOVL mode while her
  selector is held at a take-back or take-over (below), so that her client
  goes on converting her back where the server does.
  Version `1C` is on the same ground, and is the first whose server tells
  a client given an aircraft her engines and flight controls at the step it
  gives her (`GIVEN_STATE`, below), so that a client taking her over begins
  her prediction from the server's and not from the aircraft it left's.
  Version `1D` is on the same ground, and is the first whose `GIVEN_STATE`
  says her levers too (below), so that a client taking her over or joining
  her again puts its stick and her prediction at them without a `WATCH`
  answered: where none was, its first input sent the stick of the
  aircraft it left.
  Version `1E` is on the same ground, and is the first whose `GIVEN_STATE`
  carries what her flight controls' integrators, filters and actuators carry
  from step to step - the S.23's boost and flaps, the F-22A's roll, yaw and
  pitch rates, filters and surfaces: each one's output among its values, and
  after every other value an integrator's sum and last input, a filter's last
  input and output, and an actuator's lag input and output, rate-limited
  output and hysteresis output, in her model's order - and whose air
  takes the ground beneath it blended between the places its lift is made at.
  Version `1F` is on the same ground, and is the first whose `LAW_STATE`
  carries all that her STOVL law's wing-borne autopilot does from step to
  step, not its pitch integral alone (below), so that a client given her
  wing-borne or converting flies the server's autopilot and not one engaged
  afresh.
  Version `20` is on the same ground, and is the first whose state update
  carries, in a client's own motion, what that autopilot's speed capture holds
  (below, "State updates"); so do the own motions in `LAW_STATE` and
  `GIVEN_STATE`.
  Version `21` is on the same ground, and is the first whose
  `COPILOT_ROUTE` may end in a vertical landing on a point (below).
  Version `22` is on the same ground, and is the first whose
  `COPILOT_ROUTE` waypoint may be flown over rather than by (below).
  Version `23` is on the same ground, and is the first whose
  `COPILOT_ROUTE` may be a landing alone, with no waypoint before it
  (below).
  Version `24` is on the same ground, and is the first whose `GIVEN_STATE`
  says her brakes and her STOVL selector as the server holds her on them
  until her client's first input (below), so that a client joining an
  F-35B again on her key while her law flies her flies the brakes and
  selector the client before left, and not its own.
  Version `25` is on the same ground, and is the first whose
  `HANDSHAKE_INITIATION` numbers its copy after the Noise message, and
  whose `HANDSHAKE_RESPONSE`'s payload says the number of the copy heard
  first (below), so that a client whose first copy was lost counts the
  steps owed at its join from the copy the server counts from.
  Version `26` is on the same ground, and is the first whose `WATCH`
  numbers its asking, and whose state update's watched controls say the
  number of the asking they answer (below), so that a client that asked
  again while unanswered counts the round trip of the asking answered and
  not of the newest it sent.
  Version `27` is on the same ground, and is the first whose state update
  carries, in a client's own motion, what of her flight controls her
  aircraft's catalogue tells (below, "State updates") - an F-35B's
  wing-borne pitch law's integrator, its path's angle a step before and its
  weight - so that a prediction whose stick once differed from the
  server's is put back to the server's law; so do the own motions in
  `LAW_STATE` and `GIVEN_STATE`.
  Version `28` is on the same ground, and is the first whose state
  update's watched controls say where the server read the asking they
  answer, on its clock, from that update's step (below), so that a client
  joining on her levers beside a server behind real time counts the steps
  it owed then, catches up after, and let slip since.
  Version `29` is on the same ground, and is the first whose own motion
  says, beside the steps the server flew her on her newest input, the steps
  it let slip while it flew them (below, "State updates"), so that a client
  joining under her law, counting on its own clock from her initiation,
  does not fly steps the server never flew; so do the own motions in
  `LAW_STATE` and `GIVEN_STATE`.
  Version `2A` is on the same ground, and is the first whose state update
  says the steps the server owed as it sent it and the client's round trip
  as the server last measured it (below, "State updates"), so that a client
  joining without asking for her levers, begun on a word seconds after her
  first, counts what the server flies before an input sent now.
- **It does not authenticate a person.** It authenticates a key. Who holds
  that key is the lobby's business.

## The envelope

Every datagram begins with the same 6 bytes.

| offset | size | field | value |
| --- | --- | --- | --- |
| 0 | 4 | magic | `47 4C 44 53`, the ASCII `GLDS` |
| 4 | 1 | version | `2A` |
| 5 | 1 | type | see below |

The body follows immediately, and what it is depends on the type.

**The magic is this project's own.** gearstick uses its own, and the two
differ, so a gearstick client and a glideslope server refuse each other at the
first four bytes rather than somewhere deeper and less clearly.

### Types

| value | name | body |
| --- | --- | --- |
| `01` | `HANDSHAKE_INITIATION` | the Noise handshake's first message, then its copy's number |
| `02` | `HANDSHAKE_RESPONSE` | the Noise handshake's second message |
| `03` | `SEALED` | ciphertext |
| `04` | `REFUSAL` | one byte, a reason |

A type this version does not know is refused.

### Refusals

A `REFUSAL` is sent in the clear, because there may be no session to seal it
with. Its body is one byte:

| value | name | means |
| --- | --- | --- |
| `00` | `UNKNOWN` | a reason this version does not know |
| `01` | `NOT_THIS_PROTOCOL` | the magic was someone else's |
| `02` | `WRONG_VERSION` | the magic was right and the version was not |
| `03` | `UNKNOWN_TYPE` | a type this version does not know |
| `04` | `TOO_SHORT` | fewer bytes than the envelope needs |
| `05` | `SERVER_FULL` | every slot is taken |
| `06` | `BAD_HANDSHAKE` | the handshake did not complete |
| `07` | `DROPPED` | the operator dropped this key; it is refused for the rest of the server's run |
| `08` | `WRONG_LAYOUT` | the initiation's payload says another controls' layout than the server's, or none (since `14`) |

**The magic is checked before the version.** A datagram from another protocol
is told that it is another protocol, rather than being told its version is
wrong - which would be true but useless. **The length is checked before
either**: fewer than 6 bytes is `TOO_SHORT`, whatever they are, and an empty
datagram is not answered at all.

A reason a client does not know is read as `UNKNOWN`, so `DROPPED`, added
after the other six, and `WRONG_LAYOUT`, after it, are refused as an unknown
reason by a client older than each: it still stops that client's attempt.

A `REFUSAL` is always 7 bytes - the envelope, with this version, `2A`, and
type `04`, then the reason - whatever the datagram it answers said its version
was. The server sends one:

- to a datagram whose envelope it cannot read, with the reason above;
- **instead of a handshake answer**: `SERVER_FULL` when every slot is taken
  and the initiation is not answered - a stranger's key, a claim of a
  player's key that does not complete, or anything past a full server's
  budget of reads (see "Starting a session") - `BAD_HANDSHAKE` when the
  initiation does not complete on a server with a slot free, `DROPPED` when it completes from a static key the
  operator has dropped (see "Leaving"), and `WRONG_LAYOUT` when it completes
  from any other key and its payload says another controls' layout than the
  server's, or none;
- to a `SEALED` datagram from an address that has no session: `BAD_HANDSHAKE`.

It sends nothing back to a `HANDSHAKE_RESPONSE` or a `REFUSAL`, which a server
is never sent, nor to a `SEALED` datagram that does not open under its
address's session. **A refusal is not sealed, so anybody can forge one.** A
client should believe one only while it is waiting for the answer to its
handshake, or once its session has already gone quiet - which are the two
times the server has a reason to send it one - and only from the server's
own address. **A session gone quiet** is one under which nothing has opened
for three seconds: three of the server's `PING`s and two of the client's own
(below) unanswered. A `BAD_HANDSHAKE` heard then says what the silence already
did, that the server has let the session go; both of this project's clients
then join again by themselves (see "Starting a session"). One heard while
the session is working is ignored, and so is any other reason then.

## Starting a session

**A session is an address.** The server knows which session a `SEALED`
datagram belongs to by the address and port it came from and nothing else -
nothing on the wire names a session - so a client sends everything from one
socket. A client whose address changes is a stranger to the server, and must
handshake again once its old session has been let go.

**The handshake is two datagrams**: the body of the response is exactly one
Noise message (see "Sealing" for the suite), and the body of the initiation
one Noise message and then two bytes, its copy's number.

| datagram | body | size with the shortest payload |
| --- | --- | --- |
| `HANDSHAKE_INITIATION`, client to server | Noise message one: the client's ephemeral key (32), its static key sealed (32 + 16), the payload sealed (n + 16); then the copy's number, a `u16` in the clear (since `25`) | 102, the layout alone, so a 108-byte datagram |
| `HANDSHAKE_RESPONSE`, server to client | Noise message two: the server's ephemeral key (32), the payload sealed (n + 16) | 50, the copy heard first, so a 56-byte datagram |

**The copy's number** (since `25`) is 0 in the first copy of an initiation
and one more in each copy resent - the Noise message the same in all of
them - kept at 65,535 past that. **The answer's payload is that number of
the copy the server heard first**, a `u16`, which made the session; every
copy after it is answered with the same answer, so it says that copy still.
The server counts the steps it holds a joining aircraft on
(`steps_into_input`) from hearing that copy, and a client counts the steps
it owes at its join from when it sent it: counted from the first copy sent,
with that one lost, this project's client with the window flew the quarter
of a second until the next too many, some 30 steps. **The number is not
sealed**: whoever can change a datagram on its way can change it, and with
it only where a client begins counting, which a client caps
(`sim::most_owed_at_a_join`) and which the clocks' difference it measures
after puts right; such a one can as well hold the datagram back that long.
A number past any the client sent is taken as its newest.

**The initiation's payload is the client's layout and the aeroplane asked
for** (the aeroplane since version `04`, 2026-10-06; the layout since `14`),
sealed with the initiation - no message of its own, because a server gives a
player an aircraft as it admits them:

| field | bytes | |
|---|---|---|
| layout | 4 | `u32`, the fingerprint of the controls the client sends: `03281B95` (since `14`) |
| length | 1, or none | 1 to 32 |
| id | length | a catalogue id: `a`-`z`, `0`-`9`, `-` and `_` |
| loading's length | 1, or none | 1 to 32 (since `0E`) |
| loading | loading's length | the name of a loading in her figures file, `vertical_landing`: `a`-`z`, `0`-`9`, `-` and `_` (since `0E`) |

and nothing after: the loading's two fields are both there or both not.
**The layout's fingerprint** is 32-bit FNV-1a - offset basis `811C9DC5`,
prime `01000193`, each byte XORed in and then multiplied - over, for each
control of an input frame in order, its name, then `:i16`, then a newline
(`0A`). The names, in order, are `elevator`, `aileron`, `rudder`,
`throttle`, `mixture`, `flaps`, `left brake`, `right brake`, `pitch trim`,
`propeller`, `gear`, `supercharger`, `speedbrake`, `throttle offset 0`,
`throttle offset 1`, `cooling flaps 0`, `cooling flaps 1`, `reverse`,
`stovl`, `roll trim` and `yaw trim` - the twenty-one of "Inputs", below - so
the string begins `elevator:i16` and a newline, and the fingerprint is
`03281B95`, written little-endian as `95 1B 28 03`.
**A client of another layout is refused, saying so.** A payload whose first
four bytes are not the server's fingerprint - another count of controls,
another order, a control renamed or replaced - or that is shorter than four
bytes, which says none, is refused `WRONG_LAYOUT` instead of a handshake
answer, and the client is not admitted: let in, its every input would be
dropped as the wrong length (below, "Inputs"), or flown as another control,
and nothing would say why. The server says so on its standard output -
`refused 11fc7622 from 127.0.0.1:50123: its controls' layout is 6F1D0E22,
and this server's is 03281B95` - and this project's clients say the refusal
by its name. **It is not a check of what each control means**: a control
whose range or sense changed under the same name is not told apart.
**A payload of the layout alone asks for nothing**: the player flies the
server's plan's aeroplane. An aeroplane that does not read so - a length of 0 or
over 32, a byte outside those, anything trailing, in the id or the loading -
is read as none, and so is
an id the server's catalogue does not hold, which it says on its standard
output; either way the player is admitted, flying the plan's, at her model's
own loading. **A loading is asked of the aeroplane asked for**: the server
gives it where it gives that aeroplane and her figures file names it -
`slot 0 asked for the vertical_landing loading, 37530 lb, and flies it` on
its standard output - and otherwise her model's own, said so (`... which the
pa28's figures do not name: she flies her model's own`). No payload asks
for a weight: a loading is content, the figures file's, which both ends
carry. The id is
looked up among the catalogue's ids, never joined to a path. The aeroplane
starts where the plan's starts, at its own starting speed; every client is
told what it is by its `AIRCRAFT` message, as any aircraft is. A second
session for a key already in shares the key's aircraft, whatever it asks for;
a client joining again asks again, in its new initiation. The answer's
payload is the number of the copy heard first (since `25`; empty before).
**The answer is the admission**:
a client that gets a `HANDSHAKE_RESPONSE` has a slot, and one that gets
`SERVER_FULL` has not. The client is not told which slot; the lobby that
would say so is one of the reliable messages, which do not travel yet.

**A lost handshake is sent again, unchanged** but for its copy's number. If
no answer comes, the client sends the same initiation, the same Noise
message byte for byte, numbered one more - this project's client every quarter
of a second, until it gives up after however long it was told to wait; the
interval is the client's to choose. **A `HANDSHAKE_RESPONSE` that does not
complete the handshake ends this project's clients' attempt**: both
`glideslope_cli connect` and the client with the window give up on it, and
connect no further. That is a weakness, not a rule of the protocol: a
response is sent in the clear, so anybody who can put a datagram at the
client's address can end its attempt with a forged one. A client may instead
drop such a response and go on waiting for the real one, and the server
neither knows nor cares which it does. The server answers a repeat of the
initiation it has already taken from that address - the same Noise message,
whatever its copy's number - with the same answer and changes nothing. A *different* initiation from an address that already has a
session is dropped without a word, so that nobody can take a live player's
session with one datagram; the address can start again once the server has
let the old session go.

**An initiation is taken once from each address.** The server remembers
every initiation that has made a session by its first 32 bytes, the client's
ephemeral key, together with the address it came from, and keeps remembering
it after that session has gone. A copy of it arriving then **from the same
address** is dropped without a word: no session, no answer, no refusal. **From
any other address** it is answered as any initiation is, with a new session
and an answer, and that is deliberate: a copy dropped from every address would
let anybody who saw an initiation inject a copy from a spoofed address to
arrive first, and keep its real sender out.

**A key has one slot and one aircraft, however many addresses it has
sessions from.** An initiation for a key that already has a session at
another address - a client started again from a new port while its old
session is live, or anybody's replay of a captured initiation - makes a
session that shares the key's aircraft rather than being given another. **It
takes over at the first datagram sealed under it that opens**, not at the
answer: the server then sends each older session on the key `LEAVING`, so
that a client still running there stops rather than joining again, and lets
it go, leaving the slot and aircraft to the new one. A replayer holds no
ephemeral secret, cannot seal, and so takes nothing.

**Until something sealed under it has opened, a session is sent nothing but
its handshake answer** (and that answer again, for a resent initiation): no
state updates, no `PING`s, no reliable messages. **So a client seals
something at once, and keeps sealing something until anything opens under
the session** - one sealed datagram may be lost, and the server will say
nothing until one arrives. This project's clients send a `PONG` nobody
pinged for as the handshake completes, which the server ignores, and
then a sealed `PING` every quarter of a second until anything has opened -
both by `net::ClientSession`, the one session both clients use. A resent initiation does not count as hearing from a session,
so one that seals nothing is let go `--timeout` after it was admitted,
however often its initiation is resent. A key may have at most two such
unproven sessions; a third lets the oldest go. The slot and the aircraft go
with the key's last *proven* session, and any unproven one left on the key
goes with them; an operator's drop lets go every session on the key.

**On a full server a key already in is let in again at once**: a client
started again from a new port, its old session not yet let go, is answered
like any other session for that key - sharing its slot and aircraft, and
taking over at the first datagram sealed under it that opens - rather than
refused until the old one's `--timeout` has run out. A full server reads an
initiation only as far as the initiator's static key, which is unsealed under
the first of IK's X25519 operations (`es`), and goes on only if that key is
one of its players'. Any other initiation is refused `SERVER_FULL` there,
before the second; and so is one claiming a player's key that does not then
complete - a full server never answers `BAD_HANDSHAKE` to an initiation, so
that which refusal came back says nothing about whether a key is a player's
here. **A full server reads at most 32 initiations a second**, with as many at
once and no more; one past that is refused `SERVER_FULL` unread, as every
initiation to a full server once was. So a player started again while
somebody floods the server may still be refused, and waits out the timeout
as before. Nothing on the wire changes: the same datagrams, the same answers.

A client sending the same initiation again must have it answered while the
session it made is live, which is what resending until answered does. **Not
defended: a client that loses every answer for a whole `--timeout`.** Its
resends are answered but, being copies, keep nothing alive; its session is
let go `--timeout` after it was admitted, and a resend after that, from the
same address, is dropped as a copy already taken. That client gives up
waiting for an answer and must start again with a new initiation. A
client whose session has gone and that wants another makes a new initiation,
with a new ephemeral key. This project's clients mint a new one for every
connection.

**A client the server has let go joins again by itself** - both of this
project's clients do, the command-line one and the one with the window. Having
heard a refusal of a session gone quiet (see "Refusals"), it makes a new
initiation with the same static key and a new ephemeral one, from the same
socket, and resends it every quarter of a second until it is answered, a
minute the most. It is not a copy, so the server takes it: a new session, a
slot, and a new aircraft, the old one having gone as `--on-leave` said. A
`BAD_HANDSHAKE` while it waits is not an answer - sealed datagrams sent under
the old session may still be on their way to be refused - and does not end
the attempt; `SERVER_FULL` and `DROPPED` from the server's address end it,
with the reason. **It knocks on the old session while it waits**: with
each initiation it sends, it sends a sealed `PING` under the old session's
keys, carrying a token chosen at random for this attempt. If the `PONG` to
that token opens under the old keys, the session was never gone, and the
client goes back to it - a server that still has it drops the new initiation
from that address without a word. **Nothing else that opens under the old
keys is a reason to go back**: an update the server sealed before it let the
session go, held on the way, opens as well as a live one, and is dropped. A
server that has let the session go answers the knock with nothing - refused
`BAD_HANDSHAKE` before the new initiation arrives, opening under nothing
after - so the client takes the new session. **Back in it, nothing starts again**: the
server's count of the client's inputs and both reliable streams are where the
session left them, so the client numbers its inputs on from the last it sent
- inputs numbered afresh would all be older than the newest the server had
applied, and dropped. A client told it was dropped does not join
again at all. **A client that ends while joining again says no goodbye**: it
has no session to seal one under, and the old one's is already gone at the
server, so there is nothing for a `LEAVING` to end. A reliable message
queued under the old session and not yet acknowledged is lost with it, and
this project's clients queue none while joining again - a new session is a
new reliable stream.

**What it does not claim.**

- **A client whose address changes between resends**, a NAT rebinding its
  port, is two addresses to the server. Each gets a session, sharing the
  key's one aircraft (below). The one the client does not use goes quiet and
  is let go after `--timeout`. It is not defended.
- **The memory is finite.** The server remembers the newest 16,384
  initiations it has taken, about 3 MiB, and forgets them all when it
  restarts. A copy of one older than that, or from before a restart, is
  answered as a new one would be.
- **Nothing can refuse an old one the server has forgotten.** The initiation
  carries no timestamp, as WireGuard's does, that would let it.

**A session ends when its client says goodbye, or when the server stops
hearing from it.** A client that is leaving sends `LEAVING` (see "Leaving"
below), and the server lets the session go at once. Otherwise the server lets
a session go when no datagram that opens under it has arrived for its
`--timeout` (10 seconds unless it was told otherwise) - a client that crashed,
or whose goodbye was lost. Either way its slot is free for somebody else, and
its aircraft goes as the server's `--on-leave` says; any sealed datagram that
opens counts as hearing from it, so a client sending inputs, or only answering
the server's `PING`s, is kept - once its session is proven. Until something
sealed under it has opened, the server sends it no `PING`s to answer, and
nothing else, not even a resent initiation, counts.

## How large a datagram is

**At most 1232 bytes, envelope and all.** IPv6 obliges every path to carry
1280 bytes; 40 of those are its header and 8 more are UDP's, which leaves
1232. Nothing this sends is ever fragmented, and a sender that offers more
than 1232 bytes is refused rather than having them broken up for it.

A datagram that arrives longer than the receiver's buffer is dropped, not
cut: half a datagram is not a datagram.

## How values are written

Inside a body, values are written one after another with no padding and no
alignment.

**Byte order is little-endian**, least significant byte first, for every
integer. Every integer is fixed-width. The machines this runs on are all
little-endian, so nothing is swapped in practice; saying so is what lets
someone else write a client.

| written as | size | notes |
| --- | --- | --- |
| `u8` | 1 | |
| `u16` | 2 | |
| `u32` | 4 | |
| `u64` | 8 | |
| `i8` | 1 | two's complement |
| `i16` | 2 | two's complement |
| `i32` | 4 | two's complement |
| `f64` | 8 | its IEEE-754 bits, written as a `u64`; never a NaN or an infinity |
| `f32` | 4 | its IEEE-754 bits, written as a `u32`; never a NaN or an infinity |
| text | 2 + n | a `u16` length, then that many bytes of printable ASCII (`20` to `7E`), not terminated; a reader refuses any other byte, and a writer sends `?` for it |
| bytes | n | a length agreed by the message, then that many bytes |

**No floating-point number is written as a floating-point number.** A double
goes on the wire as its IEEE-754 bits in a `u64`, which has one
representation rather than a compiler's choice of one. So `1.0` is
`00 00 00 00 00 00 F0 3F`.

**`f32` is for a velocity or an angle and never for a position.** A float has
24 bits of mantissa, which at Earth's radius is half-metre steps - so every
world position on this wire is an `f64`, and the only things written as `f32`
are the ones a float holds far better than anything can measure them.

**A number that is not one is not a value this protocol carries.** The eight
bytes of an `f64` can say NaN or infinity as easily as they can say a
latitude, and nothing downstream would notice: a NaN position spreads through
the floating origin and the terrain query, and an infinite duration never
ends. So no message field may hold one, and a reader refuses the whole
message that carries one. Every finite double is allowed, including the
largest, the smallest subnormal and both zeros.

Text is bytes, not characters: the length is in bytes, and it is not
terminated. A reader is entitled to a limit and to refuse anything longer.

### What a reader must do

**Everything that comes off the wire is hostile until it has been read.** A
reader must never read past the end of the datagram it was given, whatever
the lengths inside it say. This project's reader marks itself broken on the
first read it cannot satisfy, answers zero from then on, and is asked once at
the end whether any of it was real; a client may do it another way, but it
must not trust a length it has not checked.

## Reliable messages

These things must each arrive, exactly once, in the order they were sent: the
lobby, the session, the weather, an aircraft's definition, the terrain
dataset, a controller swap, which aircraft a client is watching, a
copilot's route, a take-over or a learnt landing refused, the runways'
conditions, a STOVL law's state, an instruction to a person for other
traffic, and a lesson asked for and how it goes. They go as **sixteen kinds
of message**,
because the weather is two of them. They ride the reliable layer below,
which numbers them and repeats them until they are acknowledged.

**An acknowledgement of a message that was never sent is not believed.** That
layer ignores an acknowledgement above the highest number it has actually put
on the wire, because an endpoint cannot have received what was never sent;
one datagram claiming `FFFFFFFF` would otherwise empty the send queue and
nothing would send those messages again. A real client never hits this, since
it only ever acknowledges what arrived. Telling a *forged* acknowledgement of
a message that was sent from a real one is the sealing's job, and the sealing
is below.

**No more than 256 messages are on the wire unacknowledged at once.** A
sender may queue up to 4,096; it numbers each as it is queued, and puts on
the wire only the 256 lowest-numbered not yet acknowledged, the next going
out as acknowledgements let the first go. A receiver holds up to 256
messages that arrive before their predecessors and drops any past that, so
a sender of this layer never has one dropped: with the lowest missing, at
most 255 are ahead of it. So a burst larger than the window - a client
joining 32 stations' weather, each blending from a few reports - arrives
whole and in order, only later. A sender with 4,096 waiting refuses more.
This is a fixed window and not congestion control: it does not shrink when
datagrams are lost. No byte of the reliable datagram changed with it, nor
the version; a receiver cannot tell it from a sender that happened to have
no more than 256 to say.

**The weather is two of them**, because it does not fit in one datagram. The
forecast above a station is nineteen pressure levels as this project fetches
it, which is 760 bytes on its own, and a single message carrying that, a
METAR and one microburst comes to 1,235 bytes - more than the 1,193 a
datagram leaves once the envelope, the sealing, the inside byte and the
reliable header are in front of it.
So the report goes as `WEATHER` and the forecast as `WEATHER_ALOFT`.

**Nothing fragments.** A body larger than 1,218 bytes cannot be sent at all:
the socket refuses it and the reliable layer would repeat it for ever. Every
limit below is chosen so that its message fits, and a test fills each message
to its limits and holds it to that.

**Every message begins with one byte saying which kind it is**, and the rest
is that kind's fields in the order given here.

| value | name |
| --- | --- |
| `01` | `LOBBY` |
| `02` | `SESSION` |
| `03` | `WEATHER` |
| `04` | `AIRCRAFT` |
| `05` | `TERRAIN_DATASET` |
| `06` | `CONTROLLER_SWAP` |
| `07` | `WEATHER_ALOFT` |
| `08` | `WATCH` |
| `09` | `COPILOT_ROUTE` |
| `0A` | `TAKE_OVER_REFUSED` |
| `0B` | `LEARNT_LANDING_REFUSED` |
| `0C` | `RUNWAY_CONDITIONS` |
| `0D` | `LAW_STATE` |
| `0E` | `TRAFFIC_INSTRUCTION` |
| `0F` | `ASK_LESSON` |
| `10` | `LESSON` |
| `11` | `GIVEN_STATE` |

A kind this version does not know is not a message, and is refused rather
than skipped.

### Who is flying: `CONTROLLER`

Several messages carry one byte saying who is flying an aircraft.

| value | name | means |
| --- | --- | --- |
| `00` | `NOBODY` | the slot is open |
| `01` | `PERSON` | a person's input |
| `02` | `AI` | an AI pilot |
| `03` | `LEARNT_LANDING` | the AI pilot, flying the landing learnt by reinforcement learning (since `08`); in a `CONTROLLER_SWAP` only |

A value this version does not know makes the message it is in unreadable, and
so does `LEARNT_LANDING` anywhere but a `CONTROLLER_SWAP`: everywhere else an
aircraft the learnt landing flies is flown by `AI`.

### `LOBBY`

Every slot the server has, and who is in it. It is sent whole rather than as
changes, because it is small and a whole one cannot be misapplied to a state
the receiver did not have.

| written as | field |
| --- | --- |
| `u8` | `01`, the kind |
| `u8` | players allowed, 1 to 4 |
| `u8` | how many slots follow, at most 4 |
| | then, per slot: |
| `u8` | the slot's index |
| `u8` | a `CONTROLLER` |
| text | the player's name, or the AI pilot's; empty for nobody, at most 64 bytes |

### `SESSION`

| written as | field |
| --- | --- |
| `u8` | `02`, the kind |
| `u64` | the session's id |
| text | its name, at most 64 bytes |
| `u64` | when it began, milliseconds since the Unix epoch, UTC |
| `f64` | the simulation's clock, seconds since it began |

### `WEATHER`

**The weather is sent as what it was made from, not as what it became.** A
METAR is a line of text with twenty optional fields in it; re-encoding them
would be twenty chances for two ends to disagree. The raw report goes on the
wire and the receiver parses it with the same rules the sender did.

| written as | field |
| --- | --- |
| `u8` | `03`, the kind |
| `u8` | the station's slot, 0 to 31 (since `12`) |
| `f64` | when the server's stations last changed, on the simulation's clock, not below nought (since `12`) |
| text | the raw METAR, at most 256 bytes |
| `f64` | the station's latitude, degrees |
| `f64` | its longitude, degrees |
| `f64` | its elevation, metres above mean sea level |
| `u8` | `01` if the turbulence severity is given, `00` to let the METAR's gusts decide |
| `u8` | the severity, 0 to 7, and `00` when not given |
| `u64` | the air seed: the same report and seed give the same air on every machine |
| `u8` | how many microbursts follow, at most 16 |
| | then, per microburst: |
| `f64` | its latitude, degrees |
| `f64` | its longitude, degrees |
| `f64` | its radius, metres |
| `f64` | its downdraught well above the outflow, metres a second |
| `f64` | when it begins, on the simulation's clock |
| `f64` | how long it lasts, seconds |
| | then: |
| `f64` | when it took over from the weather before it, on the simulation's clock, not below nought |
| `f64` | how long it blends in over from then, seconds, 0 to 86,400; nought, none |
| `u8` | `01` if a `WEATHER_ALOFT` follows it, `00` if none does |

At its limits this is 1,088 bytes.

**A server flies the weather of several stations** (since `12`), each in a
numbered slot, 0 to 31, and a `WEATHER` is one slot's. Each place flies the
nearer station's weather: each station has a share `1 - (d - d0) / 20 km` -
`d` its distance, `d0` the nearest's - none below nought, all divided by
their sum, so that the nearer station's weather is flown alone wherever the
next is 20 km farther or more, and in a band between them the shares move
with the place and the wind does not step. Every value is the shares' sum
but the runway's condition code and the turbulence's severity, which are
the greatest share's. A slot's station sending a new report (the same
station, by its METAR's name and its place) blends it in as below. **A slot
given another station, emptied (an empty METAR) or filled changes the
stations**: the air of the stations before and the air of those after are
each made whole, and the air blends from the one to the other over the
`WEATHER`'s blend, from when the stations changed - a moment every `WEATHER`
of the change names, so that a change of several slots is one change. The
first stations there are, from none, are flown whole. A server that flies
one station flies it in slot 0, and its `WEATHER` names the moment it was
given as when the stations changed. **A client joining while the stations
blend is told first the stations they blend from**: each change of the
stations that still reaches the air - what the newest change blends from,
and what that blends from while its own blend has not ended - the oldest
first, each as the slots that differ from the change before: a `WEATHER`
for each slot filled or given another station, with everything it blends
from before it while it does - the oldest first: a station given a new
report while its last still blended blends from that blend, a chain - and
an empty METAR for each slot emptied, each
naming that change's moment as when the stations changed, and the station's
`RUNWAY_CONDITIONS` straight after that slot's weather;
then the slots the newest change differs in, at its moment. A station there
in both changes is told once, so that it is one station's weather on the
client as on the server. Each `WEATHER` names, as when it took over, the
moment its report did - the moment its station was given its slot, or of its
last new report - and an emptied slot the moment of the change it is told
with. So it blends from the same stations as the server, and does not fly
the new ones whole until the blend ends. **What the server keeps, and so
tells, is bounded**: a change of the stations lets go of every change before
the newest whose blend ended a minute or more before it (blend_kept_s), so
the changes kept are those made within a blend and a minute of each other,
and a joiner is told those whose blend has not ended. So is each station's
chain of reports: a new report lets go of everything before the newest
report whose blend ended a minute or more before it, so a station given a
report every `r` seconds keeps at most (blend + 60) / `r` + 2 of them. **The
queue is not bounded with it**: the server looks for the stations at every
refresh and whenever an aircraft is added or removed or has flown 50 km, so
how often a station is given a report is not a setting, and a join told
more than the reliable layer puts on the wire at once (256 messages) is
possible - 32 slots each blending from a few reports. The rest wait their
turn behind the first 256 (above, "Reliable messages") and arrive after
them, in order. A server that cannot queue all of it - more than 4,096
waiting - says so on its standard error. No
byte of any message changed with this, nor the version: a client that keeps
only each slot's newest flies the new stations whole, as before.

**Both ends blend from the same moment.** A new weather is blended in, not
stepped to: every value moving linearly, over the blend, from what the old
report gives to what this one gives, and the turbulence changing halfway. The
receiver blends from when the sender says and over as long, so the air is the
same while it changes as well as before and after. A first weather has
nothing to blend from and is flown whole. **A client joining while one blends
in is told first the weather it blends from**, with when that one took over
(and, while that one blends from another, that one before it, the oldest
first), and then the new one: so it blends from the same weather as the server, and
does not fly the new one whole until the blend ends. A receiver making its air
afresh - a client's flight made since - makes it from those two, in that
order, the same way. No byte of either message changed with this, nor the
version: a client that keeps only the newest flies it whole, as before.

**The air is on the simulation's clock**, not on each aircraft's own: gusts,
turbulence, a microburst's start and the blend are all of the session's time,
so two aircraft side by side meet the same gust whichever was made first.

**A weather whose forecast follows is not flown until the forecast has
come**, so that a report is never flown for a moment without the forecast
above it. The reliable layer delivers them in order: the forecast is the next
of the two. A `WEATHER_ALOFT` with no such `WEATHER` before it is dropped.

**An empty METAR is still air**: the standard atmosphere with no wind, which
is what a server given no weather flies. Every other field of it must then be
nought, or `00`, and its microbursts none; a reader refuses still air carrying
a place, a turbulence severity, a seed, a microburst or a forecast to follow.
It is sent all the same, so that a client is told the server flies no weather
rather than left to fly one of its own.

**A reader refuses a station past the pole** - a latitude beyond 90 degrees
either way or a longitude beyond 180 - a change before nought or a blend
below nought or over a day (86,400 s), a slot of 32 or more, or stations
changed before nought. A METAR the receiver cannot read is
refused too: the weather flown before it is kept, and the client says so.

**A METAR longer than 256 bytes is cut by the server, whole words from its
end**, and the server flies the report as cut: a report cut on the wire alone
would be one its clients never heard.

### `WEATHER_ALOFT`

The forecast above the station, sent after a `WEATHER`. A station with no
forecast simply has no `WEATHER_ALOFT`, which is how its absence is said.
The forecast has no raw text of its own, so its levels are numbers.

| written as | field |
| --- | --- |
| `u8` | `07`, the kind |
| `u8` | the slot of the `WEATHER` it completes, 0 to 31 (since `12`); one for another slot is dropped |
| text | the forecast's time, `2026-09-22T00:00`, UTC, at most 32 bytes |
| `u8` | how many pressure levels follow, at most 24 |
| | then, per level: |
| `f64` | its pressure, hectopascals |
| `f64` | its height, metres above mean sea level |
| `f64` | the air's velocity towards north, metres a second |
| `f64` | towards east |
| `f64` | its temperature, degrees Celsius |
| `u8` | how many near-ground winds follow, at most 4 |
| | then, per wind: |
| `f64` | the height above the ground, metres |
| `f64` | the air's velocity towards north, metres a second |
| `f64` | towards east |

At its limits this is 1,094 bytes, the largest message there is. The forecast
this project actually fetches - nineteen levels and four winds - is 878.

### `AIRCRAFT`

Which aeroplane an aircraft is, by the server's number for it - the number
state updates carry. Not a slot's index: an AI aircraft has no slot, and a
client must know what every aircraft is to draw it. The server sends one for
every aircraft to each client as it is admitted, and to every client when an
aircraft appears; a number taken out of the sky and later given to another
aircraft is introduced again. **And again, to every client, each time the
server loads her again**: the same number, id and model, and the loading
she is at now - another, or the one she had, her tanks filled to it again -
as a lesson loads her at the weight its figures were measured at as it
begins, and again where it puts her back for her own turn. **And again
each time she is given back to a person** (since `18`): a lesson's
hand-over, taken back from the AI, or taken over - the same number, id,
model and loading, with her tanks as they are then. A reader takes an
`AIRCRAFT` for a number it knows as that: said again. **Sent before a
`LESSON`** to her client where it is new, so that her client has heard her
loaded again, and her tanks, before it hears the hand-over that put her
back.

| written as | field |
| --- | --- |
| `u8` | `04`, the kind |
| `u8` | the aircraft's number, as a state update gives it |
| text | the catalogue's id, `c172p`, at most 64 bytes |
| text | the JSBSim model's directory, at most 64 bytes |
| text | what she is loaded as: the name of a loading in her figures file, `vertical_landing`, or empty for her model's own, at most 64 bytes (since `0E`) |
| `u8` | how many tanks follow, at most 32 tanks (since `18`) |
| `f64` | each, in JSBSim's order for her tanks: the pounds of fuel it holds as the server sends this - finite, and not below nought (since `18`) |

**The loading is what a predicting client loads her as**, before it puts
her anywhere, looking it up by name in its own copy of her figures file -
never joining it to a path. A client predicting her at another weight than
the server's flies another aeroplane: an F-35B at her model's 45,400 lb
cannot hover, at `vertical_landing`'s 37,530 she can. A name its figures do
not hold is the server's data, not its own, and it predicts her at her
model's own, said so. **Told its own aircraft loaded again**, a client
puts the loading on her where she is - every pointmass and tank it names -
and begins its prediction again from there: the steps it held were flown
at the old loading's tanks, and a replay would put them back. A loading
names what it sets, and leaves the rest as it was, so an empty loading
after a named one undoes nothing - the server sends one so only where a
lesson's loading is not among its figures, and her client keeps the one it
had.

**Her tanks are what a predicting client puts on her after the loading**
(since `18`), each time this is said of its own aircraft and the first time
it is heard for her flight - joined, taken over, joined again - where they
are not hers already, and begins its prediction again from there if it was
predicting. So the fuel she burned while her client did not predict her -
an instructor flying a lesson begun in the air, up to the hand-over (up to
1,120 lb), or the AI flying her - is told, and from the hand-over on she is
predicted as heavy as the server flies her. A NaN or an infinity, a tank
below nought, more than 32 tanks, or fewer `f64`s than the count says, and
the message is refused. **A client judges the rest from her model**: a count
that is not her model's count of tanks, or a tank holding more than her
model says it can, is the server's data, not hers - she is predicted with
the tanks she had, said so. **A loading is put on her only when its name is
not the one she has**: the same name said again - a put-back, or this
message said again as she is given back - would put the same pointmasses
on her, and her tanks are these. **A writer never says more than 32**: one
given more writes the first 32, which a client of a model with more refuses
as not her count.

It does not claim more. **The tanks are said only when she is introduced,
loaded or given back**, not as she flies: between those her client burns
her fuel itself, and the two drift as any prediction does, a step's fuel at
a time, bounded by the reconciliation of her motion and not by this
message. The figures are the server's as it wrote the message; the fuel
burned while it was on its way is not in them. `glideslope_cli`'s
predicting client puts the tanks it was last told on her each time its
prediction of her begins; told them again while it predicts her, it goes on
as it was until its prediction next begins, as it does with a loading.
For an aircraft that is not its own a client keeps them and does nothing
with them: it draws that one from the state updates.

### `TERRAIN_DATASET`

The ground both ends must agree on. The collision terrain decides where the
ground is, and a client predicting against a different dataset would drift
from the server for a reason no measurement would explain.

| written as | field |
| --- | --- |
| `u8` | `05`, the kind |
| text | the dataset's name, at most 64 bytes |
| text | its version, at most 64 bytes |
| bytes | its pinned SHA-256, exactly 32 bytes |

**What is hashed.** The collision ground is the Copernicus DEM as the build
knows it - `dem/coverage.txt`, which says which tiles exist and is made from
the two buckets' pinned tile lists - with the runway strips the ground under
runways is made from (`runways/strips.csv`) and the rules it is made by. The
SHA-256 is over three lines, each ending in a line feed:

```
coverage.txt <the SHA-256 of coverage.txt, 64 lowercase hex digits>
strips.csv <the SHA-256 of strips.csv, likewise>
ground rules <the rules' number, 1>
```

The name and version are for a person - this server sends
`Copernicus DEM GLO-30 and GLO-90, with runway strips` and
`coverage 24e568c5, strips 6c1ba3c3, ground rules 1`, the first eight digits of
each file's hash - and only the hash is compared.

**A client on other ground refuses it**, says so, and leaves; it does not
fetch the server's. The ground is the data the build carries and the tiles
it names, fetched from the open buckets by every machine alike - there is
nothing the server could send but a hash - so a client whose hash differs is
another build or has other data, and its remedy is the matching release.

### What a client is told on joining

**A server tells each client what the session is** before anything else it
must arrive, in this order, once the session is proven (it has opened
something sealed under it) and on the update after: `TERRAIN_DATASET`, then
`SESSION` - its clock as it was when sent - then `LOBBY`, then for each
slot in order a `WEATHER`, and `WEATHER_ALOFT` after it where the weather
has a forecast (and, while a weather blends in, the one it blends from before
it, the same way; and while the stations change, the stations they blend
from before all of them, as above), and an empty slot naming the moment
the stations last changed; then, after every slot's weather, each slot's
`RUNWAY_CONDITIONS` in order - **an order changed on 2026-11-14**: before,
each slot's `RUNWAY_CONDITIONS` followed that slot's own weather; then each
`AIRCRAFT`. After that:

- **the lobby again, whole, whenever it is not what was last sent** - a
  player joining or going;
- **the weather again whenever it changes**: a station's fetched again
  (every fifteen minutes by default), the stations around the aircraft
  found again, or a test's change, each slot changed saying when it took
  over and over how long it blends in, with `RUNWAY_CONDITIONS` after it;
- **the runways' conditions again when the server's runways come**;
- **an aircraft's `AIRCRAFT` again whenever the server loads her again** -
  a lesson loading her as it begins, and where it puts her back - **and
  whenever she is given back to a person**, with her tanks then (since `18`);
- the ground and the session never again: neither changes in a session.

A client joined again after being let go is in a new session, and is told all
of it again. **A client flies the weather it is told**, not one of its own,
and a client on other ground than the server's refuses it and leaves.

A server running no aircraft at all sends no state updates and none of these
either.

### `CONTROLLER_SWAP`

An aircraft handed between a person and an AI pilot, by the server's number
for it. **It travels both ways.** A client asks for its own aircraft to be
handed to the AI pilot (`02`) or back to it (`01`), with the time written as
nought; the server honours it only for that client's own aircraft, and says
so to every client, with the time it took effect. A request for another's
aircraft, or to `NOBODY`, is acknowledged and nothing more - with one
exception, taking over.

**Taking over.** A client asks for an aircraft the AI is flying, not its own,
to go to `PERSON` (`01`). Unless the server was started with `--no-take-over`,
it is that client's aircraft from then on: the next state update to it names
it as the client's own, carrying its motion, and the client predicts it from
there. The aircraft the client had goes to the AI and is given a new number,
as an aircraft appearing, with its `AIRCRAFT` message. Its old number is free
again, and may be given to a player who joins later. Numbers are used again,
lowest first: an aircraft's number is unique while it flies, and no longer. The server announces both to every client, the one taken over to
`PERSON` and the one left, under its new number, to `AI`. A request for a
player's aircraft, one the AI is not flying, a wreck, or on a server that
forbids it is acknowledged, and answered to that client alone with a
`TAKE_OVER_REFUSED` (since `07`).

While the AI flies an aircraft, the server applies none of its client's
inputs, and a state update gives its controller as `AI`. A client whose
aircraft has been handed over stops predicting it and draws it from the
updates like any other; given it back, it predicts again from the next
update carrying its motion, and until the server has applied an input sent
since, it knows nothing of how it is being flown. The server brings the
controls from the AI's to the pilot's at the pace of a hand - full travel in a
second - rather than jumping them, so for that second the pilot's inputs are
not yet all it flies.

**The learnt landing** (since `08`). A client asks for its own aircraft to
go to `LEARNT_LANDING` (`03`), with the time written as nought. The server
honours it only for that client's own aircraft, only where the server has a
learnt landing for its model, and only where the aircraft is at that
landing's gate on the final approach to a runway: 1.6 to 2.4 nautical miles
before the threshold, within 60 m of the extended centreline and 20 m of a
3-degree glidepath aimed 300 m past the threshold, within 5 degrees of the
runway's heading, from 3 kt under the landing's reference speed to 8 kt over
it, with the landing flap out and not moving, and in a wind of no more than
15 kt across, 8 kt ahead and 5 kt behind (the numbers are the learnt
landing's file's and the simulation's, not the wire's). Honoured, it says so to every client
with `LEARNT_LANDING` and the time it took effect; from then a state update
gives the aircraft's controller as `AI`. Otherwise it is acknowledged, and
answered to that client alone with a `LEARNT_LANDING_REFUSED` saying why
(since `09`; before it the client was told nothing). Taking it back is `PERSON` (`01`), as from any AI.

| written as | field |
| --- | --- |
| `u8` | `06`, the kind |
| `u8` | the aircraft's number, as a state update gives it |
| `u8` | the `CONTROLLER` it is going to |
| `f64` | when it takes effect, on the simulation's clock |

### `WATCH`

**Which aircraft a client is riding along in**, sent by a client: the
server's number for it, or `FF` for none. It changes only what that client is
told - its own state updates carry the watched aircraft's controls (below).
Any number reads; one that is not flying is told nothing. A client may watch
any aircraft, its own and other players' among them.

| written as | field |
| --- | --- |
| `u8` | `08`, the kind |
| `u8` | the aircraft's number, as a state update gives it, or `FF` for none |
| `u16` | the asking's number (since `26`): 0 for an asking not numbered, any other the client chooses |

**Each asking numbered** (since `26`): a request past the server's rate is
acknowledged and ignored, so a client asks again while unanswered, and the
watched controls a state update then carries say the number of the newest
`WATCH` the server took from that client (below). A client counting the
round trip of its asking counts it from the one answered: counted from the
newest it sent, an older asking answered more than a second after it went
was counted up to a second short. **0 is not numbered**: a client that
does not count a round trip by it sends 0 (the windowed client,
glideslope_cli riding along in another aircraft or flooding), and is told 0
back; the server echoes whatever number it took, and does not read it.

### `COPILOT_ROUTE`

**A route for the client's own aircraft, from its copilot**, sent by a
client (the project owner, 2026-09-30; `REQUIREMENTS.md` section 5). The
player's client asks a language model with the player's own key and sends
only what came of it: waypoints and orbits, a glide airspeed for an
engine that has stopped, and since `0A` a runway to land on after the last
waypoint, or since `21` a point to land on vertically; since `22` a
waypoint may be flown over rather than by; since `23` a route may be a
landing alone, with no waypoint before it - on final, the landing is all
there is to fly. **The key is never sent.**

**It is an input, not an order.** The server honours it only for that
client's own aircraft, and a wreck's not at all. It reads the route as a
flight plan from where the aircraft is, and checks it against the aircraft
as the server has it - every waypoint within 200 km, every height 500 ft
above both the sea and the ground beneath the aircraft - the collision
ground, as the aircraft meets it - and every airspeed
within the speeds the aircraft's figures file says it holds clean round a
tight turn - never below its approach speed (none of these for a glide,
which flies neither), every orbit wide enough for its airspeed,
a glide only with the engine stopped and from the approach speed to the best
climb (with no approach speed, between its climb-away speed and its slowest
plan speed), and with the engine stopped nothing but a glide. **A landing**
is flown only on a runway of the server's own collision ground (the runway
strips the build carries): one end whose threshold is within 100 m of the
landing's and whose heading is within 5 degrees of it - and then on that
end's threshold, heading and length and the ground's elevation there, not
the route's numbers - and only under power, by an aircraft with an approach
speed, after no orbit flown for ever. **A vertical landing** is flown only
by an aircraft with a lift system - the F-35B - at a weight she hovers at,
as the server has her, under power, after no orbit flown for ever, and on a
point within 200 km: she flies on to it, converts, hovers over it the
seconds it says and lets down onto it. **A route that fails
is refused, and nothing changes**: the aircraft goes on as it was. The server
says nothing back; a client learns what its aircraft does from the state
updates, like any other. A route that passes is flown by the server's AI
pilot, from the step it is read: if the player was flying the aircraft it is
handed to the AI first, announced to every client with a `CONTROLLER_SWAP` as
any hand-over is, and the client stops predicting it.

| written as | field |
| --- | --- |
| `u8` | `09`, the kind |
| `u8` | the aircraft's number, as a state update gives it |
| `u8` | `01` if the route is a glide, `00` if not |
| `f64` | the glide's airspeed, knots calibrated, and nought when there is no glide |
| `u8` | how many waypoints follow, 1 to 12: at most 12; since `23`, none when the route lands |
| | then, per waypoint, in the order they are flown: |
| text | its name, at most 32 bytes: letters, digits and underscores |
| `f64` | its latitude, degrees |
| `f64` | its longitude, degrees |
| `f64` | its altitude, feet above mean sea level |
| `f64` | its airspeed, knots calibrated |
| `u8` | its kind: `00` flown to and passed by, its turn to the next begun short of it; `01` an orbit; `02` (since `22`) flown over, and only then turned from |
| | and only for an orbit: |
| `f64` | its radius, metres |
| `u8` | how many times round, `00` for round and round |
| `u8` | `01` turning right, `00` turning left |
| `u8` | `01` if the route ends in a landing, `00` if not (since `0A`) |
| | and only for a landing: |
| text | the runway's name, at most 32 bytes: letters, digits and underscores |
| `f64` | its landing threshold's latitude, degrees |
| `f64` | its landing threshold's longitude, degrees |
| `f64` | its elevation, feet above mean sea level |
| `f64` | its heading, degrees true, the direction of landing |
| `f64` | its length from the threshold, metres |
| `u8` | `01` if the route ends in a vertical landing, `00` if not (since `21`); never `01` with a landing |
| | and only for a vertical landing: |
| text | the point's name, at most 32 bytes: letters, digits and underscores |
| `f64` | its latitude, degrees |
| `f64` | its longitude, degrees |
| `f64` | the seconds to hover over it before letting down |

At its limits this is 1,012 bytes: 12 before the waypoints, 77 for each of
twelve orbits with 32-byte names - a text's two-byte length, 32 bytes, four
`f64`s, the kind, the radius, the turns and the direction - 75 for the
landing flag and a landing with a 32-byte name, and the vertical landing's
flag, `00`; ending in a vertical landing instead, 996 bytes. A count of none
without a landing (before `23`, none at all), or more than 12, a name - a waypoint's, the landing's or the vertical
landing's - longer than 32 bytes, empty or with any byte but `A`-`Z`,
`a`-`z`, `0`-`9` and `_` - a newline would add a plan's line, a `#` comment
one out, and an escape reach the operator's terminal - a waypoint's kind
other than `00`, `01` or `02`, a flag other than `00` or `01` in any of its
four other places, a vertical landing with a landing,
and a glide airspeed other than nought with the flag `00` are refused.

### `TAKE_OVER_REFUSED`

**A take-over the server will not make**, sent by the server to the client
that asked for it and to no other (since `07`): the aircraft's number as the
request gave it. **The server answers every take-over it reads** - a
`CONTROLLER_SWAP` to `PERSON` for an aircraft not the client's own: made,
which the state updates say, or refused with this, whatever refused it - a
server that forbids it, a player's aircraft, one the AI is not flying, a
wreck, a client with no aircraft to leave, or a request past the client's
rate (`THREATS.md`). The one answer that can still go missing is one the
server could not queue, or one lost with a session let go; so a client
gives up a take-over unanswered after a while of its own choosing (the
client with the window: five seconds of flight). A request for the
client's own aircraft to `PERSON` is not a take-over but a take-back, and is
answered as a take-back is: by a `CONTROLLER_SWAP` if anything changed. A take-over made is said by the state updates, which name
the aircraft taken as the client's own; this says the other answer, so that
a client can tell a take-over refused from one still on its way, and need
not guess which of its aircraft a request sent meanwhile - a hand-over, say -
would reach. It says nothing of why; the server's own log does.

| written as | field |
| --- | --- |
| `u8` | `0A`, the kind |
| `u8` | the aircraft's number, as the take-over asked for it |

### `LEARNT_LANDING_REFUSED`

**The learnt landing the server will not give**, sent by the server to the
client that asked for it for its own aircraft and to no other (since `09`):
the aircraft's number, and why, in the words the server's own log uses -
`not at the learnt landing's gate: YSSY 16R: 2.9 miles out; the gate is 1.6
to 2.4 miles out`, `the c182 has no learnt landing`. The reason is for a
person to read, not for a program to parse: its wording is not part of the
protocol. A server cuts a longer one at 160 bytes; a reader refuses one
longer than that, and one with any byte outside printable ASCII (`20` to
`7E`) - it is printed on the player's terminal, where an escape would reach -
and an empty one is allowed. The server writes any other byte as `?`, so
it never sends what a reader refuses. A request for another
client's aircraft is neither honoured nor answered, and one the server could
not queue an answer for is said in its log.

| written as | field |
| --- | --- |
| `u8` | `0B`, the kind |
| `u8` | the aircraft's number, as the request gave it |
| text | why, 0 to 160 bytes |

### `RUNWAY_CONDITIONS`

**What a client cannot know from the METAR alone** (since `0B`): the runways
its runway-state groups lie on, which are the server's to fetch (OurAirports'
runways, at the station), and how long the runways near the station stay wet
from rain the server flew before - which a client joining after the rain
never heard. So the server sends both, as what it flies rather than what it
was made from: each runway a state lays a condition on, as the end it is
measured from - its threshold, true heading and length - with the runway
condition code, and the moment, on the simulation's clock, until which the
runways within 8 km of the station are wet (code 5) whatever the weather says.

**When.** After every `WEATHER` (and its `WEATHER_ALOFT`) - on joining, and
at every change - and again when the server's runways come, which is not at
once: they are fetched off the stepping thread, and until they have come a
state lies on no runway, on the server and in what it says. **For one
weather**: it names the moment the weather it is for took over, and a client
flying another drops it. A client joining while a weather blends in is told
the runways of the one it blends from too, after both weathers.

| written as | field |
| --- | --- |
| `u8` | `0C`, the kind |
| `u8` | the slot of the weather it is for, 0 to 31 (since `12`) |
| `f64` | when the weather it is for took over, on the simulation's clock, not below nought |
| `u8` | `01` if the runways stay wet until a moment, `00` if not |
| `f64` | that moment, on the simulation's clock, not below nought; `0` when not given |
| `u8` | how many runways the weather now lays a condition on, at most 16 |
| | then, per runway: |
| `f64` | its threshold's latitude, degrees |
| `f64` | its longitude, degrees |
| `f64` | its true heading, 0 to 360 degrees |
| `f64` | its length, metres, more than nought and at most 20,000 |
| `u8` | its runway condition code, `01` (ice) to `05` (wet) |
| | then: |
| `u8` | how many the weather it blends from lays a condition on, at most 16 |
| | and each as above |

At its limits this is 1,077 bytes. A place on a runway is on it when it is
along it from the threshold no farther than its length and within 30 m of
its centreline; the most slippery code of any runway it is on, and of the
weather's own, is flown. **It does not say** which runway state a condition
came from, nor anything of a runway more than 8 km from the station: beyond
that every runway is dry, as for the weather.

A reader refuses a moment below nought, a flag that is neither `00` nor `01`,
a time with the flag `00` that is not `0`, a count over 16, a runway past
either pole or 180 degrees, a heading below nought or over 360, a length of
nought or less or over 20 km, and a code that is not `01` to `05`.

### `LAW_STATE`

**Her STOVL law's whole state, for a client given her while it flies her**
(since `10`). An aeroplane with a lift system - the F-35B - is flown in
STOVL mode by a flight-control law whose state is not in her motion: which
stage it is in, the bank her pilot's stick left held, the speed and height
it asks, its integrals, and where her lift system's doors, nozzle and vanes
stand. A client predicting her from a model just loaded has the fan's doors
shut, so its own law is made wing-borne whatever the server's is, and level
where the server's holds a bank. So the server tells it the whole law, once,
when it gives a client an aircraft a law flies - joining, joining again on
its key, taking her over, or taking her back from the AI - and to no other
client.

**When.** In the pass that sends the first state update in which that
client flies her as a person (`CONTROLLER` `PERSON` in that update) and its
own motion's height asked is not -1, before that update. Once each time she
is given; never while she stays its own.

**Self-contained.** It carries the server's clock, the client's newest input
applied and her own motion exactly as that state update does, and the law at
the same step. A client puts its prediction there and flies its own inputs
since forward from it, as it does from a correction, so it never pairs this
with a state update, which may be lost or already used. **A client given her
with a height asked in its own motion does not predict her until this
arrives**, and draws her from the updates meanwhile.

| written as | field |
| --- | --- |
| `u8` | `0D`, the kind |
| `u8` | her number, as the state update's |
| `f64` | the simulation's clock at that step, seconds |
| `u32` | the newest input sequence from this client the server has applied |
| | her own motion, every field as "State updates" writes it after its `01` flag, from her position to the last of the told values: 111 bytes |
| `u8` | the law's stage: `00` wing-borne, `01` converting, `02` jet-borne, `03` hovering |
| `u8` | flags: `01` a wing-borne autopilot flies her; `02` the law has been asked which way to go; `04` it was last asked for a hover (only with `02`); `08` the lever is latched at the selection; `10` the hover law follows (exactly when the stage is `03`); `20` that hover law is flying a ground speed asked (only with `10`); `40` the selector is held as it was when she was taken back or over; `80` while it is, she is held in STOVL mode - her law was last asked for a hover, or not yet asked, at the take-back - and not, converting back (only with `40`) |
| `f64` | the height above the ground the law is asked to hold, feet |
| `f64` | the heading it holds, degrees |
| `f64` | the bank her pilot's stick left held, degrees, right positive |
| `f64` | the height of the ground it hovers over, as it stood, feet |
| `f64` | the speed it asks along her heading, knots |
| `f64` | the attitude it slows from, degrees |
| `f64` | the speed it slows from, knots |
| `f64` | the attitude it converts back from, degrees |
| `f64` | its throttle integral |
| `f64` | its thrust's angle integral, degrees |
| `f64` | its stabilator integral |
| `f64` | its fan's share integral |
| `f64` | its roll posts' integral |
| `f64` | its wing-borne autopilot's pitch integral, degrees (`0` with no autopilot) |
| `f64` x9 | the controls it last gave her: elevator, aileron, rudder, throttle, flaps, gear, pitch trim, roll trim, yaw trim |
| `f64` x7 | her lift system's commands: STOVL mode, the nozzle (degrees), the fan's vanes (degrees), the fan's share, the roll posts, the nozzle's swivel, the thrust's split |
| `f64` x3 | where it stands: the fan's doors' travel (0 shut, 1 open), the nozzle, degrees, the fan's vanes, degrees |
| `f64` | the lever where it was latched; `0` when the flag `08` is not set |
| `f64` | the selector where it was held; `0` when the flag `40` is not set |
| | and with the flag `10`, the hover law: |
| `f64` | the height it stood at, feet |
| `f64` | the heading it holds, degrees |
| `f64` | the point it holds over: latitude, degrees |
| `f64` | longitude, degrees |
| `f64` | its throttle integral |
| `f64` | its fan's share integral |
| `f64` | its roll posts' integral |
| | and with the flag `01`, what the wing-borne autopilot carries beside its pitch integral (since `1F`): |
| `f64` x31 | in order: the most it may climb, holding a speed, ft/min; her airspeed a step ago, knots; that airspeed's smoothed trend, knots a second; what a turn may still spend, knots; the bank asked, degrees; its bank integral, degrees; the most bank she sustains, degrees, never under `0`; her energy at the turn's start, feet; her energy a step ago, feet; its smoothed rate, ft/min; the pitch asked, degrees; the speed asked raised for a nose at its stop, knots; its speed-on-elevator integral, degrees; the sink added while the speed came too slowly, ft/min; how long it has unloaded the wing, seconds; the angle of attack's smoothed trend, degrees a second; the lift coefficient's smoothed trend, a second; the angle of attack a step ago, degrees; the lift coefficient a step ago; the greatest lift coefficient seen; the angle of attack it came at, degrees; the flaps and gear it was seen with, as the flaps' degrees and ten times the gear's position (0 up, 1 down); its elevator trim; its aileron trim; its rudder integral; the yaw rate's slow part, degrees a second; its throttle integral; how much of the engaging offsets is left, 1 to 0; the aileron's offset; the elevator's; the rudder's |
| `u16` | its flags: `0001` its climb loop is still to be seeded; `0002` it holds the speed, not the height; `0004` it took that up early, before the throttle's stop; `0008` the turn has spent what it may; `0010` the nose is at its highest pitch; `0020` the speed was on the elevator a step ago; `0040` it is unloading the wing; `0080` that unloading was released; `0100` a stall's entry is past the lift's peak; `0200` the wing was seen to stall; `0400` it is still to take its first step |

It is 407 bytes, 463 hovering, and 657 with a wing-borne autopilot - which a
client makes on the law's last controls and puts these on, and whose commands
are then the server's, bit for bit, on the same aircraft. **It does not say**
the controls the law does not move (the mixture, the
brakes, the propeller), nor how far a moving actuator had to go: a client
puts her lift system where it stands, and the actuators move on at their
rates from there. Nor is it repeated: a client that has begun on one is put
right from then on by the state updates, as any prediction is.

A reader refuses a stage past `03`, `04` without `02`, `20` without `10`,
`80` without `40`, the hover law present when the stage is not `03`
or missing when it is, a value after an unset `08` or `40` flag that is not
`0`, every bit of it, a bit of the autopilot's flags past `0400`, `01` when the
stage is past `01`, a most bank under `0`, an own motion the state update would refuse or whose
height asked is -1, and a NaN or infinity anywhere.

### `GIVEN_STATE`

**Her engines and flight controls, for a client given her** (since `1C`),
**and her levers** (since `1D`).
What a prediction flies on from besides her motion: each engine's propeller
or rotor rpm, a turbine's spools and phase, a piston's manifold pressure
(which lags its throttle), every value of her flight controls - each
actuator's and kinematic's position, each filter's and integrator's output,
and since `1E` what each of those carries from step to step beside its output
- and each tank's contents. A client taking her over has another aircraft's
in its model, and began her prediction from them: a Cessna's propeller,
manifold and actuators where the aircraft it left had them, which put her
right at the first word after by 24 mm (2026-12-05). So the server tells it
hers, when it gives a client an aircraft - joining, joining again on its
key, taking her over, or taking her back from the AI - and to no other
client.

**When.** In the pass that sends the first state update in which that
client flies her as a person (`CONTROLLER` `PERSON` in that update), before
that update, and before any `LAW_STATE` of the same pass. Once each time she
is given; never while she stays its own.

**Self-contained**, as `LAW_STATE` is: the server's clock, the client's
newest input applied and her own motion exactly as that state update has
them, and her engines and flight controls at the same step. **A client
given her to fly does not take her up until it has the whole of one** -
it is sent only when a person flies her, so a client given her while the AI
flies her waits for none. Taking her over, it flies her on from its step and
motion; joining, it begins her at the newest state update's motion with
them, their step's; and where a `LAW_STATE` comes with it, that one's, the
same step.

**None to say.** Where the server cannot write hers - a number that is not
one, a count past its limit - or cannot queue every part, it sends one part
whose count of parts is `00`, every count after it `0`, and nothing after
them: her client begins her on its own, and says so, rather than waiting for
ever.

**In parts.** Her flight controls' values are her model's - forty for a
Cessna, about a hundred and eighty for the S.23 - and more than one message holds,
so the server sends as many parts as they need, in order, each a message of
its own. Every part says the aircraft, the step, which part it is and of
how many, how many values there are in all, and which run of them it
carries; the first carries the rest. A client keeps the parts of one
aircraft's one step until it has every one, and starts again at a part of
another.

| written as | field |
| --- | --- |
| `u8` | `11`, the kind |
| `u8` | her number, as the state update's |
| `f64` | the simulation's clock at that step, seconds |
| `u8` | which part this is, from `00` |
| `u8` | how many parts there are, at most 16 parts; `00`, none to say |
| `u16` | how many flight-control values there are in all, at most 1024 values |
| `u16` | the place of the first this part carries, from `0` |
| `u16` | how many this part carries |
| | in the first part alone: |
| `u32` | the newest input sequence from this client the server has applied |
| | her own motion, every field as "State updates" writes it after its `01` flag, from her position to the last of the told values: 111 bytes |
| `u8` | how many engines, at most 8 engines; and each: |
| `u8` | flags: `01` it has an N1; `02` an N2; `04` a manifold pressure; `08` a phase |
| `u8` | its phase as JSBSim numbers a turbine's or turboprop's: `0` off, `1` running, `2` spinning up, `3` starting, and a turbine's `4` stalled, `5` seized, `6` trim, a turboprop's `4` trim; `00` without the flag `08`. A client refuses a phase its model's engine has none of: past `04` for a turboprop, any for a piston |
| `f64` | its propeller's or rotor's rpm |
| `f64` | its N1, percent; `0` without the flag `01` |
| `f64` | its N2, percent; `0` without the flag `02` |
| `f64` | its manifold pressure before any boost, pascals; `0` without the flag `04` |
| `u8` | how many tanks, at most 32 tanks; and each: |
| `f64` | what it holds, pounds |
| | her levers (since `1D`), every field as "State updates" writes the watched aircraft's controls after her number, from the aileron to where her flaps are: 28 bytes |
| `i16` | her left brake as the server holds her on it until her client's first input (since `24`), a 16-bit fraction as an input's controls are, 0 off to 1 full |
| `i16` | her right brake, the same |
| `i16` | her STOVL mode selector, the same: 0 off, 1 STOVL mode |
| | and in every part: |
| `f64` x the count | the run of her flight controls' values it carries, in her model's order |

The values are in the order her model's flight controls are read by both
ends from the same model files: a client of another model than the server
names cannot use them, and says so. **After all of those** (since `1E`), in
the order of her model's channels and their components: an integrator's sum
and last input; a filter's last input and last output; an actuator's lag input
and output, rate-limited output and hysteresis output. A part is 18 bytes and eight for each
value it carries, and the first 124 more (118 before `24`, 109 before `20`, 81 before `1D`), 34 for each
engine and eight for each tank; each part is filled before the next is begun, and is each at most 1024 bytes - well inside the 1,193 a sealed datagram leaves a reliable body, which
the 1,218 above, counting no sealing, is not.

**Her levers** are what the server holds her on until her client's first
input since she was given (a take-over's, or a player's joining's), as her
controller has applied them. **While a STOVL law flies her** they are the
input the server holds her on - joined again on her key, the last input of
the client before - and not her model's levers, which are the law's own
commands, carried by `LAW_STATE` (2026-12-14): her
client puts its stick there, and its prediction flies them until then,
without asking them by a `WATCH` of her own - whose answer, never had, left
a client taking her over to send the stick of the aircraft it left
(2026-12-06). A client joining for the first time still asks them by
`WATCH`, as before.

**Her brakes and selector** (since `24`) are what the server holds her on
until her client's first input, for every aircraft: the brakes and STOVL
selector of the input it holds - a take-over's, the controller's brakes and
her law's selector; joined again on her key, the client before's. Her
levers do not say them. A client joining an F-35B on her key while her law
flew her flew its first steps on brakes off and on a selector worked out
from `LAW_STATE`, where the server flew the client before's (2026-12-15).

**It does not say** a turbine's fuel flow and temperatures or a piston's
temperatures - none of which her power is figured from - nor a second-order
filter's inputs and outputs of two steps ago or a delay's line, which no
aircraft's flight controls here have; nor her accelerations, which a
client settles on her motion itself. Nor is it repeated: a client that has
begun on one is put right from then on by the state updates.

A reader refuses, besides a part cut short or with anything after it:

- a part number not below the count of parts;
- more than 16 parts;
- none to say (`00` parts) with any count after it not `0`, or anything after them;
- more than 1024 values;
- a run that goes past the count;
- a first part whose run does not begin at `0`;
- a later part whose run begins at `0`;
- more than 8 engines;
- more than 32 tanks;
- a flag past `08`;
- a phase that is not `00` without its flag;
- a phase past `06`;
- a value after an unset flag that is not `0`, every bit of it;
- a tank below nought;
- an own motion the state update would refuse;
- levers the state update would refuse (`-32768` in any but the gear, the speedbrake lever and the held trim), or `-32768` in her brakes or selector;
- a NaN or infinity anywhere.

### `TRAFFIC_INSTRUCTION`

**What a person is asked to do for other traffic**, as a tower would ask
it, sent by the server to the client flying that aircraft and to no other
(since `11`): the aircraft's number, and the instruction in words. The
server sends one when an AI aircraft with nowhere to divert, or short of
fuel, asks for her runway's circuit to be cleared, to each person whose
aircraft has a place in that runway's circuit - once for each AI aircraft
asking, until she stops asking and asks again: `leave the circuit on the
dead side, heading 205 true; rejoin when aircraft 3 (737-300), with
priority, has landed on 16R`. Nothing makes the person do it: an AI aircraft waits for
her to leave until it is short of fuel, and then lands whatever she does.
It sends one too, once, to a person whose aircraft has held the final past
the bound over where the next player would start, on a server that starts
its players on final: `leave the final to YSSY 16R: go around and clear it;
traffic has waited behind you past its time, and is put on another runway
if one will take her`. Nothing makes her do that either: the next is put on
another runway end whose wind her gate admits, whether she goes or not, and
where there is none she waits.
The wording is for a person to read, not for a program to parse: it is not
part of the protocol. As a `LEARNT_LANDING_REFUSED`'s reason, a server cuts
a longer one at 160 bytes and writes any byte outside printable ASCII (`20`
to `7E`) as `?`; a reader refuses one longer than that and one with any
byte outside printable ASCII, and an empty one is allowed.

| written as | field |
| --- | --- |
| `u8` | `0E`, the kind |
| `u8` | the aircraft's number, the person's; `FF` for a person given none yet |
| text | what she is asked to do, 0 to 160 bytes |

**To `FF`, why she waits**: a server that starts its players on final sends
one to a person admitted with no aircraft, her turn not come - `waiting for
the aircraft ahead: aircraft 0, 0.02 miles from where she starts, until it is
3 miles on or landed, at most 228 s more` - once a session, and again when
the aircraft she waits on changes, to her client alone. A reader already read
any number here; nothing in the layout moved. **An older reader** is
harmless with it: the window client keeps an instruction to its own
aircraft, and its own is `FF` until it is joined, so it keeps this one and
says it once joined; the command-line client prints it as it prints any,
`aircraft 255 told: ...`. The version is unchanged.

### `ASK_LESSON`

**A lesson asked for, for the client's own aircraft** (since `16`), sent
by a client to the server: the aircraft's number, the client's own, and
the lesson's id - the name of its file in the data's `lessons/`, less
`.lesson`, which both ends carry: `light-aircraft-turns`. The server
answers every one with a `LESSON` to that client: begun - **the server's
instructor takes her**, puts her where the lesson begins (on the threshold
of the longest runway within 50 km of her, from the end nearer her; two
miles out on its approach; or in the air over it - a flying boat's on the
first 3,000 m of water under her, from north round to the right), flies the lesson first
as the AI, and then hands her over - or refused, saying why: another
client's aircraft, a lesson the server has not got, one for another class
of aeroplane than hers (`c172p is light-aircraft, and fighter-turns teaches
fighter`), one she cannot be taught, or no runway within 50 km. **She is
moved only because her own client asked**, and while the instructor has
her a state update says the AI flies her (`CONTROLLER`, above); the
hand-over is announced as any `CONTROLLER_SWAP` is. A lesson asked while
another is flown ends that one first (`LESSON`, `ENDED`).

| written as | field |
| --- | --- |
| `u8` | `0F`, the kind |
| `u8` | the aircraft's number, the client's own |
| text | the lesson's id, 1 to 64 bytes of `a`-`z`, `0`-`9` and `-` |

A reader refuses an id that is empty, longer than 64 bytes, or has any
other byte. The writer cuts one longer at 64.

### `LESSON`

**How a lesson goes** (since `16`), sent by the server to the client
flying that aircraft and to no other: when it is refused, when the
instructor begins settling her (a lesson in the air begins with her
autopilot settling her for some seconds), when each stage of the lesson
begins as the instructor flies it, when she is handed over, and when it
ends before the hand-over; and (since `17`) **her own flying of it after
the hand-over**: each stage as she begins it herself, and her own debrief
once she has flown every stage, stopped flying it, or been wrecked. A
client draws a stage's words from its own copy of the lesson; **a debrief
is the server's alone**, because only the server flew it - the
demonstration's at the hand-over, hers at the end, never one for the
other: what to do differently, a line a fault, in the order it happened,
and none for a lesson flown to the book. There is no score.

| written as | field |
| --- | --- |
| `u8` | `10`, the kind |
| `u8` | the aircraft's number |
| text | the lesson's id, as asked: 1 to 64 bytes of `a`-`z`, `0`-`9` and `-` |
| `u8` | the part: `00` `REFUSED`, `01` `SETTLING`, `02` `DEMONSTRATING`, `03` `HANDED_OVER`, `04` `ENDED`, and since `17` `05` `FLYING`, `06` `DEBRIEFED` |
| `u8` | `DEMONSTRATING` and `FLYING`: the stage being flown, from 0, below the count; `HANDED_OVER` and `DEBRIEFED`: how many stages were flown, at most the count; otherwise `00` |
| `u8` | the count of the lesson's stages: 1 or more, or for `REFUSED` 0 or more (0 where the server did not look the lesson up: it has no such lesson, or it was asked for another client's aircraft) |
| `u8` | how many lines follow: `REFUSED` and `ENDED` 1, why; `HANDED_OVER` 0 to 6, the demonstration's debrief; `DEBRIEFED` 0 to 6, her own; `SETTLING`, `DEMONSTRATING` and `FLYING` 0 |
| text, each | a line, 0 to 160 bytes of printable ASCII (`20` to `7E`) |

**`ENDED`** is a lesson the instructor was flying that ended before it
handed her over, and why: her client took her back or handed her to the
AI (`taken back from the instructor`), asked for the learnt landing or
sent a copilot's route, took over another aircraft, asked for another
lesson, or left; or she was wrecked; or (since `17`) putting her back where
the lesson begins, for her own turn, failed as a start can - a trim that
does not converge there (`her own turn could not begin: ...`). **`HANDED_OVER` is a controller
swap**: the server announces `CONTROLLER_SWAP` to `PERSON` for her at the
same step, and her client predicts her from the next state update, as at
any taking back. **She flies the lesson herself from there**: a lesson
begun on the runway or on the approach is put back where it began - the
threshold, or two miles out - on the hand-over's step, while the
instructor still has her, since the demonstration ended elsewhere; one in
the air is flown on from where the demonstration left her. From the
hand-over nothing moves her but her own inputs.
**`FLYING`** is the stage she is on, said as she begins each, the first
on the hand-over's step. **`DEBRIEFED`** is her own flying judged, the
lesson's stages against what her inputs did, and ends the lesson: every
stage flown, or fewer - she stopped flying it (handed her to the AI,
asked for the learnt landing, sent a copilot's route, took over another
aircraft or asked for another lesson; a stage she was on is not judged),
or she was wrecked (what the stage she was on needed is judged as it
stood, and the debrief's last line says she was wrecked, kept within the
six by cutting the faults before it). A client that has gone is told nothing.
A server cuts a debrief longer than six lines at six, and a line longer
than 160 bytes at 160, and writes any byte outside printable ASCII as `?`.
A reader refuses a part past `06`; a stage or a count of lines not as the
part says; a stage at or past the count while demonstrating or flying, or
a count flown past it; a count of nought but for `REFUSED`; more than six
lines; and a line longer than 160 bytes or with a byte outside printable
ASCII.

### What a reader must refuse

A count larger than the limit above is refused rather than trimmed: a sender
asking for more than this protocol allows is not one to guess at. A message
with anything left over after its last field is refused, so that nothing can
be hidden behind one. A message that has been cut short is refused. A slot
index of 4 or more in a `LOBBY` is refused, because a session has at most four. The
turbulence severity byte must be `00` when the flag before it says there is
none, because a byte nobody reads is a byte that can carry anything. **An
`f64` holding a NaN or an infinity is refused**, in any field of any message,
exactly as a bad count is. None of these may be read as a different kind.

## Inputs

**A client sends its inputs, never its state.** They are not sent reliably,
they are sent repeatedly: a lost input frame is worth nothing a moment later,
so retransmitting one until it is acknowledged would deliver it too late to
use and cost a round trip to find out. Every packet instead carries the last
**4** frames.

**The bound, stated.** A frame rides in the packet of its own number and the
three after it, so it survives losing any three of those four. Lose all four
and it is gone: there is nothing left carrying it. The frames at the very end
of a stream have less cover, because the packets that would have carried them
have not been sent yet.

| written as | field |
| --- | --- |
| `u8` | `02`, the kind (see "What is inside a sealed body") |
| `u32` | the newest frame's sequence number, from 1 |
| `u8` | how many frames follow, 1 to 4 |
| | then, per frame, oldest first: |
| `u32` | the step of the client's it was sent at, or `FFFFFFFF`, not said (since `13`) |
| `i16` x21 | the twenty-one controls, in the order the initiation's layout said (since `14`) |

The frames are consecutive, so only the newest sequence is sent: the oldest
is the newest less one fewer than the count.

**A frame names the step it was sent at**: the client's own count of its
steps of 1/120 s, at the pace it flies, as the frame left. The server uses
only the difference between two frames' steps, so the count may begin where
the client likes, and may begin again: where a frame's step is not more than
the one before it, that pair is taken as not said. A client not counting its
steps - before it predicts, or while an AI pilot flies her - sends
`FFFFFFFF`. What the server does with it is in "Where the server's word falls
on the client's clock", below: of frames read together, each older one is
flown as many steps before the next as their steps are apart.

**Every control is a 16-bit fraction of -1 to 1**, written as a `u16` holding
its two's-complement bits. `-32767` is -1 and `32767` is 1, both exact, so a
control held hard over arrives hard over. The step is about 3e-5, far finer
than any stick, and a quarter of what a double would cost.

**A value is rounded to the nearest step**: the `i16` is `v x 32767` rounded
to the nearest whole number, halves away from nought, and read back as that
over 32767.

**A client must fly what it sent, not what its stick said.** The client
predicts its own aircraft by running the flight model on its own inputs; if it
flew the stick's exact number while the server flew the rounded one, the two
would diverge for a reason no measurement could explain. So the client rounds
first and flies the rounded value.

The twenty-one controls, in order, **every one of them sent in every frame**:
a frame is the whole cockpit, and the server flies exactly what it says. A
control a client does not move must be sent at the value that leaves the
aeroplane alone - which for several is not nought.

| # | control | range used | means | leave it at |
| --- | --- | --- | --- | --- |
| 0 | elevator | -1 to 1 | +1 nose up | 0 |
| 1 | aileron | -1 to 1 | +1 rolls right (right wing down) | 0 |
| 2 | rudder | -1 to 1 | +1 yaws the nose left, as JSBSim's own command does | 0 |
| 3 | throttle | 0 to 1 | 1 full power | as wanted |
| 4 | mixture | 0 to 1 | 1 full rich; 0 cuts the engine | 1 |
| 5 | flaps | 0 to 1 | 1 fully down | 0 |
| 6 | left brake | 0 to 1 | 1 full | 0 |
| 7 | right brake | 0 to 1 | 1 full | 0 |
| 8 | pitch trim | -1 to 1 | +1 nose up | 0 |
| 9 | propeller | 0 to 1 | 1 highest rpm | 1 |
| 10 | gear | 0 or 1 | 1 down, 0 up | 1 |
| 11 | supercharger | 0 or 1 | 1 automatic, 0 held in low gear | 1 |
| 12 | speedbrake | 0 to 1 | 1 fully out | 0 |
| 13 | throttle offset, port engine | -1 to 1 | added to the throttle for that engine | 0 |
| 14 | throttle offset, starboard engine | -1 to 1 | the same | 0 |
| 15 | cooling flaps, port engine | 0 to 1 | 1 open | 0 |
| 16 | cooling flaps, starboard engine | 0 to 1 | the same | 0 |
| 17 | reverse | 0 to 1 | 0 stowed; more deploys the thrust reversers on the ground, 0.1 idle reverse, 1 maximum | 0 |
| 18 | STOVL mode | 0 or 1 | 1 asks a lift-system aeroplane's flight controls for STOVL mode, 0 for conventional flight; in STOVL mode her flight controls fly the lift system and the elevator asks for height | 0 |
| 19 | roll trim | -1 to 1 | added to the aileron, as the aileron (since `0F`) | 0 |
| 20 | yaw trim | -1 to 1 | added to the rudder, as the rudder (since `0F`) | 0 |

An aeroplane without a control ignores it. **Nothing is clamped on the way in**
but each engine's throttle-plus-offset, which is held to 0 to 1: a value outside
a control's range reaches the flight model as it is, so a client must not send
one. **Frames of all zeros are not "no input"**: they cut the mixture and raise
the gear. The wire itself does not know what the controls are - the flight
model hands them over as a flat list and takes them back the same way, which is
what keeps the list above and the simulation from drifting apart when a control
is added; a test holds the count to twenty-one.

### What is inside a sealed body

**Everything that is not a handshake or a refusal travels inside a `SEALED`
datagram**, and there is more than one kind of thing to send. So the plaintext
inside the seal begins with one byte saying which kind it is. That byte is
inside the seal, not in the envelope, because nothing outside a session needs
to know which of these a datagram is.

The kind byte is the first byte of the plaintext and belongs to what
follows it: the input packet's and the state update's tables below begin with
it, and there is no second one.

| value | name | what follows |
| --- | --- | --- |
| `01` | `RELIABLE` | the reliable layer's datagram, carrying one message |
| `02` | `INPUTS` | an input packet |
| `03` | `STATE` | a state update from the server |
| `04` | `PING` | `u64`, a token |
| `05` | `PONG` | `u64`, the token from the `PING` it answers |
| `06` | `LEAVING` | nothing: a client's goodbye |

**A client refuses nothing.** Refusals are the server's, sent to strangers;
a client drops what it cannot read, in silence.

A kind this version does not know is **ignored, not refused**: a client of a
later version may send one, and dropping its session for it would make every
future addition a breaking change. A kind it does know but cannot read - a
`PING` that is not nine bytes - is ignored the same way.

**`PING` and `PONG` are the keepalive and the round trip.** The server knocks
on each connection once a second; the other end sends the same token straight
back; the server takes the time between as the round trip and draws it on its
dashboard. Only the token the server has outstanding counts, so an old or
invented one tells it nothing. **A client knocks too, when it has heard
nothing**: both of this project's clients send a `PING` of their own once a
second while nothing has opened under the session for a second, with a token
each counts up from 1. A server that has the session answers with a `PONG`, and
one that has let it go refuses it (`BAD_HANDSHAKE`), which is how a client
that sends nothing else learns it has been let go. **A client that answers is also a client the
server does not let go** when `--timeout` comes round, which is why the
knocking is the server's job: the server is the one deciding who has gone.

A client sends `INPUTS`, `RELIABLE`, `PING`, `PONG` and `LEAVING`; the server
sends `STATE`, `RELIABLE`, `PING`, `PONG`, and `LEAVING` to a player it drops
or whose session a newer one took over (see "Leaving"), and ignores a
`STATE` from a client. What the server does with a client's `RELIABLE` is
under "Reliable messages" above.

### Rates

**A server holds each session to two rates**, each with a second's worth at
once and no more (a token bucket):

- **240 sealed datagrams a second**, of any kind but `LEAVING`. One past it
  is opened - so that a datagram forged from the client's address spends
  nothing - and then dropped unread: no input applied, no `PONG`, no
  acknowledgement. A `LEAVING` is never dropped for it.
- **8 requests a second**: reliable messages from the client. One past it is
  acknowledged, as every reliable message is, and ignored - a swap not made,
  a route not read, a watch not changed.

Nothing is sent to say so; a client that sends this fast is not one of this
project's (inputs go 30 times a second) and gets nothing for it. Nothing on
the wire changed with them (2026-10-06).

### Leaving: `LEAVING`

**A client that is leaving says so**, and the server lets its session go at
once - its aircraft as `--on-leave` says, its slot back - rather than after
its `--timeout` of silence.

| written as | field |
| --- | --- |
| `u8` | `06`, the kind |

That is the whole plaintext: one byte. Sealed, it is a 31-byte datagram - the
envelope (6), the sequence number (8), the byte, and the tag (16). **A `06`
with anything after it is not a goodbye**, and is ignored like any kind that
cannot be read; the session stays.

**It is sealed, so only the session's own client can end it.** The server
lets a session go for a goodbye only once it has opened under that address's
session keys. One sealed under another session, or sent from another address,
opens under nothing there and lets nobody go (`docs/THREATS.md`, "Ending
somebody else's session").

**It is not reliable: it is sent three times.** The client is going away and
will not wait a round trip to hear it acknowledged, and nothing acknowledges
it. This project's clients send it three times back to back, each sealed
afresh under its own sequence number - one sealed once and sent three times
would be refused twice by the replay window. The first to arrive lets the
session go; the copies after it arrive at an address with no session, and are
answered with `REFUSAL` `BAD_HANDSHAKE`, which a client that has left does not
read. **If all three are lost**, the server's timeout lets the session go as
it always did. So a client may leave the goodbye out altogether: it is let go
all the same, only later, and its slot is held until then.

**The server says goodbye too, when its operator drops a player, or when a
newer session for the same key takes over.** It sends the same `LEAVING`,
sealed under that session, three times, each sealed afresh, and lets the
session go. A client that opens a `LEAVING` from the server has been dropped
or taken over - it cannot tell which, and needs not: it stops, and does not
join again. **A session that has never had anything open under it is sent
no goodbye**, as it is sent nothing else; it is let go in silence. The server
also remembers the dropped player's static key for the rest of its run and
refuses any initiation from it with `DROPPED` (`07`), whatever address it
comes from - so if all three goodbyes are lost, the client that joins again
is refused, and stops there. A server that restarts forgets whom it dropped.

**A goodbye does not make an initiation new.** A client that comes back from
the same address after its goodbye must handshake again with a new initiation,
as after a timeout ("An initiation is taken once from each address").

`glideslope_cli connect` says goodbye at the end of its stay (not with no
`SECONDS`, which is a test's silent client, nor with `--no-goodbye`), and the
client with the window says it when it quits or its session otherwise goes.

### State updates

**What the server sends back, and why the server is authoritative.** A client
sends inputs and predicts its own aircraft from them; the server flies every
aircraft for real and says, 25 times a second, where they all are. The
client reconciles its prediction against its own aircraft's line and
interpolates everybody else's.

It rides inside a `SEALED` datagram as the kind `STATE` (`03`) - the kind
byte is the table's first row, not a second byte in front of it - and **it is
not reliable and must not be**: a state update is worth nothing once a newer one
exists, so repeating a lost one would deliver stale positions late. Each is
sent once; the sealing's replay window throws away an old one that arrives out
of order.

| written as | field |
| --- | --- |
| `u8` | `03`, the kind |
| `f64` | the simulation's clock, seconds since the session began |
| `u32` | the newest input sequence from this client the server has applied - flown from the step that was due when it arrived; see "Where the server's word falls on the client's clock" |
| `u16` | the steps the server owed as it sent this: due on its clock and not yet flown, which it flies after this update and before an input read now, from `0000` to `FFFF`, which is that many or more (since `2A`) |
| `u16` | this client's round trip as the server last measured it - its `PING` answered - in steps of 1/120 s, from `0000` to `FFFE`, which is that many or more; `FFFF` before the server has measured one (since `2A`) |
| `u8` | `your_aircraft`: the number, as below, of this client's own aircraft, or `FF` for none - its number, not its place in the list |
| `u8` | how many aircraft follow, at most 20 |

Then, for each aircraft:

| written as | field |
| --- | --- |
| `u8` | the server's number for this aircraft, steady for as long as it flies |
| `u8` | who is flying it, a `CONTROLLER` |
| `u8` | whether it is flying or a wreck: `00` flying, `01` wrecked, `02` flying with an engine stopped |
| `u8` | which engine has stopped, the first by its number from `00`, when the condition is `02`; `FF` exactly when it is not (version `04`). Anything else is refused |
| `f64` | its position, Earth-centred and Earth-fixed, metres, x |
| `f64` | the same, y |
| `f64` | the same, z |
| `i16` | its velocity in the same frame, metres a second, x: in sixteenths of one, -2,048 to 2,047.9375 (since `15`; an `f32` of metres a second before) |
| `i16` | the same, y |
| `i16` | the same, z |
| `f32` | its heading, degrees: true, 0 to 360, clockwise from north |
| `f32` | its pitch, degrees: positive nose up |
| `f32` | its roll, degrees: positive right wing down |
| `i8` | its left aileron's deflection, JSBSim's `fcs/left-aileron-pos-rad`, in half degrees, -64 to 63.5 (since `15`) |
| `i8` | its right aileron's deflection, `fcs/right-aileron-pos-rad`, the same |
| `i8` | its elevator's deflection, `fcs/elevator-pos-rad`, the same |
| `i8` | its rudder's deflection, `fcs/rudder-pos-rad`, the same |

**Its control surfaces** (since `15`) are where its flight model has them,
so that a client draws another aircraft's ailerons, elevator and rudder
moving, between two updates as it moves its attitude: each the value of the
JSBSim property named, which is radians, written as the nearest whole number
of half degrees and held at -128 or 127 past them - a quarter of a degree at
most from what was flown, beyond any surface's travel at the ends. A model
without one of the four is sent `00` for it. Which way a positive value
moves which part is the model's own, as its flight model says it; a client
draws each surface its model has by the one of the four its property is.
Every byte is a deflection: nothing here is refused.

**Its velocity** (since `15`) is the nearest whole number of sixteenths of
a metre a second, held at -32,768 or 32,767 past them: 3 cm/s at most from
what was flown, a millimetre over the 40 ms between updates, where no
aircraft flies a third of the range. It was an `f32`; the six bytes it gives
up an aircraft are what make room for its surfaces in a full packet.

After the last aircraft, **this client's own aircraft's motion**, so that its
prediction can be put right (see "Predicting your own aircraft" below):

| written as | field |
| --- | --- |
| `u8` | `01` if the motion follows, `00` if this client has no aircraft |
| `f64` | its position, Earth-centred and Earth-fixed, metres, x |
| `f64` | the same, y |
| `f64` | the same, z |
| `f32` x4 | its attitude, a unit quaternion from north-east-down to the body, scalar first |
| `f32` x3 | its velocity relative to the Earth along its own axes - forward, right, down - metres a second |
| `f32` x3 | its rotation rates about those axes - roll, pitch, yaw - radians a second |
| `u16` | how many steps of 1/120 s the server had flown it on the newest input it had applied, when it took this motion - or, its client having taken it back or taken it over with its own flown by the AI, since it let the newest one go - from `0000`, the input applied and not yet flown, to `FFFF`, which is that many or more |
| `u16` | how many steps the server let slip while it flew those: steps that came due on its clock, behind real time past what it would catch up, and that it never flew - counted from the same input, or the same input let go, as the steps before it, from `0000` to `FFFF`, which is that many or more (since `29`) |
| `f32` | the height above the ground beneath her that her STOVL transition law is asked to hold, feet, when it took this motion - or exactly -1 when no such law flies her lift system (since `0D`) |
| `u8` | `01` if her STOVL law's wing-borne autopilot's pitch integral follows, `00` only when no wing-borne autopilot is flying her: no law, or a law flying her jet-borne, hovering, or converting back from jet-borne (since `0D`) |
| `f32` | that pitch integral, degrees - or `00 00 00 00`, every bit nought, when the flag before it is `00` (since `0D`) |
| `u8` | what that autopilot's speed capture holds: `01` it holds her speed, not her height; `02` it took that up early, before the throttle's stop - so `00` to `03` (since `20`) |
| `f32` | the climb it holds back to, ft/min (since `20`) |
| `f32` | its throttle integral, `0` idle to `1` (since `20`) |
| `u8` | how many of her flight controls' values follow, `00` to `06`: those her aircraft's catalogue tells, `00` for most (since `27`) |
| `f32` x6 | those values, in her catalogue's order, each in her flight model's own unit - and `00 00 00 00`, every bit nought, in each slot past the count (since `27`) |

With no pitch integral the three after it are nought, every bit of them. A flag
other than `00` or `01`, a speed capture's past `03`, a count of values past
`06`, or a NaN or infinity in any of the seventeen numbers or the values
counted, or a height asked below nought other than exactly -1, or a pitch
integral with a height of -1, or anything but nought after a `00` pitch
integral flag or in a slot past the count, makes the packet unreadable.

**The steps let slip** (since `29`) are what a client counting on its own
clock cannot tell from steps flown. A client joining under her law counts
the steps the server has held her since it heard her initiation by the time
since it sent it, and the server flies none of those it lets slip: an input
sent now is due where the server's clock is, the wall's less what it let
slip. With a giving held 600 steps and 180 of them let slip, both clients
flew 179 and 180 steps more than the server had. So a client takes them off
its count. **What it does not claim**: steps let slip after this motion
was taken are not in it - a client counting from an older word is that much
long - nor is a server's delay in reading the input. A server catching up
flies what it owes, and catching up is not slipping. A client that does not
join under her law may read it and need not use it.

**The steps owed and the round trip** (since `2A`, in the update's head)
are what a client joining without asking for her levers cannot see. It
begins on the newest word with her once it can predict her - seconds after
the first, beside a loaded machine - and the steps the server flies before
an input this client sends now is flown are what it owed at that word and
the trip there and back. Counted instead as every input since her stay
began, a join beside 40 busy loops was placed -306 to +182 steps off. **What
they do not claim**: steps owed or let slip after the update are not in
it; the round trip is the newest the server measured, once a second, with
its own delay in reading the answer; and neither says anything of a client
that asks for her levers, which counts from its asking. A client may read
them and need not use them.

**The height asked, the pitch integral and the speed capture are what a predicting client
cannot work out for itself.** In STOVL mode the pilot's stick asks a height,
not the surfaces; each end begins from her height above the ground as it
sees her at the selector, and moves it alike from there. And the law's
wing-borne autopilot seeds its pitch integral from her as it finds her when
it is made, which is a step apart on the two ends when the selector reaches
the server a step later or sooner than the clocks' difference places it.
Either difference, once made, is kept for as long as the law flies her,
because both ends are put back to the same motion and integrate alike from
there; so a client puts its own law's height, and its autopilot's pitch
integral where it has one, to these before it flies the steps since again,
where a law flies her in its prediction too. The capture is a choice: slowing
faster than a knot a second towards the speed asked, the autopilot opens its
throttle and holds her climb back. The two ends' trends differ in the third
figure, so now and then one end alone takes it up, and its throttle integral
is off from then on (until `20`, for as long as she flew).

**The values of her flight controls are what a law in her flight model
carries from step to step** and her motion does not say. An F-35B's
wing-borne pitch law asks a load factor of her stick through an integrator
(her catalogue names six values, in this order: whether the server arms it
- a person's stick, which a client's prediction never decides for itself -
`fcs/pitch-law-armed`; its sum and its output, `fcs/pitch-law-integral/sum`
and `fcs/pitch-law-integral`; her flight path's angle at the step before,
from which it takes the path's rate, `fcs/pitch-law-path-rate/last-input`;
the law's weight as it fades in or out, `fcs/pitch-law-air`; and her path
off the one she had when her stick was let go, an integrator's sum,
`fcs/pitch-law-path-off/sum`). Each end integrates its own stick; once
the two sticks have differed - a client flying ahead of its inputs reaching
the server - a prediction put back to the server's motion alone flew on from
its own integrator, and stayed apart for good. So a client puts these on its
prediction, after what it keeps of the step and before it flies the steps
since again. Which values an aircraft tells, and in what order, is in its
catalogue; both ends read the same one.

**Last, the controls of the aircraft this client is watching** (`WATCH`),
after a flag of their own. Each is a 16-bit fraction, as inputs are, of -1 to
1 or 0 to 1; there is no room in a full packet for every aircraft's, so a
client is told of the one it watches. A lever that is not a number is never
written, here or in a `GIVEN_STATE`: a server whose watched aircraft has one
sends the update without them.

| written as | field |
| --- | --- |
| `u8` | `01` if the controls follow, `00` if this client watches nothing |
| `u8` | the watched aircraft's number |
| `i16` | the aileron, right positive, -1 to 1 |
| `i16` | the elevator, back positive, -1 to 1 |
| `i16` | the rudder, right positive, -1 to 1 |
| `i16` | the first engine's throttle, 0 to 1 |
| `i16` | the flaps, 0 to 1 |
| `i16` | the gear, down at 1 - or `-32768` where it does not retract |
| `i16` | the speedbrake lever, out at 1 - or `-32768` where it has no speedbrakes (since `06`) |
| `i16` | the pitch trim, nose up positive, -1 to 1 (since `0F`) |
| `i16` | the roll trim, as the aileron, -1 to 1 (since `0F`) |
| `i16` | the yaw trim, as the rudder, -1 to 1 (since `0F`) |
| `i16` | the held trim, -1 to 1 - or `-32768` where her model has none (since `0F`) |
| `i16` | the first engine's mixture lever, full rich at 1, 0 to 1 (since `0F`) |
| `i16` | the first engine's propeller lever, highest rpm or fine pitch at 1, 0 to 1 (since `0F`) |
| `i16` | where her flaps are, up at 0 and fully down at 1 over their travel - 0 where her model has none (since `19`; over their travel as below since `1A`) |
| `u16` | the number of the `WATCH` these answer: the newest the server took from this client (since `26`) |
| `i16` | where the server read that asking, in steps on from this update's step: the step an input read with it was due at, less the steps the server has let slip since, less this update's step - 0 for an asking never read, or read and not yet stamped by the pass that read it (since `28`) |

A flag other than `00` or `01`, or `-32768` in any control but the gear, the
speedbrake lever and the held trim - the mixture and propeller levers and
where her flaps are included - makes the packet unreadable.

**Where her asking was read** (since `28`) is what a client joining on her
levers needs to place her first words when the server is behind real time.
A server that owes steps sends each update short of where its clock is by
what it owes, and catches them up after; a server that lets steps slip
flies none of them. An input is flown from the step due when it was read,
so one sent a round trip after the asking is flown that round trip on from
the asking's own step, less what slips after. Counted from the update's
step alone, a client beside a loaded server - 40 busy loops on 20 threads -
placed her first words up to 382 steps off. **What it does not claim**:
steps the server lets slip after this update are not in it, nor is a
server's delay in reading the asking or the input. A client watching
another aircraft reads it and need not use it. Past -32,768 or 32,767 it
is held at them.

**Where her flaps are is not the flaps lever**: the lever is what her pilot
asks, and her flaps run to it at her model's rate - the Short S.23's motor
takes a minute to wind them out. A client joining her begins its prediction
with her flaps where this says and runs them to the lever from there, as the
server does; begun at the lever, its flaps were where the server's would be
only once the server's had stopped.

**Where her flaps are is said over their travel** (since `1A`): where her
flap lever drives a kinematic - every aeroplane with a flap lever but the
S.23 - it is the kinematic's own position, from its first setting to its
last: the 737-300's flaps at 20 degrees of her 0 to 40 are 0.5. Where it
does not, it is her model's `fcs/flap-pos-norm` - the S.23's motor's, the
F-22A's own. Before `1A` it was always `fcs/flap-pos-norm`, which a
kinematic computes after its own position and reads nothing back from, so
a client could not put such flaps where it said, and which the 737-300's
model bends from her degrees (20 of them are 0.6875 of it).

**The held trim is not a control**: no input carries it, and a client never
sends it. It is a deflection the server's trim finds after a fly-by-wire
pitch loop - the F-22A's, whose pilot's pitch trim commands a pitch rate,
which a trim made with time stopped cannot move - and holds her at for the
flight. A predicting client puts its own model's at what it is told, as it
joins, so that its prediction's elevators are the server's.

**A player's own aircraft, watched as she joins, says what the server holds
her on until her first input**: what her trim found - her pitch trim, and
the aileron and rudder it found as her roll and yaw trim, the stick and
pedals centred. Her client's inputs begin from those controls, every one of
them, and move from there, so that her first input, and her stick and
pedals centred after it, keep the trim she was held on; before version `0F`
there were no trims here, and her first input put them at nought.

**Two of the fields are meant for one client and not for the others**, which
is why a state update is sealed to each connection separately rather than
built once and sent to all: the input sequence and the index of this client's
own aircraft. A client cannot reconcile its prediction without knowing which
line is its own.

**Positions are Earth-centred, Earth-fixed and double precision**, because the
whole world is in play: there is no session origin for an aircraft to be near,
and two aircraft in one session may be on opposite sides of the planet. The
number for an aircraft is not a slot - an AI aircraft has no slot - and it is
the server's to hand out.

**20 aircraft is the most one can hold**, which is the four players
`--players` allows and the sixteen AI aircraft `--ai` allows. A packet that
full, with the client's own motion and a watched aircraft's controls, is
1,165 bytes, and 1,195 with the
envelope and the sealing in front of it, inside the 1,232 a datagram holds; a test fills one to its limits and
holds it to that. Each aircraft's four surfaces would not have fitted
twenty times beside its velocity's three `f32`s: 1,273 bytes sealed.

**A server with nothing to fly sends no state updates at all.** Until the
server is flying aircraft - AI aircraft, or a flight plan the players' aircraft
are given - a client is admitted, knocked on and kept, and never told where
anything is. A client is given an aircraft when it is admitted if the server
has one to give, and `FF` otherwise.

**A wreck** is an aircraft that has crashed - into another, or into the ground
harder than its gear takes. The server decides it and says it here, and the
aircraft stays where it hit, a wreck, for a few seconds; then it flies again
from where it started, under the same number, `00` again.

**An engine stopped** (`02`, 2026-09-30) is an aircraft still flying with at
least one of its engines not running, for whatever reason the flight model
has: a failure the server was told to give it (`--fail-engine-at`, a
test's), and as much its fuel run out, in any flight. A player's copilot,
asked on the player's machine, is told so, and answers with a glide
(`COPILOT_ROUTE`). Since version `04` it says which engine - the first
stopped - so that a client predicting its own aircraft stops the same one;
not whether it will start again: flown again after a wreck, an aircraft's
engines run, and the condition goes back to `00`.

**A client built before the condition `02` refuses the whole state update**
while any aircraft in it has an engine stopped, as it refuses any condition
it does not know (below) - every aircraft's position with it, not only that
one's - as an older client refuses `DROPPED` as an unknown reason. The
condition `02`, like `COPILOT_ROUTE`, came without the protocol's version
moving (it is `02` too, for the ground; "It does not keep the version with
the layout, yet", above): such a client must be brought up to date to play
on a server where an engine can stop.

**A reader refuses**: a kind that is not `03`, fewer bytes than the fields
need, any byte left over at the end, more than 20 aircraft, a controller or a
condition this version does not know, and any NaN or infinity in any of the seven numbers that
can hold one - the clock, and an aircraft's position and angles. It
does not refuse a `your_aircraft` that names no aircraft in the packet: a
client that cannot find itself has no aircraft yet, which is what `FF` says.
A server that starts its players on final admits a player whose turn has
not come with no aircraft, and says `FF` until it gives her one; a client
waits on that for as long as updates keep coming. Why is a
`TRAFFIC_INSTRUCTION` to aircraft `FF` (below). The version and the layout
are unchanged by either.

### The session's clock

**Every update is stamped with the simulation's clock, and a client must not
assume that clock keeps time with its own.** A server that cannot keep real
time - a slow machine, a loaded one - runs its clock slower, and a client that
took the fastest update it ever heard and counted on from there in real time
would get further ahead of the server every second, drawing other aircraft
where nothing it had heard put them. Fit the rate as well as the offset, over
the last few seconds of updates; the update that says the clock is furthest
on, at that rate, is the one that waited least in the network.

### Predicting your own aircraft

**A client flies its own aircraft ahead of the server**, so that its controls
answer at once, and puts it right when the server's word arrives - a round
trip late. The server's word is the motion at the end of the state update,
and the newest input sequence it had applied. The client sets its own flight
model's position, attitude, velocity and rates to that motion, and flies it
forward again from the step of its own that the motion was about - see "Where
the server's word falls on the client's clock" below - through every step it
has flown since, on the inputs it flew them on. How far that moves the
aircraft is the correction; a small one is hidden by blending it in, and one
larger than about a wingspan is not.

**The first update is already a trip old**, so a client should keep the
inputs it sends before it has heard one, and fly those the server has not
yet applied forward from it. Until the server has applied an input of the
client's, though, the client is joining rather than predicting: the server
flew the aircraft for that trip on no input of the client's, and the client
cannot know how.

**Where the server's word falls on the client's clock.** The server flies
an input from **the step that was due when it was read** - the steps it had
flown, and those it owed real time, up to 30 more (a quarter of a second) -
until the next input is, so an input that jitter makes late is flown late,
and for longer or shorter than the client flew it. A server held up does not
fly the inputs that came in meanwhile early: before 2026-10-08 it flew them
from the step it had got to, and a stall of 24 steps put its clients'
clocks' difference 24 steps low for two seconds. A server held up for longer
than 30 steps flies them early by what is over; one that never catches up
flies each 30 steps after it came. **Inputs read together** - several in
one pass, as after a hold-up, whose inputs wait in the socket - are not
flown as one: the newest is flown from the step due, and each older one as
many steps before the input after it as their frames' steps are apart, never
before the step the server has flown to nor before the input stamped before
them (since `13`; before it only the newest was flown, and a server stopped
3 s flew none of the stick's moves in those 3 s, its client put right 4.9 m
at worst). A pair whose steps are not said is flown as one, as before. At a
switch of controller the newest input is flown at once. The update says how many steps the server had flown on the
input it names, and its clock says how many steps it had flown in all (the
clock times 120): so the input began at the server's step `clock x 120 -
steps into it`. Less the step at which the client began flying that input, that
is how far the server's clock is behind the client's, plus however late the
network made that input. The least of it over the last two seconds of updates
is the clocks' difference - the input that waited least - and the motion is
about the client's step `clock x 120 - difference`. The client puts its
aircraft back to the motion there and flies every step after it again.

A client that replayed from the end of the applied input instead - as though
the server had flown every input exactly as long as it had - was wrong by up
to the aeroplane's speed times the jitter and an input's length: at 50 m/s, 60
ms of jitter and inputs thirty a second, 5 m. One that took each input's own
lateness as the difference, rather than the least, was wrong by the jitter
alone. For its first second the difference is still coming down as inputs that
waited less arrive, and each time it does the client is moved by the steps it
changed by.

**An update can arrive after a newer one** - the network reorders them - and
a client must not put its aircraft back to it: it has already been put right
by the newer one, and the inputs the older one would have it fly again are
gone.

Nothing else about the aircraft is sent - its engines, its controls' positions,
its fuel: the client, flying the same inputs, already has them, and sending
them would make every update many times larger for nothing. The one exception
is what of her STOVL law the client's own began from her as the client saw
her, or chose on what it saw, and so does not have: the height it is asked to
hold and its autopilot's pitch integral (since `0D`, above), and what that
autopilot's speed capture holds (since `20`); and what a law in her flight
model carries that her motion does not say (since `27`, above).

## Sealing

**A `SEALED` datagram's body is ciphertext** under the keys the handshake
agreed. Each end seals under the key it sends with and opens under the key it
receives with, so the two directions never share a key and a datagram cannot
be reflected back at the end that sent it.

| written as | field |
| --- | --- |
| `u64` | the sequence number, from 0, one per direction |
| bytes | the body, ChaCha20-Poly1305 sealed, with its 16-byte tag |

The sequence number is the cipher's nonce: four bytes of nought then the
number, least significant byte first, as ChaCha20-Poly1305's twelve. It is
sent in the clear because it is not a secret, and **its eight bytes as written
are the additional data the tag covers** - those eight and nothing else, not
the envelope - so changing it only stops the body opening.

**Which key is which.** Noise's `Split()` gives two keys. The first is the
client's sending key and the server's receiving key; the second is the
server's sending key and the client's receiving key.

**A replay window of 64.** The opener keeps the highest number it has opened
and a bitmap of the 64 before it. A number it has already opened is refused,
and so is one 64 or more behind the newest: 63 behind is the oldest opened. **That is the stated limit**: a
datagram delayed by more than the window cannot be told from a replay, and is
refused rather than guessed at. Only a body that opens moves the window, so a
datagram that is not ours cannot push the window forward.

**The handshake** is `Noise_IK_25519_ChaChaPoly_BLAKE2b`, exactly as the Noise
Protocol Framework (revision 34) defines it, with an empty prologue: any
standard Noise implementation of that suite completes it, and this project's
matches the Noise community's `cacophony` known-answer vector for it byte for
byte. The hash is BLAKE2b, libsodium's own, where the brief named BLAKE2s,
which libsodium does not have; the project owner decided it on 2026-10-02
(`REQUIREMENTS.md` 6.7 and section 9). The initiator must
already know the responder's static public key, which the server prints at
startup.

## What is not here yet

- **A session's name chosen by its operator.** `SESSION` names a server by
  its port; nothing sets a name of anyone's choosing.
- **Any check on what a client's inputs say.** They reach its aircraft with
  no range check: a value outside -1 to 1 cannot be written, because the wire
  is a 16-bit fraction. How often it sends is held (below, "Rates").
- **Choosing where to start.** A player may ask for an aeroplane (the
  initiation's payload, above), and starts where the server's plan starts.
- **Rate limiting before a session, and the cookie an overloaded server
  would demand.** A server does an X25519 operation for any stranger that
  sends it an initiation. `docs/THREATS.md` says what that costs and what would bound it.

What a client written from this document **can** do today: complete the
handshake with a server whose public key it was given, be admitted to a slot,
seal and open datagrams under the keys that handshake agreed, answer the
server's knocking so that it stays in its slot and the server can measure the
round trip, **read where every aircraft is 25 times a second, learn what
aeroplane each one is, and fly its own aircraft by sending inputs**, and say
goodbye when it leaves, or be let go when it stops, **and be told the
session, the lobby, the ground it collides on and the weather it flies**.
