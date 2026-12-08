---
title: Simulator
nav_order: 8
---

# Simulator

The simulator stands in for the gateway and any number of buzzers. It speaks
the gateway's line protocol and follows the same anonymity rules, so a game
that works with it works with hardware.

## Starting it

```
node bin/buzzer-bridge.js --simulate 20 --named 0.5
```

`--named` is the share of players who play visibly; the others chose
anonymous. The virtual buzzers join by themselves while login is open.

## Commands

| Command | Effect |
|---|---|
| `sim.add` `{count, named, lead, board, caps}` | more virtual buzzers: `named: true` plays visibly without a choice, `named: false` chose anonymous; `lead: true` adds a lead device; `board` and `caps` set what they report (default `sim` with the capabilities of a rev 1 buzzer), e.g. `{count: 2, board: "buzzerboard-rev2"}` |
| `sim.press` `{player, key, hold}` | presses a key of player `player` (or of `mac`); while the session asks (`session.ask`) Up and Down choose name or anonymous; `buzz` on a buzzer that has not joined lets it join; `hold: true` on the lead device sends its command (`input.action`) |
| `sim.turn` `{player, orientation}` | player `player` comes to stand `upright`, `sideways`, `sideways-left` or `flat`; the buzzer follows the round's `hold`: `auto` takes the mapping, `choose` offers it (`sim.press` with `center` takes it), the others keep it |
| `sim.crowd` `{on, minMs, maxMs}` | every player acts once per round at a random moment between `minMs` and `maxMs` after the start: a random answer, value or buzz, letting go in `letgo`, a few presses in `move` |
| `sim.list` | the virtual buzzers |

In `letgo` rounds `sim.press` with `buzz` switches between holding and
letting go. Outside a round `sim.press` with `buzz` during login says
"here" ([`buzzer.pressed`](events.md#buzzerpressed)).

Every admitted virtual buzzer reports its status every 10 s, so players stay
`online`. The simulated gateway names the
features `fleet` and `config` and answers the [Gateway](commands.md#gateway)
and [Fleet](commands.md#fleet) commands like the firmware. Outside a session
it reports the fleet status of every virtual buzzer.

## Simplifications

No radio loss or delay, no LED output, no batteries running down, no
orientation changes. Scale values via tilt come only from the crowd. The
virtual buzzers do not act on fleet commands except the charge target, and
the simulated gateway keeps no WiFi passwords.

## Playground

`http://127.0.0.1:8737/` (the bridge) or the page on the project website
runs the playground: session and round buttons, virtual buzzers to press,
the counts, a field for any command, and every event. Opened from the
website it runs the bridge and the simulator inside the page. It can also
connect to a bridge on this computer: start the bridge with
`--allow-origin <the website's origin>` and press Connect.

## Using it in tests

The bridge core and the simulator are plain JavaScript modules without
Node-only APIs. Tests can run them on a manual clock:

```js
import { createBridge, ManualClock } from './tools/buzzer-bridge/src/core/index.js';

const clock = new ManualClock();
const bridge = createBridge({ clock });
bridge.sim.add({ count: 6, named: true });
const client = { name: 'test', send: (m) => console.log(m) };
bridge.host.attach(client);
bridge.start();
clock.advance(100);
await bridge.host.run(client, 'hello', { role: 'control' });
```

See `tools/buzzer-bridge/test/` for complete examples.
