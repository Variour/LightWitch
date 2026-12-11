---
title: Python client
description: The Python library for the Buzzer API v1, with a mini quiz, every function and its threading rules.
audience: developer
nav_order: 12
---

# Python client

`lightwitch_buzzer` runs games on the buzzers from Python. It speaks the
[Buzzer API v1](README.md) over the WebSocket, keeps the bridge's state
current, collects the events of each round and returns its result. Calls
block until the bridge answers; events arrive as callbacks on a thread of
their own.

## Install

The library lives in `tools/buzzer-client-python` and needs Python 3.9 or
later. It brings its one dependency, `websockets`:

```
pip install tools/buzzer-client-python
```

## A mini quiz

Three questions, answers on the cross, a point for each right answer. Start
the bridge with the simulator (`node bin/buzzer-bridge.js --simulate 12` in
`tools/buzzer-bridge`), or with the gateway on USB, then run the script.

```python
from lightwitch_buzzer import connect

KEYS = ["up", "right", "down", "left"]
QUESTIONS = [
    # the question, the answers on up, right, down, left, and the right key
    ("Which planet is the largest?", ["Mars", "Jupiter", "Venus", "Earth"], "right"),
    ("What is the chemical symbol of gold?", ["Au", "Ag", "Gd", "Go"], "up"),
    ("How many legs has a spider?", ["6", "10", "8", "12"], "down"),
]

with connect(client="mini-quiz") as hub:
    hub.on("player.joined", lambda player, message: print(f"player {player['number']} joined"))
    hub.open_session()
    if hub.state["simulator"]:
        hub.sim.crowd(min_ms=500, max_ms=4000)  # virtual players answer by themselves
    input("Players join with the big button. Press Enter to start.\n")
    hub.close_session()

    points = {}
    for question, answers, right in QUESTIONS:
        print(question)
        for key, answer in zip(KEYS, answers):
            print(f"  {key:>5}: {answer}")
        rnd = hub.start_choice(4)
        rnd.countdown(20)
        try:
            hub.wait_for(
                "round.tally",
                lambda t: t["round"] == rnd.id and t["answered"] == t["players"],
                timeout=20,
            )
        except TimeoutError:
            pass
        rnd.reveal(right)  # closes the round; every buzzer shows right or wrong
        result = rnd.result(timeout=5)
        print("answers:", {KEYS[int(v) - 1]: n for v, n in result["counts"].items()})

        final = {}  # player -> key of the last answer
        for i in result["inputs"]:
            if i.get("hidden") or i.get("late"):
                continue  # leave anonymous and late answers out of the points
            if i["ev"] == "input.choice":
                final[i["player"]] = i["key"]
            elif i["ev"] == "input.release":
                final.pop(i["player"], None)
        for player, key in final.items():
            if key == right:
                points[player] = points.get(player, 0) + 1

    rnd.end()
    for player, n in sorted(points.items(), key=lambda p: -p[1]):
        print(f"player {player}: {n} points")
    hub.end_session()
```

What it shows:

- `connect` says `hello` as the controlling client; `hub.state` holds the
  whole state from then on.
- The round waits until everybody answered or 20 s passed, then
  `reveal` closes it. `result` waits for the complete
  [`round.tally`](events.md#roundtally), which holds the anonymous answers
  too.
- `result["inputs"]` lists the round's input events in order. A player may
  change the answer, so the last `input.choice` counts. Answers with
  `hidden` belong to players who play anonymously: keep them out of names
  and points ([Anonymity](anonymity.md)).

## Connecting

```python
hub = connect("ws://127.0.0.1:8737/v1", client="my-quiz", role="control")
```

`connect` opens the WebSocket, sends `hello` and returns the `Hub` once the
bridge accepted it. One client controls the bridge at a time
([Transport](transport.md#hello-and-roles)): `force=True` takes control
from another client, `role="view"` connects a screen that only reads. A
bridge started with `--token` needs `token=`. Close the hub with
`hub.close()`, or use it in a `with` block. `room="red"` binds the client
to a [breakout room](breakouts.md#the-client-of-a-room).

Every timeout in the library is in **seconds** (a float); `None` waits
without limit.

## Reference

Arguments with the default `None` are left out of the command, so the
bridge's default applies. Each function returns the command's reply data
as described in [Commands](commands.md).

### `connect`

| Signature | Does |
|---|---|
| `connect(url="ws://127.0.0.1:8737/v1", *, client=None, role="control", force=False, room=None, token=None)` | connects, says `hello` and returns the `Hub`; a refused hello raises `ApiError` |

### `Hub`

| Member | Command | Returns |
|---|---|---|
| `hub.state` | | the `hello` reply (as `state.get`, plus `role`), kept current from `session.state`, `player.joined`, `player.changed`, `player.left`, `round.state`, `round.tally`, `control.changed`, `bridge.status`, `direct.state`, `breakout.changed` and `breakout.report`; each read gives a fresh copy |
| `hub.cmd(name, args=None)` | any | the reply's data; an error reply raises `ApiError` |
| `hub.on(event, fn)` | | a function that unsubscribes; `fn(data, message)` runs for every `event`, `"*"` for every event; `message` is the whole `{ev, t, data}` |
| `hub.wait_for(event, predicate=None, timeout=None)` | | the data of the next `event` whose data passes `predicate` (see [Threads](#threads)) |
| `hub.close()` | | closes the connection |
| `hub.open_session(channel=None, anonymity=None, ask=None)` | `session.open` | `{active, login, channel, anonymity, ask}` |
| `hub.close_session()` | `session.close` | as above |
| `hub.ask(on)` | `session.ask` | as above |
| `hub.set_anonymity(mode)` | `session.anonymity` | as above |
| `hub.end_session()` | `session.end` | as above; the session is over once `session.state` says `"active": false` |
| `hub.release_player(player)` | `player.release` | `{}` |
| `hub.start_round(preset, **args)` | `round.start` | a `Round`; `args` with their API names, e.g. `answers=4`, `anonymous=True`, `firstOnly=True`, `startInMs=500`, `meta={…}` |
| `hub.start_choice(answers=4, **opts)` | `round.start`, preset `choice` | a `Round` |
| `hub.start_buzz(**opts)` | preset `buzz` | a `Round` |
| `hub.start_scale(**opts)` | preset `scale` | a `Round`, e.g. `start_scale(min=1, max=10)` |
| `hub.start_scene(scene, **opts)` | preset `scene` | a `Round`, see [Scenes](scenes.md) |
| `hub.start_pick(count, cols, **opts)` | preset `pick` | a `Round`, see [Rounds](rounds.md#pick-everyone-picks-an-avatar) |
| `hub.set_avatar(player, avatar)` | `player.avatar` | `{player, avatar}`; `avatar` None takes it away; `ApiError` with code `taken` if another player has it |
| `hub.set_role(player, operator=None, kid=None)` | `player.role` | `{player, operator, kid}`; None keeps a role; `ApiError` with code `anonymous` for an operator who plays anonymously |
| `hub.set_looks(looks)` | `avatar.looks` | `{looks}`; `looks` maps an avatar number to `{"a", "b", "pattern", "tempo"}` or None |
| `hub.set_scene(show, target=None)` | `scene.set` | the reply; `target` is `"all"` or `{"players": [n, …]}` |
| `hub.clear_scene(target=None)` | `scene.clear` | the reply |
| `hub.flash(target=None, color=None, ms=None)` | `effect.play` with `effect: "flash"` | `{}` |
| `hub.play_sound(sound=None, notes=None, target=None)` | `sound.play` ([Sound](sound.md)) | `{players}` |
| `hub.set_volume(level)` | `fleet.volume` | `{level}` |
| `hub.begin_direct(players)` | `direct.begin` | `{players, layout}`, see [Direct](direct.md) |
| `hub.leds(player, *, fill=None, column=None, ring=None, dot=None, keys=None)` | `direct.leds` | `{}` |
| `hub.beat(player, period, *, color=None, perfect=None, good=None, keys=None, restart=None)` | `direct.beat` | `{}`; `period` None ends the beat, see [Beat](direct.md#beat-directbeat) |
| `hub.hold(player, ms, *, key=None, color=None)` | `direct.hold` | `{}`; `ms` None ends the hold |
| `hub.tilt(player, hz, *, zero=None)` | `direct.tilt` | `{}`; `hz` None ends the tilt, see [Tilt](direct.md#tilt-directtilt) |
| `hub.end_direct(players=None)` | `direct.end` | the reply; without `players` for everybody |
| `hub.start_breakout(rooms=None, split=None)` | `breakout.start` | `{active, rooms}`; give `rooms` (`[{"id", "name", "players"}]`) or `split` (`{"count", "players"}`), see [Breakouts](breakouts.md) |
| `hub.move_to_room(player, room)` | `breakout.move` | `{active, rooms}`; `room` None is the plenum |
| `hub.end_breakout()` | `breakout.end` | `{active, rooms, ended}` |
| `hub.report_room(data, room=None)` | `breakout.report` | `{room}`; the client of a room leaves `room` out |
| `hub.sim` | | the simulator commands, below |

### `Round`

`hub.start_round` and its shortcuts return a `Round`. Its commands act on
the bridge's running round, which is this one until it ends; a round that
has ended raises `ApiError` with the code `no_round`.

| Member | Command | Returns |
|---|---|---|
| `rnd.id` | | the round id |
| `rnd.data` | | the latest [round data](events.md#roundstate), as a copy |
| `rnd.open()` | `round.open` | round data |
| `rnd.close()` | `round.close` | round data |
| `rnd.reveal(correct)` | `round.reveal` | round data; `correct` is 1-5 or a key name |
| `rnd.winner(player, verdict=None)` | `round.winner` | round data; `player` None for none, `verdict` `right` or `wrong` |
| `rnd.answering(player, seconds=None)` | `round.answering` | round data; `player` None ends the answering |
| `rnd.countdown(seconds)` | `round.countdown` | `{seconds}` |
| `rnd.end()` | `round.end` | the data of the pause that follows |
| `rnd.on(event, fn)` | | like `hub.on`, for the events of this round only (`"*"` for all of them) |
| `rnd.wait_closed(timeout=None)` | | round data, once the phase is `closed` or `ended` |
| `rnd.result(timeout=None)` | | the result, see below |

`result` waits until the round is closed or ended. For a round with
[`round.tally`](events.md#roundtally) events (`choice`, `scale`, a `custom`
round of type `choice` or `scale`, a scene round with `choose` or `adjust`)
it also waits for the tally with `"complete": true`, unless the round
ended without closing. It returns:

| Field | Content |
|---|---|
| `round` | the round id |
| `preset` | the preset |
| `counts` | answer or value to the number of players, from the last `round.tally`; the keys are strings as in the JSON (`{"1": 4, "3": 2}`); None for a round without tally |
| `answered` | players with an answer, from the last `round.tally`; None without tally |
| `players` | players in the session, without the lead device |
| `anonymous` | `anonymous` of the last `round.tally`; None without tally |
| `inputs` | the `input.*` events of the round in order, each as `{"ev": "input.choice", **data}` |

### `hub.sim`

The commands of the [Simulator](simulator.md), for a bridge started with
`--simulate`.

| Member | Command | Returns |
|---|---|---|
| `hub.sim.add(count=None, named=None, lead=None, board=None, caps=None)` | `sim.add` | `{added}` |
| `hub.sim.press(player, key)` | `sim.press` | `{}`; `player` is a number or a buzzer's mac |
| `hub.sim.key(player, key, edge)` | `sim.key` | `{}`; `edge` is `down` or `up` |
| `hub.sim.tilt(player, x, y)` | `sim.tilt` | `{}` |
| `hub.sim.crowd(on=None, min_ms=None, max_ms=None)` | `sim.crowd` | `{on, minMs, maxMs}` |
| `hub.sim.list()` | `sim.list` | the list of virtual buzzers |
| `hub.sim.turn(player, orientation)` | `sim.turn` | the reply |
| `hub.sim.power(player, on)` | `sim.power` | `{}` |

### `ApiError`

An error reply of the bridge: `err.code` (see
[Commands](commands.md#errors)) and `err.message`.

## Threads

- Each hub runs two threads. The reader thread takes the replies and the
  events and updates `hub.state` and the rounds. The event thread runs the
  callbacks of `hub.on` and `rnd.on`, one after another, in the order of
  the events.
- A callback may call every function of the hub, `cmd` and `wait_for`
  included. Later callbacks wait while one runs: keep callbacks short and
  hand long work to a thread of your own.
- Send commands from any thread; each call waits for its own reply.
- `wait_for` takes the first matching event that arrived after the calling
  thread's last command reply or `wait_for` result. A wait right after a
  command therefore sees every event after its reply, also one that came
  in before the wait began. In a callback it starts after the event being
  handled. Events that came before a command's reply are already in
  `hub.state`.
- A round collects its events from its start on, so `rnd.result()` holds
  every input of the round, whenever you ask for it.
- `hub.state` and `rnd.data` give copies: read them again for news.
- A connection that closes ends every waiting call with `ConnectionError`.
  Connect again after the bridge restarts: the `hello` reply carries the
  whole state.
