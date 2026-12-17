---
title: Hall keys
description: "The shoulder keys L1 and L2 of Buzzerboard rev 2: a magnet in the key moves toward a TMAG5273 Hall sensor. Sensor setup, calibration, thresholds, magnet geometry and the USB test."
audience: developer
---

# Hall keys

Buzzerboard rev 2 reads its left shoulder keys L1 and L2 without a switch: a
small magnet in the key cap moves toward a 3-axis Hall sensor on the board.
The firmware turns the field into a travel (0 at rest, 255 fully pressed)
and into a press with hysteresis. To the rest of the firmware L1 and L2 are
ordinary keys with the roles `l1` and `l2`, so every game that uses the side
keys uses them as they are. R1 and R2 stay switches on GPIO8 and GPIO9.

Code: `src/io/Tmag5273.*` (sensor), `src/buttons/HallKey.h` (travel,
thresholds, checks; plain C++ with host test `test/host/hall_key_test.cpp`),
`src/buttons/HallKeys.h` (polling, NVS), `src/buttons/HallPins.h`
(addresses), `src/fleet/HallSoundTest.h` (USB test, host test
`test/host/hall_sound_test_test.cpp`).

## Hardware

| | L1 | L2 |
|---|---|---|
| Part | U6 TMAG5273B2QDBVR | U7 TMAG5273D2QDBVR |
| I2C address | 0x22 | 0x44 |
| Position (KiCad, board repo 729aae0) | x 6.96, y 7.23 (top left) | x 7.65, y 111.0 (bottom left) |
| Side | bottom (B.Cu), rotation 180 | bottom (B.Cu), rotation 180 |

Both sensors share the board's I2C bus (SDA GPIO22, SCL GPIO23) with the
charger (0x6A) and the IMU (0x6B). Their INT pins are tied to GND: the
firmware masks the interrupt output (INT_CONFIG_1 MASK_INTB) and polls.
Both are x2 variants: ±133 mT range, 246 counts per mT at 16 bit.

`hall::kBoardHasHall` is true for `-DBOARD_BUZZERBOARD -DBUZZERBOARD_REV=2`.
The board profile then appends L1 and L2 as keys with `viaHall` (`pin` = key
index 0 or 1); `main.cpp` starts the sensors right after `Wire.begin()` on a
detected board.

## Sensor mode

The sensors stay in standby and convert X, Y and Z once per read: each read
takes the result of the conversion the last read started, then starts the
next one in a frame of its own (a one-byte read of CONV_STATUS with the
trigger bit in the register address), so the conversion runs while the bus
is free. The loop polls each sensor
every 10 ms, so a key reading is at most 10 ms old. Setup per sensor:

| Register | Value | Meaning |
|---|---|---|
| INT_CONFIG_1 | MASK_INTB | no interrupt output |
| SENSOR_CONFIG_1 | X, Y, Z | three axes |
| SENSOR_CONFIG_2 | 0 | ±133 mT on all axes |
| DEVICE_CONFIG_1 | CONV_AVG 2 | 4 samples per axis |
| DEVICE_CONFIG_2 | standby | conversions on request |

`begin()` runs one wake-up-and-sleep cycle before standby (the datasheet asks
for it after a supply ramp slower than 3 V/ms). Before the ESP deep sleep
`HallKeys::sleep()` puts both sensors into sleep mode (FleetManager
`beforeDeepSleep`).

Current per sensor: standby 0.45 mA plus about 2.3 mA for the ~0.3 ms of each
conversion, about 0.5 mA in all; sleep 5 nA.

## Travel and press

A calibration holds the mean reading with the key released (`rest`) and
fully pressed (`pressed`), each X, Y, Z in raw counts. The travel of a
reading is its projection onto the line from rest to pressed, scaled to
0-255: the field along the movement, not millimetres. Readings off that
line (stray fields, a magnet slightly askew) count only with their share
along it.

The key goes down when the travel reaches `press` % of the span and up again
when it falls to `release` % (hysteresis). Defaults: 55 % and 35 %.

A key without a calibration stays up. Calibrate each key once per device
(below); the calibration stays in NVS (namespace `hall`, keys `l1` and `l2`,
15-byte blob, version 1) across updates.

A calibration is stored only when:

| Check | Rule | Error |
|---|---|---|
| Span | rest to pressed at least 1 mT | `cal_span` |
| Noise | span at least 20 × the noise along it (larger of rest and pressed) | `cal_noise` |
| Thresholds | `press` ≤ 95, `release` ≥ 5, `press` − `release` ≥ 10 | `cal_thresholds` |

## Magnet

For the first tests: a 4 × 4 mm cylinder magnet, magnetised along its axis
(N35 to N52), axis at right angles to the left board edge and pointing at
the sensor, its centre at the sensor's height (about 2.2 mm below the top
face, the sensor sits on the bottom side) and in line with the sensor (y
7.23 for L1, 111.0 for L2). The field at the sensor, by the gap between the
magnet's face and the board edge (model, not measured):

| Gap | N35 | N42 | N52 |
|---|---|---|---|
| 0 mm | 13.5 mT | 14.7 mT | 16.3 mT |
| 0.5 mm | 11.4 mT | 12.5 mT | 13.8 mT |
| 1 mm | 9.8 mT | 10.7 mT | 11.8 mT |
| 1.5 mm | 8.4 mT | 9.2 mT | 10.2 mT |
| 2 mm | 7.3 mT | 8.0 mT | 8.9 mT |
| 3 mm | 5.6 mT | 6.2 mT | 6.8 mT |
| 4 mm | 4.4 mT | 4.8 mT | 5.3 mT |
| 6 mm | 2.9 mT | | |
| 10 mm | 1.4 mT | | |

- A key that moves the magnet from about 2.3 mm to 0.3 mm gives about 6 to
  13 mT (N35): a span of 7 mT, about 1700 counts, far inside ±133 mT. The
  noise at 4 samples is below 0.1 mT.
- Moved 1 mm off the line (along the edge or in height) the field drops by
  2 to 4 %; the calibration takes that in.
- A magnet with its axis along the edge or upright gives about half the
  field.
- Steel near the sensor (screws in the corner holes, the cell cans) bends
  the field. Calibrate with the final screws in place.
- The L1 magnet adds about 5 µT at L2: the keys do not disturb each other.

## Test over USB

Over the USB link (`test` namespace, [usb-link.md](usb-link.md#test-any-device-factory-test)):

1. `{"ns":"test","cmd":"hall"}` streams the raw field of both keys
   (`field` lines, every 50 ms). Check that both sensors answer and that
   the field changes when the key moves.
2. Key released, untouched:
   `{"ns":"test","cmd":"hall-cal","key":"l1","step":"rest"}` averages 100
   readings (about 1 s).
3. Key held fully down:
   `{"ns":"test","cmd":"hall-cal","key":"l1","step":"pressed"}`.
4. `{"ns":"test","cmd":"hall-cal","key":"l1","step":"save"}` checks and
   stores it; `press` and `release` set other thresholds.
5. Repeat for `l2`. The `field` lines now carry the travel `t` and `down`;
   `test keys` shows the presses like those of every other key.

Travel in game events (`hall` in [compatibility.md](compatibility.md)) is a
later step; games get L1 and L2 as presses.
