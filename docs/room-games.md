---
title: Without a session
description: "Feedback at the exit and two small games for the room, started at the hub without a session and without a laptop."
audience: user
---

# Without a session

Three things the buzzers do without a session and without a laptop
(#594, #595). They start at the hub from one key, "Ohne Sitzung": it stands
beside "Sitzung starten" in Jetzt.

| On the hub | What it is |
|---|---|
| [Feedback](#feedback) | up to three buzzers hang on the wall and count presses in red, yellow and green, also with the hub switched off |
| [Finde deine Gruppe](#finde-deine-gruppe) | deals everybody into 2 to 6 groups |
| [Farben-Crash](#farben-crash) | two people with the same colour bump their buzzers, everybody together collects Treffer |

A Haupt-Hub offers them outside a session. Every buzzer needs a firmware
that knows them: update the ones that stay dark ([Update every
device](hub.md#update-every-device)).

## Feedback

Hang three buzzers beside the exit and let people press one on their way
out: red, yellow or green. The question is your own sheet of paper beside
them.

### Set it up

1. "Ohne Sitzung", "Feedback".
2. Choose how many buzzers you hang up: 1, 2 or 3 (3 is chosen).
3. The free buzzers light up red. Press the Großer Knopf on the one that
   shall be red, then on the next for yellow and the next for green.
4. "Starten". Hang them up. The hub can leave the room or be switched off.

| Buzzers | Colours |
|---|---|
| 3 | red, yellow, green; any key counts |
| 2 | red, green; any key counts |
| 1 | all three on one buzzer: Hoch green, Links yellow, Runter red, each key lit in its colour |

The Säule tells the colours apart without seeing colours: a third of it for
red, two thirds for yellow, all of it for green.

### While it runs

- Each press counts once. The buzzer thanks with a light that runs up the
  Säule and stays in the colour pressed; for 1.5 s after a press it takes no
  other one.
- The glow breathes slowly and goes down to about a third of the brightness
  when nobody has pressed for a minute.
- Off, a restart and an empty battery keep the counts. An abrupt loss of
  power takes at most the last 4 presses of up to a minute with it.
- The buzzers stay out of sessions. Start one with the others at any time;
  Geräte shows the Feedback-Buzzers with the word "Feedback", and they do
  not count as missing.
- One charge lasts about 35 hours, about 30 from 80 %. This is an estimate:
  about 120 mA from the values in [techlog.md](techlog.md#runtime-on-the-hub)
  (170 mA in an open round, less half of the receiver's time and most of the
  light) and 4500 mAh. A buzzer on a charging cable counts as well.

### Read and end it

"Ohne Sitzung" reads "Feedback 14" while it runs: the presses in all. A tap
opens the counts per colour. Beside each buzzer stands how fresh its count
is: "aktuell", "vor 12 min gelesen" or "nicht erreichbar" with the time of
the last reading. Bring the hub close to read a buzzer out of reach. The hub
asks once a minute outside a session, and a buzzer reports within 2 s of a
press.

- "Beenden und speichern" fetches the last counts, writes them to the
  SD-Karte and frees the buzzers. The result stands in
  [Protokoll](hub.md#session-log) of the picked group as "Feedback, 14
  Rückmeldungen", in a folder of its own.
- "Verwerfen" deletes the counts and frees the buzzers, after a question.
- A buzzer out of reach at the end becomes free when this hub hears it
  again. The saved result holds its last count the hub read.

The counts are sums per colour. No name, no time of a single press and no
buzzer number is stored.

### Without its hub

Another main hub of the same Funknetz reads Feedback-Buzzers too, as long as
it has no Feedback of its own.

With no hub at all: hold the Großer Knopf and Mitte together for 5 seconds.
The Säule fills, and the buzzer is a normal one again. Its counts are gone
with that, so read them at a hub first. Held a second time the same keys
bring the buzzer [to another hub](hub.md#buzzers-of-another-hub).

## Finde deine Gruppe

1. "Ohne Sitzung", "Finde deine Gruppe".
2. Choose 2 to 6 groups, then "Einteilen".
3. Every buzzer awake lights in the colour of its group. The strokes in the
   Säule are the group's number, so it works without seeing colours too.

The groups differ in size by one at most. With fewer than two buzzers for
each group the hub makes fewer groups. The hub shows how many buzzers each
group has. "Neu mischen" deals again, "Fertig" makes the buzzers normal.
Starting a session ends the groups as well. Out of the hub's reach a buzzer
shows its group for ten more minutes.

## Farben-Crash

1. "Ohne Sitzung", "Farben-Crash".
2. Choose 1, 2 or 3 minutes, then "Starten".
3. Every buzzer lights in a colour. Find somebody with the same colour and
   bump the two buzzers together gently.
4. Both celebrate and get a new colour. The hub counts one Treffer.

There is one total for everybody: the room plays together, nobody ranks. The
hub shows the total and the time left. In the last ten seconds the buzzers
pulse. Everybody always has a partner: each colour in play is on at least
two buzzers.

A bump counts when both buzzers feel a shock within a short time, show the
same colour and hear each other very strongly. With three at once the pair
that hears each other best counts.

## For developers

| File | What it holds |
|---|---|
| `src/fleet/AsideBuzzer.h` | the buzzer: presses, storage, shocks, its frames |
| `src/fleet/AsideRender.h` | its light |
| `src/display/HubAside.h` | the hub: setting up, reading, ending, both games |
| `src/display/HubAsideDeal.h` | dealing groups and colours, matching bumps |
| `src/display/HubAsideWords.h`, `HubAsideSheet.h` | the hub's texts and screens |
| `test/host/aside_test.cpp` | hub and buzzers in one simulated room |

The buzzer side is compiled for the Buzzerboards only (`FEATURE_GAME`).

### Storage

A Feedback-Buzzer keeps its counts in RTC memory after each press and in NVS
(`aside` in the fleet module's namespace) after 5 presses, a minute after the
first unsaved one, and right before it switches off. The hub keeps which
buzzers belong to Feedback and their last counts in NVS `hubaside`, at most
once a minute.

### Radio

Frame `FleetAside` (type 70, [compatibility.md](compatibility.md#fleetaside)),
sealed like every core frame. The hub's go down over the relays, the
buzzers' go up. A device with an older firmware passes them on and ignores
them itself.

| Sender | When |
|---|---|
| hub, Feedback | once a second while it is set up, every 0.65 s for up to 10 s at the start, one question a minute outside a session, every 0.7 s for up to 4 s at the end |
| hub, games | a call of 2.5 s, the deal three times, every group again each 5 s, every colour each 2.5 s |
| Feedback-Buzzer | one report within 2 s after presses and one repeat after 20 s; the answer to the question |
| buzzer in Farben-Crash | three frames within 160 ms after a shock, nothing without one |

A Feedback-Buzzer's radio rests as in standby (it listens half of the time),
and it does not relay for others.

### Thresholds of Farben-Crash

All of them are provisional until they are measured on real buzzers.

| Constant | Value | Meaning |
|---|---|---|
| `TAP_THS_562MG` (`Imu.h`) | 562 mg | the shock the sensor reports |
| `kBumpWindowMs` | 150 ms | the two shocks of one bump are at most this far apart |
| `kBumpNearDbm` | -40 dBm | the other buzzer is heard at least this strong |
| `kBumpMutualDb` | 6 dB | advantage of a pair in which each hears the other, against a third buzzer |
| `kBumpSettleMs` | 220 ms | the hub waits this long after the second shock for the repeats |
| `kBumpLockMs` | 1 s | time after a shock before the same buzzer reports another |

Each frame carries the age of its shock, so the buzzers and the hub need no
common clock. Tap buzzers of both builds together in the hand, on a table and
through a sleeve, and set the values from what the hub reads.
