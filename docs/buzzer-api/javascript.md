---
title: JavaScript client
description: A JavaScript library for the Buzzer API that runs in browser pages and in Node.
audience: developer
nav_order: 11
---

# JavaScript client

`tools/buzzer-client-js` wraps the Buzzer API v1 for JavaScript: it sends
commands and matches their replies, delivers events, keeps the state current
and turns a round into one object with its own events and its result. It has
no dependencies and runs unchanged in browser pages and in Node 22 or later;
Node 20 needs the `ws` package. It speaks the API described in
[Transport](transport.md), [Commands](commands.md) and [Events](events.md),
so everything there applies.

## Install

In Node, install the folder from a checkout of the repository:

```
npm install path/to/LightWitch/tools/buzzer-client-js
```

```js
import { connect } from 'lightwitch-buzzer-client';
```

In a browser page, copy `tools/buzzer-client-js/src/` beside the page and
import `./src/index.js` (see [In a browser page](#in-a-browser-page)).

## A mini quiz

Start the bridge with the simulator (`node bin/buzzer-bridge.js --simulate 12`
in `tools/buzzer-bridge`), save this as `quiz.mjs` and run `node quiz.mjs`. It
opens login, asks three questions, plays one buzz round and prints the
points of the players who play visibly. With hardware, start the bridge
without `--simulate`; the quiz stays the same.

```js
import { connect } from 'lightwitch-buzzer-client';

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const KEYS = ['up', 'right', 'down', 'left'];
const questions = [
  { text: 'Which planet is closest to the sun?', answers: ['Mercury', 'Venus', 'Mars', 'Jupiter'], correct: 'up' },
  { text: 'How many legs does a spider have?', answers: ['6', '8', '10', '12'], correct: 'right' },
  { text: 'Which gas do plants take in?', answers: ['Oxygen', 'Nitrogen', 'Carbon dioxide', 'Helium'], correct: 'down' },
];

const hub = await connect('ws://127.0.0.1:8737/v1', { client: 'mini-quiz' });
const points = new Map(); // player number -> points, visible players only
const score = (player, n) => points.set(player, (points.get(player) ?? 0) + n);

// Login: every buzzer that presses the big button joins.
hub.on('player.joined', (p) => console.log(`player ${p.number} joined`));
await hub.openSession();
if (hub.state.simulator) await hub.sim.crowd({ minMs: 500, maxMs: 4000 });
await sleep(5000);
await hub.setSession({ login: false });
console.log(`${hub.state.players.length} players`);

for (const q of questions) {
  console.log(`\n${q.text}`);
  q.answers.forEach((answer, i) => console.log(`  ${KEYS[i]}: ${answer}`));
  const round = await hub.startChoice(4, { meta: { question: q.text } });
  round.on('round.tally', (t) => console.log(`  ${t.answered} of ${t.players} answered`));
  await round.countdown(8);
  await sleep(8000);
  await round.close();
  const result = await round.result(5000);
  await round.reveal(q.correct);
  console.log('  answers:', result.counts);

  // The last answer of each player counts; hidden players get no points on screen.
  const last = new Map();
  for (const input of result.inputs) {
    if (input.hidden || input.late) continue;
    if (input.type === 'choice') last.set(input.player, input.key);
    if (input.type === 'release') last.delete(input.player);
  }
  for (const [player, key] of last) if (key === q.correct) score(player, 1);
}

// Who is first? The winner answers out loud.
console.log('\nBuzz round: press the big button');
const round = await hub.startBuzz();
const first = await hub.waitFor('input', (d) => d.type === 'buzz' && d.round === round.id, 15000).catch(() => null);
if (first) {
  await round.answering(first.player, 10);
  await sleep(3000);
  await round.winner(first.player, 'right');
  if (!first.anonymous && !first.hidden) score(first.player, 2);
}
await round.end();

console.log('\nPoints:', [...points].sort((a, b) => b[1] - a[1]));
const over = hub.waitFor('session.state', (s) => !s.active, 10000);
await hub.endSession();
await over;
await hub.close();
```

## Connecting

```js
const hub = await connect(url, { client, role, force, room, token, WebSocket });
```

| Option | Meaning |
|---|---|
| `url` | the API's WebSocket address, default `ws://127.0.0.1:8737/v1` |
| `client` | name shown to other clients, up to 64 characters |
| `role` | `control` (default) runs the game; `view` only reads, for screens and logs |
| `force` | `true` takes control from another client |
| `room` | binds the client to a [breakout room](breakouts.md#the-client-of-a-room): with `control` it controls that room |
| `token` | the bridge's `--token`, sent as `?token=` |
| `WebSocket` | the WebSocket class to use, default `globalThis.WebSocket` |

`connect` resolves with the hub once `hello` succeeded; `hub.state` then holds
the reply. One client controls the bridge at a time
([Transport](transport.md#hello-and-roles)): a second `control` client passes
`force: true` to take over.

## Errors

Every command that the bridge refuses rejects with an `ApiError`:

```js
import { ApiError } from 'lightwitch-buzzer-client';

try {
  await hub.startRound({ preset: 'choice', answers: 6 });
} catch (err) {
  if (err instanceof ApiError) console.log(err.code, err.message); // bad_args answers must be 2-5
}
```

`code` is one of the codes in [Commands](commands.md#errors), or one of the
client's own:

| Code | Meaning |
|---|---|
| `timeout` | a wait with `timeoutMs` ran out |
| `closed` | the connection is closed; pending commands and waits end with it |

## Reference

### `connect(url?, options?)`

Connects and says `hello`; resolves with a `Hub`. See [Connecting](#connecting).

### `hub.state`

The state as [`state.get`](commands.md#stateget) gives it, plus `role`. The
hub keeps it current from events:

| Field | Follows |
|---|---|
| `session` | `session.state` |
| `players` | `player.joined`, `player.changed`, `player.left` (sorted by number) |
| `round` | `round.state` (null once the round has ended without a new one) |
| `tally` | `round.tally` of the running round (null at the start of each round) |
| `gateway` | `bridge.status`, with `control`: the name of the controlling client |
| `direct` | `player.changed` with `direct` |
| `devices` | `device.changed` (sorted by address) |
| `breakout` | `breakout.changed` (`{active, rooms}`, each room with its `report`) |

The state keeps no `live` of `player.changed` and no `restarted` of
`bridge.status`; read them with `hub.on`.

### `hub.cmd(name, args?)`

Sends any command and resolves with the reply's `data`, e.g.
`await hub.cmd('state.get', { gateway: true })`. All helpers below use it.

### `hub.on(event, fn)`

Calls `fn(data, message)` for every event with this name; `'*'` for every
event. `message` is the whole event `{ev, t, data}`. Returns a function that
unsubscribes.

### `hub.waitFor(event, predicate?, timeoutMs?)`

Resolves with the data of the next event with this name (`'*'`: any event)
for which `predicate(data, message)` returns true. Without `timeoutMs` it
waits without limit. Set up the wait before the command that causes the
event:

```js
const left = hub.waitFor('player.left', (d) => d.number === 7, 3000);
await hub.releasePlayer(7);
await left;
```

### `hub.close()`

Closes the connection; resolves once it is closed.

### Session

| Method | Command |
|---|---|
| `hub.openSession({channel, anonymity, ask, admission})` | [`session.open`](commands.md#sessionopen) |
| `hub.setSession({login, admission, anonymity, ask, review, paused, hold, shared})` | [`session.set`](commands.md#sessionset), e.g. `{login: false}` closes login, `{paused: true}` [pauses](commands.md#pause), `{shared: 'ask'}` lets people [share a buzzer](commands.md#shared-buzzers) |
| `hub.endSession()` | [`session.end`](commands.md#sessionend); the session is over with `session.state` `active: false` |
| `hub.setPlayer(n, {number, avatar, operator, kid})` | [`player.set`](commands.md#playerset); `avatar` null takes it away; a role left out stays; rejects with code `taken` if another player has the avatar, `anonymous` for an operator who plays anonymously |
| `hub.releasePlayer(n)` | [`player.release`](commands.md#playerrelease) |

Each resolves with the command's reply. See [Anonymity](anonymity.md) for
`anonymity` and `ask`.

### Rounds

| Method | Round |
|---|---|
| `hub.startRound(args)` | any [`round.start`](commands.md#roundstart), e.g. `{preset: 'custom', …}` |
| `hub.startChoice(answers = 4, options)` | `{preset: 'choice', answers, ...options}` |
| `hub.startVotes(votes = 3, answers = 4, options)` | `{preset: 'votes', votes, answers, ...options}` |
| `hub.startBuzz(options)` | `{preset: 'buzz', ...options}` |
| `hub.startRaise(options)` | `{preset: 'raise', ...options}` |
| `hub.startScale(options)` | `{preset: 'scale', ...options}` |
| `hub.startScene(scene, options)` | `{preset: 'scene', scene, ...options}` |
| `hub.startPick(count, cols, options)` | `{preset: 'pick', count, cols, ...options}` |

Each resolves with a `Round`. The presets and their options are in
[Rounds](rounds.md).

Correct an earlier round of the session by its id; every client hears it as
[`round.corrected`](events.md#roundcorrected):

| Method | Command |
|---|---|
| `hub.correctRound(id, correct)` | [`round.correct`](commands.md#roundcorrect) with the right answers, null for none |
| `hub.correctVerdict(id, player, verdict)` | `round.correct` with the verdict on one player of a `buzz` round, null takes it back |
| `hub.strikeRound(id, on = true)` | [`round.strike`](commands.md#roundstrike); `on` false lets the round count again |

### `Round`

| Member | Meaning |
|---|---|
| `round.id` | the round id |
| `round.data` | the latest round data ([`round.state`](events.md#roundstate)) |
| `round.set(fields)` | [`round.set`](commands.md#roundset) with any of its fields |
| `round.open(startInMs?)` | `round.set` with `open: true` |
| `round.close()` | `round.set` with `open: false` |
| `round.reveal(correct)` | `round.set` with `reveal`; null takes it back |
| `round.winner(player, verdict?)` | `round.set` with `winner` and `verdict` |
| `round.answering(player, seconds?)` | `round.set` with `answering` and `seconds`; in a `raise` round it calls the player on |
| `round.countdown(seconds)` | `round.set` with `countdown` |
| `round.end(ended?)` | `round.start` with the preset `pause` |
| `round.on(event, fn)` | like `hub.on`, for the events of this round only: `round.state`, `round.tally`, `input` |
| `round.waitClosed(timeoutMs?)` | resolves with the round data once the round is closed or has ended |
| `round.result(timeoutMs?)` | resolves with the result, see below |

The commands act on the bridge's running round: use them while this round
runs.

`round.result()` waits until the round is closed, and for a round with
counts (`choice`, `scale`, a `custom` round of type `choice` or `scale`, a
scene with `choose` or `adjust`) until [`round.tally`](events.md#roundtally)
says `complete: true`. A round that ended (the next round started, or the
session ended) gives its result at once. The result:

| Field | Meaning |
|---|---|
| `round` | the round id |
| `preset` | the preset |
| `counts` | answer or value to the number of players, from the last `round.tally`; null for rounds without counts |
| `answered` | players with an answer, from the last `round.tally`; null for rounds without counts |
| `players` | players in the session, without the lead device |
| `anonymous` | as in the last `round.tally`, else null |
| `inputs` | the data of the round's `input` events in order, each with its `type` and `source` |

`inputs` holds what the API sent: a player who plays anonymously appears
with `hidden: true`, or not at all in the mode `secret`
([Anonymity](anonymity.md)).

### Light and sound

| Method | Command |
|---|---|
| `hub.show({target, layers})` | [`show`](commands.md#show) with layers between rounds; `layers: null` takes them away |
| `hub.show({target, flash: {color, ms}})` | `show` with a flash |
| `hub.show({player, pixels})` | `show` with the picture of a player in direct mode |
| `hub.show({looks})` | `show` with the looks of avatars; resolves with `{looks}` |
| `hub.playSound({target, sound, notes})` | `sound.play` ([Sound](sound.md)) |

`target` is `'all'` (the default) or `{players: [n, …]}`. Layers, zones and
colours are described in [Scenes](scenes.md). Players pick avatars in a
[`pick`](rounds.md#pick-everyone-picks-an-avatar) round; each player in
`hub.state.players` carries its `avatar`.

### Direct mode

| Method | Command |
|---|---|
| `hub.setDirect({players, on: true})` | [`direct.set`](commands.md#directset); resolves with `{players, layout}`, plus `failed` |
| `hub.setDirect({players, beat, hold, tilt, count})` | `direct.set`; `null` ends beat, hold and tilt, `count: false` counting |
| `hub.setDirect({on: false})` | `direct.set`; without `players` for everybody in direct mode |

Players in direct mode report `input` of type `key` and, with a beat,
`beat`, with tilt, `tilt`, with counting, `count`, and `player.changed`
with `orientation`; see
[Direct mode](direct.md).

### Devices

| Method | Command |
|---|---|
| `hub.setDevices(devices, fields)` | [`device.set`](commands.md#deviceset), e.g. `hub.setDevices('all', {volume: 4})` |
| `hub.doDevices(devices, action, options)` | [`device.do`](commands.md#devicedo), e.g. `hub.doDevices(['02:00:00:00:00:11'], 'identify', {seconds: 5})` |
| `hub.meshTest({mode, seconds})` | [`mesh.test`](commands.md#meshtest) |
| `hub.setMarker(label)` | [`marker.set`](commands.md#markerset), e.g. `hub.setMarker('test-3')` |

`devices` is `'gateway'`, `'all'` or a list of buzzer addresses. The
answers of the buzzers land in `hub.state.devices`.

### Breakouts

| Method | Command |
|---|---|
| `hub.setBreakout({rooms})` or `hub.setBreakout({split: {count, players?}})` | [`breakout.set`](commands.md#breakoutset); resolves with `{active, rooms}` |
| `hub.setBreakout({player, room})` | `breakout.set`; `room: null` is the plenum |
| `hub.endBreakout()` | `breakout.end`; resolves with `{active, rooms, ended}` |
| `hub.reportRoom(data, room?)` | `breakout.report`; the client of a room leaves `room` out |

A client connected with `room` acts on the players of its room and gets
their events, see [Breakouts](breakouts.md#the-client-of-a-room).

### Simulator

With the bridge running `--simulate` ([Simulator](simulator.md)):

| Method | Command |
|---|---|
| `hub.sim.add({count, named, lead, board, caps})` | `sim.add` |
| `hub.sim.press(player, key, {hold})` | `sim.key` without `edge`; `player` is a number, or the mac of a virtual buzzer |
| `hub.sim.key(player, key, edge)` | `sim.key`; `edge` is `'down'` or `'up'` |
| `hub.sim.pose(player, {orientation, x, y})` | `sim.pose` |
| `hub.sim.crowd({on, minMs, maxMs})` | `sim.crowd` |
| `hub.sim.list()` | `sim.list`; resolves with the list of virtual buzzers |
| `hub.sim.power(player, on)` | `sim.power` |

### `ApiError`

`err.code` and `err.message`, see [Errors](#errors).

## In a browser page

A page may use the API from the bridge's own origin, or from an origin the
bridge allows with `--allow-origin` ([Transport](transport.md#who-may-connect)).
This screen shows the answers of each round as they come in; it connects with
the role `view`, so the game keeps control:

```html
<!doctype html>
<p id="status">connecting…</p>
<script type="module">
  import { connect } from './src/index.js';

  const status = document.querySelector('#status');
  const hub = await connect('ws://127.0.0.1:8737/v1', { client: 'screen', role: 'view' });
  const show = () => {
    const t = hub.state.tally;
    status.textContent = t ? `${t.answered} of ${t.players} answered` : `${hub.state.players.length} players`;
  };
  hub.on('*', show);
  show();
</script>
```

Serve the page and `src/` from one folder with any static web server, e.g.
`python3 -m http.server 8000`, and start the bridge with
`--allow-origin http://localhost:8000` (the page's origin).

## In Node 20

Node 20 has no built-in WebSocket. Install the `ws` package and pass its
class:

```js
import WebSocket from 'ws';
import { connect } from 'lightwitch-buzzer-client';

const hub = await connect('ws://127.0.0.1:8737/v1', { client: 'my-quiz', WebSocket });
```
