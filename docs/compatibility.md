---
title: Compatibility registry
description: The one list of radio frame types, modules, fleet ops, capability words, boards, versions and release files of the buzzer family.
audience: developer
---

# Compatibility registry

This page is the single place where numbers and names of the buzzer family
are assigned: radio frame types, protocol modules and their messages, fleet
ops, capability words, board ids, USB link feature words, versions and
release file names. The wire format and the rules behind them are in
[Protocol](protocol.md).

Rules:

- Enter a number or name here first, in the same pull request that uses it,
  with the PR number. Pick the next free value.
- Never reuse a number or a name, also not after its PR closed unmerged.
  Mark it `retired` instead.
- Names and numbers that a released firmware sends stay as they are. A
  change of meaning gets a new number.

## Versions

| Item | Current | Rule |
|---|---|---|
| Firmware | `1.0.0` in `version.txt` (not released yet); date form `YYYY.MM.DD.N` before | From 1.0: `MAJOR.MINOR.PATCH`, releases on `main` tagged `vMAJOR.MINOR.PATCH`, PR builds `MAJOR.MINOR.PATCH-pr.N.RUN`. Compared as semantic versions, a pre-release is older than its release. |
| Core protocol | none (pre-1.0 frames below) | Core 1 from firmware 1.0, `magic` 0xC1 ([Protocol](protocol.md)). |
| Quiz frames | `proto` 2 | Pre-1.0, exact match. Becomes module `quiz` 1.0. |
| Fleet frames | `proto` 1 | Pre-1.0, exact match. Becomes module `fleet` 1.0. |
| Mesh routing frames | `ver` 1 | Pre-1.0, exact match. Becomes part of core 1. |
| USB link | `hello` with `spaces`, `caps`, `fw`, `proto`, `ver`, `board`, `hw` | Fields are only added. Receivers ignore unknown fields. |
| Buzzer API | `v1` in the WebSocket path | [Buzzer API](buzzer-api/README.md). Fields are only added. |

## Release files

A release holds one firmware file per board. The names are part of the
update contract: devices look for exactly this name in the release, so a
name never changes.

| Board | File |
|---|---|
| `buzzerboard-rev1` | `firmware-esp32c5.bin` |
| `buzzerboard-rev2` | `firmware-esp32c6.bin` |
| `hub-c5-lcd35` | `firmware-esp32c5-hub.bin` |
| `hub-s3-lcd35` | `firmware-esp32s3-hub.bin` |

## Boards

`board` in the device info, the USB link and the Buzzer API. The id is the
byte on the radio.

| Id | Name | Hardware |
|---|---|---|
| 0 | `unknown` | board not detected |
| 1 | `buzzerboard-rev1` | Buzzerboard rev A0, ESP32-C5 |
| 2 | `buzzerboard-rev2` | Buzzerboard rev 2, ESP32-C6 (#504, draft board) |
| 3 | `hub-c5-lcd35` | Waveshare ESP32-C5 Touch LCD 3.5 |
| 4 | `hub-s3-lcd35` | Waveshare ESP32-S3 Touch LCD 3.5 |
| – | `sim` | simulated device of the bridge, never on the radio |

## Capability words

What a device can do, in `caps` of the device info, the USB link and the
Buzzer API (`players[].caps`). The list is the board profile plus the
device's own equipment (stored on the device, see [Protocol](protocol.md),
"Equipment"). On the radio and as `hw` in the USB link the words travel as a
32-bit mask, the bit is fixed here. A device without `caps` runs firmware older than 1.0: treat it
as `buzzerboard-rev1` without `side`.

| Bit | Word | Meaning | Rev 1 | Rev 2 | Hubs |
|---|---|---|---|---|---|
| 0 | `keys` | direction cross with centre key: `up`, `right`, `down`, `left`, `enter` | yes | yes | no |
| 1 | `buzz` | buzz key `buzz` | yes | yes | no |
| 2 | `side` | side keys `l1`, `l2`, `r2` as game keys (`r1` is the help key) | when equipped | yes | no |
| 3 | `hall` | `l1` and `l2` also report travel 0-255 | no | yes | no |
| 4 | `tilt` | orientation sensor | yes | yes | no |
| 5 | `ring` | LED ring | yes | yes | no |
| 6 | `column` | LED column | yes | yes | no |
| 7 | `dot` | status dot | yes | yes | no |
| 8 | `display` | screen | no | no | yes |
| 9 | `touch` | touch screen input | no | no | when the touch chip is detected |
| 10 | `sound` | piezo buzzer | never | yes | no |
| 11 | `battery` | battery with level | yes | yes | S3 only |
| 12 | `vibration` | vibration motor | when equipped | when equipped | no |
| 13 | `motor` | stepper motor | when equipped | when equipped | no |
| 14 | `help` | help key: marks a problem or calls for help ([Hub](hub.md#help-key)); `r1` on rev 2, Up and Down held 2 s on rev 1 | yes | yes | no |

Key names are the same on every board, after the rev 2 layout. Hall keys
also send presses, so a game that does not read travel uses them like
`side` keys.

## USB link feature words

`caps` in the USB link `hello` names link features of the gateway firmware.
They are not hardware capabilities.

| Word | Meaning | PR |
|---|---|---|
| `lage2` | orientation hold, allow and mapping | #517 |
| `hub` | `game hub` actions of the hub | #527 |
| `direct` | direct mode | #524 |
| `scene` | scenes | #524 |
| `beat` | beat and hold in direct mode | #528 |
| `tilt` | tilt in direct mode | #528 |
| `avatar` | avatar pick rounds | #534 |
| `settings` | `hub settings` and `hub setting`: the client's settings on the hub's screen | #560 |
| `role` | `game role` and the device line's `operator` and `kid` (#573) | #612 |
| `count` | `game count` and the event `count`: counting in direct mode | #PRNUM |

## Radio frame types before 1.0

The first byte of every pre-1.0 frame. Types 1-36 belong to the light mesh
of the LightWitch lamps, 37 and up to the buzzer family. From 1.0 the buzzer
family sends core frames (`magic` 0xC1): each of these frames, type byte
first, is the body of a message of the module in the last column, with
`kind` = type. The light mesh keeps its types.

A new type of the buzzer family: add it here and in `core::moduleOfType`
(`src/core/CoreLink.h`), and keep the frame at most 226 bytes.

| Type | Name | Owner | PR | 1.0 |
|---|---|---|---|---|
| 1-36 | light mesh (`Presence` … `Hello`) | lamps | | stays |
| 37 | `QuizInvite` | quiz | | quiz |
| 38 | `QuizState` | quiz | | quiz |
| 39 | `QuizReport` | quiz | | quiz |
| 40 | `QuizStatus` | quiz | | quiz |
| 41 | `QuizAdmit` | quiz | | quiz |
| 42 | `QuizRelease` | quiz | | quiz |
| 43 | `QuizChannel` | quiz | | quiz |
| 44 | `FleetStatus` | fleet | | fleet |
| 45 | `FleetCommand` | fleet | | fleet; `update` also goes out as a pre-1.0 frame, to update pre-1.0 devices |
| 46 | `QuizKeys` | quiz | #487 | quiz |
| 47 | `QuizRules` | quiz | | quiz |
| 48 | `QuizTeacher` | quiz | #506 | quiz |
| 49 | `QuizLive` | quiz | #517 | quiz |
| 50 | `MeshBeacon` | mesh | #507 | core |
| 51 | `MeshTopo` | mesh | #507 | core |
| 52 | `MeshFleetUp` | mesh | #521 | core |
| 53 | `MeshTrace` | mesh | #507 | core |
| 54 | `QuizShow` | direct | #524 | direct |
| 55 | `QuizScene` | scene | #524 | scene |
| 56 | `QuizEffect` | scene | #524 | scene |
| 57 | `QuizDirect` | direct | #524 | direct |
| 58 | `QuizLeds` | direct | #524 | direct |
| 59 | `QuizRaw` | direct | #524 | direct |
| 60 | `FleetInfo` | fleet | #527 | fleet |
| 61 | `QuizLocal` | direct | #528 | direct |
| 62 | `QuizMarks` | quiz | #530 | quiz |
| 63 | `QuizSound` | sound | #536 | sound |
| 64 | `QuizLooks` | quiz | #534 | quiz |
| 65 | `QuizTilt` | direct | #528 | direct |
| 66 | `HubSync` | hub | #541 | quiz |
| 67 | `QuizPalette` | quiz | #609 | quiz |
| 68 | `QuizKeyColors` | quiz | #645 | quiz |

Conflicts to resolve before merging: #463 (`LightOverride`) uses 37 and
#515 (`TorchFlame`) uses 46. Both need a free number from this table.

### Fields added at the end of frames

A frame grows only at its end. Receivers read a shorter frame from older
firmware with the added fields zero; the minimum length stays the length
before the addition.

| Frame | Added | Bytes | Minimum length | PR |
|---|---|---|---|---|
| 40 `QuizStatus` | `power` ([power report](techlog.md#power-report)) | 12 | 47 | #544 |
| 44 `FleetStatus` | `power` ([power report](techlog.md#power-report)) | 12 | 20 | #544 |
| 52 `MeshFleetUp` | carries the longer `FleetStatus` | 12 | 30 | #544 |
| 40 `QuizStatus` | `help`: running number of the last [help key](hub.md#help-key) press, for 60 s, else 0 | 1 | 47 | #615 |
| 44 `FleetStatus` | `help`, as in `QuizStatus` | 1 | 20 | #615 |
| 52 `MeshFleetUp` | carries the longer `FleetStatus` | 1 | 30 | #615 |
| 40 `QuizStatus` | `settings`: `flags` (bit 0 reported, bit 1 has a piezo), `volume` 0-10, `bright` light 0's brightness 0-255 as op brightness and the keys set it (`fleet::SettingsReport`); sent at once on a change | 3 | 47 | |
| 44 `FleetStatus` | `settings`, as in `QuizStatus` | 3 | 20 | |
| 52 `MeshFleetUp` | carries the longer `FleetStatus` | 3 | 30 | |
| 66 `HubSync` state | `set2`: Töne of the main hub's session, `game::Tones` + 1 in bits 0-1 (0 from older firmware) | 1 | 137 | |
| 66 `HubSync` state | `set2` bits 2-7 for the Presenter-Zeile of a Tutor-Hub: what Buzz starts in Bereit (`display::PresenterReady`) in bits 2-3, more than one step in Ablauf in bit 4, the kind of round offered (`display::HubPreset`) in bits 5-7 (0 from older firmware) | 0 | 137 | |

### QuizRaw event kinds

`kind` of each event in `QuizRaw` (type 59).

| Kind | Name | PR |
|---|---|---|
| 0 | key edge | #524 |
| 1 | orientation | #524 |
| 2 | beat press | #528 |
| 3 | counted presses: `value` = presses since the last report | #PRNUM |

### QuizLocal list entries

The list after the entries of `QuizLocal` (type 61): `type`, `len`, value.

| Type | Name | Value | PR |
|---|---|---|---|
| 1 | `counting` | uint16, bit i: the device of entries[i] counts its buzz presses | #PRNUM |

### FleetStatus flags

`flags` of `FleetStatus` (type 44).

| Bit | Name | PR |
|---|---|---|
| 0 | `usb` (USB power present) | |
| 1 | `wifi` (a WiFi network configured) | |
| 2 | `parked` | #527 |
| 3 | `usbData` (a computer on the USB data lines) | #544 |
| 4-7 | free | |

### QuizState flags2

`flags2` of `QuizState` (type 38), the byte that was spare before.

| Bit | Name | PR |
|---|---|---|
| 0 | `raise`: a race round is [Melden](hub.md#melden); the echo carries each device's place in line, 1 = next | #615 |
| 1-2 | `tones`: [Töne](sound.md#game-sounds) of the session, 0 Alle, 1 Nur Sieger, 2 Aus (3 reads as Alle) | |
| 3-7 | free | |

### MeshBeacon flags

`flags` of `MeshBeacon` (type 50).

| Bit | Name | PR |
|---|---|---|
| 0 | `mobile` (never a parent) | #507 |
| 1 | `powerMax` (root: whole mesh at full power) | #507 |
| 2 | `usb` | #507 |
| 3 | `roundOpen` | #507 |
| 4 | `saving` (power saving, a parent only without a better way) | #544 |
| 5-7 | free | |

## Fleet ops before 1.0

`op` of `FleetCommand` (type 45).

| Op | Name | PR |
|---|---|---|
| 0 | none | |
| 1 | `update` | |
| 2 | `charge` | |
| 3 | `off` | |
| 4 | `ap` | |
| 5 | `brightness` | |
| 6 | `identify` | #527 |
| 7 | `light` | #527 |
| 8 | `role` | #527 |
| 9 | `anonymous` | #527 |
| 10 | `lage` | #527 |
| 11 | `park` | #527 |
| 12 | `reboot` | #527 |
| 13 | `info` | #527 |
| 14 | `join` | #527 |
| 15 | `pair` | #527 |
| 16 | `volume` | #536 |
| 17 | `autoupdate` | #522 |
| 18 | `equip` | #522 |
| 19 | `save` | #544 |
| 20 | `move` (join from another session of the network) | #565 |
| 21 | `forget` (give up the network key, listed devices only) | #565 |

## Core 1 modules

`module` in the core header ([Protocol](protocol.md)). Messages (`kind`)
of the modules 1-5 are the pre-1.0 types above; core messages are listed
below.

| Id | Module | Current version |
|---|---|---|
| 0 | `core` | 1.0 |
| 1 | `fleet` | 1.0 |
| 2 | `quiz` | 1.0 |
| 3 | `direct` | 1.0 |
| 4 | `scene` | 1.0 |
| 5 | `sound` | 1.0 |
| 6-254 | free | |
| 255 | reserved | |

### Core messages

`kind` of module 0 ([Protocol](protocol.md#core-messages)).

| Kind | Name |
|---|---|
| 0 | `info` |
| 1 | `infoRequest` |
| 2 | `unsupported` |
| 3 | `keyOffer` |
| 4 | `pairHello` |
| 5 | `pairReply` |
| 6 | `pairOpen` |
| 7 | `pairConfirm` |
| 8 | `pairKey` |
| 9 | `hub` |
| 10-49 | free |
| 50-53 | mesh tree, types 50-53 above |
| 54-255 | free |

### Sizes in 1.0

A sealed body holds 226 bytes. These frames were cut for 1.0:

| Frame | Before 1.0 | 1.0 |
|---|---|---|
| `QuizState` | echo page 200 numbers, 248 bytes | 178 numbers, 226 bytes |
| `QuizMarks` | 200 numbers | 178 numbers |
| `QuizLocal` | 10 entries, 245 bytes | 9 entries, 222 bytes |
| `QuizLooks` | 32 looks | 29 looks, 222 bytes |
| `QuizSound` | 229 bytes of targets and steps | 207 bytes, 226 bytes in all |
| `QuizLeds` | 34 pixels in the rev 1 layout, 118 bytes | 35 pixels: 21 column and 8 ring places, the dot, 5 keys (owner, 2026-11-14), 121 bytes |
| `QuizState` scale | `redMax`, `greenMin`, at most 21 values | `scaleLook` and a spare byte, at most 41 values, own colours in `QuizPalette` (owner, 2026-11-14) |
