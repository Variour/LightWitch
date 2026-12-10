---
title: Breakouts
description: "Split the players into rooms: polls counted per room, a game per room, a client that controls one room, and everybody back together."
audience: developer
nav_order: 10.8
---

# Breakouts

A breakout splits the players of a session into rooms. The bridge keeps one
**room plan**: which player is in which room, and which client controls each
room. Players in no room are in the **plenum**. Every client sees the same
plan, and the plan ends with the session.

Use it for polls counted per room, for teams, and for games that run once
per room: a game draws every room on one screen, or one computer per room
connects as the client of its room.

```
                       ┌── client of room "red"  (its players, its inputs)
console (controls) ──▶ bridge ──▶ gateway ──radio──▶ every buzzer of the session
                       └── client of room "blue"
```

All rooms share the session: one radio channel, one gateway, one round at a
time. Direct mode, scenes, effects and sounds reach single players, so each
room runs its own game and pictures.

## The plan

A room is `{id, name, players, control, report}`:

| Field | Meaning |
|---|---|
| `id` | 1-16 letters, digits, `_` or `-` |
| `name` | a text of up to 40 characters, or null |
| `players` | the numbers in the room, sorted |
| `control` | the name of the client that controls the room, or null |
| `report` | the room's last result from [`breakout.report`](commands.md#breakoutreport), or null |

`state.get` carries the plan as `breakout`: `{active, rooms}`. Every change
comes as [`breakout.changed`](events.md#breakoutchanged).

The controlling client sets the plan:

- [`breakout.start`](commands.md#breakoutstart) with `rooms` sets 1-8 rooms
  with their players. With `split` `{count}` the bridge deals every player
  but the lead device at random into rooms `"1"` … `"count"` of equal size;
  `split.players` deals those numbers instead. A new `breakout.start`
  replaces the plan.
- [`breakout.move`](commands.md#breakoutmove) moves one player into a room,
  or into the plenum with `room` null.
- [`breakout.end`](commands.md#breakoutend) brings everybody back into the
  plenum. Its reply and its `breakout.changed` list the rooms as they ended,
  with their reports, as `ended`.

The plan keeps numbers. A player who joins later, or whose buzzer restarts
or goes offline, is in the room its number is in; `player.renumber` takes the
place along. A player who leaves the session (`player.left`) leaves its room
too: a buzzer that gets the number later starts in the plenum.
The lead device stays in the plenum unless a plan names it.

## Polls and rounds per room

A round runs for everybody. While a breakout runs, every
[`round.tally`](events.md#roundtally) also carries `rooms`: per room id
`{answered, players, counts}`, counted like the whole round. A poll per room
is one round for everybody, read per room. Answers that reach the bridge
only as sums (anonymity mode `secret`, or an anonymous round) count in the
round's `anonymous` field, not in a room.

Every event about one player carries `room` while a breakout runs: the room
id, or null for the plenum. Inputs with a pseudonym (`"anonymous": true`)
carry none.

## The client of a room

A client binds itself to a room with `room` in [`hello`](commands.md#hello),
or with [`control.take`](commands.md#controltake) `{room}`:

```json
{"id": 1, "cmd": "hello", "args": {"api": 1, "client": "game red", "role": "control", "room": "red"}}
```

With role `control` it controls that room. One client controls a room at a
time; another one takes it with `"force": true`. The room may come later:
a client can bind to a room id before a plan names it, and a new plan with
that id gives it its room again. A client controls either the bridge or one
room.

The client of a room may send these commands for the players of its room:

| Command | In the room |
|---|---|
| `direct.begin`, `direct.leds`, `direct.beat`, `direct.hold`, `direct.tilt`, `direct.end` | its players only; `direct.end` without `players` ends the room's players |
| `scene.set`, `scene.clear`, `effect.play`, `sound.play` | `target` `"all"` (or none) means every player of the room but the lead device |
| `breakout.report` | the result of its room |
| `sim.press`, `sim.key`, `sim.tilt`, `sim.turn` | its players, by number |

A player of another room gets `not_in_room`; any other command of the role
`control` gets `not_allowed`. Rounds, the session and the plan belong to the
client that controls the bridge.

What the client of a room gets:

- `state.get` and the reply to `hello` carry `room`. `direct` lists the
  players of its room, `tally` its room's counts, `waiting` is empty.
- `bridge.status`, `control.changed`, `session.state`, `round.state`,
  `breakout.changed`, `breakout.report`, `gateway.restarted` and the
  `player.*` events in full, so it knows every player and the whole plan.
- Inputs and other events about one player for the players of its room.
- `round.tally` as `{round, room, answered, players, counts, complete}`,
  the counts of its room; `direct.state` and `scene.state` with the players
  of its room.

With role `view` and `room` a client sees the same as the client of that
room and sends nothing: a screen per room.

## Direct mode and room changes

Direct mode belongs to the player and stays on when the player changes rooms:
the client of the new room takes the player over as it is, with its beat,
hold and tilt. After every plan change that moves a player in direct mode,
`direct.state` comes again, so each room's client sees its list.

Direct mode ends for a player who leaves a room with a client for the plenum
or for a room without a client: those players are drawn by the controlling
client. It ends before the new plan takes effect.

When a client disconnects, the players it drew leave direct mode: the client
of a room its room's players, the controlling client the players in the
plenum and in rooms without a client.

## Two ways to run a game in rooms

- **One screen for every room**: the controlling client reads `room` on
  every input and draws all rooms. No room needs a client.
- **One computer per room**: each computer connects as the client of its
  room, to the same bridge over the network
  ([Who may connect](transport.md#who-may-connect)). The console keeps the
  bridge and sets the plan; each room's game reports its result with
  `breakout.report`, and the console collects them from `breakout.end`.

## Several hubs

A main hub runs the session; tutor hubs follow it and show the same round
([Several hubs](../hub.md#several-hubs)). The room plan lives in the bridge
at the main hub's computer. A tutor hub shows the whole round, not a room.
