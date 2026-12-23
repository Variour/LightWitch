---
title: Vibration
description: "The vibration motor of Buzzerboard rev 2: what it signals, its patterns and levels, the rules for when it runs, how the TMC2300 drives it, and the USB test for the first boards."
audience: developer
---

# Vibration

Buzzerboard rev 2 carries a coin vibration motor on J8, driven by the
TMC2300 (U10) that the board has for a small stepper. The motor speaks only
to the person holding the device and only about that device: the own input
went in, the own turn, the own result. What the whole room sees (a round
opens or closes) stays off the motor. Rev 1, the hubs and every other board
have no driver and ignore everything here. A second motor on J8's other
coil takes turns with the first ([Two motors](#two-motors)).

Code: `src/vibration/` (patterns, sequencer, rules, TMC2300 registers and
UART, driver task, player), the cue hook `Out::feel` in
`src/game/GameSounds.h` and the USB test in `src/fleet/VibrationTest.h`.
The capability `vibration` (bit 12) is in the
[compatibility registry](compatibility.md).

## Hardware

| | Rev 2 (board repo 729aae0) |
|---|---|
| Motor | coin motor LEADER LCM1027A2445F (LCSC C2759984), 10 × 2.7 mm, rated 3.0 V, range 2.7-3.3 V, starts at 2.3 V at the latest, at most 80 mA (120 mA starting), 30 Ohm |
| Connection | Vibrationsmotor B on J8 pins 3 and 4 (coil B of U10); Vibrationsmotor A, where fitted, on pins 1 and 2 (coil A) |
| Driver | U10 TMC2300 in UART mode, address 0; STEP and DIR on GND, EN on VIO |
| VIO | GPIO16 (U0TXD) through R46 1 kOhm with C79 1 µF: high runs the chip, low puts it in standby and resets its registers |
| UART | GPIO17 (U0RXD) through R44 1 kOhm, R45 10 kOhm up to VIO; one wire, 115200 baud |
| Supply | VS is VSYS, the charger's system rail |

`src/vibration/VibrationPins.h` names the pins for `BUZZERBOARD_REV` 2.

## Patterns

A pattern is a short list of pulses; strength 0 is a pause. A pulse from
rest starts with a kick at 3.3 V for the level's kick time and then holds
the level's voltage ([Levels](#levels)). A pulse's strength scales both,
and the voltage after the kick stays at 1.2 V at least. A kick pulse lasts
as long as its kick. With two motors the pulses run on the motors in the
last column; with one, every pulse runs on B.

| No. | Name | Pulses | Use | Rank | Two motors |
|---|---|---|---|---|---|
| 1 | `tap` | kick | the own input went in: answer logged in or taken back, help key, joined the session, a hold done, switched on | input | B |
| 2 | `double` | kick, pause 150, kick | this device's turn (race, called on in Melden) | input | B, A |
| 3 | `tick` | kick at 70 % | a countdown second while the own answer is still owed | tick | B |
| 4 | `right` | kick, pause 150, 300 ms | the own answer is right | result | B, A |
| 5 | `winner` | kick, pause 150, kick, pause 150, 400 ms | the race is won | result | B, A, B |
| 6 | `wrong` | 300 ms at 70 % | the own answer is wrong, soft on purpose | result | B |
| 7 | `locate` | 300 ms, pause 200, 300 ms, pause 1200, repeating | the hub shows the device | locate | B, A |

Numbers and names are part of the USB link: never renumber, only add at
the end. A pattern of the same or a higher rank cuts the running one off; a
lower one is dropped while a higher one runs. Ranks from low to high: tick,
input, result, locate.

## Levels

| Level | Name | Kick at 3.3 V | Voltage after the kick |
|---|---|---|---|
| 0 | Aus | none, also for `locate` | |
| 1 | Leicht | 80 ms | 1.5 V |
| 2 | Mittel (default) | 120 ms | 2.1 V |
| 3 | Stark | 200 ms | 3.3 V, the top of the motor's range |

The values come from a sweep by feel on the first rev 2 board, with raw
pulses of `test vibration` and the LEADER motor held to J8 by hand:

- Running from rest for 3 s, the motor was clear at 1.5 V, the lowest
  step, and strong from 2.2 V.
- After a kick of 100 ms at 3.3 V it was still felt at 1.2 V, the lowest
  step, and clear from 1.8 V.
- Single pulses at 3.3 V were weak from 20 to 80 ms, clear at 120 ms and
  strong from 200 ms.

Check them with the motor glued in place (see the USB test below).

The level is stored per device in NVS (namespace `vibe`, key `lvl`). The
hub sets it like the volume: under Alle bedienen for every device with the
motor, under Gerät > Mehr for one ([hub.md](hub.md#settings-for-all-devices)),
with the fleet op `vibration`. Over USB `config vibration` sets it as well
([usb-link.md](usb-link.md)). The device reports its level in its settings
(`SettingsReport.flags`: bit 2 `kSetVibe`, bits 3-4 the level), outside a
session and in it.

## Two motors

Vibrationsmotor B on J8 pins 3 and 4 is in every rev 2 buzzer with
vibration; Vibrationsmotor A on pins 1 and 2 is optional. The chip cannot
tell whether a motor is on a coil, so the device stores the number:
`config vibration` with `motors` 1 or 2 over USB, in NVS namespace `vibe`,
key `mot`, 1 from the start.

- One motor: every pulse runs on B, every pattern plays whole.
- Two motors: each pulse names its coil (`Pulse::coil` in `Patterns.h`).
  Every pattern starts on B; `double`, `right`, `winner` and `locate` take
  turns ([Patterns](#patterns)), the others stay on B. A pulse on the other
  motor starts from rest and kicks.
- Put a pause of at least 50 ms between pulses on different motors: the
  driver turns the sine table to the next coil in that pause
  ([Drive](#drive), step 3).
- `test vibration` plays raw steps on A, B or both together (`AB`, 71 %
  per coil, at most about 2.8 V per coil at 4.1 V VSYS).

## Rules

1. Only a device with the driver vibrates (rev 2). Rev 1, the hubs and every
   other board play nothing.
2. Level 0 is still, also for `locate`.
3. The session's Töne do not apply: a quiet room keeps its vibration, and
   only the person holding the device feels it.
4. Anonymous (an anonymous round, or a player who plays anonymously): the
   device feels the own input go in (`tap` on lock and unlock, `double` for
   the own turn), like its LEDs show the own choice. Results (`right`,
   `wrong`, `winner`) are never felt, and the personal sounds stay off as
   before ([sound.md](sound.md), rule 3).
5. Dimmed (the fleet's dimmed mode after 10 min): the game patterns stay
   off; `locate` runs.
6. Charging mode: only `locate`.
7. The console's gateway (bridge) plays no game patterns.
8. `test vibration` plays whatever the rules say.

## Events

`GameSounds` hands every cue of the device's own game to `Out::feel`,
whatever the Töne; `vibration::fromCue` picks the pattern:

| Event | Cue | Pattern |
|---|---|---|
| admitted to the session | `join` | `tap` |
| the answer is logged in / taken back | `lock` / `unlock` | `tap` |
| the race turn comes to this device, called on in Melden | `buzz` | `double` |
| a countdown runs and the device has not answered | `tick` | `tick`, once a second in the last 5 s |
| the answer review rates the round | `right`, `wrong`; race won: `winner` | the same |
| a hold is done (centre key, teacher key, direct mode) | `done` | `tap` |
| a round opens or closes, the device leaves, a hold runs, the beat and its ratings in direct mode | `start`, `end`, `leave`, `hold`, `beat`, `perfect`, `good`, `miss` | none |

Outside the game: `tap` when the power key switches the device on on
battery (with the greeting) and when the help key sets a new mark;
`locate` while the hub's identify runs, identify 0 stops it.

## Drive

The TMC2300 runs in voltage mode: PWM_OFS sets the voltage on the motor's
coil directly, without current regulation (`pwm_autoscale` 0, `PWM_GRAD` 0), so
R47 and R48 stay as fitted (0.33 Ohm). A task of its own (`vibration`,
priority 3) plays the patterns and owns the UART; callers hand patterns over
through a queue and never wait.

1. Wake for a pattern: VIO high, 5 ms for R46/C79 and the chip's start,
   then `Serial1` at 115200 baud with RX and TX on GPIO17.
2. Registers after the reset: `IHOLD_IRUN` 0x00011F1F (IRUN and IHOLD 31),
   `CHOPCONF` 0x10008001 (256 microsteps, interpolation, driver on),
   `PWMCONF` 0xC4010000 (PWM_OFS 0, about 35 kHz at 12 MHz, no
   autoscale, freewheel normal).
3. Turn: after a reset MSCNT is 0, coil A (J8 pins 1/2) at its peak and
   coil B at zero, as the first rev 2 board showed. Each coil has two
   spots where it gets the full voltage: A at MSCNT 0 and 512, B at 256 and
   768, both together (`AB`) at 128, 384, 640 and 896 with 71 % each.
   `VACTUAL` 17896 moves the table about 256 microsteps in 20 ms at a clock
   of 12 MHz (9-15 MHz by the datasheet), `VACTUAL` 0 holds it.
   `tmc::turnTo` moves the distance to the nearest spot of the coil in the
   direction the table counts, reads MSCNT back, learns direction and step
   time from it and corrects once when it ends more than 16 microsteps off.
   The wake turns to the pattern's first coil; with two motors the driver
   turns again, with the motor off, before each pulse on the other coil.
4. Brake (raw steps with `flip`): the motor off, half a turn (MSCNT +512)
   at 8 × `VACTUAL` 17896, timed in microseconds from the learned step
   time (about 5 ms); the coil then runs with its polarity reversed.
5. Pulses: `PWM_OFS` is the highest value whose coil voltage stays at or
   below the pulse's voltage: `VSYS × PWM_OFS/256 × 248/256 × share`, the
   share being the coil's sine at MSCNT, at most 255. It is written
   whenever it changes. VSYS comes from the charger's ADC (every 2 s);
   without a reading from the last 10 s the driver takes 4.6 V, which puts
   less on the motor.
6. 1.5 s after the last pattern: `PWM_OFS` 0, UART off, GPIO17 an input
   without pull, VIO low. The chip sleeps (1 µA at most by the datasheet)
   and forgets its registers; the next pattern wakes it again.

`PWM_OFS` per level and VSYS with the coil at its peak, computed by
`test/host/vibration_test.cpp`:

| VSYS | Leicht 1500 mV | Mittel 2100 mV | Stark 3300 mV |
|---|---|---|---|
| 3000 mV | 132 = 1498 mV | 184 = 2088 mV | 255 = 2894 mV |
| 3400 mV | 116 = 1492 mV | 163 = 2097 mV | 255 = 3280 mV |
| 3700 mV | 107 = 1498 mV | 149 = 2086 mV | 235 = 3290 mV |
| 4000 mV | 99 = 1498 mV | 138 = 2088 mV | 218 = 3299 mV |
| 4200 mV | 94 = 1493 mV | 132 = 2097 mV | 207 = 3289 mV |
| 4600 mV | 86 = 1497 mV | 120 = 2088 mV | 189 = 3289 mV |

The kick uses the Stark column. Below about 3.4 V VSYS, Stark and the kick
reach what VSYS allows.

Standby:

- `setup()` calls `vibration::holdStandby()` (`DriverStandby.h`) right
  after the piezo's pins: VIO low, held by the pad hold (`gpio_hold_en`)
  through restarts, crashes and deep sleep.
- The driver lifts the hold only to wake the chip (`_powerUp()`) and sets it
  again whenever the chip goes back to sleep (`_sleep()`).
- `esp_restart()` and the step before deep sleep call `silence()`: the
  motor stops at once and VIO stays low and held.
- From power-on until `setup()` the ROM drives GPIO16 (U0TXD) high; see
  [Known issues](known-issues.md#buzzerboard-rev-2-motor-driver-awake-until-setup).

The capability `vibration` follows the start: the firmware reads `IOIN`
once and reports `vibration` when the chip answers with version 0x40. The
chip cannot tell whether a motor is on J8. A board whose chip does not
answer still drives the motor, without reading back.

## USB test and first boards

`test vibration` ([usb-link.md](usb-link.md)) plays every pattern or one,
at a level and for one or two motors, or raw steps (voltage, ramp, coil,
brake; no kick, no minimum), and answers with what the chip reported. On a
board with the motor glued in place:

1. `{"ns":"test","cmd":"vibration","id":1}`: every pattern can be felt;
   the reply shows `found` and `readsOk` true and `amp` at least 950.
2. Levels 1 to 3 with `pattern` `tap` and `right`: three steps that can be
   told apart in the hand. Adjust `kickMs()` and `levelMv()` in
   `Patterns.h`; raw pulses measure the motor itself.
3. Battery current with the device idle, on this firmware and on
   1.0.0-pr.612.589, which leaves the chip running (7 mA typical in
   operation by the datasheet).
4. Pattern lengths by feel, in a quiz round with Töne Aus.
5. With Vibrationsmotor A: `motors` 2 against 1 with `double`, `right`,
   `winner` and `locate`, and raw steps on `A`, `B` and `AB`.
6. Raw steps with and without a brake step (`flip`) after a pulse.

## Not built

- Patterns from the console or a game (Buzzer API): no command yet.
- Telling a fitted motor from an empty J8.
- A brake in the patterns: only raw steps brake (`flip`).
- The number of motors on the hub: it is set over USB.
