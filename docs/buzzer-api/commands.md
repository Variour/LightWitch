---
title: Commands
description: Every command of the Buzzer API with its arguments and answer.
audience: developer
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
| `session` | `{active, login, channel, anonymity, ask}`, as in [`session.state`](events.md#sessionstate) |
| `players` | list of players, as in [`player.joined`](events.md#playerjoined) |
| `round` | round data, or null |
| `tally` | the running round's counts, as in [`round.tally`](events.md#roundtally), or null |
| `control` | name of the controlling client, or null |
| `simulator` | true when the bridge runs the simulator |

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
| `preset` | `choice`, `scale`, `buzz`, `letgo`, `move`, `pause`, `custom` | the kind of round |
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

## Simulator

Only when the bridge runs the simulator (`--simulate`); see
[Simulator](simulator.md).

| Command | Arguments | Reply |
|---|---|---|
| `sim.add` | `count` 1-200, `named` (true: plays visibly, false: chose anonymous, or the share 0-1 of visible players), `lead` (boolean) | `{added}` |
| `sim.press` | `player` (number) or `mac`, `key` (`buzz`, `up`, `right`, `down`, `left`, `center`) | `{}` |
| `sim.crowd` | `on` (default true), `minMs`, `maxMs` | `{on, minMs, maxMs}` |
| `sim.list` | | `{buzzers: [{mac, number, admitted, named, chosen, lead}]}` |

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
