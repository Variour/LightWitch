---
title: Events
nav_order: 5
---

# Events

Every client gets every event after its `hello`:
`{"ev": "<name>", "t": <ms since the bridge started>, "data": {…}}`.

Fields that are unknown stay `null`. Inputs of anonymous players carry the
number and `"hidden": true` (mode `hidden`, level 2), or `"anonymous": true`
and a pseudonym as `player` (mode `secret`, level 3), see
[Anonymity](anonymity.md).

## Bridge and session

### `bridge.status`

The gateway connection changed: `{connected, simulated, port, firmware, detail}`.
`detail` is a human-readable line such as "connected to /dev/cu.usbmodem1101".
`features` lists what the gateway firmware offers beyond the rounds of v1
(see [`state.get`](commands.md#stateget)).

### `control.changed`

`{client}`: the name of the controlling client, or null.

### `session.state`

`{active, login, channel, anonymity, ask}` whenever one of them changes.
`anonymity`: `hidden` or `secret`, null without a session. `ask`: true
while the players are asked to choose name or anonymous
([`session.ask`](commands.md#sessionask)).

## Players

### `player.joined`

A buzzer was admitted: `{number, named, chosen, lead, battery, charging, rssi, orientation, firmware}`.

| Field | Meaning |
|---|---|
| `number` | 1-999 |
| `named` | true: plays visibly (level 1); false: anonymously (level 2 or 3, after the anonymity mode) |
| `chosen` | true: the player chose (name or anonymous); false: no choice, plays visibly |
| `lead` | true for the lead (teacher) device |
| `battery` | percent, or null |
| `charging` | boolean |
| `rssi` | signal at the gateway in dBm |
| `orientation` | `upright`, `sideways`, `sideways-left`, `flat`, or null |
| `firmware` | build id |

### `player.changed`

`{number, …}` with the fields that changed, e.g. `{"number": 4, "named": true}`.
In the mode `hidden`, `"named": true` lifts the hiding of all that player's
answers of the session, and `"named": false` hides them again.

### `player.left`

`{number}`: released, or the session ended.

### `player.live`

During login with no round running: what a player does with the buzzer
right now, for a "try your buzzer" screen. `{number, keys, orientation, held}`:
`keys` lists the keys held down, `orientation` the key mapping in use,
`held` the orientation the buzzer is held in (null for none).

## Rounds

### `round.state`

The round started or changed:

| Field | Meaning |
|---|---|
| `round` | round id |
| `preset` | as in `round.start` |
| `phase` | `announced`, `open`, `closed`, or `ended` (the next round started, or the session ended) |
| `anonymous` | true for an anonymous round |
| `answers` | answer keys of a `choice` or `buzz` round, e.g. `["up","right","down","left"]` |
| `scale` | `{min, max, red, green, rainbow, via}` for a scale |
| `players` | number of players (without the lead device) |
| `correct` | the revealed answer, if any |
| `winner`, `verdict`, `answering` | `buzz` rounds |
| `meta` | as given to `round.start` |
| `adopted` | true for a round the bridge found running on the gateway after a restart |
| `scene` | a `scene` round: the scene as given to `round.start` ([Scenes](scenes.md)); `answers` is null, a scene with `buzz` has `winner`, `verdict` and `answering` |

### `round.tally`

The counts of a `choice` or `scale` round, whenever they change:

| Field | Meaning |
|---|---|
| `round` | round id |
| `answered` | players with an answer |
| `players` | players in the session (without the lead device) |
| `counts` | answer (1-5) or scale value to the number of players holding it |
| `complete` | true once the round is closed: `counts` then includes the anonymous answers |
| `anonymous` | null, or `{scope, answered}`: `scope` is `round` (anonymous round) or `players` (players who play anonymously, hidden or secret); `answered` how many of them answered |

While the round is open, `counts` holds only the answers of visible players;
anonymous answers count in `answered` only. Late answers do not count.

## Inputs

All inputs carry `round`, `player`, and, where it applies, `ms` (the moment
of the press in ms since the round opened, measured on the buzzer) and
`late` (the press came after the round closed or the answer time ran out).

### `input.choice`

`{round, player, answer, key, ms, late}` (plus `hidden`): a player answered a `choice`
(answer 1-5, `key` its position) or changed the answer.

### `input.release`

`{round, player}` (plus `hidden`): the player took the answer back with the center key.

### `input.value`

`{round, player, value, ms, late}` (plus `hidden`): a player's value in a `scale`.

### `input.buzz`

`{round, player, rank, ms, late}` (plus `hidden` or `anonymous`): a player pressed in a
`buzz` round. `rank` is the order of arrival at the gateway; `ms` decides
who was first.

### `input.answer`

`{round, player, answer, key, ms, late}` (plus `hidden` or `anonymous`): the answering
player's answer in a `buzz` round with `answers`.

### `input.hold`

`{round, player, state, rank, ms, late}` (plus `hidden` or `anonymous`): a `letgo` round.
`state` is `holding`, `released` (let go after the start, at `ms`) or `out`
(let go before the start).

### `input.key`

`{round, player, key, orientation}` (plus `hidden`, or `anonymous` and then without
`orientation`): one key press in a `move` round, in order per player. `key`
is as the player sees it (after the orientation).

### `input.action`

`{player, key, hold}`: a key of the lead device. `hold` is true for a key
held for 0.8 s. Suggested meaning: right next, left back, buzz closes the
open round, a direction held in a closed `choice` reveals that answer.

In a scene round with `action` keys ([Scenes](scenes.md#inputs-sceneinputs)):
`{round, player, name, key}` (plus `hidden`, or `anonymous` with a
pseudonym as `player`) for every press of a bound key, in order per player.
`name` is the binding's name; `round` tells it apart from a key of the lead
device.

## Scenes and direct mode

### `scene.state`

`{players, show}` after `scene.set` and `scene.clear`, and with
`"players": "all", "show": null` when a round ends every look:
`players` is `"all"` or the list of numbers, `show` the layers as given or
null. See [Scenes](scenes.md#look-between-rounds-sceneset-sceneclear).

### `direct.state`

`{players}`: the numbers of the players in direct mode, on every change
([Direct mode](direct.md)).

### `input.raw`

`{player, key, edge}`: a key of a player in direct mode went `down` or
`up`. `key` is the key as built on the board, not turned with the
orientation.

### `input.beat`

`{player, key, offset, period, rating, n}`: a player in direct mode pressed
a key of its [beat](direct.md#beat-directbeat), rated by the buzzer.
`offset`: ms from the full moment the press belongs to, negative = early.
`period`: the period that ended in that full moment. `rating`: `perfect`,
`good`, `miss`, or `double` for every further press in the same window.
`n`: that full moment, counted from 1 since the beat (re)started. The key
edge comes as [`input.raw`](#inputraw) as well.

### `input.sensor`

`{player, orientation}`: a player in direct mode holds the buzzer in a new
orientation (`upright`, `sideways`, `sideways-left`, `flat`).
