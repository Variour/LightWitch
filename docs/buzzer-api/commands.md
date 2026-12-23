---
title: Commands
description: Every command of the Buzzer API with its arguments and answer.
audience: developer
nav_order: 4
---

# Commands

Each command answers with `data` as listed, or with an error. "Round data"
is the object described under [`round.state`](events.md#roundstate).

The API has 35 commands: one per subject, and one `*.set` per subject
that takes every field it changes in one go.

| Subject | Commands |
|---|---|
| connection | [`hello`](#hello), [`state.get`](#stateget) |
| session | [`session.open`](#sessionopen), [`session.set`](#sessionset), [`session.end`](#sessionend) |
| players | [`player.admit`](#playeradmit), [`player.set`](#playerset), [`player.release`](#playerrelease) |
| rounds | [`round.start`](#roundstart), [`round.set`](#roundset), [`round.correct`](#roundcorrect), [`round.strike`](#roundstrike) |
| light and sound | [`show`](#show), [`sound.play`](#soundplay) |
| direct mode | [`direct.set`](#directset) |
| devices | [`device.set`](#deviceset), [`device.do`](#devicedo), [`mesh.test`](#meshtest), [`marker.set`](#markerset) |
| network | [`network.offer`](#network), [`network.pair`](#network) |
| hub | [`hub.question`](#hubquestion), [`hub.round`](#hubround), [`hub.settings`](#hubsettings), [`hub.flow`](#hubflow), [`hub.flowText`](#hubflowtext) |
| breakouts | [`breakout.set`](#breakoutset), [`breakout.end`](#breakoutend), [`breakout.report`](#breakoutreport) |
| simulator | [`sim.add`, `sim.key`, `sim.pose`, `sim.power`, `sim.crowd`, `sim.list`](#simulator) |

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

Send `hello` again to change the role: with `role` `control` the client
takes control of the bridge, or with `room` of that room, and gives up
what it controlled before. `control_taken` while another client controls
the bridge, `room_taken` while another client controls the room, unless
`force` is true.

### `state.get`

`{gateway}`: with `gateway` true the bridge also reads the device on the
cable (its settings, its network and its place in the mesh); the client of
a room reads the state without it.

Reply: `{api, bridge, gateway, session, players, round, tally, simulator, direct, devices, breakout}`:

| Field | Content |
|---|---|
| `api` | 1 |
| `bridge` | the bridge's version |
| `gateway` | as in [`bridge.status`](events.md#bridgestatus): `{connected, simulated, port, firmware, version, board, mac, features, stats, detail, control}`, and `group` and `hubLocal` from a hub |
| `session` | as in [`session.state`](events.md#sessionstate) |
| `players` | list of players, as in [`player.joined`](events.md#playerjoined) |
| `round` | round data, or null |
| `tally` | the running round's counts, as in [`round.tally`](events.md#roundtally), or null |
| `simulator` | true when the bridge runs the simulator |
| `direct` | numbers of the players in direct mode |
| `devices` | every buzzer the gateway reported, player or not, as in [`device.changed`](events.md#devicechanged); among them those that wait for [`player.admit`](#playeradmit) |
| `breakout` | the room plan `{active, rooms}`, see [Breakouts](breakouts.md#the-plan) |
| `room` | only for the client of a room: its room id. `direct` and `tally` then cover its room, `devices` is empty, see [Breakouts](breakouts.md#the-client-of-a-room) |

With `gateway` true, `gateway` also has `config` and `mesh`, and the reply
has `network`; each is null when the gateway does not give it:

| Field | Content |
|---|---|
| `gateway.config` | the stored settings of the device on the cable: `{number, wifiCount, target, name, look, role, side, autoUpdate}`: stored number, WiFi networks stored, charge target (`store` or `event`), device name, whether it has its own look, `player` or `teacher`, side keys fitted, automatic updates. Fields the gateway does not give are null |
| `gateway.mesh` | its place in the mesh: `{root, hops, parent, parentRssi, tx, txMax, powerMax, children, roundOpen, test, testLeft, sent, relayed, failed, switches, overflow, neighbors}`; each neighbor `{buzzer, number, hops, rssi, loss, prr, age}` ([mesh-routing.md](../mesh-routing.md)) |
| `network` | the network key of the device on the cable: `{keyed, network, otherNetwork, offering, stats, keyless}`, see [Network](#network) |

## Session

### `session.open`

| Argument | Type | Meaning |
|---|---|---|
| `channel` | 1-13 | radio channel for a new session (default 6) |
| `anonymity` | `hidden` or `secret` | default: as before, else `hidden`, see [Anonymity](anonymity.md#the-anonymity-mode) |
| `ask` | boolean | default false, see [`session.set`](#sessionset) |
| `admission` | `auto` or `manual` | default: as before, else `auto`, see [Admission](#admission) |
| `fleet` | 0-65535 | the fleet the session invites; default: as before, else 0 (every buzzer) |

Starts a session if none runs and opens login: buzzers in reach join when
their player presses the big button. Every player plays visibly until they
choose otherwise. Reply: session data, as in
[`session.state`](events.md#sessionstate).

When the gateway is connected (`bridge.status`), the bridge already knows
whether a session runs on it: `state.get` shows it. Send `session.open` to
start a new one or to open login in the running one.

### `session.set`

Changes the running session; give the fields to change. Reply: session data.

| Argument | Type | Meaning |
|---|---|---|
| `login` | boolean | false closes login and ends the asking; true opens it |
| `admission` | `auto` or `manual` | see [Admission](#admission); `auto` while login is open admits every waiting buzzer |
| `anonymity` | `hidden` or `secret` | the anonymity mode from the next round on; the running round keeps its mode |
| `ask` | boolean | true asks every player to choose name (Up) or anonymous (Down) now and opens login; false ends the asking and leaves login as it is. Players choose while no round runs. See [Anonymity](anonymity.md#choosing) |
| `review` | boolean | while true, a player holding the center key between rounds sees the last questions on the buzzer's column, one light per question; until false or the end of the session. Anonymous rounds do not show there |
| `paused` | boolean | true pauses the session, false goes on, see [Pause](#pause) |
| `hold` | a [`hold`](rounds.md#orientation-hold-allow) except `fixed` | with `paused` true: how the application's game is held, e.g. `sideways`; the hub shows it large |
| `shared` | `off`, `ask` or `on` | several people share a buzzer, see [Shared buzzers](#shared-buzzers) |

`login` false with `ask` true is `bad_args`.

With login closed, admitted players stay; a player whose buzzer restarts
joins again by itself. Login can stay open for the whole session, so a
latecomer joins at any time with one press of the big button. Close it for
a fixed set of players, and while another session with open login runs
within reach: a new buzzer joins the invite it saw last. While a round is
open or a buzzer is in direct mode, a gateway with firmware from 2026-12-10
leaves its channel for invites only every 3 s, so an open login costs
rounds and games next to no airtime. Keep login open past the start only
with such a gateway.

#### Pause

One pause for the whole session. It starts and ends with `session.set`
`{"paused": true}` and `{"paused": false}`, at the hub, or with the center
key of the lead device held for 1 s; a new round ends it as well. Every
client sees each change in [`session.state`](events.md#sessionstate):
`paused`, and `pausedBy` (`client`, `hub` or `lead`).

While it runs, the round stands still: no key gives an answer, answers
already given stay, and the times in inputs leave the pause out. The
buzzers show their keys for trying out; held keys and orientation come as
[`player.changed`](events.md#playerchanged) with `live`, so a screen can
show who holds the buzzer how. Players in direct mode go on sending their
inputs: the application holds its own clocks and its game until `paused`
is false.

When the pause starts at the hub or the lead device while a game in direct
mode runs, send `{"paused": true, "hold": "sideways"}` so that the hub
shows how the game is held.

The gateway names the feature `pause` in [`bridge.status`](events.md#bridgestatus);
without it `paused` answers `unsupported`.

#### Shared buzzers

For a group with more people than buzzers ([how it works at the
buzzer](../shared-buzzers.md)). `{"shared": "ask"}` lets the people set at
their buzzer how many they are (1-4: Up adds one, Down takes one away)
while no round runs; the next round turns it to `on`. `{"shared": "on"}`
keeps the numbers, `{"shared": "off"}` makes every buzzer one player again.
Every client sees the setting in [`session.state`](events.md#sessionstate)
as `shared`; the hub changes it too.

Each person is a player: person 1 has the buzzer's number, persons 2-4 join
([`player.joined`](events.md#playerjoined)) with numbers from 501 on.
`device` names the number of the buzzer, `person` which one it is, `people`
how many share it. In `choice`, `votes` and `scale` rounds (not `via`
`tilt`) they answer in turn, each with inputs under their own number, and
the tally counts every one. In every other round, in direct mode and in a
look, effect or sound the buzzer is one player, person 1; a `target` or a
list of `players` may name any of them.

Number, avatar, roles and release belong to the buzzer: `player.set` and
`player.release` take person 1 and answer `bad_args` for the others. In a
breakout the people at a buzzer are in the same room.

The times in inputs count from the opening of the round, so a later person
always has a later time: leave speed out of the scoring for them.

The gateway names the feature `share` in [`bridge.status`](events.md#bridgestatus);
without it `shared` answers `unsupported`.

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
While login is open it admits every other buzzer that joins (admission
`auto`), or lets it wait for `player.admit` (`manual`: a
[`device.changed`](events.md#devicechanged) with `waiting`). A new player
gets its stored number if free, else the lowest free one. Each admitted
buzzer arrives as [`player.joined`](events.md#playerjoined).

### `player.admit`

`{buzzer, number}`: admits a waiting buzzer (`buzzer`: its address).
`number` 1-999 is optional: without it the buzzer gets its stored number if
free, else the lowest free one. Reply: `{number}` once the gateway confirms.
Errors: `unknown_player` (no such buzzer waits), `bad_args` (the number is
taken), `admit_timeout` (the buzzer did not confirm).

### `player.set`

`{player, number, avatar, operator, kid}`: changes a player; give at least
one of `number`, `avatar`, `operator` and `kid`. Reply:
`{player, avatar, operator, kid}` with the player's number after the
change.

| Argument | Meaning |
|---|---|
| `number` | another free number 1-999. [`player.left`](events.md#playerleft) for the old number and [`player.joined`](events.md#playerjoined) for the new one come with it; `buzzer` stays the same |
| `avatar` | an avatar 1-250, or null to take it away. The number need not have joined yet: this way an application restores the avatars of a session, for example after it restarted. Each avatar belongs to one player at most; a joined player's change comes as [`player.changed`](events.md#playerchanged). Players pick avatars themselves in a [`pick`](rounds.md#pick-everyone-picks-an-avatar) round |
| `operator` | true: the player operates the application between rounds, like the lead device: moves its frame, starts what it marks. Only a joined player who plays visibly; the lead device operates anyway |
| `kid` | true: a child plays, the application balances its games and questions for it |

The bridge keeps `operator` and `kid` for the session and reports them in
[`player.joined`](events.md#playerjoined) and
[`player.changed`](events.md#playerchanged); the buzzers know nothing of
them. A hub as gateway keeps them too and shows them; roles set on the
hub's device card come as [`player.changed`](events.md#playerchanged)
(#573). They stay with the buzzer when it gets another number and end when
it leaves or the session ends. A player who turns anonymous stops
operating. What an operator may do is the application's choice: it reads
the operators' keys in [direct mode](direct.md) between rounds.

Errors: `unknown_player`, `taken` (another player has the avatar),
`anonymous` (`operator` for a player who plays anonymously), `bad_args`
(the number is taken, a value is out of range, or `operator` for the lead
device).

### `player.release`

`{player}`: number. Lets one buzzer leave the session. The bridge ignores
the buzzer's own lines for 5 s after that, then it may join again.

## Rounds

### `round.start`

Starts a new round; the one before it ends. Arguments by preset are in
[Rounds](rounds.md). Common arguments:

| Argument | Type | Meaning |
|---|---|---|
| `preset` | `choice`, `votes`, `scale`, `buzz`, `letgo`, `move`, `pick`, `pause`, `custom`, `scene` | the kind of round |
| `announce` | boolean | start in phase `announced`: the buzzers show the round but take no input until `round.set` with `open` |
| `startInMs` | 0-5000 | the round opens this long after the command (shared start for everyone) |
| `hold` | `free`, `choose`, `auto`, `upright`, `sideways`, `flat`, `fixed` | how the key mapping follows the buzzer's orientation, see [Rounds](rounds.md#orientation-hold-allow); with `pause` all but `fixed` |
| `allow` | list of `upright`, `sideways`, `sideways-left`, `flat` | the orientations that count, with `hold` `choose`, `auto`, `upright`, `sideways` or `flat` |
| `meta` | any JSON | kept with the round and repeated in its `round.state` events |

Reply: round data.

`round.start` with the preset `pause` ends the running round without a
new one: the buzzers go to rest. With `ended: true` they show that a block
of the game ended.

### `round.set`

Changes the running round; give the fields to change. The bridge applies
them in the order of the table. Reply: round data.

| Argument | Type | Meaning |
|---|---|---|
| `open` | boolean | true opens an announced round (else `bad_phase`); false closes the round: the buzzers take no more input, anonymous counts follow in `round.tally` |
| `startInMs` | 0-5000 | with `open` true: the round starts this long after the command, the same moment for every buzzer; default 0 |
| `reveal` | 1-5, a key name, a list of them, 1-21, or null | the right answer (1-5, or its key name such as `"right"`) of a `choice` round, or the right step (1-21) of a rainbow scale. A list (`[1, "down"]`) reveals several right answers of a `choice`: every player still gives one answer, each right one counts. Closes the round if it is open. Each buzzer shows whether its own answer was right. Send it again with another answer to correct it; null takes the Auflösung back: the round stays closed and the buzzers show their own answers again |
| `winner` | number, pseudonym or null | in a `buzz` round, the winner (null for none) |
| `verdict` | `right` or `wrong` | with `winner`, default `right`. Right celebrates on the winner's buzzer; wrong shows the wrong mark. Set `answering` for the next in line after a wrong answer |
| `answering` | number, pseudonym or null | in a `buzz` round, the player who answers now; null ends it. In a round with `answers`, only this player's answer keys light up, and the answer arrives as [`input`](events.md#input) with type `answer`. In a `raise` round, the player called on: its hand goes down ([Rounds](rounds.md#raise-raising-hands-melden)) |
| `seconds` | 0-60 | with `answering`: the time to answer, 0 for no limit |
| `countdown` | 0-60 | in an open `choice` or `scale`, a countdown of 1-60 s on every buzzer without an answer; 0 ends it. Close the round yourself when it runs out |

```json
{"cmd": "round.set", "args": {"open": false, "reveal": 2}}
```

### `round.correct`

Corrects an earlier round of the session; the running one changes with
`round.set`. The bridge keeps the newest 64 rounds.

| Argument | Type | Meaning |
|---|---|---|
| `round` | round id | the earlier round |
| `correct` | as `reveal` of `round.set`, or null | the right answers of a `choice` round, or the right step of a rainbow scale; null for none |
| `player` | number or pseudonym | instead of `correct`, in a `buzz` round: a player who pressed |
| `verdict` | `right`, `wrong` or null | with `player`: the verdict on this player, null takes it back. One player wins a round: with a new `right` the winner before has no verdict |

Reply: how the round stands now, as in
[`round.corrected`](events.md#roundcorrected) without `source`. Every client
gets that event; count your points and results again with it. The buzzers
show nothing: they show the running round. A hub with the feature
`corrections` counts its own points again and adds a row to its session
log; the log misses the correction when the hub restarted since the round.

```json
{"cmd": "round.correct", "args": {"round": 51230, "correct": ["up", "down"]}}
{"cmd": "round.correct", "args": {"round": 51231, "player": 7, "verdict": "right"}}
```

Errors: `no_round` for a round the bridge does not know, `bad_round` for
the running round, a round of another kind, or a struck one (take the strike
back first).

### `round.strike`

`{round, on}`: with `on` true an earlier round of the session counts
nowhere and stays in the hub's session log as struck; false lets it count
again. Reply, event and errors as for `round.correct`.

## Devices

`device.set` and `device.do` reach the device on the USB cable (the hub, or
a buzzer that serves as the gateway) and the buzzers over the radio, in
and outside a session. `devices` names them:

| `devices` | Means |
|---|---|
| `"gateway"` | the device on the cable |
| `"all"` | every buzzer in radio range |
| a list of 1-32 addresses | those buzzers, e.g. `["02:00:00:00:00:11"]` |

Each reply comes once the gateway has the command. The buzzers report
what they did in [`device.changed`](events.md#devicechanged): `status` from
time to time outside a session, `info` after every command but `reboot`,
`join`, `move` and `forget`.

### `device.set`

`{devices, …}`: settings; give the fields to change. Reply: the fields as
applied.

| Field | `"gateway"` | `"all"` | list | Value |
|---|---|---|---|---|
| `number` | ✓ | | | the stored number 1-999 of the device on the cable, null clears it |
| `wifi` | ✓ | | | `{ssid, password}`: one WiFi network in place of the ones before, for the next update. `ssid` 1-32 bytes; `password` empty (open network) or 8-63 printable ASCII characters. The password goes to the device only: no event, reply or log of the bridge shows it. Reply: `{count}`, the networks stored |
| `name` | ✓ | | | the device name: 1-31 of `a-z`, `0-9` and `-`, not starting or ending with `-` |
| `look` | ✓ | | | the device's own look: 24 colours `#rrggbb` from LED 1 on, or `[]` for none |
| `role` | ✓ | | ✓ | `player` or `teacher` (the lead device) |
| `side` | ✓ | ✓ | ✓ | true: side keys fitted |
| `autoUpdate` | ✓ | ✓ | ✓ | true: the device installs new releases by itself |
| `target` | ✓ | ✓ | | the charge target: `store` (80 %) or `event` (100 %); for `"all"` outside a session |
| `brightness` | | ✓ | | the LED brightness 0-255 (8 is the default), also of the players in a session |
| `volume` | | ✓ | | 0-10 (0 silent, 2 the default), every buzzer with a sounder, also in a session ([Sound](sound.md)) |
| `orientation` | | ✓ | ✓ | the orientation the buzzer counts as standing in (`upright`, `sideways`, `sideways-left`, `flat`), null: the rounds decide |
| `save` | | ✓ | ✓ | power saving: `off`, `gentle` or `strong` |
| `anonymous` | | ✓ | ✓ | only `true`: the buzzer plays anonymously in its session. Only the player takes it back, at the buzzer |

The network key stays at the cable: [`network.offer`](#network) and
[`network.pair`](#network) hand it on.

```json
{"cmd": "device.set", "args": {"devices": "all", "brightness": 32, "volume": 4}}
```

### `device.do`

`{devices, action, …}`: something buzzers do once; `"gateway"` takes no
action. Reply `{}`.

| `action` | `"all"` | list | Options | Effect |
|---|---|---|---|---|
| `update` | ✓ | | `pr` 1-65535 | every buzzer installs the newest release, or the build of PR `pr`; a buzzer needs a stored WiFi network for it (`status.wifi`). Outside a session |
| `off` | ✓ | | | buzzers on battery switch off; those on USB stay on. Outside a session |
| `maintenance` | | one | | that buzzer opens its maintenance WiFi for 10 minutes. Outside a session |
| `identify` | ✓ | ✓ | `seconds` 0-255, default 10 | the buzzers blink so you find them; 0 stops |
| `light` | ✓ | ✓ | `on` | false: the buzzers go dark; true: lit again |
| `park` | ✓ | ✓ | `on` | true: the buzzers take no part until parked off again |
| `reboot` | ✓ | ✓ | | the buzzers restart |
| `info` | ✓ | ✓ | | the buzzers report `info` |
| `join` | | ✓ | | the buzzers join the running session without a key press (`no_session` without one) |
| `move` | | ✓ | | as `join`, also from another session, which they leave first |
| `forget` | | ✓ | | the buzzers delete their network key and restart; pair them again with [`network.pair`](#network) |

```json
{"cmd": "device.do", "args": {"devices": ["02:00:00:00:00:11"], "action": "identify", "seconds": 5}}
```

### `mesh.test`

`{mode, seconds}`: every device in reach shows its place in the mesh on its
LEDs ([mesh-routing.md](../mesh-routing.md)). `mode` `tree` (default),
`slow` or `off`; `seconds` 10-3600, default 300. Reply `{mode, seconds}`;
the gateway's table of the devices comes as
[`device.changed`](events.md#devicechanged) with `mesh`. The gateway
refuses it while another main hub is in reach (`hub_role`).

### `marker.set`

`{label}`: notes this moment, for a test run or when something went wrong.
Every client may send it, also with the role `view` and over HTTP while
another client controls the bridge.
The marker gets the next running number (1-255, then 1 again) and goes into
the [diagnostic file](diagnose.md) of the bridge and, with the gateway
feature `mark`, into the hub's [technical log](../techlog.md). `label` is
optional: 1-23 letters, digits, `.`, `_` or `-`, such as `test-3`; put no
names of people in it. Reply `{seq, file, hub}`: the number, and whether
the file and the hub took it. `unsupported` when the bridge writes no file
and no such hub is on the cable.

## Network

The buzzers seal every radio frame with the network key
([protocol](../protocol.md#security)). These commands work on the key of
the device on the cable. No reply and no event carries the key.
[`state.get`](#stateget) with `gateway` true reads the gateway's network
and the devices in radio range that have no key as `network`:
`{keyed, network, otherNetwork, offering, stats, keyless}`.

| Command | Arguments | Effect | Reply |
|---|---|---|---|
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
group, which catalog questions were played. A gateway that is no hub
answers `hub.question` with `unsupported`.

### `hub.question`

`{round, qid, question, answers, correct, category, solution}`: one catalog
question of a round, sent before the round closes. `round` is the round's
id, `qid` the catalog's id (1-47 bytes), `question` its text; all three
are required. `answers` (2-4 texts, in the catalog's order) and `correct`
(1 to the number of answers) go with a question that has answers; leave
both out for one without, such as an estimate on a scale. `category` and
`solution` are optional. The hub logs it with the
round and counts it as played in the group picked at the hub (`group` in
[`bridge.status`](events.md#bridgestatus)). The bridge cuts the texts to what the
hub keeps (question 203 bytes, each answer 83, category 31, solution 127)
and keeps the line within 512 bytes: without the solution, then with
shorter texts. Reply: `{round, known}`; `known` is true when the picked
group, a group above it or one below it played the question already.

### `hub.round`

`{round, poll}`: what a round is for the hub's screen. Send `"poll": true`
right after the `round.start` of a `choice` without a right answer (an
Abstimmung): once it closes, the hub names it Abstimmung and shows one
result bar per answer, as for its own; `"poll": false` takes it back.
`round` is the round's id. Reply: `{round, poll}`. A gateway without the
feature `poll` answers `unsupported`.

### `hub.settings`

`{title, items}`: the client's settings on the hub's screen. The hub shows
each item by its label and sends a value picked there as
[`hub.action`](events.md#hubaction) `setting`; it knows nothing about what a
setting means. `title` (1-31 bytes) names the list; `"title": null` takes it
off the hub. `items` lists up to 16 settings in the order the hub shows them:

| Field | |
|---|---|
| `key` | 1-23 letters, digits, `.`, `_` or `-`; each key once |
| `label` | 1-31 bytes |
| `help` | optional, 0-191 bytes: what the setting does, in a sentence or two; a tap on the label at the hub shows it |
| `pin` | optional, true or false: true shows the setting on the hub's session page too; the hub shows the first two pinned settings there |
| `type` | `switch`, `number` or `choice` |
| `value` | `switch`: true or false; `number`: an integer from `min` to `max`; `choice`: the `value` of one of its options |
| `min`, `max`, `step`, `unit` | `number` only: integers from -32768 to 32767 with `min` < `max`; `step` 1 to `max` - `min` (default 1); `unit` 0-7 bytes, shown after the number |
| `options` | `choice` only: 2-16 entries `{value, label}`; `value` a text, number or boolean, each once; `label` 1-15 bytes |

Send the whole list again whenever a value changes, also after a
picked value the client turns down: the bridge sends the hub only what
changed, and the hub shows a picked value as waiting until the list carries
it. The bridge keeps the list and sends it again after every hello of the
gateway and once the hub's own session ends. Reply: `{shown}`; `shown` is
true when the hub shows the list now. A gateway that is no hub shows
nothing; the bridge sends the list once a hub connects.

### `hub.flow`

`{title, cards, choices, more, add, free, undo, why, seq, note}`: the
client's Ablauf on the hub's screen, what runs now and what comes. The
client owns the list. The hub shows it, sends each tap on it as
[`hub.action`](events.md#hubaction) `flow` and knows none of the client's
rules. A gateway with the feature `flow` shows it.

| Field | |
|---|---|
| `title` | 1-31 bytes: the name of what runs; `"title": null` takes the list off the hub, then only `seq` may go with it |
| `cards` | up to 12 cards in their order, the running one first |
| `choices` | `{category, game, style, break}`, each optional: up to 32 entries `{value, label}` to pick from; `value` a text or a number, each once in its list; `label` 1-31 bytes |
| `more` | 0-255: so many cards come after these |
| `add` | true: something can go in before the first card that comes |
| `free` | true: after the cards the quiz goes on with Zufallsfragen, without a fixed end |
| `undo` | 1-47 bytes: the title of the card that `undo` brings back |
| `why` | 1-95 bytes: why nothing can be changed now |
| `seq`, `note` | the answer to the tap with this number; `note` (1-95 bytes) says why the client refused it |

A card:

| Field | |
|---|---|
| `key` | 1-255, each once: names the card as long as it is in the list |
| `kind` | `question`, `game`, `standings`, `break` or `step` (anything else) |
| `title`, `line` | 1-47 bytes and 0-63 bytes: the large and the small text on the card |
| `now` | true: it runs now; at most one card, the first |
| `locked` | true: nothing on it can be changed |
| `can` | what goes with it: `up`, `down`, `skip`, `remove`, `redraw`, `category`, `style`; the hub shows only these buttons |
| `after` | true: something can go in behind it |
| `category`, `style`, `styles` | a question's category and kind now, and the kinds it can take, as `value` of `choices` |

The hub lies open on the table: put only what everybody may read into
`title` and `line`, such as the category and the keyword of a question.

Send the whole list again whenever it changes, and after every tap, also one
the client refuses, with the tap's `seq`. The bridge keeps the list and sends
the hub only what changed; after a hello of the gateway and once the hub's
own session ends it sends the whole list. Reply: `{shown}`, as for
[`hub.settings`](#hubsettings).

### `hub.flowText`

`{key, question, answers}`: the text of one card, sent when someone opens
the card at the hub ([`hub.action`](events.md#hubaction) `flow` with `do`
`open`). `question` and up to 5 `answers` are optional; leave both out for a
card without a question. The command has no field for the solution. The
bridge cuts the question to 203 bytes and each answer to 83, then the
longest text until the line fits 512 bytes. The hub shows the text on the
open card only and forgets it when the card is closed. Send it again when an
opened card gets another question and its title and line stay the same: every
hub that has the card open takes the new text. Reply: `{shown}`.

## Breakouts

See [Breakouts](breakouts.md). The plan needs a session; it ends with the
session. Each command replies with the plan `{active, rooms}`, as in
[`breakout.changed`](events.md#breakoutchanged).

### `breakout.set`

`{rooms}` or `{split}`: a new plan in place of the one before; or
`{player, room}`: one player into room `room`, or into the plenum with
`room` null.

| Argument | Type | Meaning |
|---|---|---|
| `rooms` | 1-8 rooms `{id, name, players}` | `id` 1-16 letters, digits, `_` or `-`; `name` up to 40 characters or null; `players` numbers 1-999, each in one room at most |
| `split` | `{count, players}` | deal `players` (default: every player but the lead device) at random into `count` (1-8) rooms `"1"` … `"count"` of equal size |
| `player`, `room` | number, room id or null | move one player |

### `breakout.end`

Everybody back into the plenum. Reply `{active, rooms, ended}`: `ended`
lists the rooms as they ended, with their reports.

### `breakout.report`

`{room, data}`: the result of a room, any JSON up to 16 KB. It stays with
the room until the plan ends and reaches every client in
[`breakout.changed`](events.md#breakoutchanged) as the room's `report`.
The client of a room leaves `room` out. Reply `{room}`.

## Light and sound

### `show`

What the buzzers' LEDs show besides the rounds, in one of four forms. Give
exactly one of `layers`, `flash`, `pixels` and `looks`.

| Form | With | Effect | Reply |
|---|---|---|---|
| `layers`: 0-4 layers, or null | `target` | the targeted buzzers show the layers until `layers` null or the next round other than `pause`. Only while no round runs (`bad_phase`). Up to 8 different looks stand at once (`busy`). See [Scenes](scenes.md#look-between-rounds-show-with-layers) | `{players, layers}`, as in [`show.state`](events.md#showstate) |
| `flash`: `{color, ms}` | `target` | a flash of the whole buzzer over what it shows, also over a player in direct mode; `color` default `white`, `ms` 100-2000, default 300 | `{}` |
| `pixels`: `{fill, column, ring, dot, keys}` | `player` | the whole picture of a player in direct mode (`bad_phase` for another). At most 20 updates per second per player reach the buzzer; a faster one replaces the one still waiting. See [Direct mode](direct.md#leds-show-with-pixels) | `{}` |
| `looks`: avatar number to a look, or null | | how avatars look on the buzzers' LEDs; null drops that look, avatars you leave out keep theirs | `{looks}`: how many looks the bridge keeps |

`target`: `"all"` (default: every player but the lead device) or
`{"players": [numbers]}` (up to 60).

A look of `looks`:

```json
{"looks": {"1": {"a": "#ff7000", "b": "#ffd000", "pattern": "breathe", "tempo": "slow"}, "2": null}}
```

| Field | Meaning |
|---|---|
| `a`, `b` | colours `#rrggbb`: `a` at both ends of the column, `b` in its middle |
| `pattern` | `none`, `breathe`, `wave`, `sparkle`, `flicker`, `hop`, `beat`, `shimmer` or `dash` |
| `tempo` | `slow`, `medium` or `fast`; default `medium` |

The bridge sends the looks again to a gateway that restarted. Only the
client that controls the bridge sets looks.

### `sound.play`

`{target, sound, notes}`, see [Sound](sound.md): `target` as for `show`;
either `sound`, a built-in sound (`lock`, `unlock`, `right`, `wrong`,
`winner`, `buzz`, `join`, `leave`, `start`, `end`, `tick`, `hold`, `done`,
`locate`, `beat`, `perfect`, `good`, `miss`, `hit`, `boom`, `charge`,
`fail`, `alarm`, `pop`), or `notes`, 1-16 notes `{hz, ms, to, level,
toLevel, noise}`. Buzzers without a sounder stay silent. Reply
`{players}`. The volume is [`device.set`](#deviceset) `volume`.

## Direct mode

See [Direct mode](direct.md).

### `direct.set`

`{players, on, beat, hold, tilt, count}`: who is in direct mode, and what their
buzzers do by themselves. Reply `{players, layout}`: everybody in direct
mode and `{column: 21, ring: 8, dot: 1, keys: ["up","right","down","left","center"]}`
(null before the gateway named it), plus `failed` when the gateway refused
some players.

| Argument | Meaning |
|---|---|
| `players` | the players it is about, 1-60 numbers. They play visibly, or are the lead device; at most 60 in direct mode at once |
| `on` | true takes `players` into direct mode, in one gateway line for all of them; false lets `players` (default: everyone) go back to the running round or scene |
| `beat` | `{period, color, perfect, good, keys, restart, fill, base}`, null ends it: the buzzer fills its column over each `period` (333-2000 ms) in `color` and rates every press of `keys` (default `["buzz"]`) against the full moment itself, as [`input`](events.md#input) with type `beat`. `perfect` and `good`: half the width of each window in ms, 1 ≤ `perfect` ≤ `good` ≤ half the period. `restart` true starts the beat anew now; without it a new period starts at the next full moment. `fill` `up` or `center`, `base` 0-100. See [Beat](direct.md#beat) |
| `hold` | `{key, ms, color}`, null ends it: while `key` is held the column fills over `ms` (200-5000) in `color` (default `white`), then flashes white for 0.3 s. See [Hold](direct.md#hold) |
| `tilt` | `{hz, zero}`, null ends it: the buzzer takes its posture as zero and reports how far it leans from it, at most `hz` (5-20) times a second, as [`input`](events.md#input) with type `tilt`. `zero` true makes the posture now zero again. At most 12 players at once (`busy`). See [Tilt](direct.md#tilt) |
| `count` | true or false: the buzzer sends the first press of its buzz key at once, counts the presses after it and reports their number about every 500 ms, as [`input`](events.md#input) with type `count`. See [Counting](direct.md#counting) |

`beat`, `hold`, `tilt` and `count` go with players in direct mode (`bad_phase` for
another), with `on` true or on their own; not with `on` false.

`failed` lists `{player, code}` for each player the gateway refused, e.g.
`busy`; the others are in direct mode.

```json
{"cmd": "direct.set", "args": {"players": [1, 2, 3], "on": true, "beat": {"period": 600, "color": "cyan", "perfect": 50, "good": 150}}}
```

## Simulator

Only when the bridge runs the simulator (`--simulate`); see
[Simulator](simulator.md).

| Command | Arguments | Reply |
|---|---|---|
| `sim.add` | `count` 1-200, `named` (true: plays visibly, false: chose anonymous, or the share 0-1 of visible players), `lead` (boolean), `board` (default `sim`, or a board name), `caps` (list of capability words; default the board's) | `{added}` |
| `sim.key` | `player` (number) or `mac`, `key` (`buzz`, `up`, `right`, `down`, `left`, `center`, and in direct mode `l1`, `l2`, `r1`, `r2`); without `edge` a press: down, up 80 ms later, `hold` true holds it 1 s (a command of the lead device); with `edge` (`down` or `up`) only that edge | `{}` |
| `sim.pose` | `player` or `mac`, and `orientation` (`upright`, `sideways`, `sideways-left`, `flat`; with `player` only) or `x` and `y` (-100 to 100: the tilt), or both | `{}` |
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
| `unsupported` | the gateway's firmware does not take the command or field, or a player lacks the capability (`caps`) it needs |
| `no_simulator` | `sim.*` without the simulator |
| `unknown_player` | no such player, waiting buzzer or virtual buzzer |
| `anonymous` | the player plays anonymously and takes no part in direct mode |
| `busy` | the gateway holds no more: 8 different looks of `show` with `layers`, 60 buzzers in direct mode, or 12 with tilt |

Any other refusal of the gateway keeps the gateway's code, e.g.
`session_active`, `admit_timeout`, `store_failed` or `hub_role` (the
gateway is a tutor hub, or another main hub is in reach: connect to the
main hub, see [Several hubs](../hub.md#several-hubs)) or `hub_local` (the
hub runs a session started at its screen: end it there, see
[`bridge.status`](events.md#bridgestatus) `hubLocal`) or `updating` (the
gateway installs an update: start the session once it is back). An error
caused by a gateway refusal carries `field` when the gateway named one:
`{"code": "bad_field", "message": "…", "field": "keys"}`.
