---
title: Buzzer API v1
description: Run games on the quiz buzzers from any program through a local WebSocket and HTTP API.
audience: developer
nav_order: 1
---

# Buzzer API v1

The Buzzer API lets any program on a Mac, PC or Raspberry Pi run games on
LightWitch quiz buzzers: open a session, start rounds, and get every press as
an event. Programs talk JSON over a WebSocket or plain HTTP to the **buzzer
bridge**, a small program on the same computer. The bridge talks to the
gateway (the hub, or one buzzer on a USB cable), and the gateway runs the
radio session with every buzzer.

```
your game ──WebSocket / HTTP──▶ buzzer bridge ──USB──▶ gateway ──radio──▶ buzzers
            Buzzer API v1        (this computer)        internal protocol
```

The line protocol between bridge and gateway ([usb-link.md](../usb-link.md))
is internal and may change with the firmware. Build on the Buzzer API.

## Contents

| Page | What it covers |
|---|---|
| [Quick start](quickstart.md) | the simulator, the playground and a first round in five minutes |
| [Transport](transport.md) | addresses, message envelope, `hello`, roles, HTTP, tokens, versions |
| [Commands](commands.md) | every command with its arguments, reply and errors |
| [Events](events.md) | every event with its fields |
| [Rounds](rounds.md) | the round presets, what the buzzers show, custom input rules |
| [Anonymity](anonymity.md) | the three levels visible, hidden and secret, and how players choose |
| [Simulator](simulator.md) | virtual buzzers, the playground page, testing without hardware |
| [Scenes](scenes.md) | rounds with their own key bindings and display rules, looks between rounds, flashes |
| [Sound](sound.md) | built-in sounds and notes on buzzers with a sounder, volume |
| [Figures, icons and look](customizing.md) | what your application can bring: avatars and their looks, figures and pictograms on the hub, the hub's colours and logo, and how to check what a device can do |
| [Direct mode](direct.md) | single buzzers as free LED panels with raw keys and orientation |
| [Breakouts](breakouts.md) | players in rooms: polls counted per room, a game per room, a client per room |
| [Diagnostic file](diagnose.md) | a file per run with what the gateway and the buzzers did, and markers in it |
| [JavaScript client](javascript.md) | the client library for browsers and Node |
| [Python client](python.md) | the client library for Python scripts |
| [asyncapi.yaml](asyncapi.yaml) | the machine-readable contract (AsyncAPI 3.0 with JSON Schema) |

## Terms

- **Player**: an admitted buzzer, known by its **number** (1-999) and its
  address (`buzzer`). The bridge admits the buzzers that join while login
  is open, by itself or one by one with `player.admit`
  ([Admission](commands.md#admission)).
- **Lead device**: a buzzer with the teacher role. Its keys arrive as
  `input` events with `source` `lead` and never count as answers.
- **Visible or anonymous**: every player plays visibly unless they choose
  otherwise. While the presenter asks (`session.set` with `ask`), each player chooses
  with Up (play with the device's name) or Down (play anonymously). The
  session's anonymity mode decides whether the computer keeps anonymous
  answers hidden (`hidden`, the default) or never learns who gave them
  (`secret`), see [Anonymity](anonymity.md).
- **Session**: the set of players of one game. Login open means new buzzers
  may join.
- **Round**: one question or game step. A round has a preset (`choice`,
  `votes`, `scale`, `buzz`, `letgo`, `move`, `pause`, `custom`, `scene`) and goes through the
  phases `announced` (optional), `open`, `closed`, and finally `ended` when
  the next round starts.
- **Answers** sit on the cross: 1 up, 2 right, 3 down, 4 left, 5 center.

## Design rules for games

- One input form per step for everyone, and say on screen which key to press.
- Answers keep their positions: 1 up, 2 right, 3 down, 4 left, 5 center.
  The buzzers light them in fixed direction colours (up green, right blue,
  down red, left yellow).
- Green means right. Use it for nothing else on screen.
- Show the round's clock and the count of answers, never a live distribution
  of anonymous answers.

## Running the bridge

```
cd tools/buzzer-bridge
npm install
node bin/buzzer-bridge.js --simulate 12    # without hardware
node bin/buzzer-bridge.js                  # with a gateway on USB
```

The bridge listens on `127.0.0.1:8737`. Open `http://127.0.0.1:8737/` for
the playground.
