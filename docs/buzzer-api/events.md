---
title: Events
description: Every event the bridge sends to its clients.
audience: developer
nav_order: 5
---

# Events

Every client gets every event after its `hello`:
`{"ev": "<name>", "t": <ms since the bridge started>, "data": {…}}`.

A client bound to a [breakout room](breakouts.md#the-client-of-a-room)
gets the events of its room. While a breakout runs, every event about one
player carries `room`: its room id, or null for the plenum (not with
`"anonymous": true`).

Fields that are unknown stay `null`. Inputs of anonymous players carry the
number and `"hidden": true` (mode `hidden`, level 2), or `"anonymous": true`
and a pseudonym as `player` (mode `secret`, level 3), see
[Anonymity](anonymity.md).

The API has 15 events:

| Subject | Events |
|---|---|
| bridge and session | [`bridge.status`](#bridgestatus), [`gateway.error`](#gatewayerror), [`session.state`](#sessionstate) |
| players and devices | [`player.joined`](#playerjoined), [`player.changed`](#playerchanged), [`player.left`](#playerleft), [`device.changed`](#devicechanged) |
| rounds and inputs | [`round.state`](#roundstate), [`round.tally`](#roundtally), [`round.corrected`](#roundcorrected), [`input`](#input) |
| light, breakouts, hub, network | [`show.state`](#showstate), [`breakout.changed`](#breakoutchanged), [`hub.action`](#hubaction), [`network.pair`](#networkpair) |

## Bridge and session

### `bridge.status`

The gateway connection, the controlling client or the gateway's counters
changed: `{connected, simulated, port, firmware, version, board, mac, features, stats, detail, control}`.

| Field | Meaning |
|---|---|
| `connected` | true once the bridge knows the gateway's session state: right after the gateway's hello and its session replay. Then `state.get` shows whether a session runs on the gateway, and a client opens a new one or takes over the running one. |
| `simulated` | true for the simulator |
| `port` | the serial port, or null |
| `firmware` | the gateway's build, or null |
| `version` | the gateway's firmware version such as `1.0.0`, or null |
| `board` | the gateway's board, see [Boards](../compatibility.md#boards), or null |
| `mac` | the gateway's address, or null |
| `features` | sorted list of what the gateway can do, see below |
| `stats` | `{uptimeMs, rxFrames, txFrames, rxOverflow, dropped}`, the gateway's counters from its last ping, or null. A `bridge.status` with new counters comes at most every 10 s |
| `detail` | a human-readable line such as "connected to /dev/cu.usbmodem1101", the gateway's answer while it refuses the connection (a hub after "Laptop trennen"), or why the bridge does not use the gateway (firmware before release 1.0) |
| `control` | the name of the controlling client, or null |
| `group` | a hub only, once it named it: the group picked at the hub as a path below the hub's group folder such as `Schule/5A`, null for none. It changes only between sessions. The hub counts the questions of [`hub.question`](commands.md#hubquestion) as played in this group |
| `hubLocal` | a hub only, present and true while the hub runs a session started at its screen. The gateway then refuses game commands with `hub_local`; once that session ends there, the bridge sends its own session and round again, and `hubLocal` goes away ([At the laptop](../hub.md#at-the-laptop)). |
| `restarted` | present once, after the gateway restarted: `{round}`. The gateway lost the session, or took it up again from its memory without the running round. The bridge has sent the session and the running round again (`round`: its id, or null) and the review if it was on. Treat a buzz ranking of that round as invalid |

Every gateway has every feature but `hub`, `settings`, `poll` and `mark`,
which only a hub has. A client checks those four before a function; a feature
added after release 1.0 gets a new name here. The bridge connects only to a
gateway whose hello names version 1 or later and every feature of release
1.0 but those a hub has; it says `bye` to any other, keeps `connected` false
with the reason in `detail` and says hello again when the gateway restarts
(after an update) or the port opens again.

| Feature | The gateway |
|---|---|
| `fleet` | takes [`device.set`](commands.md#deviceset) and [`device.do`](commands.md#devicedo) for the buzzers |
| `config` | takes `device.set` for the device on the cable (`"devices": "gateway"`) |
| `mesh` | takes [`mesh.test`](commands.md#meshtest) |
| `core` | seals radio frames with the network key ([Network](commands.md#network)) |
| `hub` | is a hub: reports what it does from its own menu ([`hub.action`](#hubaction)) and takes [`hub.question`](commands.md#hubquestion) |
| `settings` | shows the client's settings on the hub ([`hub.settings`](commands.md#hubsettings)) |
| `flow` | shows the client's Ablauf on the hub, where it can be changed ([`hub.flow`](commands.md#hubflow)) |
| `poll` | shows an Abstimmung of the client with result bars ([`hub.round`](commands.md#hubround)) |
| `mark` | writes a program's marker into the hub's technical log ([`marker.set`](commands.md#markerset)) |
| `lage2` | takes the round fields `hold` and `allow` (orientation on request) |
| `latejoin` | keeps its channel while a round runs, so login can stay open for the whole session ([`session.set`](commands.md#sessionset)) |
| `room` | names the room colour of its session (`color` in [`session.state`](#sessionstate)) |
| `scene` | takes [scenes](scenes.md) |
| `direct` | takes [direct mode](direct.md) |
| `beat`, `tilt` | take beat and hold, and tilt, in [direct mode](direct.md#beat) |
| `count` | takes counting in [direct mode](direct.md#counting): the buzzer counts quick presses of its buzz key itself |
| `sound` | takes [`sound.play`](commands.md#soundplay) and `device.set` with `volume` |
| `avatar` | takes [`pick`](rounds.md#pick-everyone-picks-an-avatar) rounds, avatars in [`player.set`](commands.md#playerset) and `show` with `looks` |
| `pause` | pauses the session ([Pause](commands.md#pause)) |
| `share` | lets several people share a buzzer ([Shared buzzers](commands.md#shared-buzzers)) |
| `raise` | takes [`raise`](rounds.md#raise-raising-hands-melden) rounds and reports the help key in a session ([`input`](#input) type `help`) |

Later firmware may name more features; a client ignores names it does not
know.

### `gateway.error`

`{code, message, field}`: an error of the gateway that answers no command.
`field` is null when the gateway named none.

### `session.state`

`{active, id, login, channel, anonymity, ask, admission, review, paused, pausedBy, shared, fleet, color}`
whenever one of them changes. `id`: the session's number on the gateway (1-65535),
the same after a restart of the bridge or the client while the gateway keeps
the session; a client compares it to continue its own state. Null without a
session. `anonymity`: `hidden` or `secret`, null without a session.
`ask`: true while the players are asked to choose name or anonymous
([`session.set`](commands.md#sessionset)). `admission`: `auto` or `manual`
([Admission](commands.md#admission)), null without a session. `review`:
true while the players see the last questions on the center key
([`session.set`](commands.md#sessionset)). `paused`: true while the session
pauses ([Pause](commands.md#pause)), then `pausedBy` says who started it:
`client`, `hub` or `lead`, else null. `shared`: `off`, `ask` or `on`
([Shared buzzers](commands.md#shared-buzzers)). `fleet`: the
fleet the session invites (0: every buzzer), null without a session.
`color`: the room colour of the hub that runs the session (`turquoise`,
`green`, `yellow`, `orange`, `red`, `pink` or `blue`), as the buzzers of
that room show it; null without a session or from a gateway without the
`room` feature ([USB link](../usb-link.md#room-colour-color-in-the-session-line-owner-2026-12-10)).

## Players

### `player.joined`

A buzzer was admitted: `{number, buzzer, device, person, people, online, named, chosen, lead, battery, charging, rssi, orientation, rest, mapping, meets, firmware, version, board, caps, avatar, operator, kid}`.

| Field | Meaning |
|---|---|
| `number` | 1-999 |
| `buzzer` | the buzzer's address: stays the same when numbers change |
| `device` | the number of the buzzer; differs from `number` for the persons 2-4 at a [shared buzzer](commands.md#shared-buzzers) |
| `person` | 1-4: which person at the buzzer this player is; 1 unless buzzers are shared |
| `people` | 1-4: how many share the buzzer |
| `online` | true: heard from within the last 40 s; false at once when the buzzer is switched off |
| `named` | true: plays visibly (level 1); false: anonymously (level 2 or 3, after the anonymity mode) |
| `chosen` | true: the player chose (name or anonymous); false: no choice, plays visibly |
| `lead` | true for the lead (teacher) device |
| `battery` | percent, or null |
| `charging` | boolean: current flows into the battery (at least 20 mA); false on a cable with a full battery |
| `rssi` | signal at the gateway in dBm |
| `orientation` | how the buzzer stands: `upright`, `sideways`, `sideways-left`, `flat`, or null |
| `rest` | provisional: what the buzzer does while nobody presses a key: `still`, `restless`, `held`, `carried`, `face-down`, or null when it does not report it (older firmware, no reading yet, an anonymous round). The states come from estimated thresholds and may change; show them for diagnosis only, let no game depend on them |
| `mapping` | the key mapping in use, same values; null for a buzzer whose firmware does not report it |
| `meets` | true or false: whether the player meets the orientation the running round or pause asks for; null when it asks for none (see [Rounds](rounds.md#orientation-hold-allow)) |
| `firmware` | build id |
| `version` | firmware version such as `1.0.0` or `1.0.0-pr.522.311` |
| `board` | `buzzerboard-rev1`, `buzzerboard-rev2`, `hub-c5-lcd35`, `hub-s3-lcd35`, `sim` or `unknown` |
| `caps` | list of [capability words](../compatibility.md#capability-words) such as `["keys", "buzz", "tilt", …]` |
| `avatar` | the player's avatar 1-250 ([`pick`](rounds.md#pick-everyone-picks-an-avatar), [`player.set`](commands.md#playerset)), or null |
| `operator` | true: the player operates the application between rounds ([`player.set`](commands.md#playerset)) |
| `kid` | true: a child plays, the application balances for it ([`player.set`](commands.md#playerset)) |

### `player.changed`

`{number, …}` with the fields that changed, e.g. `{"number": 4, "named": true}`
or `{"number": 4, "online": false}`.
In the mode `hidden`, `"named": true` lifts the hiding of all that player's
answers of the session, and `"named": false` hides them again.

A buzzer switched off with its power key reports `"online": false` at once
and keeps its number. Switched on again while the session runs, it comes
back by itself with `"online": true`, without a press.

Besides the fields of `player.joined`:

| Field | Meaning |
|---|---|
| `direct` | true: the player went into [direct mode](direct.md); false: back to the session |
| `orientation` | in direct mode too: the buzzer is held in a new orientation |
| `live` | during login with no round running, and in a [pause](commands.md#pause): what the player does with the buzzer right now, for a "try your buzzer" screen. `{keys, orientation, held}`: `keys` lists the keys held down, `orientation` the key mapping in use, `held` the orientation the buzzer is held in (null for none). The state keeps no `live` |

### `player.left`

`{number}`: released, renumbered (the new number follows as
`player.joined`), left at the buzzer (buzz and centre held 3 s, firmware
from 2026-12-10), or the session ended.

### `device.changed`

What the bridge knows about one buzzer the gateway hears, player or not,
whenever it changes: `{buzzer, number, waiting, status, info, mesh}`.
`state.get` lists them all as `devices`.

| Field | Meaning |
|---|---|
| `buzzer` | its address |
| `number` | its stored number, or null |
| `waiting` | while it waits for [`player.admit`](commands.md#playeradmit) (admission `manual`): `{lead, battery, charging, firmware}`; null once admitted or the session ended |
| `status` | its latest status outside a game session, after every new report and all of them again after the gateway's hello, see below; null before the first |
| `info` | its answer to [`device.set`](commands.md#deviceset) and [`device.do`](commands.md#devicedo), and its report 2-6 s after it starts, see below; null before the first |
| `mesh` | its place in the mesh during a [`mesh.test`](commands.md#meshtest): `{parent, hops, rssi, tx, children, neighbors, battery, usb, mobile, sent, relayed, failed, switches, lost, age}` ([mesh-routing.md](../mesh-routing.md)); null before the first |

`status`:

| Field | Meaning |
|---|---|
| `state` | `active`, `charging` or `standby` |
| `battery` | percent, or null |
| `voltage` | battery voltage in mV, or null |
| `charging` | `charging`, `full`, `discharging`, `fault`, or `none` (no charger) |
| `target` | charge target, `store` or `event` |
| `usb` | USB power present |
| `wifi` | at least one WiFi network stored |
| `firmware` | build id |
| `update` | last update: `idle`, `checking`, `downloading`, `installing`, `failed` |
| `progress` | update progress 0-100 |
| `updateError` | why the last update failed (`no_wifi`, `wifi_failed`, `low_battery`, `failed`, `lookup_failed`, `no_file`, `download_failed`, `rolled_back`, `restarted`), or null |
| `error` | error bits of the charger and battery, see [usb-link.md](../usb-link.md#error-bits-err) |
| `rest` | provisional: its rest state, as in [`player.joined`](#playerjoined); null when not reported |
| `failed`, `switches` | radio counters since the buzzer started: sends without an ACK and changes of its way to the hub; null when not reported |
| `rssi` | signal of its last report at the gateway in dBm |
| `age` | seconds since that report |

`info`:

| Field | Meaning |
|---|---|
| `name` | the device name |
| `teacher`, `anonymous`, `dark`, `parked`, `session`, `identify`, `usb`, `autoUpdate` | its state: lead device, plays anonymously, dark (`light` off), parked, in a session, blinks for `identify`, on USB power, installs updates by itself |
| `orientation` | the orientation it stands in; `orientationSet` the one set with `device.set`; null for none |
| `uptimeS`, `heapKb`, `channel`, `txDbm` | uptime in s, free internal heap in KB, WiFi channel, transmit power |
| `hops` | mesh hops to the gateway, null without a route |
| `battery` | percent, null without a battery |
| `firmware`, `version`, `board`, `caps` | as in `player.joined` |
| `rssi` | signal at the gateway in dBm |

## Rounds

### `round.state`

The round started or changed:

| Field | Meaning |
|---|---|
| `round` | round id |
| `preset` | as in `round.start` |
| `phase` | `announced`, `open`, `closed`, or `ended` (the next round started, or the session ended) |
| `anonymous` | true for an anonymous round |
| `answers` | answer keys of a `choice`, `votes` or `buzz` round, e.g. `["up","right","down","left"]` |
| `votes` | the votes per player of a `votes` round |
| `scale` | `{min, max, colors, show, gaps, rainbow, via, start}` for a scale; `colors`: the zones of `round.start` with `#rrggbb` colours, or null for the default colours; `show`: `fill` or `mark` in force; `start`: the start value in force, or null |
| `players` | number of players (without the lead device) |
| `correct` | the revealed answer, if any; a list (`[1, 3]`) for several right answers |
| `winner`, `verdict`, `answering` | `buzz` rounds |
| `ended` | true for a `pause` that shows the end of a block |
| `meta` | as given to `round.start` |
| `adopted` | true for a round the bridge found running on the gateway after a restart, or one the hub started |
| `hub` | true for a round the hub started from its own menu; the hub closes and resolves it |
| `scene` | a `scene` round: the scene as given to `round.start` ([Scenes](scenes.md)); `answers` is null, a scene with `buzz` has `winner`, `verdict` and `answering` |
| `pick` | a `pick` round: `{count, cols}` ([Rounds](rounds.md#pick-everyone-picks-an-avatar)) |

### `round.tally`

The counts of a `choice`, `votes` or `scale` round, whenever they change:

| Field | Meaning |
|---|---|
| `round` | round id |
| `answered` | players with an answer (in a `votes` round: with at least one vote) |
| `players` | players in the session (without the lead device) |
| `counts` | answer (1-5) or scale value to the number of players holding it; in a `votes` round answer (1 up, 2 right, 3 down, 4 left) to the votes on it |
| `cast` | only in a `votes` round: every vote counted in `counts` |
| `complete` | true once the round is closed: `counts` then includes the anonymous answers |
| `anonymous` | null, or `{scope, answered, counts}`: `scope` is `round` (anonymous round) or `players` (players who play anonymously, hidden or secret); `answered` how many of them answered; `counts`, once `complete`, the counts of the answers that reached the bridge only as sums (mode `secret`, or an anonymous round), null while open |
| `rooms` | only while a [breakout](breakouts.md#polls-and-rounds-per-room) runs: room id to `{answered, players, counts}`, counted like the round; answers that came only as sums count in `anonymous` |

The client of a breakout room gets `{round, room, answered, players, counts, complete}`,
the counts of its room.

While the round is open, `counts` holds only the answers of visible players;
anonymous answers count in `answered` only. Late answers do not count.
Hidden answers (mode `hidden`) are not in `anonymous.counts`: they came as
input events.

### `round.corrected`

An earlier round of the session was corrected or struck, by
[`round.correct`](commands.md#roundcorrect),
[`round.strike`](commands.md#roundstrike) or somebody at the hub. The data
say how the round stands now:

| Field | Meaning |
|---|---|
| `round` | round id |
| `correct` | a `choice` round or a rainbow scale: the right answer, a list (`[1, 3]`), or null for none |
| `verdicts` | a `buzz` round: `[{player, verdict}, …]`, `verdict` `right` or `wrong`; a player without a verdict is not in it |
| `struck` | true: the round counts nowhere |
| `source` | who corrected it: `hub` (at its screen), `teacher` (the lead device, the hub's Presenter-Buzzer), `tutor` (a Tutor-Hub), `console` (a client named `game-console`) or `api` (any other client) |

Changes of the running round come as `round.state`, those made at the hub
with [`hub.action`](#hubaction) before it.

## Inputs

### `input`

Everything a player, the lead device or the device on the cable puts in:
`{type, source, …}`. `type` says what it is, `source` who gave it:
`buzzer` (a player), `lead` (the lead device) or `gateway` (a key of the
device on the cable, the presenter's remote).

| `type` | Fields | When |
|---|---|---|
| `choice` | `round, player, answer, key, ms, late` | a player answered a `choice` (answer 1-5, `key` its position) or changed the answer |
| `votes` | `round, player, votes, ms, late` | a player's votes in a `votes` round changed: `votes` the votes on up, right, down, left, in this order, `[2, 1, 0, 0]` |
| `release` | `round, player` | the player took the answer back with the center key (in a `votes` round every vote); in a `raise` round the hand went down (center key held, or the player was called on) |
| `value` | `round, player, value, ms, late` | a player's value in a `scale` |
| `buzz` | `round, player, rank, ms, late` | a player pressed in a `buzz` round. `rank` is the order of arrival at the gateway; `ms` decides who was first |
| `raise` | `round, player, rank, ms` | a player raised the hand in a `raise` round. `rank` is the place in the line: the lowest rank is next. A hand raised again gets a new, higher rank |
| `answer` | `round, player, answer, key, ms, late` | the answering player's answer in a `buzz` round with `answers` |
| `hold` | `round, player, state, rank, ms, late` | a `letgo` round. `state` is `holding`, `released` (let go after the start, at `ms`) or `out` (let go before the start) |
| `key` | `round, player, key, orientation, mark` | one key press in a `move` round, in order per player, each press once. `key` is as the player sees it (after the orientation). `mark`: the player's colour mark in this round, one colour or two (`["red"]`, `["red", "blue"]`), for every player under a pseudonym; see [anonymity.md](anonymity.md#colour-marks-in-move) |
| `key` | `player, key, edge` | a key of a player in [direct mode](direct.md) went `down` or `up`. `key` is the key as built on the board, not turned with the orientation |
| `key` | `key` | `source` `gateway`: a key of the device on the USB cable (`buzz`, `up`, `right`, `down`, `left`, `center`). Use it as the presenter's remote |
| `pick` | `round, player, at, avatar, mark` | a `pick` round. The player's frame moved to the avatar `at`, or the player took an avatar: `avatar` is the player's own, null while there is none. `mark`: the frame's colours, one or two, as on the player's ring. Every player gets one event when the round starts or they join during it |
| `action` | `player, key, hold` | `source` `lead`: a key of the lead device held for 1 s (`hold` is true; short presses go to the hub only). The center key sends none. Suggested meaning: right next, left back, buzz closes the open round, a direction held in a closed `choice` marks that answer correct and reveals it |
| `action` | `round, player, name, key` | a press of a bound key in a scene round with `action` keys ([Scenes](scenes.md#inputs-sceneinputs)), in order per player. `name` is the binding's name; `round` tells it apart from a key of the lead device |
| `beat` | `player, key, offset, period, rating, n` | a player in direct mode pressed a key of its [beat](direct.md#beat), rated by the buzzer. `offset`: ms from the full moment the press belongs to, negative = early. `period`: the period that ended in that full moment. `rating`: `perfect`, `good`, `miss`, or `double` for every further press in the same window. `n`: that full moment, counted from 1 since the beat (re)started. The key edge comes as type `key` as well |
| `tilt` | `player, x, y` | how far a player's buzzer leans from its posture at zeroing, with [tilt](direct.md#tilt) on. `x` to the right, `y` forward (away from the player), each -100 to 100 for 45° either way |
| `count` | `player, key, n` | a player in direct mode with [counting](direct.md#counting) on pressed `key` (`buzz`) `n` more times since the last report (or since the first press, which came as type `key`). Count each as one press. Reports come about every 500 ms while the player keeps pressing, and once more when counting ends |
| `press` | `buzzer, player` | someone pressed the big button of a buzzer while login is open, to join or to say "here". `player`: its number when it is a player, else null |
| `help` | `buzzer, player, seq` | someone pressed the help key of a buzzer ([hub.md](../hub.md#help-key)), in a session or outside one: once per press, at most one every 10 s per buzzer. `player`: its number when it is a player, else null; `seq`: the buzzer's running number of the press, 1-255, as the hub's technical log and the [diagnostic file](diagnose.md) have it. Show it to the presenter until seen; it names the buzzer even when its player plays anonymously |

Inputs of a round carry, where it applies, `ms` (the moment of the press in
ms since the round opened, measured on the buzzer) and `late` (the press
came after the round closed or the answer time ran out). `choice`,
`votes`, `value`, `buzz`, `answer` and `hold` carry `orientation` (as in
`player.joined`) when the gateway reports how the buzzer was held, never
with `anonymous`. Inputs of anonymous players carry `hidden` (mode
`hidden`), or `anonymous` with a pseudonym as `player` (mode `secret`,
`buzz`, `answer`, `hold`, `key` and scene `action`; then without
`orientation`).

The lead device is a remote and gives no answers.

```json
{"ev": "input", "t": 81234, "data": {"type": "choice", "source": "buzzer", "round": 7, "player": 3, "answer": 2, "key": "right", "ms": 1840, "late": false}}
```

## Light and breakouts

### `show.state`

`{players, layers}` after [`show`](commands.md#show) with `layers`, and
with `"players": "all", "layers": null` when a round ends every look:
`players` is `"all"` or the list of numbers, `layers` the layers as given
or null. See [Scenes](scenes.md#look-between-rounds-show-with-layers).

### `breakout.changed`

`{active, rooms}` on every change of the room plan: `rooms` lists
`{id, name, players, control, report}`, see
[Breakouts](breakouts.md#the-plan); `report` is what the room handed in
with [`breakout.report`](commands.md#breakoutreport), or null. When rooms
end (`breakout.end`, or the session ends), `ended` lists them as they
ended, with their reports.

## Hub

### `hub.action`

The hub (a gateway with a display) acts from its own menu, also while a
client is connected. `done: true`: the hub did it; the bridge has taken
the new state, and `session.state`, `round.state` or `player.left` follow
as usual. `done: false`: a wish for the client's next step.

| `action` | `done` | Fields |
|---|---|---|
| `close` | true | `round`: the hub closed the open round |
| `correct` | true | `round`, `correct` (answer number, or a list of them for several right answers): the hub marked it and resolved; null: it took the Auflösung back, the round stays closed |
| `verdict` | true | `round`, `player`, `verdict` (`right`, `wrong`): the hub judged the answer in a `buzz` round; `verdict` null: it took the verdict on that player back, with `player` null every one |
| `release` | true | `player`, `buzzer`: the hub released the player |
| `login` | true | `on`: the hub opened or closed login |
| `ask` | true | `on`: the hub asks the anonymous buzzers for name or anonymous (a player leaves anonymous only by its own press; asking opens login), or stopped asking |
| `mode` | true | `anonymity` (`hidden`, `secret`): the hub switched the mode |
| `end` | true | the hub ended the session after its own confirmation. The hub keeps the end of a client's session: after the bridge was away (cable, laptop asleep), the bridge ends the session on its return instead of opening it again, and this event comes then |
| `start` | true | `round`, `preset` (`choice` with 2-4 answers, `votes` with 2-4 answers, `buzz`, `raise`, `scale`), `answers` (choice, votes), `votes` (votes), `min` and `max` (scale: 1-10, 1-5 or 0-10), `anonymous`, `multi` (a Quizfrage with several right answers: `correct` comes as a list), `seconds` (the hub closes it after them and reports `close`): the hub started a round of its templates |
| `call` | true | `round`, `player` (null for nobody): the hub called a player on in a `raise` round (`answering`) |
| `next`, `back` | false | the next or previous step of the client (slide, question) |
| `setting` | false | `key`, `value`: someone picked this value at the hub for a setting of [`hub.settings`](commands.md#hubsettings), in the form the client gave it (`switch` true or false, `number` an integer, `choice` the option's `value`). The client decides: it sends `hub.settings` again with the value it keeps. Until then the hub shows the picked value as waiting, and after 3 s it shows the client's value again |
| `flow` | false | `do`, `key`, `value`, `what`, `after`, `seq`, `source`, `hub`: a tap on the client's Ablauf ([`hub.flow`](commands.md#hubflow)), see below |

`flow`: `do` says what was tapped, `key` the card it is about (left out with
`add` and `undo`). `value` is the picked entry's `value` of the list the
client gave. `source` is `hub` or `tutor` (a Tutor-Hub), `hub` its name.

| `do` | Button | What it asks for |
|---|---|---|
| `up`, `down` | Früher, Später | one place to the front or back |
| `skip` | Überspringen | leave the card out this time |
| `remove` | Entfernen | take the card out |
| `redraw` | Andere Frage | another question of the same category |
| `category` | Kategorie | another question out of the category `value` |
| `style` | Art der Frage | ask the question as `value` |
| `add` | + Zufallsfrage, + Anderes | `what` (`question`, `game`, `standings`, `break`) goes in behind the card `after`, 0: as the next one; without `after` the client finds the place. `value` picks from the list `category`, `game` or `break`; without it the client picks |
| `undo` | Rückgängig | bring back the card named in `undo` |
| `open` | Öffnen | the text of the card: answer with [`hub.flowText`](commands.md#hubflowtext) |

The client decides and answers each tap but `open` with `hub.flow` and the
tap's `seq`, also when nothing changed. Until then the hub shows the card as
waiting, after 3 s without an answer its list as before. For an `open` it
cannot answer, for example because the card left, it sends `hub.flow` with
`seq` and `note`. A pick from a list the client has replaced meanwhile gets
its answer from the bridge.

A `did` for a round the bridge does not run is dropped.

## Network

### `network.pair`

A change of the gateway's pairing ([`network.pair`](commands.md#network)):

| Field | Meaning |
|---|---|
| `phase` | `off`, `searching` (no device without a key answered yet), `showing` (the person presses the directions on the device), `done` (the device has the key) or `failed` (ended without a key: start it again) |
| `buzzer` | the device being paired, with `showing` and `done`, else null |
| `name` | its name, or null |
| `directions` | with `showing`: the four directions (`up`, `right`, `down`, `left`) to press after the device's centre key, else null |
