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
| `force` | boolean | take control from another client, or the room from its client |
| `room` | room id | bind the client to this [breakout room](breakouts.md#the-client-of-a-room): with `control` it controls the room, with `view` it sees the room |

Reply: the state (as `state.get`) plus `role`.

### `state.get`

Reply: `{api, bridge, gateway, session, players, waiting, round, tally, control, simulator, direct, breakout}`:

| Field | Content |
|---|---|
| `api` | 1 |
| `bridge` | the bridge's version |
| `gateway` | `{connected, simulated, port, firmware, mac, features, detail}` as in [`bridge.status`](events.md#bridgestatus), plus `stats` |
| `gateway.features` | the `features` of [`bridge.status`](events.md#bridgestatus), among them `"scene"` ([Scenes](scenes.md)), `"direct"` ([Direct mode](direct.md)) and `"beat"` (beat and hold in [direct mode](direct.md#beat-directbeat)); empty while no gateway is connected |
| `session` | `{active, id, login, channel, anonymity, ask, admission, fleet, color}`, as in [`session.state`](events.md#sessionstate) |
| `players` | list of players, as in [`player.joined`](events.md#playerjoined) |
| `waiting` | buzzers that wait for [`player.admit`](#playeradmit), as in [`buzzer.waiting`](events.md#buzzerwaiting) |
| `round` | round data, or null |
| `tally` | the running round's counts, as in [`round.tally`](events.md#roundtally), or null |
| `control` | name of the controlling client, or null |
| `simulator` | true when the bridge runs the simulator |
| `direct` | numbers of the players in direct mode |
| `breakout` | the room plan `{active, rooms}`, see [Breakouts](breakouts.md#the-plan) |
| `room` | only for the client of a room: its room id. `direct`, `tally` and `waiting` then cover its room, see [Breakouts](breakouts.md#the-client-of-a-room) |

`gateway.stats`: `{uptimeMs, rxFrames, txFrames, rxOverflow, dropped}`, the
gateway's counters from the last ping (every 2 s), or null. They come only
here, not with an event.

### `control.take`

`{force, room}`. Makes this WebSocket client the controlling one, or with
`room` the client that controls that [breakout room](breakouts.md#the-client-of-a-room).
A client controls the bridge or one room; it gives up what it controlled
before. Reply: `{control}`, with `room` `{room, control}`; `room_taken`
while another client controls the room, unless `force` is true.

## Session

### `session.open`

| Argument | Type | Meaning |
|---|---|---|
| `channel` | 1-13 | radio channel for a new session (default 6) |
| `anonymity` | `hidden` or `secret` | default: as before, else `hidden`, see [Anonymity](anonymity.md#the-anonymity-mode) |
| `ask` | boolean | default false, see `session.ask` |
| `admission` | `auto` or `manual` | default: as before, else `auto`, see [Admission](#admission) |
| `fleet` | 0-65535 | the fleet the session invites; default: as before, else 0 (every buzzer) |

Starts a session if none runs and opens login: buzzers in reach join when
their player presses the big button. Every player plays visibly until they
choose otherwise. Reply: session data `{active, id, login, channel,
anonymity, ask, admission, fleet, color}`, as in [`session.state`](events.md#sessionstate).

When the gateway is connected (`bridge.status`), the bridge already knows
whether a session runs on it: `state.get` shows it. Send `session.open` to
start a new one or to open login in the running one.

### `session.close`

Closes login and ends the asking. Admitted players stay; a player whose
buzzer restarts joins again by itself. Reply: session data.

Login can stay open for the whole session, so a latecomer joins at any time
with one press of the big button. Close it for a fixed set of players, and
while another session with open login runs within reach: a new buzzer
joins the invite it saw last. While a round is open or a buzzer is in direct
mode, a gateway with `"latejoin"` in `gateway.features` leaves its channel
for invites only every 3 s, so an open login costs rounds and games next to
no airtime. Keep login open past the start only with such a gateway.

### `session.admission`

`{mode}`: `auto` or `manual`. Switching to `auto` while login is open admits
every waiting buzzer. Reply: session data.

### `session.anonymity`

`{mode}`: `hidden` or `secret`. Changes the anonymity mode from the next
round on; the running round keeps its mode. Login and the asking stay as
they are. Reply: session data.

### `session.ask`

`{on}`: boolean. `true` asks every player to choose name (Up) or anonymous
(Down) now and opens login; `false` ends the asking and leaves login as it
is. Players choose while no round runs. See
[Anonymity](anonymity.md#choosing). Reply: session data.

### `session.end`

Releases every buzzer. The session is over once
[`session.state`](events.md#sessionstate) says `"active": false`, about 5 s
later.

A buzzer that hears its session no more leaves it by itself: after 60 s,
or after 10 s once a gateway invites to another session. It then joins the
next session like any buzzer.

## Players

### Admission

The bridge admits at any time, login open or closed, a buzzer that is a
player of the session, a buzzer that restarted and lost its admission, the
lead device, and a buzzer the hub took into the session from its own menu.
While login is open it admits every other buzzer that
joins (admission `auto`), or lets it wait for `player.admit` (`manual`,
event [`buzzer.waiting`](events.md#buzzerwaiting)). A new player gets its
stored number if free, else the lowest free one. Each admitted buzzer
arrives as [`player.joined`](events.md#playerjoined).

### `player.admit`

`{buzzer, number}`: admits a waiting buzzer (`buzzer`: its address).
`number` 1-999 is optional: without it the buzzer gets its stored number if
free, else the lowest free one. Reply: `{number}` once the gateway confirms.
Errors: `unknown_player` (no such buzzer waits), `bad_args` (the number is
taken), `admit_timeout` (the buzzer did not confirm).

### `player.renumber`

`{player, number}`: gives a player another free number 1-999. Reply:
`{number}`; [`player.left`](events.md#playerleft) for the old number and
[`player.joined`](events.md#playerjoined) for the new one come with it.
`buzzer` stays the same. Errors: `unknown_player`, `bad_args` (the number is
taken).

### `player.release`

`{player}`: number. Lets one buzzer leave the session. The bridge ignores
the buzzer's own lines for 5 s after that, then it may join again.

### `player.avatar`

`{player, avatar}`: gives a player an avatar 1-250, or takes it away with
`avatar` null. The number need not have joined yet: this way an application
restores the avatars of a session, for example after it restarted. Each
avatar belongs to one player at most. Reply: `{player, avatar}`; a joined
player's change comes as [`player.changed`](events.md#playerchanged).
Errors: `taken` (another player has it), `bad_args`, `unsupported` (the
gateway lacks the feature `avatar`). Players pick avatars themselves in a
[`pick`](rounds.md#pick-everyone-picks-an-avatar) round.

### `player.role`

`{player, operator, kid}`: the roles of a player for the session. Give
`operator`, `kid` or both as true or false; a role left out stays.

| Field | Meaning |
|---|---|
| `operator` | the player operates the application between rounds, like the lead device: moves its frame, starts what it marks. Only a player who plays visibly; the lead device operates anyway |
| `kid` | a child plays: the application balances its games and questions for it |

The bridge keeps the roles for the session and reports them in
[`player.joined`](events.md#playerjoined) and
[`player.changed`](events.md#playerchanged); the buzzers know nothing of
them. They stay with the buzzer when it gets another number and end when
it leaves or the session ends. A player who turns anonymous stops
operating. What an operator may do is the application's choice: it reads
the operators' keys in [direct mode](direct.md) between rounds. Reply:
`{player, operator, kid}`. Errors: `unknown_player`, `anonymous` (operator
for a player who plays anonymously), `bad_args`.

### `avatar.looks`

`{looks}`: how avatars look on the buzzers' LEDs, an object from avatar
number (1-250) to a look or null (drops that look). Avatars you leave out
keep their look.

```json
{"looks": {"1": {"a": "#ff7000", "b": "#ffd000", "pattern": "breathe", "tempo": "slow"}, "2": null}}
```

| Field | Meaning |
|---|---|
| `a`, `b` | colours `#rrggbb`: `a` at both ends of the column, `b` in its middle |
| `pattern` | `none`, `breathe`, `wave`, `sparkle`, `flicker`, `hop`, `beat`, `shimmer` or `dash` |
| `tempo` | `slow`, `medium` or `fast`; default `medium` |

Reply: `{looks}`, how many looks the bridge keeps. The bridge sends them
again to a gateway that restarted. Errors: `bad_args`, `unsupported`.

## Rounds

### `round.start`

Starts a new round; the one before it ends. Arguments by preset are in
[Rounds](rounds.md). Common arguments:

| Argument | Type | Meaning |
|---|---|---|
| `preset` | `choice`, `scale`, `buzz`, `letgo`, `move`, `pick`, `pause`, `custom`, `scene` | the kind of round |
| `announce` | boolean | start in phase `announced`: the buzzers show the round but take no input until `round.open` |
| `startInMs` | 0-5000 | the round opens this long after the command (shared start for everyone) |
| `hold` | `free`, `choose`, `auto`, `upright`, `sideways`, `flat`, `fixed` | how the key mapping follows the buzzer's orientation, see [Rounds](rounds.md#orientation-hold-allow); with `pause` all but `fixed` |
| `allow` | list of `upright`, `sideways`, `sideways-left`, `flat` | the orientations that count, with `hold` `choose`, `auto`, `upright`, `sideways` or `flat` |
| `meta` | any JSON | kept with the round and repeated in its `round.state` events |

Reply: round data.

### `round.open`

`{startInMs}`: opens an announced round. `startInMs` (0-5000, default 0):
the round starts this long after the command, the same moment for every
buzzer. Reply: round data.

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

`{ended}`: ends the running round without a new one: the buzzers go to
rest. With `ended: true` they show that a block of the game ended. Same as
`round.start` with the preset `pause`.

### `review.set`

`{on}`: while on, a player holding the center key between rounds sees the
last questions on the buzzer's column, one light per question. Stays on
until off or the end of the session. Anonymous rounds do not show there.
Reply: `{on}`.

## Gateway

The device on the USB cable: the hub, or a buzzer that serves as the
gateway. `gateway.wifi` and `gateway.config` need the feature `config`
(see [`bridge.status`](events.md#bridgestatus)), else the error
`unsupported`.

### `gateway.number`

`{number}`: the stored number of the device on the cable. Without `number`
it reads the number, `null` clears it, 1-999 sets it. Reply: `{number}`
(null for none).

### `gateway.wifi`

`{ssid, password}`: stores one WiFi network on the device on the cable, in
place of the ones before. `ssid` 1-32 bytes; `password` empty (open
network) or 8-63 printable ASCII characters. The device uses it for its
next update. The password goes to the device only: no event, reply or log
of the bridge shows it. Reply: `{count}`, the networks stored.

### `gateway.config`

Reads the configuration of the device on the cable. Reply: `{firmware,
number, wifiCount, target, name, role}`: build, stored number, WiFi
networks stored, charge target (`store` or `event`), device name, and
`player` or `teacher`. Fields the gateway does not give are null.

## Fleet

Commands to every buzzer outside a game session, over the radio. They need
the feature `fleet` (see [`bridge.status`](events.md#bridgestatus)), else
the error `unsupported`. During a session the gateway refuses every one
except `fleet.brightness` and `fleet.volume` with `session_active`. Each reply comes once the
gateway has queued the command; the buzzers report in
[`fleet.status`](events.md#fleetstatus).

| Command | Arguments | Effect | Reply |
|---|---|---|---|
| `fleet.update` | `pr` (optional, 1-65535) | every buzzer installs the newest release, or the build of PR `pr`; a buzzer needs a stored WiFi network for it (`wifi` in `fleet.status`) | `{}` |
| `fleet.charge` | `target`: `store` (80 %) or `event` (100 %) | the charge target of every buzzer | `{}` |
| `fleet.off` | | buzzers on battery switch off; those on USB stay on | `{}` |
| `fleet.maintenance` | `buzzer`: its address | that buzzer opens its maintenance WiFi for 10 minutes | `{}` |
| `fleet.brightness` | `level` 0-255 (8 is the buzzers' default) | the LED brightness of every buzzer, also of the players in a session | `{level}` |
| `fleet.volume` | `level` 0-10 (0 silent, 6 the default) | the volume of every buzzer with a sounder, also in a session; needs the feature `sound` ([Sound](sound.md)) | `{level}` |

## Network

From firmware 1.0 the buzzers seal every radio frame with the network key
([protocol](../protocol.md#security)). These commands work on the key of
the device on the cable. They need the feature `core` (see
[`bridge.status`](events.md#bridgestatus)), else the error `unsupported`.
No reply and no event carries the key.

| Command | Arguments | Effect | Reply |
|---|---|---|---|
| `network.status` | | the gateway's network and the devices in radio range that have no key | `{keyed, network, otherNetwork, offering, stats, keyless}` |
| `network.offer` | | for 10 s every device in radio range without a key takes the gateway's key; a gateway without one creates it first. Use it once, at home, when the buzzers move to 1.0 | `{created, network, seconds}` |
| `network.pair` | `on`: true or false | starts or ends pairing a later device: the gateway finds a device without a key in radio range and shows four directions in [`network.pair`](events.md#networkpair); the person presses the centre key and then these directions on that device | `{phase, buzzer, name, directions}` |

`network` is the network id (4 hex digits), null without a key.
`otherNetwork` is true when the gateway heard frames of another network in
the last minute. A gateway without a key that hears another network takes
no new key (`other_net`): pair it at a hub of that network instead.
`network.pair` needs a gateway with a key (`no_key`). Each entry of `keyless` has `buzzer`, `name`, `board`,
`version`, `rssi` and `age` (seconds since its info).

## Hub

A hub on the USB cable logs every session on its SD card and keeps, per
group, which catalog questions were played. `hub.question` needs the
feature `hub` (see [`bridge.status`](events.md#bridgestatus)), else the
error `unsupported`.

### `hub.question`

`{round, qid, question, answers, correct, category, solution}`: one catalog
question of a round, sent before the round closes. `round` is the round's
id, `qid` the catalog's id (1-47 bytes), `question` its text; all three
are required. `answers` (2-4 texts, in the catalog's order) and `correct`
(1 to the number of answers) go with a question that has answers; leave
both out for one without, such as an estimate on a scale. `category` and
`solution` are optional. The hub logs it with the
round and counts it as played in the group picked at the hub
([`hub.group`](events.md#hubgroup)). The bridge cuts the texts to what the
hub keeps (question 203 bytes, each answer 83, category 31, solution 127)
and keeps the line within 512 bytes: without the solution, then with
shorter texts. Reply: `{round, known}`; `known` is true when the picked
group, a group above it or one below it played the question already.

### `hub.settings`

`{title, items}`: the client's settings on the hub's screen. The hub shows
each item by its label and sends a value picked there as
[`hub.setting`](events.md#hubsetting); it knows nothing about what a
setting means. `title` (1-31 bytes) names the list; `"title": null` takes it
off the hub. `items` lists up to 16 settings in the order the hub shows them:

| Field | |
|---|---|
| `key` | 1-23 letters, digits, `.`, `_` or `-`; each key once |
| `label` | 1-31 bytes |
| `type` | `switch`, `number` or `choice` |
| `value` | `switch`: true or false; `number`: an integer from `min` to `max`; `choice`: the `value` of one of its options |
| `min`, `max`, `step`, `unit` | `number` only: integers from -32768 to 32767 with `min` < `max`; `step` 1 to `max` - `min` (default 1); `unit` 0-7 bytes, shown after the number |
| `options` | `choice` only: 2-16 entries `{value, label}`; `value` a text, number or boolean, each once; `label` 1-15 bytes |

Send the whole list again whenever a value changes, also after a
`hub.setting` the client turns down: the bridge sends the hub only what
changed, and the hub shows a picked value as waiting until the list carries
it. The bridge keeps the list and sends it again after every hello of the
gateway and once the hub's own session ends. Reply: `{shown}`; `shown` is
true when the hub shows the list now. A gateway without the feature
`settings` shows nothing; the bridge sends the list once a gateway with it
connects.

## Breakouts

See [Breakouts](breakouts.md). The plan needs a session; it ends with the
session. Each command replies with the plan `{active, rooms}`, as in
[`breakout.changed`](events.md#breakoutchanged).

### `breakout.start`

`{rooms}` or `{split}`; the plan replaces the one before.

| Argument | Type | Meaning |
|---|---|---|
| `rooms` | 1-8 rooms `{id, name, players}` | `id` 1-16 letters, digits, `_` or `-`; `name` up to 40 characters or null; `players` numbers 1-999, each in one room at most |
| `split` | `{count, players}` | deal `players` (default: every player but the lead device) at random into `count` (1-8) rooms `"1"` … `"count"` of equal size |

### `breakout.move`

`{player, room}`: the player into room `room`, or into the plenum with
`room` null.

### `breakout.end`

Everybody back into the plenum. Reply `{active, rooms, ended}`: `ended`
lists the rooms as they ended, with their reports.

### `breakout.report`

`{room, data}`: the result of a room, any JSON up to 16 KB. It stays with
the room until the plan ends and reaches every client as
[`breakout.report`](events.md#breakoutreport). The client of a room leaves
`room` out. Reply `{room}`.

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

## Sound

See [Sound](sound.md). Needs `"sound"` in `gateway.features`.

### `sound.play`

`{target, sound, notes}`: `target` as for `scene.set`; either `sound`, a
built-in sound (`lock`, `unlock`, `right`, `wrong`, `winner`, `buzz`,
`join`, `leave`, `start`, `end`, `tick`, `hold`, `done`, `locate`, `beat`,
`perfect`, `good`, `miss`, `hit`, `boom`, `charge`, `fail`, `alarm`,
`pop`), or `notes`, 1-16 notes `{hz, ms, to, level, toLevel, noise}`.
Buzzers without a sounder stay silent. Reply `{players}`.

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

### `direct.tilt`

`{player, hz, zero}`: the buzzer takes its posture as zero and reports how
far it leans from it, at most `hz` (5-20) times a second:
[`input.tilt`](events.md#inputtilt). `zero` true makes the posture now
zero again. `hz` null ends it. At most 12 players at once (`busy`). Needs
`"tilt"` in `gateway.features`. Reply `{}`. See
[Tilt](direct.md#tilt-directtilt).

### `direct.end`

`{players}`: these players (default: all) go back to the running round or
scene. Reply `{players}`: who is still in direct mode.

## Simulator

Only when the bridge runs the simulator (`--simulate`); see
[Simulator](simulator.md).

| Command | Arguments | Reply |
|---|---|---|
| `sim.add` | `count` 1-200, `named` (true: plays visibly, false: chose anonymous, or the share 0-1 of visible players), `lead` (boolean), `board` (default `sim`, or a board name), `caps` (list of capability words; default the board's) | `{added}` |
| `sim.press` | `player` (number) or `mac`, `key` (`buzz`, `up`, `right`, `down`, `left`, `center`, and in direct mode `l1`, `l2`, `r1`, `r2`): down, up 80 ms later; `hold` (boolean: held 0.8 s, a command of the lead device) | `{}` |
| `sim.key` | `player` or `mac`, `key` as for `sim.press`, `edge` (`down` or `up`) | `{}` |
| `sim.turn` | `player` (number), `orientation` (`upright`, `sideways`, `sideways-left`, `flat`) | `{}` |
| `sim.tilt` | `player` or `mac`, `x`, `y` (-100 to 100) | `{}` |
| `sim.power` | `player` or `mac`, `on` (boolean) | `{}` |
| `sim.crowd` | `on` (default true), `minMs`, `maxMs` | `{on, minMs, maxMs}` |
| `sim.list` | | `{buzzers: [{mac, number, admitted, named, chosen, lead, orientation, look}]}` |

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
| `room_taken` | another client controls this breakout room |
| `not_in_room` | the player is not in the room of this client |
| `no_session` | no session runs |
| `no_round` | no round runs, or the bridge does not know it (after a restart: start a new one) |
| `bad_round` | the command does not go with this round's preset |
| `bad_phase` | the round is not in a phase for this command |
| `bad_field` | the gateway refused a value, e.g. a pseudonym of another round; `field` names it |
| `round_fixed` | the gateway refused to change a fixed field of a running round |
| `gateway` | the gateway is not connected or did not answer |
| `unsupported` | the gateway does not have the feature the command needs, or a player lacks the capability (`caps`) it needs |
| `no_simulator` | `sim.*` without the simulator |
| `unknown_player` | no such player, waiting buzzer or virtual buzzer |
| `anonymous` | the player plays anonymously and takes no part in direct mode or as operator |
| `busy` | the gateway holds no more: 8 different looks of `scene.set`, or 60 buzzers in direct mode |

Any other refusal of the gateway keeps the gateway's code, e.g.
`session_active`, `admit_timeout`, `store_failed` or `hub_role` (the
gateway is a tutor hub, or another main hub is in reach: connect to the
main hub, see [Several hubs](../hub.md#several-hubs)) or `hub_local` (the
hub runs a session started at its screen: end it there, see
[`bridge.status`](events.md#bridgestatus) `hubLocal`) or `updating` (the
gateway installs an update: start the session once it is back). An error
caused by a gateway refusal carries `field` when the gateway named one:
`{"code": "bad_field", "message": "…", "field": "keys"}`.
