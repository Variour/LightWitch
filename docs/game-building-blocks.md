---
title: Game building blocks
description: The building blocks the firmware holds for game mechanics; games and rounds come from the console as data.
audience: developer
---

# Game building blocks

Goal (owner, 2026-11-16): the device firmware holds only the building blocks
every game mechanic needs. Game and round logic comes from the console or the
hub as data. New games need a console change, not a firmware release.

Status: proposal. Builds on the game session of `src/game/` (round format v0,
gateway protocol v0).

## Fixed cases in the firmware today

| Where | Fixed case |
| --- | --- |
| `GameTypes.h` `RoundType` | Race, Scale, Choice, Move as closed list |
| `Participant::_onMemberPress` | one input rule per round type: race takes Buzz once, choice maps Up/Right/Down/Left/Enter to 1-5 (first or last counts), scale counts Up/Down with "first tap sets the middle" and optional Enter confirm, move logs direction presses |
| `Participant` | answering device of a race, countdown for choice, plain scale and race, naming phase with Up/Down |
| `GameRender.h` `renderParticipant` | one LED picture per round type and phase: free keys white, chosen pulse, confirmed ring colour, scale column in each value's colour, rainbow scale, race winner celebration, answer timer, wrong answer orange red |
| `GameFrames.h` header flags | `firstOnly`, `winnerWrong`, `rainbow` carry game meaning instead of display or input parameters |
| `GameTypes.h` | 9 colour palette, 21 rainbow steps, wrong colour, direction colours |
| `GameConfig.h` | Buzzerboard rev A0 LED indices (column, ring, dot, keys) inside the game module |

Session handling (invite, join, admit, release, channel change, status, echo,
reliable reports, time base, orientation) is already generic and stays.

## Building blocks

### 1. Inputs

A round names its inputs and one rule per input group.

- **Sources:** keys and triggers from the board profile (Buzz, D-pad, Enter,
  shoulder keys, Hall triggers), orientation (Lage), later IMU gestures.
  Every input carries its edge time from the interrupt.
- **Rules:**
  - `once`: the first press sets a value (race).
  - `pick`: each key of the group maps to a value; `first` or `last` counts
    (choice, vote, yes/no).
  - `counter`: two keys step a value between min and max, start value, hold
    repeat, optional confirm key (scale, points).
  - `log`: every press goes into the key log (move, sequence games).
- **Send policy:** at once, after a quiet time, after a commit time, on the
  confirm key.

### 2. Values and states

- One value per device and round, plus the key log. Reports, echo and
  retries stay as they are.
- Phases announced, open, closed; open and close times; the device with
  the turn and its time; a result value per round (`correct`, `winner`).
- Device states the round can refer to: `free`, `chosen`, `confirmed`
  (logged in), `checking` (logged in, resolution pending), `locked`, `turn`,
  `right`, `wrong`, `none` (no rating: nothing in or late), `winner`.
- At the resolution the zone "right key" gets its own rule.

### 3. LED output

- **Zones** from the board profile: `column`, `ring`, `dot`, `keys` (per
  logical key, follows orientation). A lamp has one zone `all`.
  Buzzerboard rev 1: a column of 24 LEDs, 4 ring corners, the dot in the
  switch window, one LED per key. Rev 2: a column of 21 LEDs, 8 ring LEDs
  (the corners and one between each two), the dot in ENTER's window, ENTER
  lit by its two side LEDs. Both show the same picture (owner, 2026-11-14):
  the column counts 21 places and each board spreads values over its own
  LEDs (`columnGroup()`: groups differ by at most one LED, a scale from 0
  gives the 0 its own LED; up to 41 values with the nearest LED and its
  neighbour at half, `scaleSpot()`); the ring has 8 places 45° apart, clockwise
  from the top, rev 1 shows two on each corner; moving light follows the
  LEDs' angles and fades between the two LEDs around it (`ringWave()`).
  Clockwise means good or on, counterclockwise no or nothing
  (`src/game/GameConfig.h` "LEDs", `src/game/LedEffects.h`).
- **Effects** per zone: `off`, `fill`, `bar` (n of m steps, reading
  direction), `pulse`, `blink` (max 3 Hz), `run` (head up the column),
  `timer` (runs down over the turn time, colour fades).
- **Colours:** palette index, direction colour, RGB, a colour per value
  (a scale's `colors`, `QuizPalette`; default lilac for 0 and red to blue)
  or "colour of the value".
- **Display rules:** a short list `state -> zone, effect, colour`. The
  device draws the first rule that matches. The console sends them with the
  round, the firmware brings presets for the v0 round types.

### 4. Sound

Same rules as LEDs: `state -> sound, volume`. Sounds by number from the
device's sound set (`src/sound/`). Built so far: the piezo of Buzzerboard
rev 2 with 24 built-in sounds, fixed game sounds for the quiz and direct
mode, `game sound` from the console and `fleet volume`
([sound.md](sound.md)); sound rules per round state are not built yet.

### 5. Display (hub, `FEATURE_DISPLAY`)

Text and number fields the console fills: round title, counter, list of
numbers. No game logic on the hub screen.

### 6. Radio

- Additive message type `QuizRules` (new id) with the input rules, display
  and sound rules of a round, sent with `QuizState` and repeated like it.
  Devices without it run the v0 presets from `roundType`.
- The v0 frames stay unchanged (D7). `roundType` stays as preset choice.

## Proposal: `QuizRules` frame and link field `input`

Open for review (owner and Variour) before any code.

**Link:** `game round` takes an optional object `input`. Without it the
device runs the preset of `type`.

```json
{"cmd": "game round", "round": 7, "type": "choice", "phase": "open",
 "keys": {"up": "white", "down": "white"},
 "input": {"mode": "pick", "values": {"up": 1, "down": 2}, "firstOnly": true}}
```

| Field | Modes | Meaning |
| --- | --- | --- |
| `mode` | all | `once`, `pick`, `counter`, `log` |
| `values` | once, pick, log | value per key, 1-254; the keys must be in `keys` |
| `up`, `down`, `confirm` | counter | key names; `confirm` optional |
| `min`, `max`, `firstUp`, `firstDown` | counter | 0-254, `min <= firstDown <= firstUp <= max` |
| `repeat` | counter | holding up / down steps on |
| `sendDelayMs` | all | 0-5000 |

The rule takes `firstOnly` from the round. `log` goes with type `move` and
only with it. With `input`, `keys` needs no type-specific key set.

**Radio:** message type 47 `QuizRules`, bridge to devices, sent right after
each `QuizState` of a round that has `input`.

```
QuizHeader h            12
uint16 session           2
uint16 roundId           2
uint8  mode              1
uint8  flags             1   bit 0 firstOnly, bit 1 repeat
uint8  keyValue[10]     10   per Key slot, 0 = no value
uint8  upKey, downKey, confirmKey   3   Key, 0xFF = none
uint8  min, max, firstUp, firstDown 4
uint16 sendDelayMs       2
                        37 bytes
```

A device applies the rule for `roundId` once it has the round's `QuizState`;
until then, and on devices without the frame, the preset of `roundType`
applies. Display and sound rules follow as their own frame once the shared
answer layout is settled.

## Scenes and direct mode: frames 54-59

Buzzer API level 2 (scenes) and level 3 (direct mode), 2026-12-07. The
gateway lines are in [usb-link.md](usb-link.md); the link hello reply names
them with `"caps":["direct","scene"]`. All frames are additive: a device
without them runs the house style.

**Layer.** One step of a display rule, drawn bottom to top over a dark
device.

```
uint8  zone              1   0 all, 1 column, 2 ring, 3 dot, 4 keys
uint8  pattern           1   0 off, 1 fill, 2 pulse, 3 blink, 4 bar, 5 run, 6 timer
uint8  ink               1   0 rgb, 1 $choice, 2 $key
uint8  rgb[3]            3   ink rgb
uint8  level             1   bar: 0-254 for 0-1, 255 = $value; else 0
                         7 bytes
```

Bar and run go on the column only, timer on the column or the ring, `$key`
on the keys only. A scene look takes neither `$choice`, `$key` nor `$value`.

**54 `QuizShow`**, bridge to devices, right after each `QuizState` (and
`QuizRules`) of a round with link field `show`:

```
QuizHeader h            12
uint16 session           2
uint16 roundId           2
uint8  count[7]          7   layers per state: announced, open, chosen,
                             closed, right, wrong, turn; 0 = house style
Layer  layers[]          7 each, state by state, at most 4 per state
                        23 + 7 per layer, at most 219 bytes
```

**55 `QuizScene`**, bridge to devices, after each `QuizState` while no
round other than idle runs: one frame per look (at most 8 looks).

```
QuizHeader h            12
uint16 session           2
uint16 roundId           2   the bridge's idle round
uint16 gen               2   +1 per `game scene`
uint8  flags             1   bit 0: every device but the Presenter-Buzzer
uint8  count             1   layers, 0 = back to rest
Layer  layers[4]        28   unused ones zero
uint8  mapBytes          1   target bytes that follow, 0 with bit 0
uint8  targets[]  mapBytes   bit n % 8 of byte n / 8 for number n
                        49 + mapBytes, at most 174 bytes
```

**56 `QuizEffect`**, bridge to devices, at once and 2 more times 50 ms
apart with one `seq`:

```
QuizHeader h            12
uint16 session           2
uint8  seq               1   per effect, 1-255
uint8  effect            1   1 flash
uint8  rgb[3]            3
uint16 ms                2   flash time left at send
uint8  flags             1   bit 0: every device but the Presenter-Buzzer
uint8  mapBytes          1
uint8  targets[]  mapBytes   as in QuizScene
                        23 + mapBytes, at most 148 bytes
```

**57 `QuizDirect`**, bridge to devices, after each `QuizState` once a device
was in direct mode in the session:

```
QuizHeader h            12
uint16 session           2
uint8  mapBytes          1   target bytes that follow, 0 = nobody
uint8  targets[]  mapBytes   the devices in direct mode, as in QuizScene
                        15 + mapBytes, at most 140 bytes
```

Up to 60 devices are in direct mode at once.

**58 `QuizLeds`**, bridge to one device in direct mode, at once on `game
leds`, then in turns: after each `QuizState` the next 10 pictures, so each
one repeats every few seconds with 60 devices:

```
QuizHeader h            12
uint16 session           2
uint16 number            2
uint8  rgb[35][3]      105   the column's 21 places from the bottom, the
                             ring's 8 places from the top clockwise, status
                             dot, keys up, right, down, left, enter
                       121 bytes
```

**59 `QuizRaw`**, device in direct mode to the bridge, at once and 2 more
times 40 ms apart with each new event:

```
QuizHeader h            12   origin = the device's number
uint16 session           2
uint8  count             1   1-4, the newest events, oldest first
Event  events[]         10 each
                        15 + 10 per event, at most 55 bytes
```

**Event.**

```
uint8  seq               1   1-255 per device, after 255 comes 1
uint8  kind              1   0 key edge, 1 orientation, 2 beat press,
                             3 counted presses
uint8  key               1   physical Key index; 0 for an orientation
uint8  value             1   edge: 1 down, 0 up; orientation: the accepted
                             Lage; beat: 0 perfect, 1 good, 2 miss, 3 double;
                             counted: presses since the last report, 1-255
int16  offset            2   beat: ms from its full moment, negative = early
uint16 beat              2   beat: that full moment, from 1 since the start
uint16 period            2   beat: ms of the period that ended in it
                        10 bytes; offset, beat and period are 0 otherwise
```

`seq` goes on across direct modes; the bridge passes each `seq` on once and
starts over when the device rejoins. A press of a key of the beat gives a
key edge and then a beat press with the next `seq`.

## Beat and hold: frame 61

Link `game beat` and `game hold`, cap `beat` (2026-12-07). The device times
and rates presses itself, so radio delay does not count against a player.

**61 `QuizLocal`**, bridge to devices in direct mode: a changed entry at
once and 2 more times 40 ms apart, every entry after each `QuizState`:

```
QuizHeader h            12
uint16 session           2
uint8  count             1   1-9 
Entry  entries[]        23 each
List   list              0 or 4: counting (see "Counting")
                        15 + 23 per entry + the list, at most 226 bytes
```

**Entry**, one per device in direct mode with a beat, a hold, a tilt or
counting:

```
uint16 number            2
uint8  beatGen           1   +1 per `game beat` for the device
uint8  flags             1   bit 0: restart the beat; bit 1: zero the tilt;
                             bit 2: fill from both ends to the middle;
                             bits 3-7: the base, 0-31 in 1/31 of the column
uint16 period            2   ms, 333-2000; 0 = no beat
uint16 perfect           2   ms on either side of the full moment
uint16 good              2   ms, perfect to period / 2
uint8  beatRgb[3]        3   the filling column
uint16 beatKeys          2   bit per Key index: the keys that count
uint8  holdKey           1   Key index, 0xFF = no hold
uint16 holdMs            2   200-5000
uint8  holdRgb[3]        3
uint8  tiltGen           1   +1 per `game tilt` for the device
uint8  tiltHz            1   5-20 reports per second; 0 = no tilt
                        23 bytes
```

A device takes each `beatGen` once. A beat that is not running, or one with
the restart bit, starts at receipt: the first full moment comes one period
later. Otherwise the new period applies from the next full moment, and
colour, windows and keys at once. The bridge starts `beatGen` at a random
value per device and session.

**Beat.** The column fills from the bottom over each period and is full at
the full moment. The ring LEDs above the buzz key light white as its target
while the beat runs. A press of a key in `beatKeys` belongs to the nearer full moment
(the midpoint between two counts to the later one). The first press for a full moment is perfect
within `perfect`, good within `good`, else miss; every further press for
it is double. The ring shows the rating for 220 ms: green, yellow, or the
orange red of a wrong answer for miss and double.

**Hold.** While `holdKey` is down, the column fills in `holdRgb` over
`holdMs`, shows white for 300 ms and then nothing until the key goes up.
It only shows; the game times a hold from the key edges.

Beat and hold draw over the `QuizLeds` picture: the column of the hold
while it runs, else the column of the beat; the ring of the beat at a full
moment and after a press. A `QuizEffect` flash draws over everything.
Leaving direct mode ends beat, hold and tilt.

## Counting

Link `game count`, cap `count` (2026-12-18). For games where many players
hammer the buzz key at once: a spamming player sends about two `QuizRaw`
frames a second instead of one per key edge.

**List of 61 `QuizLocal`.** After the entries comes a list of `type`,
`len`, value (docs/protocol.md, "Modules"); a receiver skips types it does
not know. A frame without an entry `counting` turns counting off for every
device in it.

```
uint8  type              1   1 = counting
uint8  len               1   2
uint16 bits              2   bit i: the device of entries[i] counts
                        4 bytes
```

**On the device.** The first press of the buzz key goes out at once as its
two key edges and starts the report times. The device counts every further
press; every 500 ms it sends their number as a `QuizRaw` event of kind 3,
until a report time passes without a press. Then the next press is a first
press again. A counted press sends no key edge, no beat press and no
release, also when it is held long. Counting off sends the presses still
counted at once. Leaving direct mode ends counting. The other keys send
their edges as before.

## Tilt: frame 65

Link `game tilt`, cap `tilt` (2026-12-08). A device takes each `tiltGen`
once (the bridge starts it at a random value per device and session). A
tilt that is not running, or one with the zero bit, takes the posture at
receipt as zero: the accelerometer's up direction, the right axis of the
logical right key in the accepted orientation made level, and forward =
up × right (out of the back of a device held upright, toward the top edge
of one lying flat). A right axis close to vertical takes the orientation of
the reading itself. Otherwise only the rate changes.

The device reads the accelerometer every 40 ms, smooths over 50 ms and
reports x = -asin(up · right) and y = -asin(up · forward) in units of
0.45°, held at ±100. It sends a change of at least 2 at most `tiltHz` times
a second and its tilt once a second while it stays; the first report after
zeroing is 0, 0. At most 12 devices have tilt at once.

**65 `QuizTilt`**, device in direct mode with tilt to the bridge, once per
report:

```
QuizHeader h            12   origin = the device's number
uint16 session           2
int8   x                 1   -100..100, to the right
int8   y                 1   -100..100, forward
                        16 bytes
```

The bridge keeps the newest report per device and writes all that came in
one `tilt` line per 50 ms.

**How a device picks what it shows.** Top to bottom, the first that
applies:

1. Direct mode: a `QuizDirect` lists the device and it does not play
   anonymously. It shows only the pixels of `QuizLeds` (dark until the
   first) with its beat and hold over it, sends every key edge,
   orientation change, beat press and counted presses as `QuizRaw`, takes
   no part in the round and sends no reports, no `QuizLive`. It leaves
   direct mode when a `QuizDirect` no longer lists it or none came for 5 s.
2. The Presenter-Buzzer shows its own display unless a look names it.
3. The change animation, a device locked by the round's hold (keys and
   column dark, the ring shows the turn), the name choice.
4. A scene look: while an idle round runs, the look with the newest `gen`
   that names the device. A round other than idle and a bridge restart end
   it.
5. The round's display rules: the layers of the device's state, if that
   state has any. An anonymous round with its resolution keeps the house
   style; before it, `$choice` is white and a bar of `$value` shows only
   while the player sets the value.
6. The house style of the round type.

Then the flash over the whole device (not during the change animation), the
status dot's gateway warning and hold lock over anything layers or the flash
drew, the orientation offer, the answer review and the admitted ring.

The device's state, the first that applies: `announced` (phase announced);
`right` or `wrong` (the race winner as rated; a closed choice with
`correct`, an own answer and not anonymous, compared by the answer key);
`turn` (the race device that answers now); `closed`; `chosen` (an own
answer, value or buzz; a counter with a confirm key once logged in);
`open`.

Drawing a layer: `off` darkens the zone, `fill` fills it, `pulse` fills it
between dimmed and bright once per second, `blink` fills it for the first
half of each second and leaves the layers below in the second. `bar` lights
the column from where it starts in reading direction: `level` of it, or
(value - min + 1) / (max - min + 1) of it for `$value` (the start value
before the first tap). `run` sends a head up the column once per second over
the layers below. `timer` shows the share left of the console's countdown,
or of the device's own answer time while it answers, on the column or as
ring places clockwise from the top (rev 1: corners from the upper right);
full without one. `$choice`
takes the direction colour of the own answer's key (no own answer: the layer
draws nothing), `$key` each key in its direction colour. Zone `keys` lights
the round's keys among up, right, down, left and enter, all five in a look;
`all` is the column, the ring, the dot and the keys. Keys follow the
orientation, the column fills in reading direction; direct mode uses the
device's own frame.

## Mapping of the v0 round types

| v0 | Input | Display rules (short) |
| --- | --- | --- |
| race | `once` Buzz | free: ring white, with a countdown the clock; chosen: ring white; confirmed: ring blue; turn: timer; winner: run, then green |
| choice | `pick` Up/Right/Down/Left/Enter = 1-5 | free: keys in their colours, Enter cycles through them (Farbkarussell); chosen: key pulse, Enter in its colour; confirmed: ring in key colour; right: run, green waves clockwise, own key green; wrong: 2 s orange red on the column, orange red wave counterclockwise, own key orange red, then the right key green; none: violet wave slowly counterclockwise, the right key green |
| scale | `counter` Up/Down, optional Enter | free: Up/Down white, the scale dark in each value's colour; value: its group at half brightness, marked or filled, optional gaps |
| scale rainbow | `counter` 1-21 | as scale, in the rainbow colours, marked |
| move | `log` directions | per press: key flash |
| votes (2026-12-19) | `spread` Up/Right/Down/Left, `max` = votes per player; each press adds a vote, Enter held takes back every vote. Preset only, no `QuizRules` | open: own votes in the column in the answer colours, free votes faint white, keys faint while votes are free, Enter cycles while votes are free, then white; closed: ring warm white, column dimmed |

## Order of the pull requests

1. This document.
2. Board zones: LED indices of the Buzzerboard into the board profile, the
   game module asks for zones. No behaviour change.
3. Input rules: `InputRule` in `src/game/`, `Participant` runs the v0 round
   types through it. No protocol change.
4. LED effects and display rules: `GameRender` draws from rules, v0 types as
   presets. No protocol change.
5. `QuizRules` frame and link command `game rules`: the console sends rules.
6. Sound rules, display fields on the hub.

Each step keeps the v0 behaviour on the devices and the console.
