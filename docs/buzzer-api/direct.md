---
title: Direct mode
description: Single buzzers as free LED panels with raw keys and orientation, for game logic of your own.
audience: developer
nav_order: 10
---

# Direct mode

In direct mode a buzzer leaves rounds and scenes: it shows only the pixels
your program sends and reports every key edge and every change of its
orientation. Use it for a few devices with a special role, such as a
showcase device or a game that needs every pixel.

Direct mode needs gateway and buzzer firmware that lists `"direct"` in
`gateway.features` ([`state.get`](commands.md#stateget)); it is built in
this release, and the [simulator](simulator.md) has it.

## Starting and ending

```json
{"cmd": "direct.begin", "args": {"players": [3, 7]}}
```

- `direct.begin {players}`: 1-10 players, at most 10 in direct mode at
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
- [`effect.play`](scenes.md#flash-effectplay) leaves buzzers in direct mode
  out.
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

## Keys and orientation

- [`input.raw`](events.md#inputraw) `{player, key, edge}` for every key
  edge: `edge` is `down` or `up`, `key` the key as built on the board
  (`buzz`, `up`, `right`, `down`, `left`, `center`, and the trigger keys
  `l1`, `l2`, `r1`, `r2` of boards that have them), not turned with the
  orientation.
- [`input.sensor`](events.md#inputsensor) `{player, orientation}` whenever
  the buzzer takes a new orientation (held steady for 2 s): `upright`,
  `sideways`, `sideways-left`, `flat`.

## Anonymity

Only players who play visibly and the lead device take part. A player who
plays anonymously gets the error `anonymous` and stays in the game as
before; a player in direct mode who switches to anonymous leaves direct
mode. No event of direct mode names a player who plays anonymously (see
[Anonymity](anonymity.md)).

## In the simulator

`sim.press` on a buzzer in direct mode sends the key down and, 80 ms later,
up. `sim.orient {player, orientation}` turns a virtual buzzer. `sim.list`
shows each buzzer's pixels under `look`.
