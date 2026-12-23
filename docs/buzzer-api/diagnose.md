---
title: Diagnostic file
description: "A file per run with what the gateway and the buzzers did, for test runs and events: how to switch it on, what is in it, and markers that line up with the hub's technical log."
audience: developer
nav_order: 10.9
---

# Diagnostic file

The bridge can write a file that says afterwards when the gateway came and
went, which buzzer was there and how well it was heard. It is off by
default; switch it on for test runs and events (LightWitch #604).

```
node bin/buzzer-bridge.js --diagnose ./logs
```

The file knows buzzers by their number only. It holds no names, no
addresses, no questions and no answers.

## Files

Each run of the bridge writes one file into the folder,
`buzzer-YYYY-MM-DD-HHMMSS.jsonl`, named after its start. At 10 MB the run
goes on in `...-2.jsonl` and so on. When the bridge opens a file it deletes
the oldest files of this kind until the folder holds at most 100 MB with the
new one; it leaves every other file alone. A quiz evening with 30 buzzers
takes a few MB.

If the folder cannot be written, the bridge says so and ends at once. If the
disk fails later, it says so and runs on without the file.

## Lines

One JSON object per line:

```json
{"at":"2026-12-21T20:15:03.412+01:00","t":183412,"ev":"player.changed","data":{"number":7,"online":false}}
```

`at` is the computer's local time, `t` the milliseconds since the bridge
started, as in the API's events. `ev` and the fields in `data` have the
names of the API's [events](events.md) where there is one; a line holds only
what changed.

| `ev` | `data` | When |
|---|---|---|
| `bridge.started` | `api, version` | first line of a run |
| `bridge.stopped` | | last line of a run that ended in order |
| `gateway.port` | `port, detail` | the USB port changed (`port` null: gone), or something new to say about it, each text once until the next connection |
| `gateway.connected` | `port, firmware, version, board, uptimeMs, restarted` | the gateway answered the hello. `uptimeMs`: how long it has been running; `restarted`: it started again since the bridge last heard it |
| `gateway.lost` | `port, reason` | `port` (the USB port went away), `restart` (the gateway said it started), `silence` (no line for 6 s) or `refused` |
| `gateway.error` | `code, message, field` | an error of the gateway that answers no command |
| `session.state` | `active, id, channel, login, anonymity` | the session changed |
| `player.joined`, `player.left` | `number`, and on joining `lead, firmware, version, board, orientation, rest` | |
| `player.changed` | `number` with `online`, `orientation` or `rest` | one of them changed |
| `player.changed`, `device.changed` | `number, battery, charging, rssi`, and outside a session `failed, switches` | at most once a minute per buzzer |
| `device.changed` | `number, rest` | the rest state of a buzzer outside a session changed |
| `marker` | `seq, source, number, label` | a marker, see below |
| `device.events` | `number, seq, events` | the event memory of a buzzer: the last 60 s before a help mark, or all of it when it was fetched at a hub. Each event has `agoS` (seconds before the buzzer sent it), `kind` and `value` ([Event memory](../protocol.md#event-memory)) |
| `device.crash` | `number, seq, agoS, reason, pc, backtrace` | the last crash of a buzzer, sent with its event memory |

A buzzer without a number has `number` null.

### Anonymous rounds

In a session with [anonymity](anonymity.md) `secret` and in a round with
`anonymous`, a buzzer appears only as online or offline
(`player.changed` with `number` and `online`; joining and leaving count as
online and offline). Markers of a buzzer come without its number, and its
event memory stays out. After a change from `secret` to `hidden` this holds
until the running round ends.

## Markers

A marker notes a moment, for example when a tester says "now". Two sources
set one, each with a running number from 1 to 255:

- **A program** sends [`marker.set`](commands.md#markerset). The bridge
  counts the number.
- **A buzzer** whose [help key](../hub.md#help-key) is pressed. The buzzer
  counts its own number; the event [`input`](events.md#input) of type `help`
  carries it as `seq`.

A hub writes both with the same number into its
[technical log](../techlog.md) (rows `marke` and `problem`). So the file and
the log line up by the number, also when the hub has no date.

## In your own program

A program that embeds the bridge passes the file to `createBridge`:

```js
import { createBridge } from './tools/buzzer-bridge/src/core/index.js';
import { DiagnoseFile } from './tools/buzzer-bridge/src/node/diagnose-file.js';

const diagnose = new DiagnoseFile('./logs', { onError: (err) => console.error(err.message) });
const bridge = createBridge({ transport, version: '1.0.0', diagnose });
```

`diagnose` takes any object with `write(entry)` and `close()`, for example
one that collects the entries in memory in a browser. `entry` is
`{t, ev, data}`; `DiagnoseFile` adds `at`.
