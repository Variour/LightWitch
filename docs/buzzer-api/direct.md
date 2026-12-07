---
title: Direct mode
description: Buzzers as free LED panels with raw keys, orientation, a beat and a hold, for game logic of your own.
audience: developer
nav_order: 10
---

# Direct mode

In direct mode a buzzer leaves rounds and scenes: it shows only the pixels
your program sends and reports every key edge and every change of its
orientation. On request it also keeps a beat and shows how long a key is
held, timed on the buzzer itself. Use it for devices with a special role,
such as a showcase device, or for a game of your own on up to 60 buzzers.

Direct mode needs gateway and buzzer firmware that lists `"direct"` in
`gateway.features` ([`state.get`](commands.md#stateget)); the beat and the
hold need `"beat"`. Both are built in this release, and the
[simulator](simulator.md) has them.

## Starting and ending

```json
{"cmd": "direct.begin", "args": {"players": [3, 7]}}
```

- `direct.begin {players}`: 1-60 players, at most 60 in direct mode at
  once. Each plays visibly (`"named": true`) or is the lead device. Reply
  `{players, layout}`: everybody in direct mode and the LED layout below.
- From then on these buzzers take no part in rounds and scenes: their round
  input is ignored and they count as not answered. Until the first
  `direct.leds` they are dark.
- `direct.end {players}`: back to the running round or scene; without
  `players` everybody. Reply `{players}`: who is still in direct mode.
- The end of the session ends direct mode. When the gateway links again
  (after a restart, or a new USB connection), the bridge sends direct mode
  and each player's last picture once more.
- [`effect.play`](scenes.md#flash-effectplay) flashes buzzers in direct
  mode over their picture, at most one flash every 333 ms.
- [`direct.state`](events.md#directstate) `{players}` comes on every change;
  [`state.get`](commands.md#stateget) has `direct`.

## LED layout

The reply's `layout`:
`{"column": 24, "ring": 4, "dot": 1, "keys": ["up", "right", "down", "left", "center"]}`.
Positions are as the board is built, held upright (USB-C at the top), and
do not turn with the orientation:

| Zone | Index |
|---|---|
| `column` | 0 at the bottom up to 23 at the top |
| `ring` | the corners around the buzz key: 0 lower left, 1 upper left, 2 upper right, 3 lower right |
| `dot` | the status dot |
| `keys` | the LEDs of `up`, `right`, `down`, `left`, `center` |

## Pixels (`direct.leds`)

```json
{"cmd": "direct.leds", "args": {"player": 3, "fill": "#000000",
  "column": ["red", "orange", "yellow"], "ring": "blue", "dot": "white", "keys": {"center": "green"}}}
```

- Each update is the whole picture: `fill` first, then the zones over it;
  LEDs it does not name are dark.
- `fill`, `dot`: a colour. `column`, `ring`: a colour for the whole zone, or
  a list from index 0 (up to 24 and 4 colours). `keys`: key to colour.
- Colours: the palette names and direction colours of
  [Scenes](scenes.md#display-sceneshow), or `#rrggbb`.
- The bridge sends at most 20 updates per second per player. An update that
  comes faster replaces the one still waiting, so the latest picture always
  arrives. Reply `{}`.
- Let nothing blink faster than three times a second, as the buzzers' own
  display keeps it.

## Beat (`direct.beat`)

For games that run in time: the buzzer fills its column over each period
and rates every press against the moment the column is full (the full
moment). The buzzer draws and measures with its own clock, so the rating
holds to a few milliseconds even at three presses per second; only the
period and each result go over the radio.

```json
{"cmd": "direct.beat", "args": {"player": 3, "period": 500, "color": "cyan",
  "perfect": 40, "good": 100, "keys": ["buzz"], "restart": true}}
```

| Field | Meaning |
|---|---|
| `period` | ms from full moment to full moment, 333-2000; `null` ends the beat |
| `color` | colour of the column while it fills |
| `perfect`, `good` | half the width of the window in ms around the full moment: a press at most `perfect` away rates `perfect`, at most `good` away `good`, else `miss`; 1 ≤ `perfect` ≤ `good` ≤ half the period |
| `keys` | the keys that count, default `["buzz"]`; any key of the board, also `l1`, `l2`, `r1`, `r2` |
| `restart` | `true`: the beat starts anew now, its first full moment one period later (for a new task). Without it the column filling now keeps its period and the new one starts at the next full moment, so the beat never jumps. A beat that does not run yet always starts now |

Reply `{}`. Send the whole object each time; the newest wins.

What the buzzer shows, over the picture of `direct.leds`:

- The column fills from the bottom over each period in `color`.
- At each full moment the ring shows white for 90 ms.
- After each rated press the ring shows the rating for 220 ms: green
  (`perfect`), yellow (`good`), the orange red of a wrong answer (`miss`,
  `double`).
- The rest of the picture stays. Nothing blinks faster than three times a
  second; the fastest beat, 333 ms, is that limit.

Rating: every press belongs to the nearer full moment. The first press of
a key of `keys` that belongs to a full moment rates by its distance; every
further one is `double`. Each rated press comes as
[`input.beat`](events.md#inputbeat) `{player, key, offset, period, rating, n}`
(`offset` negative = early, `n` counts the full moments since the beat
started). The key edges come as `input.raw` as well. A full moment without
a press sends nothing.

Rules of tempo, such as faster after `perfect` and slower after `miss`,
belong in your game: send the new period after each `input.beat`.

## Hold (`direct.hold`)

```json
{"cmd": "direct.hold", "args": {"player": 3, "key": "center", "ms": 1000}}
```

While `key` is held, the column fills over `ms` (200-5000) in `color`
(default `white`, the buzzers' own way of showing a hold); once full it
flashes white for 0.3 s. Let go earlier and it goes out at once. The hold
covers the beat while it shows. It only shows the hold: your game times it
from the `input.raw` edges with the same `ms`. One hold per player; a new
`direct.hold` replaces it, `ms` null ends it. Reply `{}`.

## Keys and orientation

- [`input.raw`](events.md#inputraw) `{player, key, edge}` for every key
  edge: `edge` is `down` or `up`, `key` the key as built on the board
  (`buzz`, `up`, `right`, `down`, `left`, `center`, and the trigger keys
  `l1`, `l2`, `r1`, `r2` of boards that have them), not turned with the
  orientation.
- [`input.sensor`](events.md#inputsensor) `{player, orientation}` whenever
  the buzzer takes a new orientation (held steady for 2 s): `upright`,
  `sideways`, `sideways-left`, `flat`.

## Radio load

The beat and the hold run on the buzzer, so a game sends little while
players play: a `direct.beat` per rated press at most, and `direct.leds`
when the picture changes, not as an animation. Every key edge and every
rated press is a radio frame from the buzzer, sent three times. How many
players can press in time at once depends on the room; measure it with
the real number of buzzers before an event.

## Leaving the session

A player leaves the session by holding the buzz key and the centre key
together for 3 s, in direct mode too. A game that asks for a long hold of
one of the two keys (such as `direct.hold` on `center`) stays clear of it
as long as the other key is not held at the same time.

## Anonymity

Only players who play visibly and the lead device take part. A player who
plays anonymously gets the error `anonymous` and stays in the game as
before; a player in direct mode who switches to anonymous leaves direct
mode. No event of direct mode names a player who plays anonymously (see
[Anonymity](anonymity.md)).

## In the simulator

`sim.key {player, key, edge}` sends one key edge, so a key stays held until
its `up`; `sim.press` on a buzzer in direct mode sends the key down and,
80 ms later, up. `sim.orient {player, orientation}` turns a virtual buzzer.
`sim.list` shows each buzzer's pixels under `look`, the beat and the hold
drawn in. The playground's virtual buzzers hold their keys while the pointer
is down.
