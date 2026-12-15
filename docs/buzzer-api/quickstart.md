---
title: Quick start
description: Start the bridge with the simulator and run a first round.
audience: developer
nav_order: 2
---

# Quick start

## 1. Start the bridge with the simulator

```
cd tools/buzzer-bridge
npm install
node bin/buzzer-bridge.js --simulate 12
```

The simulator stands in for the gateway and twelve buzzers, about half of
them playing with their name. Open `http://127.0.0.1:8737/` to see the
playground: virtual buzzers you can press, buttons for the common commands,
and every event as it arrives. The same page runs without any install in the
browser: it then runs the bridge and the simulator inside the page.

## 2. A round with curl

Each command is one HTTP POST. The reply is `{"ok":true,"data":…}` or
`{"ok":false,"error":{"code":…,"message":…}}`.

```
curl -X POST http://127.0.0.1:8737/v1/cmd/session.open
curl -X POST http://127.0.0.1:8737/v1/cmd/sim.crowd -d '{"minMs":500,"maxMs":4000}'
curl -X POST http://127.0.0.1:8737/v1/cmd/round.start -d '{"preset":"choice","answers":4}'
sleep 5
curl -X POST http://127.0.0.1:8737/v1/cmd/round.set -d '{"open":false,"reveal":"right"}'
curl http://127.0.0.1:8737/v1/state
```

`session.open` opens login; the virtual buzzers join by themselves.
`sim.crowd` lets them answer each round at random moments. The state shows
the players and the round with its counts.

## 3. Events over the WebSocket

Events only come over the WebSocket. A minimal game in JavaScript (Node 22
or a browser page served by the bridge):

```js
const ws = new WebSocket('ws://127.0.0.1:8737/v1');
let id = 0;
const send = (cmd, args = {}) => ws.send(JSON.stringify({ id: ++id, cmd, args }));

ws.onopen = () => {
  send('hello', { api: 1, client: 'my-quiz', role: 'control' });
  send('session.open');
};

ws.onmessage = (e) => {
  const m = JSON.parse(e.data);
  if (m.re !== undefined && !m.ok) console.error(m.error);
  if (m.ev === 'player.joined') console.log(`player ${m.data.number} joined`);
  if (m.ev === 'input' && m.data.type === 'choice') console.log(`player ${m.data.player}: answer ${m.data.answer}`);
  if (m.ev === 'round.tally') console.log('answers so far', m.data.counts, `${m.data.answered}/${m.data.players}`);
};

// Later: send('round.start', { preset: 'choice', answers: 4 });
```

The same in Python with the `websockets` package:

```python
import asyncio, json, websockets

async def main():
    async with websockets.connect("ws://127.0.0.1:8737/v1") as ws:
        await ws.send(json.dumps({"id": 1, "cmd": "hello", "args": {"api": 1, "client": "py", "role": "control"}}))
        await ws.send(json.dumps({"id": 2, "cmd": "session.open"}))
        await asyncio.sleep(2)
        await ws.send(json.dumps({"id": 3, "cmd": "round.start", "args": {"preset": "buzz"}}))
        async for text in ws:
            m = json.loads(text)
            if m.get("ev") == "input" and m["data"]["type"] == "buzz":
                print("first:", m["data"]["player"])
                break

asyncio.run(main())
```

## 4. With hardware

Plug in the gateway (the hub, or a buzzer with game firmware) and start the
bridge without `--simulate`. It finds the only Espressif USB port; name
another with `--port /dev/cu.usbmodem1101` (macOS), `--port COM5` (Windows)
or `--port /dev/ttyACM0` (Linux). Your game does not change.

A real buzzer joins when login is open and its player presses the big
button and plays visibly. To let players choose Up (play with name) or Down
(anonymously), send `session.set` with `{"ask": true}`, see
[Anonymity](anonymity.md#choosing).
