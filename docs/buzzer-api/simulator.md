---
title: Simulator
description: The simulator stands in for the gateway and any number of buzzers, in Node and in the browser.
audience: developer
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
| `sim.key` `{player, key, hold}` | presses a key of player `player` (or of `mac`) and lets go; while the session asks (`session.set` with `ask`) Up and Down choose name or anonymous; `buzz` on a buzzer that has not joined lets it join; `hold: true` on the lead device sends its command (`input` of type `action`) |
| `sim.key` `{player, key, edge}` | one edge of a key: `down` or `up`, so a key stays held until its `up`; `key` also `l1`, `l2`, `r2` in direct mode |
| `sim.pose` `{player, orientation}` | player `player` comes to stand `upright`, `sideways`, `sideways-left` or `flat`; the buzzer follows the round's `hold`: `auto` takes the mapping, `choose` offers it (`sim.key` with `center` takes it), the others keep it; [`player.changed`](events.md#playerchanged) with `orientation` follows, in direct mode too |
| `sim.pose` `{player, x, y}` | leans player `player`'s buzzer (or `mac`'s): `x` to the right, `y` forward, -100 to 100; with [tilt](direct.md#tilt) on, an [`input`](events.md#input) of type `tilt` reports it against the posture at zeroing |
| `sim.crowd` `{on, minMs, maxMs}` | every player acts once per round at a random moment between `minMs` and `maxMs` after the start: a random answer, value or buzz, random votes in `votes`, letting go in `letgo`, a few presses in `move`, a few moves and the centre key in `pick` |
| `sim.list` | the virtual buzzers, each with `off` (switched off with `sim.power`), its `orientation`, its `look` (below), its `volume` (0-10), the last `sound` it played (`{sound, at}` or `{notes, at}`, null for none; every virtual buzzer has a sounder), and `avatar`, `at` (the avatar under its frame in a `pick` round, else null) and `avatarLook` (the look of the avatar it shows, or null) |
| `sim.power` `{player, on}` | switches player `player`'s buzzer (or `mac`'s) off or on with its power key: off, the player is offline at once ([`player.changed`](events.md#playerchanged) with `online` false) and keeps its number; on, it comes back into the session with it |

`sim.key` with `r1` presses the help key, in a session and outside one
([`input`](events.md#input) of type `help`, at most one every 10 s per
buzzer). In a `raise` round `center` puts the hand down, as holding it for
1 s does on a buzzer.

In `votes` rounds each `sim.key` with an answer key adds a vote, and
`center` takes back every vote, as holding it for 1 s does on a buzzer.

In `letgo` rounds `sim.key` with `buzz` and no `edge` switches between
holding and letting go; with `edge` it holds with `down` and lets go with
`up`. Outside a round `sim.key` with `buzz` during login says "here"
([`input`](events.md#input) of type `press`). Outside direct mode a key
going `down` acts as a press. In [direct mode](direct.md) every edge is an
`input` of type `key`, `sim.key` without `edge` sends the key down and,
80 ms later, up, and the virtual buzzer runs its beat, hold, tilt and
counting on the bridge's clock like the firmware.

The simulated gateway is no hub: it keeps no session log, and
[`round.correct`](commands.md#roundcorrect) and
[`round.strike`](commands.md#roundstrike) act in the bridge alone, with the
same reply and event.

Every admitted virtual buzzer reports its status every 10 s, so players stay
`online`. The simulated gateway takes every command of the API, its
sessions are green (`color`), it checks every line like the firmware and
answers [`device.set`](commands.md#deviceset),
[`device.do`](commands.md#devicedo) and [`mesh.test`](commands.md#meshtest)
like the firmware. Outside a session it reports the status of every
virtual buzzer ([`device.changed`](events.md#devicechanged)).

## Looks

Each entry of `sim.list` has `look`, what the buzzer shows:

| Field | Meaning |
|---|---|
| `source` | `house` (the firmware's own display of the round), `scene-round` (the round's `show` for this state), `scene` (`show` with `layers`), `direct`, `rest` |
| `state` | the buzzer's state in the round (`announced`, `open`, `chosen`, `closed`, `right`, `wrong`, `turn`), else null |
| `layers` | `scene-round` and `scene`: the layers with colours as `#rrggbb`, `$choice` resolved, `level` `$value` as a number; zones `keys` and `all` list their lit keys under `keys` |
| `leds` | `direct`: `{column, ring, dot, keys}` in `#rrggbb`, with the beat and the hold drawn in |
| `moving` | `direct`: true while a beat runs or a hold fills; the look changes by itself |
| `flash` | the colour of a running flash (`show` with `flash`) |

Patterns stay names; the simulator runs no animation. The playground shows
each look on the picture of the buzzer (`tools/buzzer-picture`): Säule, ring,
status dot and keys in their LED colours, again and again while a look is
`moving`. In an open round of the firmware's own display the keys of the
round's `answers` are lit. The picture stays upright; the line under it
names the orientation. Its keys go down with the pointer and up when it lets
go, so holding works; L1, L2, R1, R2 are the trigger keys.

## Simplifications

No radio loss or delay, no LED animation (a beat's column fills whole
LEDs), no batteries running down. Orientation changes only with `sim.pose`.
Scale values via tilt come only from the crowd. Of the device commands the
virtual buzzers keep the charge target, orientation, park, light, role and
auto update, answer with `info` and join on `join` and `move`; the
simulated gateway keeps no WiFi passwords.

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
