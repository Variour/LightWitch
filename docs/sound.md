---
title: Sound
description: "The piezo sounder of Buzzerboard rev 2 with its built-in sounds, game sounds, volume, the rules for when a device plays, and how the console and games send sounds."
audience: developer
---

# Sound

Buzzerboard rev 2 has a piezo sounder. A device plays short tones for its
own game events (answer in, right, wrong, countdown) and the sounds the
console or a game sends. Rev 1 has no sounder and never gets one (owner,
2026-12-08): every game works the same without sound, and a device without
a sounder ignores every sound command. The hubs have no sounder either.

Code: `src/sound/` (cue set, sequencer, loudness, rules, driver, player)
and `src/game/GameSounds.h` (the game sounds). The device side (player, game
sounds, `QuizSound` in the participant) is built only with
`BOARD_BUZZERBOARD`; the gateway side (link command, bridge, fleet
`volume`) is built on every board, since any board can be the gateway. Radio frame 63 `QuizSound`,
fleet op 16 `volume` and the capability `sound` are in the
[compatibility registry](compatibility.md).

## Hardware

| | Rev 2 (board repo 729aae0) |
|---|---|
| Part | BZ1 Murata PKLCS1212E4001, bottom side, sound leaves sideways |
| Pins | GPIO19 (P) and GPIO20 (N), each through 1 kOhm |
| Second footprint | BZ2 at GPIO18 / GPIO21, not fitted, not driven |
| Loudest | around 4 kHz (resonance); below 2 kHz much quieter |

`src/sound/PiezoPins.h` names the pins for `BUZZERBOARD_REV` 2. An env for
rev 2 needs `-DBOARD_BUZZERBOARD -DBUZZERBOARD_REV=2`.

## Drive

Both pins run one LEDC timer at the tone's pitch (10 bit). Pin P is high for
`w` ticks from the start of each period, pin N for `w` ticks from its
middle: the piezo sees +3.3 V, 0, -3.3 V, 0, never a DC level, and no even
harmonics. The loudness follows `sin(pi * w / 1024)`; `w` 511 is the
loudest, 0 leaves both pins low. A task of its own runs the sequencer, so
glides and rests keep their timing while `loop()` draws LEDs.

Loudness = step level (0-100 %) x volume (0-10, 3 dB per step, 10 = full)
x EQ. The EQ lowers the pitches near the resonance so that every sound is
about as loud as the others. The EQ table in `src/sound/Loudness.h` is an
estimate from the datasheet curve: calibrate it on the first rev 2 device.
The USB test plays what that takes ([usb-link.md](usb-link.md), `test
sound`): `sweep` with `"eq":false` gives the piezo's own curve (measure each
step with a sound level meter at a fixed distance), the same with
`"eq":true` checks the table, `levels` checks the 3 dB steps of the volume,
and `cues` plays every built-in sound for a listening check. Then play
`right`, `wrong` and `tick` at volume 10 and 3 and adjust the table.

## Built-in sounds

Numbers and names are fixed: never renumber, only add at the end. Pitches
stay between 1.5 and 6.3 kHz.

| No. | Name | Use | Rank | Personal |
|---|---|---|---|---|
| 1 | `lock` | own answer in | input | yes |
| 2 | `unlock` | own answer taken back | input | yes |
| 3 | `right` | own answer right | result | yes |
| 4 | `wrong` | own answer wrong | result | yes |
| 5 | `winner` | race won | result | yes |
| 6 | `buzz` | the race turn comes to this device | input | yes |
| 7 | `join` | joined the session | input | |
| 8 | `leave` | left the session | input | |
| 9 | `start` | round opens | round | |
| 10 | `end` | round closes | round | |
| 11 | `tick` | last 5 s of an answer time | tick | |
| 12 | `hold` | a hold fills (rises over its time) | input | |
| 13 | `done` | the hold is full | input | |
| 14 | `locate` | the hub shows the device (loops) | locate | |
| 15 | `beat` | full moment of the beat (direct mode) | tick | |
| 16 | `perfect` | press rated perfect | input | |
| 17 | `good` | press rated good | input | |
| 18 | `miss` | press rated miss | input | |
| 19 | `hit` | game: a hit | round | |
| 20 | `boom` | game: an explosion | round | |
| 21 | `charge` | game: charging up | round | |
| 22 | `fail` | game: something breaks down | round | |
| 23 | `alarm` | game: a warning | round | |
| 24 | `pop` | game: a short pop | round | |

Switched on with the power key on battery, a device greets once with
three quiet, rising tones (about 0.25 s, owner 2026-12-15). The greeting is
no cue: it has no number and the console cannot send it. It follows the
rules of the game sounds and does not play after an update, a restart, a
wake from standby or on USB.

A sound of a higher rank cuts a lower one off; a lower one waits for
nothing and is dropped while a higher one plays. Ranks from low to high:
tick, round, input, result, locate.

## Rules

1. Only a device with a sounder plays (rev 2). Rev 1, hubs and every other
   board play nothing.
2. Volume 0 is silent, also for `locate`.
3. Personal sounds (who pressed, how it went) never play in an anonymous
   round or for a player who plays anonymously, also when the console or a
   game sends one by name.
4. Dimmed (the fleet's dimmed mode after 10 min): the device's own game
   sounds stay off; what the console or a game sends plays, and `locate`.
   A sound wakes nothing.
5. Charging mode: only `locate`.
6. The console's gateway (bridge) plays no game sounds.
7. Sounds from the console: at most 4 at once per device, then 4 per
   second.

## Game sounds

`GameSounds` watches the participant every tick and changes nothing in
it:

| Event | Sound |
|---|---|
| admitted to the session / leaving it | `join` / `leave` |
| a round opens / closes | `start` / `end` |
| choice: the bridge confirms the answer; zone scale: the centre key logs it in | `lock` |
| the answer is taken back (centre key held) | `unlock` |
| the answer review rates the round | `right`, `wrong`; race won: `winner` |
| the race turn comes to this device | `buzz` |
| a countdown runs and the device has not answered | `tick` once a second in the last 5 s |
| the centre key or a teacher key is held toward its action | `hold` over the time left, `done` when it goes off; let go early stops it |
| direct mode: full moment of the beat | `beat` |
| direct mode: a rated press | `perfect`, `good`, `miss` (`double` stays silent) |
| direct mode: the hold set with `direct.set` | `hold`, then `done` |

Töne of the session (owner, 2026-12-16): the hub's settings line sets which
of the session's sounds play, `QuizState.flags2` bits 1-2
([compatibility.md](compatibility.md#quizstate-flags2)):

| Töne | What plays |
|---|---|
| Nur Sieger (the hub's default) | `right` and `winner` only: whoever is right or wins the race |
| Alle (also from a console or an older bridge, which send 0) | every sound of the table |
| Aus | none |

`join` waits for the session's first state, so a device admitted to a
session set to Nur Sieger or Aus stays silent. Sounds from the console and
games are not affected.

## From the console and games

USB link (cap `sound`, [usb-link.md](usb-link.md)): `game sound` with
`targets` and either `sound` (name or number) or `notes` (1-16 steps).
Buzzer API: [`sound.play`](buzzer-api/sound.md). The bridge sends one
`QuizSound` frame twice, 30 ms apart, with one `seq`; a device plays each
`seq` once. A new sound takes the place of the repeat of the one before.

A note is `{hz, ms, to, level, toLevel, noise}`: `hz` 0 is a rest, else
200-12000; `to` glides to that pitch; `level` and `toLevel` 0-100 % fade;
`noise` plays random pitches around the gliding centre (crashes,
explosions).

## Volume and locate

- `fleet volume` (op 16, `level` 0-10, default 2): stored per device, also
  reaches devices in a session; a Buzzerboard bridge sets its own volume
  too. Devices without a sounder keep nothing. The hub sets it as the
  standard Lautstärke of Alle Geräte or for one device under Mehr
  ([hub.md](hub.md#settings-for-all-devices)); each device reports its
  volume back in `FleetStatus` and `QuizStatus`.
- `identify` from the hub plays `locate` for as long as the device blinks;
  identify 0 stops it.

## Not built

- The hub's ES8311 speaker (Waveshare C5 and S3 boards): pins not known yet.
- Sound rules per round state (`state -> sound` in
  [game-building-blocks.md](game-building-blocks.md)): the built-in game
  sounds cover the quiz for now.
- A device reporting the capability `sound`: comes with the device
  description of [protocol 1.0](protocol.md).
