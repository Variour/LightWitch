---
title: Direct mode
description: Buzzers as free LED panels with raw keys, orientation, tilt, a beat, a hold and counting, for game logic of your own.
audience: developer
nav_order: 10
---

# Direct mode

In direct mode a buzzer leaves rounds and scenes: it shows only the pixels
your program sends and reports every key edge and every change of its
orientation. On request it also keeps a beat and shows how long a key is
held, timed on the buzzer itself, reports how far it is tilted, and counts
quick presses of its buzz key itself. Use it for devices with a special role,
such as a showcase device, or for a game of your own on up to 60 buzzers.

One command, [`direct.set`](commands.md#directset), takes players into
direct mode and out of it and sets what their buzzers do by themselves;
[`show`](commands.md#show) with `pixels` draws their picture. Gateway and
buzzer firmware of this release take all of it, and the
[simulator](simulator.md) has it; older firmware answers `unsupported`.

## Starting and ending

```json
{"cmd": "direct.set", "args": {"players": [3, 7], "on": true}}
```

- `direct.set` with `on` true: 1-60 players, at most 60 in direct mode at
  once, in one gateway line for all of them. Each plays visibly
  (`"named": true`) or is the lead device. Reply `{players, layout}`:
  everybody in direct mode and the LED layout below, plus `failed`
  `[{player, code}]` for players the gateway refused.
- From then on these buzzers take no part in rounds and scenes: their round
  input is ignored and they count as not answered. Until the first
  picture they are dark.
- `direct.set` with `on` false: back to the running round or scene;
  without `players` everybody. Reply `{players, layout}`: who is still in
  direct mode.
- The end of the session ends direct mode, and so does the controlling
  client when it disconnects. When the gateway links again
  (after a restart, or a new USB connection), the bridge sends direct mode
  and each player's last picture once more.
- [`show`](commands.md#show) with `flash` flashes buzzers in direct mode
  over their picture, at most one flash every 333 ms.
- [`player.changed`](events.md#playerchanged) with `direct` true or false
  comes for each player that goes in or out;
  [`state.get`](commands.md#stateget) has `direct`.

## LED layout

The reply's `layout`:
`{"column": 21, "ring": 8, "dot": 1, "keys": ["up", "right", "down", "left", "center"]}`.
Positions are as the board is built, held upright (USB-C at the top), and
do not turn with the orientation. The layout is the same on every board:
the column has 21 places and the ring 8. Each board shows them on its own
LEDs: Buzzerboard rev 2 has one LED per place; rev 1 spreads the 21 places
over its 24 column LEDs and shows two ring places on each of its 4 corners
(their mean).

| Zone | Index |
|---|---|
| `column` | 0 at the bottom up to 20 at the top |
| `ring` | the places around the buzz key, 45° apart: 0 at the top, then clockwise, 2 right, 4 at the bottom, 6 left. Rev 1: 0 and 1 upper right, 2 and 3 lower right, 4 and 5 lower left, 6 and 7 upper left |
| `dot` | the status dot |
| `keys` | the LEDs of `up`, `right`, `down`, `left`, `center` |

## LEDs (`show` with `pixels`)

```json
{"cmd": "show", "args": {"player": 3, "pixels": {"fill": "#000000",
  "column": ["red", "orange", "yellow"], "ring": "blue", "dot": "white", "keys": {"center": "green"}}}}
```

- Each update is the whole picture: `fill` first, then the zones over it;
  LEDs it does not name are dark.
- `fill`, `dot`: a colour. `column`, `ring`: a colour for the whole zone, or
  a list from index 0 (up to 21 and 8 colours). `keys`: key to colour.
- Colours: the palette names and direction colours of
  [Scenes](scenes.md#display-sceneshow), or `#rrggbb`.
- The bridge sends at most 20 updates per second per player. An update that
  comes faster replaces the one still waiting, so the latest picture always
  arrives. Reply `{}`.
- Let nothing blink faster than three times a second, as the buzzers' own
  display keeps it.

## Beat

For games that run in time: the buzzer fills its column over each period
and rates every press against the moment the column is full (the full
moment). The buzzer draws and measures with its own clock, so the rating
holds to a few milliseconds even at three presses per second; only the
period and each result go over the radio.

```json
{"cmd": "direct.set", "args": {"players": [3], "beat": {"period": 500, "color": "cyan",
  "perfect": 40, "good": 100, "keys": ["buzz"], "restart": true}}}
```

`beat` takes:

| Field | Meaning |
|---|---|
| `period` | ms from full moment to full moment, 333-2000; `null` ends the beat |
| `color` | colour of the column while it fills |
| `perfect`, `good` | half the width of the window in ms around the full moment: a press at most `perfect` away rates `perfect`, at most `good` away `good`, else `miss`; 1 ≤ `perfect` ≤ `good` ≤ half the period |
| `keys` | the keys that count, default `["buzz"]`; any key of the board; `l1`, `l2`, `r1`, `r2` for players whose [`caps`](events.md#playerjoined) list `side` |
| `restart` | `true`: the beat starts anew now, its first full moment one period later (for a new task). Without it the column filling now keeps its period and the new one starts at the next full moment, so the beat never jumps. A beat that does not run yet always starts now |
| `fill` | `"up"` (default): the column fills from the bottom; `"center"`: from both ends to the middle, for a buzzer held sideways |
| `base` | 0-100, default 0: percent of the column that stays lit; each period fills from there to full. Show the player's power with it, for example with a brighter `color` |

`beat` null ends the beat. Send the whole object each time; the newest
wins. One `direct.set` can give the same beat to many players.

What the buzzer shows, over its picture:

- The column fills over each period in `color`, from `base` to full: from
  the bottom, or with `"center"` from both ends to the middle. The buzzer
  keeps `base` in steps of 1/31 of the column.
- The target lights white: with `"up"` the ring's places at the top (7, 0
  and 1), with `"center"` the middle of the column until the fill reaches
  it; the ring then keeps the picture.
- After each rated press the ring shows the rating for 220 ms: green
  (`perfect`), yellow (`good`), the orange red of a wrong answer (`miss`,
  `double`).
- The rest of the picture stays. Nothing blinks faster than three times a
  second; the fastest beat, 333 ms, is that limit.

Rating: every press belongs to the nearer full moment. The first press of
a key of `keys` that belongs to a full moment rates by its distance; every
further one is `double`. Each rated press comes as [`input`](events.md#input) with type `beat`
`{player, key, offset, period, rating, n}` (`offset` negative = early, `n`
counts the full moments since the beat started). The key edges come as
type `key` as well. A full moment without a press sends nothing.

Rules of tempo, such as faster after `perfect` and slower after `miss`,
belong in your game: send the new period after each rated press.

## Hold

```json
{"cmd": "direct.set", "args": {"players": [3], "hold": {"key": "center", "ms": 1000}}}
```

While `key` is held, the column fills over `ms` (200-5000) in `color`
(default `white`, the buzzers' own way of showing a hold); once full it
flashes white for 0.3 s. Let go earlier and it goes out at once. The hold
covers the beat while it shows. It only shows the hold: your game times it
from the key edges (type `key`) with the same `ms`. One hold per player; a
new `hold` replaces it, `hold` null ends it. A trigger key (`l1`, `l2`,
`r1`, `r2`) needs `side` in the player's `caps`, as for the beat.

## Tilt

For steering and aiming by leaning the buzzer. The buzzer takes the posture
it is in when the tilt starts as zero and reports how far it leans from it.

```json
{"cmd": "direct.set", "args": {"players": [3], "tilt": {"hz": 20}}}
```

| Field of `tilt` | Meaning |
|---|---|
| `hz` | reports per second at most, 5-20 |
| `zero` | `true`: the posture now becomes zero again, the tilt goes on |

`tilt` null ends it. Tilt goes to players whose `caps` list `tilt`. At
most 12 players have tilt at once (error `busy`). A new `hz` while the
tilt runs keeps the zero.

Each report comes as [`input`](events.md#input) with type `tilt` `{player, x, y}`:
`x` how far the buzzer leans to the right, `y` how far its far edge leans
forward, away from the player, each -100 to 100 for 45° either way, held at
±100 beyond. Right and forward are as the player sees the buzzer in the
orientation it had at zeroing, like the keys: a buzzer held upright, held
sideways or lying flat. The first report after the start or `zero` is
`x: 0, y: 0`; after that the buzzer reports a change of at least 2, at most
`hz` times a second, and once a second while it is held still.

The buzzer measures the tilt with its accelerometer: shaking it moves the
values as well. Switching the tilt on and off by a key is up to your game:
the key edges come as type `key`.

## Counting

For games where many players hammer the buzz key at once: the buzzer
counts the presses itself and sends their number twice a second, instead
of a radio frame for every key edge.

```json
{"cmd": "direct.set", "args": {"players": [3, 7], "count": true}}
```

`count` `true` turns counting on, `false` ends it. It needs the gateway
feature `count`. One `direct.set` can take players into direct mode and
turn counting on at once.

- The first press of the buzz key goes out at once, as type `key` with
  `edge` `down` and then `up`, as without counting.
- The buzzer counts every further press. About every 500 ms it sends their
  number as [`input`](events.md#input) with type `count`
  `{player, key, n}` (`key` is `buzz`). Count each as one press.
- Once 500 ms pass without a press, the next press is a first press again
  and goes out at once.
- A press it counts sends no key edges and no beat rating; its release
  sends nothing either, also when it is held long.
- `count` `false` sends the presses still counted at once. Leaving direct
  mode ends counting.
- The other keys send their edges as before, so players walk with the
  cross and hammer the buzz key.

Presses add up in steps of up to 500 ms: show the effect of each press
when its `count` comes, not as a reaction to the moment of the press.

## Keys and orientation

- [`input`](events.md#input) with type `key` `{player, key, edge}` for
  every key edge: `edge` is `down` or `up`, `key` the key as built on the
  board (`buzz`, `up`, `right`, `down`, `left`, `center`, and the trigger
  keys `l1`, `l2`, `r1`, `r2` of boards that have them), not turned with
  the orientation.
- [`player.changed`](events.md#playerchanged) `{number, orientation}`
  whenever the buzzer takes a new orientation (held steady for 2 s):
  `upright`, `sideways`, `sideways-left`, `flat`.

## Radio load

The beat and the hold run on the buzzer, so a game sends little while
players play: a new beat per rated press at most, and a picture when it
changes, not as an animation. Every key edge and every rated press is a
radio frame from the buzzer: sent once where the radio confirms it to the
next buzzer on the way, else three times. A buzzer
with tilt sends up to `hz` small frames a second, once each; switch the
tilt off for players who do not steer. With [counting](#counting) a player
who hammers the buzz key sends about two frames a second instead of one
per key edge: turn it on where many players press quickly at once. How many
players can press in time at once depends on the room; measure it with
the real number of buzzers before an event.

## Leaving the session

A player leaves the session by holding the buzz key and the centre key
together for 3 s, in direct mode too. A game that asks for a long hold of
one of the two keys (such as a `hold` on `center`) stays clear of it
as long as the other key is not held at the same time.

## Anonymity

Only players who play visibly and the lead device take part. A player who
plays anonymously gets the error `anonymous` and stays in the game as
before; a player in direct mode who switches to anonymous leaves direct
mode. No event of direct mode names a player who plays anonymously (see
[Anonymity](anonymity.md)).

## In the simulator

`sim.key {player, key, edge}` sends one key edge, so a key stays held until
its `up`; without `edge` it sends the key down and, 80 ms later, up. A
virtual buzzer with counting on counts its presses as the firmware does.
`sim.pose {player, orientation}` turns a virtual buzzer, `sim.pose
{player, x, y}` leans it (-100 to 100, as in the input `tilt`); with tilt
on it reports that against its posture at zeroing, by the same rules as
the firmware. `sim.list` shows each buzzer's pixels
under `look`, the beat and the hold drawn in. The playground's virtual buzzers hold their keys while the pointer
is down.
