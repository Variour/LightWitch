---
title: Scenes
description: Rounds with their own key bindings and display rules, the look of buzzers between rounds, and flashes.
audience: developer
nav_order: 9
---

# Scenes

A scene says what each key does in a round (`inputs`) and what each buzzer
shows in each of its states (`show`). Between rounds,
[`show`](commands.md#show) with `layers` gives buzzers a look of their own,
and with `flash` flashes them.

## What runs where

| Part | Gateway and buzzer firmware |
|---|---|
| Scene inputs: `round.start` with `"preset": "scene"` and no `show` | every firmware of API v1 |
| `show` in a scene round, the command [`show`](#look-between-rounds-show-with-layers) with `layers` or [`flash`](#flash-show-with-flash) | every firmware of API v1, and the [simulator](simulator.md) |

## A scene round

```json
{"cmd": "round.start", "args": {"preset": "scene", "scene": {
  "inputs": {"left": {"do": "choose"}, "right": {"do": "choose"}, "center": {"do": "release"}},
  "show": {
    "open":   [{"zone": "keys", "pattern": "fill", "color": "$key"}],
    "chosen": [{"zone": "ring", "pattern": "fill", "color": "$choice"}],
    "right":  [{"zone": "all", "pattern": "blink", "color": "green"}],
    "wrong":  [{"zone": "column", "pattern": "fill", "color": "red"}]
  }}}}
```

| Argument | Meaning |
|---|---|
| `scene` | `{inputs, show, value}`: the key bindings, the display rules (optional), the range of `adjust` |
| `anonymous` | boolean, for scenes with `choose`, `adjust` or `action` (see [Anonymity](anonymity.md)) |
| `firstOnly` | boolean: the first answer stays; not with `action` or `release` |
| `announce`, `startInMs`, `hold`, `meta` | as for every round ([`round.start`](commands.md#roundstart)) |

## Inputs (`scene.inputs`)

`inputs` maps keys (`buzz`, `up`, `right`, `down`, `left`, `center`) to a
binding `{do, …}`:

| `do` | Extra | Keys | Event |
|---|---|---|---|
| `choose` | | `up`, `right`, `down`, `left`, `center` | [`input`](events.md#input) `choice` `{round, player, answer, key}`, `answer` = the key's answer slot (up 1, right 2, down 3, left 4, center 5) |
| `release` | | `center`, with `choose` | `input` `release` |
| `buzz` | | `buzz`, alone | `input` `buzz` with `rank` |
| `adjust` | `by`: 1 or -1 | two keys, one with 1 and one with -1 | `input` `value` `{round, player, value}` |
| `confirm` | | one key, with `adjust` | `input` `value`, `release` |
| `action` | `name`: 1-24 characters of `a-z`, `0-9`, `_`, `-` | any | `input` `action` `{round, player, name, key}` |
| `none` | | any | none: the key is off, as when left out |

A scene round takes one kind of input:

| Kind | Bindings | Works like the preset | Commands of the round |
|---|---|---|---|
| choose | `choose`, optionally `release` | `choice` | [`round.set`](commands.md#roundset) `reveal`, `countdown`; counts in [`round.tally`](events.md#roundtally) |
| buzz | `buzz` | `buzz` | `round.set` `answering`, `winner` |
| adjust | two `adjust`, optionally `confirm` | `scale` | `round.set` `countdown`; counts in `round.tally` |
| action | `action` on any keys | `move` | |

- **choose**: each key gives its answer slot, as in a `choice` round.
  Without `release` the last key pressed counts. With `release` the first
  answer stays until the player presses center, then every key is free
  again. `round.set` `reveal` takes an answer of the scene (its slot) or
  its key name, such as `"right"`.
- **buzz**: as the preset `buzz`, with `answering` and `winner` of
  `round.set`.
- **adjust**: needs `scene.value`, `{min, max, start}`: `min` 0-98, `max`
  above it and at most 99, at most 41 values, `start` within them. The first
  tap sets `start` plus or minus one, or without `start` the middle (Down
  the lower, Up the upper middle). Holding the key steps on. With `confirm`
  the value counts once the player presses the confirm key; with `center` as
  the confirm key a second press takes it back.
- **action**: every press of a bound key is one `input` of type `action`,
  in order per player. The buzzer shows the state `chosen` for 0.6 s after
  each press, so a scene confirms every press on the buzzer itself.
- `anonymous` works with choose and adjust; then the round counts only in
  sums, as an anonymous `choice` or `scale`. With action every player but
  the lead device presses under a pseudonym, new in every round, as in an
  anonymous `move`.

Example: players mark moments of a video with the big button. The ring
glows faintly while the round is open and lights white for 0.6 s after each
press:

```json
{"cmd": "round.start", "args": {"preset": "scene", "scene": {
  "inputs": {"buzz": {"do": "action", "name": "moment"}},
  "show": {
    "open":   [{"zone": "ring", "pattern": "fill", "color": "#333333"}],
    "chosen": [{"zone": "ring", "pattern": "fill", "color": "white"}],
    "closed": []
  }}}}
```

## Display (`scene.show`)

`show` maps a buzzer's state to its layers. A state the scene leaves out
shows the buzzer's own display for the kind of round (the house style).

| State | The buzzer |
|---|---|
| `announced` | the round is announced |
| `open` | the round is open, no own input yet |
| `chosen` | its own input is in: a choice, a value or a buzz; in an action scene for 0.6 s after each own press |
| `closed` | the round is closed |
| `right`, `wrong` | after `reveal`: its own choice is right or wrong; buzz: it is the winner, after `winner` with that verdict |
| `turn` | it answers now (`answering`) |

The first state in this order applies: `announced`, `right` or `wrong`,
`turn`, `closed`, `chosen`, `open`. An anonymous round shows the house style
after `reveal`; before it, `$choice` is white and a `bar` with `$value`
shows only while the player sets the value. The firmware's own signals stay on top of every
layer: the orientation offer, the warning and lock on the status dot, and
the choice between name and anonymous.

A layer is `{zone, pattern, color, level}`; a state has 0-4 layers, drawn
bottom to top over a dark buzzer (`[]` keeps it dark in that state).

| Field | Values |
|---|---|
| `zone` | `all`, `column` (21 places from the bottom; rev 1 spreads them over its 24 LEDs), `ring` (8 places around the buzz key, clockwise from the top; rev 1 shows two on each of its 4 corners), `dot` (status dot), `keys` (the LEDs of the keys bound in `inputs`); `all` is column, ring, dot and keys together |
| `pattern` | `off` (dark, without `color`), `fill`, `pulse` (between 20 % and full, once per second), `blink` (1 Hz; its dark half shows the layers below), `bar` (column only, with `level`), `run` (a head runs up the column once per second), `timer` (column or ring: runs down over the `countdown` of [`round.set`](commands.md#roundset), in state `turn` over the player's answer time of `answering`; full without one) |
| `color` | a palette name, a direction colour, `#rrggbb`, or a token below |
| `level` | `bar` only: 0-1, or `"$value"` (adjust: (value − min + 1) / (max − min + 1) of the column for the player's own value, before the first tap the start value) |

| Colour | RGB |
|---|---|
| `white` | `#ffffff` |
| `red` | `#ff0000` |
| `green` | `#00ff00` |
| `yellow` | `#ffaa00` |
| `blue` | `#0000ff` |
| `magenta` | `#ff00ff` |
| `cyan` | `#00ffff` |
| `orange` | `#ff4600` |
| `answer.up` | `#00ff00` |
| `answer.right` | `#0028ff` |
| `answer.down` | `#ff0000` |
| `answer.left` | `#ffaa00` |
| `answer.center` | `#ff2896` |

| Token | Meaning |
|---|---|
| `$choice` | choose scenes, in `chosen`, `closed`, `right` and `wrong`: the direction colour of the key the player chose (dark without a choice, white in an anonymous round) |
| `$key` | zone `keys`: each lit key in its direction colour |

- The round goes to the gateway in one line of at most 2048 bytes: four
  layers in every state fit; `round.start` names the size of a scene that
  needs more.

## Round events

- [`round.state`](events.md#roundstate) of a scene round has
  `"preset": "scene"`, `scene` (as given to `round.start`) and
  `"answers": null`; a scene with `buzz` also has `winner`, `verdict` and
  `answering`.
- The inputs come as the `input` events of the table above, with `hidden`
  or `anonymous` as in every round (see [Anonymity](anonymity.md)).

## Look between rounds (`show` with `layers`)

```json
{"cmd": "show", "args": {"target": {"players": [3, 7]},
  "layers": [{"zone": "column", "pattern": "bar", "color": "cyan", "level": 0.5}]}}
```

- `show {target, layers}`: the targeted buzzers show these 0-4 layers
  until `layers` null or the next `round.start` with a preset other than
  `pause`. Send it while no round runs (after a `pause`). The tokens do
  not apply; zone `keys` lights all five key LEDs; `[]` keeps the buzzers
  dark. Use it for standings, team colours or a waiting loop.
- Up to 8 different looks stand at once (more answer `busy`); give players
  with the same look one `show`.
- `show {target, layers: null}`: back to rest.
- `target`: `"all"` (the default: every player of the session but the lead
  device, also players who join later) or `{"players": [numbers]}` with up
  to 60 players, where the lead device may be listed.
- When the gateway links again (after a restart, or a new USB connection),
  the bridge sends the looks that stand once more.
- Both reply `{players, layers}` and send the same as
  [`show.state`](events.md#showstate): `players` is the list or `"all"`,
  `layers` the layers or null. A new round sends `show.state` with
  `"players": "all", "layers": null`.

## Flash (`show` with `flash`)

`{"cmd": "show", "args": {"target": "all", "flash": {"color": "yellow", "ms": 300}}}`

A short flash of the whole buzzer over whatever it shows, in rounds and in
[direct mode](direct.md) too. A buzzer starts at most one flash every third
of a second and leaves out one that comes sooner. `color` default `white`;
`ms` 100-2000, default 300. `target` as for `layers`. Reply `{}`.
