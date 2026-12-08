---
title: Sound
description: Built-in sounds and notes of your own on the buzzers that have a sounder, and their volume.
audience: developer
nav_order: 10.5
---

# Sound

Buzzers with a piezo sounder (Buzzerboard rev 2) play their own game sounds
(answer in, right, wrong, countdown, beat) and the sounds a game sends with
`sound.play`. Buzzers without one (every rev 1) stay silent: build the game
so that it works without sound. Firmware details: [Sound](../sound.md).

| Needs | |
|---|---|
| `sound.play`, `fleet.volume` | firmware that lists `"sound"` in `gateway.features` ([`state.get`](commands.md#stateget)), else `unsupported`; the [simulator](simulator.md) has it |

## Play a sound (`sound.play`)

`{"cmd": "sound.play", "args": {"target": "all", "sound": "right"}}`

`{"cmd": "sound.play", "args": {"target": {"players": [3]}, "notes": [{"hz": 3000, "to": 5000, "ms": 200}, {"hz": 0, "ms": 50}, {"hz": 4000, "ms": 300, "noise": true, "toLevel": 0}]}}`

| Argument | |
|---|---|
| `target` | `"all"` (default, every player but the lead device) or `{"players": [numbers]}` (up to 60) |
| `sound` | a built-in sound, see below |
| `notes` | instead of `sound`: 1-16 notes |

A note: `hz` 0 (a rest) or 200-12000, `ms` 1-5000, optional `to` (glide to
that pitch, not on a rest), `level` and `toLevel` 0-100 (fade, default 100
all through), `noise` true (random pitches around the gliding centre). The
piezo is loudest around 4000 Hz and quiet below 2000 Hz.

Players without a sounder are no error: they ignore the sound. Which
players have one is their capability `sound`
([compatibility.md](../compatibility.md)).

Reply `{players}`: `"all"` or the list. Errors: `bad_args` (also when
targets and notes do not fit one radio frame: fewer notes, or players with
lower numbers), `unknown_player`, `no_session`, `unsupported`.

Each buzzer plays at most 4 sounds at once, then 4 per second; a sound of
the buzzer's own with a higher rank (a result, locate) cuts a game sound
off. Sounds are sent twice, 30 ms apart, and not repeated after that: one
can get lost on a busy radio.

### Built-in sounds

| Sound | Meant for |
|---|---|
| `lock`, `unlock` | answer in, taken back |
| `right`, `wrong`, `winner` | results |
| `buzz` | it is your turn |
| `join`, `leave` | in, out |
| `start`, `end` | a round or phase starts, ends |
| `tick` | a clock |
| `hold`, `done` | something fills up, is full |
| `locate` | where is this buzzer (loops on its own only from the hub) |
| `beat`, `perfect`, `good`, `miss` | rhythm |
| `hit`, `boom`, `charge`, `fail`, `alarm`, `pop` | game effects |

## Volume (`fleet.volume`)

`{"cmd": "fleet.volume", "args": {"level": 4}}`: 0-10 (0 silent, default 6)
on every buzzer with a sounder, stored on the buzzer, also during a
session. Reply `{level}`.

## Rules on the buzzer

- No sound in charging mode except locate.
- Dimmed buzzers (no use for 10 minutes) play what `sound.play` sends but
  none of their own game sounds; a sound does not wake them.
- Players who play anonymously, and every buzzer in an anonymous round,
  play no sound that tells how they answered.
