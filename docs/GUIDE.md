# Player's guide

The first ten minutes, then every control, then what to do when something goes
wrong. The commands are typed in a terminal, in the folder you unpacked:
`./glideslope` on Linux and macOS, `.\glideslope.exe` on Windows, written
`glideslope` below. On Linux's AppImage, `glideslope` is the file itself, `glideslope_server` is the file followed by `server`, and `glideslope_cli` the
file followed by `cli`.

## Before you start

**Download** the file for your system from the
[releases page](https://github.com/GavinMGlynn/glideslope/releases) and unpack
it. Nothing is installed. You need a 64-bit machine, a graphics card with
Vulkan (Linux), Direct3D 12 (Windows) or Metal (an Apple-silicon Mac), and an
internet connection: the ground, its imagery, the buildings and the weather are
fetched as you fly, and kept for next time.

**The downloads are not signed.** Windows may show a SmartScreen warning.
macOS is expected to refuse the program until you allow it in System Settings,
under Privacy & Security. [`RELEASES.md`](RELEASES.md) says what each system
does, and what the AppImage needs.

## The first ten minutes

**1. Fly.** Start `glideslope`. You are in a Cessna 172 in the air near Sydney
airport. The ground is blurred at first and sharpens as it arrives.

- Hands off, she flies level.
- The **arrow keys** are the stick: left and right roll her, the **down** arrow
  raises the nose and the **up** arrow lowers it. Let go and the stick centres.
- **Page Up** and **Page Down** are the throttle.
- **F1** shows every control. Press it again to hide it.

**2. Let the AI fly.** Press **A**. The screen says `FLYING AI`, and the panel
of controls moves as the AI moves them. Press **A** again and she is yours, as
she was.

**3. Look around.** Press **V** for each view in turn: the cockpit, ahead,
behind, left, right, above, and an orbit.

**4. Take off.** Close the window and start her standing at Sydney airport,
with the checklist up:

```sh
glideslope --checklist take-off --on-ground --at -33.9461,151.1772,0
```

The brakes are on until you press **B**. Open the throttle, keep her straight
with **Z** and **X**, and at about 55 knots hold the **down** arrow gently. The
checklist ticks what the aeroplane can show has been done.

**5. Fly in today's weather**, or something else:

```sh
glideslope --weather YSSY                # as Sydney airport reports it now
glideslope --aircraft f22 --view behind  # one of sixteen aircraft
glideslope --plan sydney-harbour         # the AI flies a tour of the harbour
```

`glideslope_cli aircraft` lists the aircraft, and `glideslope --help` every
option. `--at LATITUDE,LONGITUDE,HEIGHT` starts you anywhere on Earth, the
height in metres.

## Lessons, traffic and friends

These need a server, which can be on your own machine. In one terminal:

```sh
glideslope_server
```

It prints `server key` and a long number. In another:

```sh
glideslope --server 127.0.0.1 47801 --server-key THAT_NUMBER
```

- **Lessons.** **F2** opens the list for the kind of aircraft you are in, **F3**
  moves down it and **Return** starts the one chosen. The instructor flies it,
  hands you the controls, watches you fly it, and tells you what to do
  differently. There is no score.
- **Other aircraft.** The server flies four AI aircraft (`--ai N`). **W** rides
  along in the next one; **T** takes it over, and the AI has yours.
- **Friends.** Up to four people can join. They need your address, the port
  (UDP 47801, which your router must let in) and the key. Add `--store
  server.sqlite` and the key stays the same from one start to the next.
- **The learnt landing.** In a Cessna, the Piper PA-28 or the Cub, two miles
  out on final, lined up, at approach speed with full flap, **L** hands her to a
  landing learnt by practice. If it cannot, the screen says why.
- **A copilot.** With your own Claude or OpenAI key, `--copilot "take off and
  orbit the city"` and then **C** has a language model plan the flight, which
  the simulator's own autopilot flies. **M** chooses which model, if any, plans
  for your aircraft when you hand it over. The
  [README](../README.md#keys-are-optional-and-yours) says where the key goes.
  It stays on your machine; your provider charges you for its use.

## Every control

**F1** shows this list in the game.

| Key | What it does |
| --- | --- |
| Up, Down | Nose down, nose up |
| Left, Right | Roll left, roll right |
| Z, X | Rudder left, right |
| Page Up, Page Down | Throttle up, down |
| , and . | Mixture leaner, richer |
| [ and ] | Propeller lever back, forward |
| F, R | Flaps down, up, a third at a press |
| G | The landing gear, down or up, where it retracts |
| ; and ' | Speedbrakes in, out |
| \\ and / | Reverse thrust stowed, raised (on the ground only) |
| B | Brakes, while held |
| H, N | The F-35B's hovering mode on, off |
| A | The AI flies, or you do |
| V | The next view |
| F1 | The controls, shown or hidden |
| F2, F3, Return | On a server: the lessons, the next one, fly it |
| W, T | On a server: ride in the next aircraft, take it over |
| L | On a server: the learnt landing |
| C, M | On a server: ask the copilot, the next language model |

**A joystick, yoke or throttle** works when plugged in. Its first two axes are
the stick, and **F1** lists the rest. To change them, edit
`data/input/bindings.txt`, which explains itself. (The AppImage cannot be
edited: use the Linux folder for that.)

**The landing gear is yours to put down.** In the air she starts with her
wheels up, and the screen says `GEAR UP` or `GEAR DOWN`. The AI works it by
itself when it flies, and when you take her back it is where the AI had it.

## When something goes wrong

- **The ground is flat-coloured.** The imagery could not be fetched; the
  program says so in the terminal. It tries again as you fly.
- **"No GPU" or a window that does not open.** Update the graphics driver. On
  Linux, check that `vulkaninfo` finds the card.
- **A client is refused by a server.** Both must be the same release.
- **Start afresh.** What was fetched is kept in `~/.cache/glideslope` (Linux),
  `~/Library/Caches/glideslope` (macOS) or `%LOCALAPPDATA%\glideslope\cache`
  (Windows). With the program closed it is safe to delete, and is fetched
  again.

What is known not to work is in the
[release notes](releases/1.0.0.md#what-it-does-not-do-yet).

**To report a bug**, [open an issue](https://github.com/GavinMGlynn/glideslope/issues/new/choose).
Say what you did, what happened and what you expected, with `glideslope
--version`, your system and graphics card, and what the terminal printed. Take
any key of yours out of it first. A way to attack a server or a player is
reported privately instead: [`SECURITY.md`](../SECURITY.md).
