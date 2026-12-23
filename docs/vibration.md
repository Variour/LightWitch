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
have no driver and ignore everything here.

Code: `src/vibration/` (patterns, sequencer, rules, TMC2300 registers and
UART, driver task, player), the cue hook `Out::feel` in
`src/game/GameSounds.h` and the USB test in `src/fleet/VibrationTest.h`.
The capability `vibration` (bit 12) is in the
[compatibility registry](compatibility.md).

## Hardware

| | Rev 2 (board repo 729aae0) |
|---|---|
| Motor | coin motor LEADER LCM1027A2445F (LCSC C2759984), 10 × 2.7 mm, rated 3.0 V, range 2.7-3.3 V, starts at 2.3 V at the latest, at most 80 mA (120 mA starting), 30 Ohm |
| Connection | J8 pins 3 and 4 (coil B of U10); pins 1 and 2 (coil A) stay free |
| Driver | U10 TMC2300 in UART mode, address 0; STEP and DIR on GND, EN on VIO |
| VIO | GPIO16 (U0TXD) through R46 1 kOhm with C79 1 µF: high runs the chip, low puts it in standby and resets its registers |
| UART | GPIO17 (U0RXD) through R44 1 kOhm, R45 10 kOhm up to VIO; one wire, 115200 baud |
| Supply | VS is VSYS, the charger's system rail |

`src/vibration/VibrationPins.h` names the pins for `BUZZERBOARD_REV` 2.

## Patterns

A pattern is a short list of pulses. A pulse's strength is a share of the
level's voltage; strength 0 is a pause.

| No. | Name | Pulses | Use | Rank |
|---|---|---|---|---|
| 1 | `tap` | 40 ms | the own input went in: answer logged in or taken back, help key, joined the session, a hold done, switched on | input |
| 2 | `double` | 40 ms, pause 90, 40 ms | this device's turn (race, called on in Melden) | input |
| 3 | `tick` | 25 ms at 70 % | a countdown second while the own answer is still owed | tick |
| 4 | `right` | 50 ms, pause 70, 150 ms | the own answer is right | result |
| 5 | `winner` | 50 ms, pause 60, 50 ms, pause 60, 250 ms | the race is won | result |
| 6 | `wrong` | 250 ms at 70 % | the own answer is wrong, soft on purpose | result |
| 7 | `locate` | 300 ms, pause 200, 300 ms, pause 1200, repeating | the hub shows the device | locate |

Numbers and names are part of the USB link: never renumber, only add at
the end. A pattern of the same or a higher rank cuts the running one off; a
lower one is dropped while a higher one runs. Ranks from low to high: tick,
input, result, locate.

A pulse from rest starts with a kick: 130 % of its voltage for 20 ms, at
least 2.3 V (the motor's start voltage), at most 3.3 V. A soft pulse gets
at least 1.8 V. Pulses and kick are first values for the LEADER motor:
tune them on the first boards with `test vibration`.

## Levels

| Level | Name | Voltage of a full pulse |
|---|---|---|
| 0 | Aus | none, also for `locate` |
| 1 | Leicht | 2.4 V |
| 2 | Mittel (default) | 3.0 V, the rated voltage |
| 3 | Stark | 3.3 V, the top of the motor's range |

The level is stored per device in NVS (namespace `vibe`, key `lvl`). The
hub sets it like the volume: under Alle bedienen for every device with the
motor, under Gerät > Mehr for one ([hub.md](hub.md#settings-for-all-devices)),
with the fleet op `vibration`. Over USB `config vibration` sets it as well
([usb-link.md](usb-link.md)). The device reports its level in its settings
(`SettingsReport.flags`: bit 2 `kSetVibe`, bits 3-4 the level), outside a
session and in it.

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

The TMC2300 runs in voltage mode: PWM_OFS sets the voltage on coil B
directly, without current regulation (`pwm_autoscale` 0, `PWM_GRAD` 0), so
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
   coil B at zero, as the first rev 2 board showed. `VACTUAL` 17896 for
   20 ms moves the sine table to about 256, coil B at its peak (192-320 for
   a clock of 9-15 MHz), `VACTUAL` 0 holds it there. The firmware reads
   MSCNT back; where coil B gets less than 95 %, one correction moves to
   the nearest peak (256 or 768), whichever way the table counts
   (`tmc::turnFix`).
4. Pulses: `PWM_OFS` is the highest value whose coil voltage stays at or
   below the pulse's voltage: `VSYS × PWM_OFS/256 × 248/256 × share`, at
   most 255. It is written whenever it changes. VSYS comes from the
   charger's ADC (every 2 s); without a reading from the last 10 s the
   driver takes 4.6 V, which puts less on the motor.
5. 1.5 s after the last pattern: `PWM_OFS` 0, UART off, GPIO17 an input
   without pull, VIO low. The chip sleeps (1 µA at most by the datasheet)
   and forgets its registers; the next pattern wakes it again.

`PWM_OFS` per level and VSYS with coil B at its peak, computed by
`test/host/vibration_test.cpp`:

| VSYS | Leicht 2400 mV | Mittel 3000 mV | Stark 3300 mV |
|---|---|---|---|
| 3000 mV | 211 = 2395 mV | 255 = 2894 mV | 255 = 2894 mV |
| 3400 mV | 186 = 2393 mV | 233 = 2997 mV | 255 = 3280 mV |
| 3700 mV | 171 = 2394 mV | 214 = 2996 mV | 235 = 3290 mV |
| 4000 mV | 158 = 2391 mV | 198 = 2997 mV | 218 = 3299 mV |
| 4200 mV | 151 = 2399 mV | 188 = 2987 mV | 207 = 3289 mV |
| 4600 mV | 137 = 2384 mV | 172 = 2994 mV | 189 = 3289 mV |

The kick uses the Stark column. Below about 3.4 V VSYS, Mittel and Stark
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
at a level, or a raw pulse with `mv` and `ms` (no kick, no minimum), and
answers with what the chip reported. On the first boards:

1. `{"ns":"test","cmd":"vibration","id":1}`: every pattern can be felt;
   the reply shows `found` and `readsOk` true and `amp` at least 950.
2. Raw pulses from rest (`mv` 1800 upwards in steps of 100, `ms` 300): the
   lowest voltage that starts the motor every time. Set `kStartMv` from it
   with some margin.
3. Levels 1 to 3 with `pattern` `right`: three steps that can be told
   apart in the hand. Adjust `levelMv()`.
4. Battery current with the device idle, on this firmware and on
   1.0.0-pr.612.589, which leaves the chip running (7 mA typical in
   operation by the datasheet).
5. Pattern lengths and the kick by feel, in a quiz round with Töne Aus.

## Not built

- Patterns from the console or a game (Buzzer API): no command yet.
- Telling a fitted motor from an empty J8.
