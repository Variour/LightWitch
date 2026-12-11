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
await hub.closeSession();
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
    if (input.ev === 'input.choice') last.set(input.player, input.key);
    if (input.ev === 'input.release') last.delete(input.player);
  }
  for (const [player, key] of last) if (key === q.correct) score(player, 1);
}

// Who is first? The winner answers out loud.
console.log('\nBuzz round: press the big button');
const round = await hub.startBuzz();
const first = await hub.waitFor('input.buzz', (d) => d.round === round.id, 15000).catch(() => null);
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
| `control` | `control.changed` |
| `gateway` | `bridge.status`; `gateway.features` lists what the gateway can do |
| `direct` | `direct.state` |
| `breakout` | `breakout.changed` (`{active, rooms}`), `breakout.report` (the room's `report`) |

### `hub.cmd(name, args?)`

Sends any command and resolves with the reply's `data`, e.g.
`await hub.cmd('review.set', { on: true })`. All helpers below use it.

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
| `hub.openSession({channel, anonymity, ask})` | [`session.open`](commands.md#sessionopen) |
| `hub.closeSession()` | [`session.close`](commands.md#sessionclose) |
| `hub.ask(on)` | [`session.ask`](commands.md#sessionask) |
| `hub.setAnonymity(mode)` | [`session.anonymity`](commands.md#sessionanonymity) |
| `hub.endSession()` | [`session.end`](commands.md#sessionend); the session is over with `session.state` `active: false` |
| `hub.releasePlayer(n)` | [`player.release`](commands.md#playerrelease) |

Each resolves with the command's reply. See [Anonymity](anonymity.md) for
`anonymity` and `ask`.

### Rounds

| Method | Round |
|---|---|
| `hub.startRound(args)` | any [`round.start`](commands.md#roundstart), e.g. `{preset: 'custom', …}` |
| `hub.startChoice(answers = 4, options)` | `{preset: 'choice', answers, ...options}` |
| `hub.startBuzz(options)` | `{preset: 'buzz', ...options}` |
| `hub.startScale(options)` | `{preset: 'scale', ...options}` |
| `hub.startScene(scene, options)` | `{preset: 'scene', scene, ...options}` |
| `hub.startPick(count, cols, options)` | `{preset: 'pick', count, cols, ...options}` |

Each resolves with a `Round`. The presets and their options are in
[Rounds](rounds.md).

### `Round`

| Member | Meaning |
|---|---|
| `round.id` | the round id |
| `round.data` | the latest round data ([`round.state`](events.md#roundstate)) |
| `round.open()` | [`round.open`](commands.md#roundopen) |
| `round.close()` | [`round.close`](commands.md#roundclose) |
| `round.reveal(correct)` | [`round.reveal`](commands.md#roundreveal) |
| `round.winner(player, verdict?)` | [`round.winner`](commands.md#roundwinner) |
| `round.answering(player, seconds?)` | [`round.answering`](commands.md#roundanswering) |
| `round.countdown(seconds)` | [`round.countdown`](commands.md#roundcountdown) |
| `round.end()` | [`round.end`](commands.md#roundend) |
| `round.on(event, fn)` | like `hub.on`, for the events of this round only: `round.state`, `round.tally`, `input.*` |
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
| `inputs` | the round's `input.*` events in order, each as `{ev, ...data}` |

`inputs` holds what the API sent: a player who plays anonymously appears
with `hidden: true`, or not at all in the mode `secret`
([Anonymity](anonymity.md)).

### Avatars

| Method | Command |
|---|---|
| `hub.setAvatar(player, avatar)` | [`player.avatar`](commands.md#playeravatar); `avatar` null takes it away; rejects with code `taken` if another player has it |
| `hub.setLooks(looks)` | [`avatar.looks`](commands.md#avatarlooks); resolves with `{looks}` |
| `hub.setRole(player, {operator, kid})` | [`player.role`](commands.md#playerrole); a role left out stays; resolves with `{player, operator, kid}`, rejects with code `anonymous` for an operator who plays anonymously |

Players pick avatars in a [`pick`](rounds.md#pick-everyone-picks-an-avatar)
round; each player in `hub.state.players` carries its `avatar`. These need a
gateway with `'avatar'` in `hub.state.gateway.features`.

### Scenes

| Method | Command |
|---|---|
| `hub.setScene({target, show})` | `scene.set` |
| `hub.clearScene(target?)` | `scene.clear` |
| `hub.flash({target, color, ms})` | `effect.play` with `effect: 'flash'` |
| `hub.playSound({target, sound, notes})` | `sound.play` ([Sound](sound.md)) |
| `hub.setVolume(level)` | `fleet.volume` |

`target` is `'all'` (the default) or `{players: [n, …]}`. Layers, zones and
colours are described in [Scenes](scenes.md). Scenes need a gateway with
`'scene'` in `hub.state.gateway.features`.

### Direct mode

| Method | Command |
|---|---|
| `hub.beginDirect(players)` | `direct.begin`; resolves with `{players, layout}` |
| `hub.leds(player, zones)` | `direct.leds` with `zones` = `{fill, column, ring, dot, keys}` |
| `hub.beat(player, {period, color, perfect, good, keys, restart})` | `direct.beat`; `period: null` ends the beat |
| `hub.hold(player, {key, ms, color})` | `direct.hold`; `ms: null` ends the hold |
| `hub.tilt(player, {hz, zero})` | `direct.tilt`; `hz: null` ends the tilt |
| `hub.endDirect(players?)` | `direct.end`; without players for everybody in direct mode |

Players in direct mode report `input.raw`, `input.sensor` and, with a
beat, `input.beat`, with tilt, `input.tilt`; see [Direct mode](direct.md). Direct mode needs a gateway with `'direct'` in
`hub.state.gateway.features`.

### Breakouts

| Method | Command |
|---|---|
| `hub.startBreakout({rooms})` or `hub.startBreakout({split: {count, players?}})` | `breakout.start`; resolves with `{active, rooms}` |
| `hub.moveToRoom(player, room)` | `breakout.move`; `room: null` is the plenum |
| `hub.endBreakout()` | `breakout.end`; resolves with `{active, rooms, ended}` |
| `hub.reportRoom(data, room?)` | `breakout.report`; the client of a room leaves `room` out |

A client connected with `room` acts on the players of its room and gets
their events, see [Breakouts](breakouts.md#the-client-of-a-room).

### Simulator

With the bridge running `--simulate` ([Simulator](simulator.md)):

| Method | Command |
|---|---|
| `hub.sim.add({count, named, lead, board, caps})` | `sim.add` |
| `hub.sim.press(player, key)` | `sim.press`; `player` is a number, or the mac of a virtual buzzer |
| `hub.sim.key(player, key, edge)` | `sim.key`; `edge` is `'down'` or `'up'` |
| `hub.sim.tilt(player, x, y)` | `sim.tilt` |
| `hub.sim.crowd({on, minMs, maxMs})` | `sim.crowd` |
| `hub.sim.list()` | `sim.list`; resolves with the list of virtual buzzers |
| `hub.sim.turn(player, orientation)` | `sim.turn` |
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
