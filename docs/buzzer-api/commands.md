---
title: Commands
nav_order: 4
---

# Commands

Each command answers with `data` as listed, or with an error. "Round data"
is the object described under [`round.state`](events.md#roundstate).

## Connection

### `hello`

| Argument | Type | Meaning |
|---|---|---|
| `api` | 1 | API version the client speaks |
| `client` | string, up to 64 | name shown to other clients |
| `role` | `view` or `control` | default `view` |
| `force` | boolean | take control from another client |

Reply: the state (as `state.get`) plus `role`.

### `state.get`

Reply: `{api, bridge, gateway, session, players, round, tally, control, simulator}`:

| Field | Content |
|---|---|
| `api` | 1 |
| `bridge` | the bridge's version |
| `gateway` | `{connected, simulated, port, firmware, detail}` |
| `gateway.features` | sorted list of what the gateway and buzzer firmware offers beyond the rounds of v1: `"scene"` ([Scenes](scenes.md)), `"direct"` ([Direct mode](direct.md)), `"beat"` (beat and hold in [direct mode](direct.md#beat-directbeat)); empty while no gateway is connected |
| `session` | `{active, login, channel, anonymity, ask}`, as in [`session.state`](events.md#sessionstate) |
| `players` | list of players, as in [`player.joined`](events.md#playerjoined) |
| `round` | round data, or null |
| `tally` | the running round's counts, as in [`round.tally`](events.md#roundtally), or null |
| `control` | name of the controlling client, or null |
| `simulator` | true when the bridge runs the simulator |
| `direct` | numbers of the players in direct mode |

### `control.take`

`{force}`. Makes this WebSocket client the controlling one. Reply: `{control}`.

## Session

### `session.open`

`{channel, anonymity, ask}`: radio channel 1-13 for a new session (default
6), anonymity mode `hidden` or `secret` (default: as before, else `hidden`,
see [Anonymity](anonymity.md#the-anonymity-mode)), `ask` boolean (default
false, see `session.ask`). Starts a session if none runs and opens login:
buzzers in reach join when their player presses the big button, and the
bridge admits each one with a number (its stored number if free, else the
lowest free one). Every player plays visibly until they choose otherwise.
Reply: `{active, login, channel, anonymity, ask}`.

### `session.close`

Closes login and ends the asking. Admitted players stay; a player whose
buzzer restarts joins again by itself. Reply: `{active, login, channel,
anonymity, ask}`.

### `session.anonymity`

`{mode}`: `hidden` or `secret`. Changes the anonymity mode from the next
round on; the running round keeps its mode. Login and the asking stay as
they are. Reply: `{active, login, channel, anonymity, ask}`.

### `session.ask`

`{on}`: boolean. `true` asks every player to choose name (Up) or anonymous
(Down) now and opens login; `false` ends the asking and leaves login as it
is. Players choose while no round runs. See
[Anonymity](anonymity.md#choosing). Reply: `{active, login, channel,
anonymity, ask}`.

### `session.end`

Releases every buzzer. The session is over once
[`session.state`](events.md#sessionstate) says `"active": false`, about 5 s
later.

### `player.release`

`{player}`: number. Lets one buzzer leave the session.

## Rounds

### `round.start`

Starts a new round; the one before it ends. Arguments by preset are in
[Rounds](rounds.md). Common arguments:

| Argument | Type | Meaning |
|---|---|---|
| `preset` | `choice`, `scale`, `buzz`, `letgo`, `move`, `pause`, `custom`, `scene` | the kind of round |
| `announce` | boolean | start in phase `announced`: the buzzers show the round but take no input until `round.open` |
| `startInMs` | 0-5000 | the round opens this long after the command (shared start for everyone) |
| `hold` | `free`, `auto`, `upright`, `sideways`, `flat`, `fixed` | how the key mapping follows the buzzer's orientation |
| `meta` | any JSON | kept with the round and repeated in its `round.state` events |

Reply: round data.

### `round.open`

Opens an announced round. Reply: round data.

### `round.close`

Closes the round: the buzzers take no more input. Anonymous counts follow in
`round.tally`. Reply: round data.

### `round.reveal`

`{correct}`: the right answer (1-5, or its key name such as `"right"`) of a
`choice` round, or the right step (1-24) of a rainbow scale. Closes the round
if it is open. Each buzzer shows whether its own answer was right. Reply:
round data.

### `round.winner`

`{player, verdict}`: in a `buzz` round, the winner (number or pseudonym, null
for none) and `right` (default) or `wrong`. Right celebrates on the winner's
buzzer; wrong shows the wrong mark. Send `round.answering` for the next in
line after a wrong answer. Reply: round data.

### `round.answering`

`{player, seconds}`: in a `buzz` round, the player (number or pseudonym)
who answers now, with 1-60 seconds or 0 for no limit; null ends it. In a
round with `answers`, only this player's answer keys light up, and the
answer arrives as [`input.answer`](events.md#inputanswer). Reply: round data.

### `round.countdown`

`{seconds}`: in an open `choice` or `scale`, a countdown of 1-60 s on every
buzzer without an answer; 0 ends it. Close the round yourself when it runs
out. Reply: `{seconds}`.

### `round.end`

Ends the running round without a new one: the buzzers go to rest. Same as
`round.start` with the preset `pause`.

### `review.set`

`{on}`: while on, a player holding the center key between rounds sees the
last questions on the buzzer's column, one light per question. Stays on
until off or the end of the session. Anonymous rounds do not show there.
Reply: `{on}`.

## Scenes

Rounds with `"preset": "scene"` are in [Scenes](scenes.md). Scene rounds
take `round.reveal` (choose), `round.winner` and `round.answering` (buzz),
and `round.countdown` (choose, adjust). The commands below need `"scene"`
in `gateway.features`.

### `scene.set`

`{target, show}`: the targeted buzzers show `show` (0-4 layers) until
`scene.clear` or the next round other than `pause`. Only while no round
runs. `target`: `"all"` (default: every player but the lead device) or
`{"players": [numbers]}` (up to 60). Up to 8 different looks stand at once.
Reply `{players, show}`, as in [`scene.state`](events.md#scenestate).

### `scene.clear`

`{target}`: the targeted buzzers go back to rest. Reply `{players, show}`
with `show` null.

### `effect.play`

`{target, effect, color, ms}`: `effect` `flash`, a flash of the whole
buzzer over what it shows, also over a player in direct mode; `color`
default `white`, `ms` 100-2000, default 300. Reply `{}`.

## Direct mode

See [Direct mode](direct.md). The commands need `"direct"` in
`gateway.features`.

### `direct.begin`

`{players}`: 1-60 players who play visibly, or the lead device; at most 60
in direct mode at once. Reply `{players, layout}`: everybody in direct mode
and `{column: 24, ring: 4, dot: 1, keys: ["up","right","down","left","center"]}`.

### `direct.leds`

`{player, fill, column, ring, dot, keys}`: the whole picture of a player in
direct mode. At most 20 updates per second per player reach the buzzer; a
faster one replaces the one still waiting. Reply `{}`.

### `direct.beat`

`{player, period, color, perfect, good, keys, restart}`: the buzzer fills
its column over each `period` (333-2000 ms) in `color` and rates every press
of `keys` (default `["buzz"]`) against the full moment itself:
[`input.beat`](events.md#inputbeat). `perfect` and `good`: half the width of
each window in ms, 1 ≤ `perfect` ≤ `good` ≤ half the period. `restart`
true starts the beat anew now; without it a new period starts at the next
full moment. `period` null ends the beat. Needs `"beat"` in
`gateway.features`. Reply `{}`. See [Beat](direct.md#beat-directbeat).

### `direct.hold`

`{player, key, ms, color}`: while `key` is held the column fills over `ms`
(200-5000) in `color` (default `white`), then flashes white for 0.3 s.
`ms` null ends it. Needs `"beat"` in `gateway.features`. Reply `{}`. See
[Hold](direct.md#hold-directhold).

### `direct.end`

`{players}`: these players (default: all) go back to the running round or
scene. Reply `{players}`: who is still in direct mode.

## Simulator

Only when the bridge runs the simulator (`--simulate`); see
[Simulator](simulator.md).

| Command | Arguments | Reply |
|---|---|---|
| `sim.add` | `count` 1-200, `named` (true: plays visibly, false: chose anonymous, or the share 0-1 of visible players), `lead` (boolean) | `{added}` |
| `sim.press` | `player` (number) or `mac`, `key` (`buzz`, `up`, `right`, `down`, `left`, `center`, and in direct mode `l1`, `l2`, `r1`, `r2`): down, up 80 ms later | `{}` |
| `sim.key` | `player` or `mac`, `key` as for `sim.press`, `edge` (`down` or `up`) | `{}` |
| `sim.crowd` | `on` (default true), `minMs`, `maxMs` | `{on, minMs, maxMs}` |
| `sim.list` | | `{buzzers: [{mac, number, admitted, named, chosen, lead, orientation, look}]}` |
| `sim.orient` | `player`, `orientation` (`upright`, `sideways`, `sideways-left`, `flat`) | `{}` |

## Errors

| Code | Meaning |
|---|---|
| `bad_json` | the message is not JSON |
| `bad_request` | the message has no `cmd` |
| `unknown_cmd` | no such command |
| `no_hello` | send `hello` first |
| `version` | the bridge does not speak this API version |
| `bad_args` | an argument is missing or out of range; `message` names it |
| `not_allowed` | the client's role does not allow the command |
| `control_taken` | another client controls the bridge |
| `no_session` | no session runs |
| `no_round` | no round runs, or the bridge does not know it (after a restart: start a new one) |
| `bad_round` | the command does not go with this round's preset |
| `bad_phase` | the round is not in a phase for this command |
| `bad_field` | the gateway refused a value, e.g. a pseudonym of another round |
| `round_fixed` | the gateway refused to change a fixed field of a running round |
| `gateway` | the gateway is not connected or did not answer |
| `no_simulator` | `sim.*` without the simulator |
| `unknown_player` | no such player or virtual buzzer |
| `unsupported` | the gateway firmware lacks the feature (`gateway.features`) |
| `anonymous` | the player plays anonymously and takes no part in direct mode |
| `busy` | the gateway holds no more: 8 different looks of `scene.set`, or 60 buzzers in direct mode |
