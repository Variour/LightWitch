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
| Firmware | `1.0.0` in `version.txt` (not released yet); date form `YYYY.MM.DD.N` for the lamps' firmware before | `MAJOR.MINOR.PATCH`, releases on `main` tagged `vMAJOR.MINOR.PATCH`, PR builds `MAJOR.MINOR.PATCH-pr.N.RUN`. Compared as semantic versions, a pre-release is older than its release. |
| Core protocol | core 1 | `magic` 0xC1 ([Protocol](protocol.md)). Release 1.0 is the baseline: receivers take the frames and lengths of 1.0. |
| Quiz frames | module `quiz` 1.0, `proto` 2 inside | `proto` exact match. |
| Fleet frames | module `fleet` 1.0, `proto` 1 inside | `proto` exact match. |
| Mesh routing frames | part of core 1, `ver` 1 | `ver` exact match. |
| USB link | `hello` with `spaces`, `caps`, `fw`, `proto`, `ver`, `board`, `hw`; the program's own with `client`, `mode`, `time`, `caps`, `needs` | Fields are only added. Receivers ignore unknown fields. |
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

Further files under fixed names, in every release and PR release:

| File | Content |
|---|---|
| `littlefs.bin` | web interface for all boards. The file `/version` in it holds the version it belongs to; a device with another version loads the image again |
| `version.txt` | the release's version in one line, `1.0.1` or `1.0.1-pr.500.812`; devices read it to look for updates |
| `firmware-<env>.elf.gz` | for the four boards above: turns the addresses of a crash into source lines ([Technical log](techlog.md#crashes)). Devices do not load it |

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
32-bit mask, the bit is fixed here.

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
| 12 | `vibration` | vibration motor ([Vibration](vibration.md)) | no | when the motor's driver chip answers at start | no |
| 13 | `motor` | stepper motor | when equipped | when equipped | no |
| 14 | `help` | help key: marks a problem or calls for help ([Hub](hub.md#help-key)); `r1` on rev 2, Up and Down held 2 s on rev 1 | yes | yes | no |
| 15 | `multi` | shows several right answers of a `choice` ([QuizState flags2](#quizstate-flags2) bit 3) | yes | yes | no |
| 16 | `votes` | plays Stimmen verteilen ([QuizState round types](#quizstate-round-types) 6) | yes | yes | no |

Key names are the same on every board, after the rev 2 layout. Hall keys
also send presses, so a game that does not read travel uses them like
`side` keys.

## USB link feature words

`caps` in the USB link `hello` names link features of the gateway firmware.
They are not hardware capabilities. Every gateway of release 1.0 names the
words without a mark; only hubs name `hub`, `settings`, `poll`,
`corrections`, `mark` and `fit`, so clients check those. A feature added after 1.0 gets a new word here.

| Word | Meaning | PR |
|---|---|---|
| `lage2` | orientation hold, allow and mapping | #517 |
| `hub` | hubs only: `game hub` actions of the hub | #527 |
| `direct` | direct mode | #524 |
| `scene` | scenes | #524 |
| `beat` | beat and hold in direct mode | #528 |
| `tilt` | tilt in direct mode | #528 |
| `avatar` | avatar pick rounds | #534 |
| `sound` | `game sound` for the devices with a piezo | #536 |
| `latejoin` | login open for the whole session, `game bye` | |
| `room` | room colour in the invites and the session line | |
| `settings` | hubs only: `hub settings` and `hub setting`, the client's settings on the hub's screen | #560 |
| `raise` | Melden rounds and `game help` lines | #615 |
| `role` | `game role` and the device line's `operator` and `kid` (#573) | #612 |
| `poll` | hubs only: `hub round` with `poll`, the console's Abstimmung | #641 |
| `corrections` | hubs only: `hub correct` and `hub strike` for an earlier round of the session (after 1.0) | #589 |
| `mark` | hubs only: `hub mark`, a program's marker in the technical log (after 1.0) | #604 |
| `fit` | hubs only: the hub reads `caps` and `needs` of the program's `link hello` and says on its screen which part is older ([usb-link.md](usb-link.md#which-part-is-older), after 1.0) | |
| `count` | `game count` and the event `count`: counting in direct mode | #646 |
| `multi` | `correct` of a `choice` as a list: several right answers | |
| `votes` | `votes` rounds: each player puts 2-6 votes on the answers (Stimmen verteilen) | #648 |
| `pause` | `game pause` and its line: one pause for the session (since 2026-12-21, after 1.0; a client asks for it before the command) | |
| `share` | `game share`, its line and `people` in `device` lines: several people share a buzzer ([shared-buzzers.md](shared-buzzers.md); since 2026-12-21, after 1.0; a client asks for it before the command) | |

## Radio frame types

Types 1-36 belong to the light mesh of the LightWitch lamps and are the
first byte of its frames. Types 37 and up belong to the buzzer family and
travel only in core frames (`magic` 0xC1): each frame, type byte first, is
the body of a message of the module in the last column, with `kind` =
type. A device drops a frame of the buzzer family that comes without a core
header.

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
| 45 | `FleetCommand` | fleet | | fleet |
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
| 69 | `FleetTrace`, after 1.0 (#602) | fleet | | |
| 70 | `FleetAside`, after 1.0 (#594, #595), [layout](#fleetaside) | fleet | | |

Conflicts to resolve before merging: #463 (`LightOverride`) uses 37 and
#515 (`TorchFlame`) uses 46. Both need a free number from this table.

### Lengths in 1.0

The frames with a fixed layout and their length in release 1.0. A receiver
takes a frame of at least this length and skips bytes past the fields it
knows.

| Frame | Length | Last fields |
|---|---|---|
| 37 `QuizInvite` | 19 | `color`, `room` (room colour and tag) |
| 40 `QuizStatus` | 63 | `power` ([power report](techlog.md#power-report)), `help` (running number of the last [help key](hub.md#help-key) press, for 60 s, else 0), `settings` (`flags` bit 0 reported, bit 1 has a piezo, bit 2 has the vibration motor's driver, bits 3-4 its level 0-3 (#658); `volume` 0-10; `bright` light 0's brightness 0-255 as op brightness and the keys set it, `fleet::SettingsReport`; sent at once on a change) |
| 41 `QuizAdmit` | 23 | `color` |
| 44 `FleetStatus` | 36 | `power`, `help`, `settings`, as in `QuizStatus` |
| 50 `MeshBeacon` | 31 | `session` of the route |
| 52 `MeshFleetUp` | 46 | the whole `FleetStatus` |
| 60 `FleetInfo` | 53 | `ident` (version, board, capabilities) |
| 66 `HubSync` announce | 40 | `color` |
| 66 `HubSync` state | 142 | `answeredAway`, `set`, `preset`, `set2` (Töne of the main hub's session, `game::Tones` + 1 in bits 0-1); `flags2` bit 7: the round takes several right answers, `correct` is a mask, its bit 7 set while they are only marked |
| 66 `HubSync` members | 24 + 32 per entry | `value`, `score` per entry |

### Fields added at the end of frames

A frame grows only at its end, from release 1.0 on. Receivers read a
shorter frame of an earlier release with the added fields zero; the minimum
length stays the length before the addition. List every addition here,
with frame, field, bytes, minimum length and PR.

| Frame | Field | Bytes | Minimum | PR |
|---|---|---|---|---|
| 44 `FleetStatus` | `wifiTag`: the WiFi list the device stores. 0 none, 1-127 one typed in (a checksum of the names, never of a password), 128-255 the `tag` of a list from a hub ([protocol.md](protocol.md), "WiFi list for every device") | 1 | 36 | #585 |
| 44 `FleetStatus` | `wifiState`: how its last try to join ended. 0 not tried with this list, 1 connected, 2 no stored network found, 3 refused, 4 found on 5 GHz only (kept free, no firmware reports it yet) | 1 | 36 | #585 |
| 44 `FleetStatus` | `diag` ([radio counters and rest state](techlog.md#radio-counters)), behind `wifiState` | 4 | 36 | #601, #602 |
| 52 `MeshFleetUp` | the same three, as part of the `FleetStatus` | 6 | 46 | #585, #601, #602 |
| 40 `QuizStatus` | `diag` | 4 | 63 | #601, #602 |
| 66 `HubSync` state | `hold` and `pause`, for the Pausenblatt of a Tutor-Hub | 142-143 | 142 | |
| 66 `HubSync` state | `clockWait` (the seconds the open round's time runs once "Zeit starten" starts it, 0 = it does not wait) and `own` (bits 0-2 the seconds until the round closes by itself, 0 = it does not; bit 3 the Proberunde, bit 4 the setting "nach dem Vorlesen", bit 5 a Kennenlernfrage) | 151-152, now 153 | 142 | owner, 2026-12-21 |
| 66 `HubSync` state | `verdicts` (the Urteile of the running Schnellrunde, 2 bits per place of its order), `fixRound` (the earlier round corrected last, 0 = none), `fixRights` (its right answers, bit 7: struck), `fixVerdicts` (its Urteile) | 144-150 | 142 | #589 |

A parent with an older firmware passes a `FleetStatus` on without the added
fields. The hub then keeps the last values it heard from the device.

`diag` is `state` (bits 0-3 the rest state, 0 unknown, 1 still, 2 restless,
3 held, 4 carried, 5 face down; bit 7: the fields are reported), `switches`
(parent changes, 8 bits) and `failed` (sends without an ACK, 16 bits); both
counters run on past their end.

### FleetAside

Buzzers without a session ([room-games.md](room-games.md)). One type with
two layouts: `kind` below 16 comes from the hub and goes down, from 16 on
from a buzzer and goes up. A device with an older firmware passes both on
and ignores them itself; the hub deals only to buzzers that answered.

From the hub, 16 bytes and 7 per entry (up to 28):

| Field | Bytes | |
|---|---|---|
| `type`, `proto` | 2 | 70, 1 |
| `kind` | 1 | 1 set, 2 pick (Feedback is set up), 3 ask |
| `mode` | 1 | 0 end, 1 Feedback, 2 call, 3 groups, 4 Farben-Crash, 5 over; pick: the colour of the next press, 255 = all taken |
| `id` | 2 | the run, not 0 |
| `rev` | 1 | counts up with each deal |
| `count` | 1 | entries |
| `leftS`, `total` | 4 | Farben-Crash: seconds left, Treffer so far |
| `start` | 4 | Feedback: its start (UTC), 0 = unknown |
| entries | 7 each | MAC and value: the colour counted (0 red, 1 yellow, 2 green, 3 all on the keys), the group from 1, or the colour in Farben-Crash with bit 7 for a bump that counted |

From a buzzer, 34 bytes:

| Field | Bytes | |
|---|---|---|
| `type`, `proto` | 2 | 70, 1 |
| `kind` | 1 | 16 report, 17 picked, 18 bump |
| `mode` | 1 | the mode it is in |
| `mac` | 6 | the buzzer |
| `id`, `value` | 3 | as above |
| `flags` | 1 | bit 0: the last counts, the buzzer is normal again |
| `counts` | 6 | presses red, yellow, green since the start |
| `start` | 4 | as above |
| `seq`, `ageMs` | 3 | bump: running number and age of the shock |
| `peer`, `rssi` | 7 | bump: the strongest buzzer of the same colour heard around the shock |
### HubSync kinds

`kind` of a `HubSync` frame (type 66), `HubSyncKind` in
`src/game/GameFrames.h`. A hub leaves a kind it does not know. From kind 6 on
a device passes later kinds on in the mesh; a device of 1.0 passes on 1-5.

| Kind | Name | Direction | PR |
|---|---|---|---|
| 1 | announce | every hub | #541 |
| 2 | state | main hub | #541 |
| 3 | members | main hub | #541 |
| 4 | text: the question of the running round | main hub | #541 |
| 5 | action | Tutor-Hub to main hub | #541 |
| 6 | Ablauf: of the main hub's own session, or of the client on its cable | main hub | #593 |

Kind 6 has a `part` behind the head:

| Part | Content | Bytes | Sent |
|---|---|---|---|
| 0 | the whole list: 5 bytes per card (id, step, settings, the hub that changed it last), up to 24 cards, the last action taken from up to four Tutor-Hubs, the Kategorie and level, `offer` as the name of the question offered next | 48-168 | three times after a change, then every 6 s |
| 1 | one word: the name of the Kategorie or the category of the question offered next | up to 74 | once after a change, then every 12 s |
| 2 | a part of the text of the question offered next | up to 205 | after `FlowAsk` only |
| 3 | the client's Ablauf: its order with a hash of each card, list and text, the last action answered for up to four Tutor-Hubs; further entries are `each` bytes apart | 52-88 | six times after a change, at first 0.5 s apart, then ever later; after that every 5 s |
| 4 | the content of some cards: 12 bytes, title and line each | up to 206 | as part 3, after that every 9 s |
| 5 | a part of a list to choose from, all parts with the hash of the list | up to 206 | as part 4 |
| 6 | the title, `undo` and `why`, or for one Tutor-Hub why the client refused its action | up to 206 | as part 4; the reason four times |
| 7 | a part of the text of a card, `offer` its key | up to 205 | four times after `CardDo` `open` only |

A main hub sends parts 0-2 in its own session, parts 3-7 while a client leads
one, and both only while it hears a Tutor-Hub. A
Tutor-Hub that has not received it leaves the Ablauf to the main hub, as
with a main hub of 1.0.

### Actions of a Tutor-Hub

`cmd` of a `HubSync` action is a value of `HubCmd::Kind`
(`src/display/HubView.h`), numbered in the order of that list. A main hub
drops a value it does not know. New values go behind the last one below 128
and into this table; 80 is the next free one.

| Value | Name | Travels to the main hub | PR |
|---|---|---|---|
| 0-70 | up to `PlanEdit`, as in 1.0 | see `HubSync::forwards` | |
| 55 | `QuizSkip` (`b`: the `offer` it means) | yes, once the main hub sent its Ablauf | #593 |
| 65-67, 70 | `PlanAdd`, `PlanMove`, `PlanGo`, `PlanEdit` (`mac[0]`: the id of the card, for `PlanAdd` the card it goes before; 0 = none) | yes, once the main hub sent its Ablauf | #593 |
| 71 | `Pause` | yes | |
| 72 | `Share` | yes | #664 |
| 73 | `VerdictBack` | yes | #589 |
| 74 | `PastCorrect` | yes | #589 |
| 75 | `PastVerdict` | yes | #589 |
| 76 | `PastStrike` | yes | #589 |
| 77 | `RoundClock` (`a`: 0 "Zeit starten", 1 "Offen lassen") | yes | owner, 2026-12-21 |
| 78 | `FlowAsk` (`b`: the `offer` it means): send the text of the Zufallsfrage offered next | yes, once the main hub sent its Ablauf | #593 |
| 79 | `CardDo` (`a`: `CardDo` in `src/display/HubCards.h`, `b`: the place in the list or 0xFFFF, `mac[0]`: the card, `mac[1]`: what to add, `mac[2]`: the card it goes behind, `mac[3]`: 1 = `mac[2]` counts): a tap on the client's Ablauf | yes, once the main hub sent the client's Ablauf | #593 |
| 128-255 | a hub's own, such as its WLAN, its SD card, from 160 the Proberunde and the Kennenlernfragen, 176 `MoveTake` (Buzzer eines anderen Hubs) and from 200 Feedback and the games [without a session](room-games.md) | no | |

`RoundSet` (63) has a field 4: the time starts nach dem Vorlesen (1) or
sofort (0). A main hub without it leaves its setting as it is.

`HubPreset` 7 is the Skala 0 bis 10 (#587). A main hub of 1.0 does not
start it for a Tutor-Hub.

### QuizRaw event kinds

`kind` of each event in `QuizRaw` (type 59).

| Kind | Name | PR |
|---|---|---|
| 0 | key edge | #524 |
| 1 | orientation | #524 |
| 2 | beat press | #528 |
| 3 | counted presses: `value` = presses since the last report | #646 |

### QuizLocal list entries

The list after the entries of `QuizLocal` (type 61): `type`, `len`, value.

| Type | Name | Value | PR |
|---|---|---|---|
| 1 | `counting` | uint16, bit i: the device of entries[i] counts its buzz presses | #646 |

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

`flags2` of `QuizState` (type 38).

| Bit | Name | PR |
|---|---|---|
| 0 | `raise`: a race round is [Melden](hub.md#melden); the echo carries each device's place in line, 1 = next | #615 |
| 1-2 | `tones`: [Töne](sound.md#game-sounds) of the session, 0 Alle, 1 Nur Sieger:innen, 2 Aus (3 reads as Alle) | |
| 3 | `multi`: a closed `choice` with several right answers; `correct` is a mask, bit v − 1 for the answer value v | |
| 4 | `pause`: the session [pauses](hub.md#pause); the round's clock stands still, the device locks its keys and reports them with `QuizLive` | |
| 5 | `share`: several people may share a buzzer ([shared-buzzers.md](shared-buzzers.md)) | |
| 6 | `shareAsk`: the players set the number of people at their buzzer | |
| 7 | free | |

### QuizState round types

`roundType` of `QuizState` (type 38). A device drops a `QuizState` with a
round type it does not know and keeps its last state.

| Type | Round | Value in `QuizReport` and echo | PR |
|---|---|---|---|
| 0 | `idle` | none | |
| 1 | `race` | buzz 1; with bit 7 (`kEchoAnswer`) the answer key of the device with the turn | |
| 2 | `scale` | the value | |
| 3 | `choice` | the answer's slot 1-5 | |
| 4 | `move` and `pick` | echo: the last `kseq` passed on | |
| 5 | `letgo` | 0, 1 or 2 | |
| 6 | `votes` | the spread of the votes as one byte, see below | #648 |
| 7-255 | free | | |

The `votes` byte: `scaleMax` (2-6) is the votes per player. A spread
(votes on up, right, down, left) with at most 6 votes in all is its place
in the list of all such spreads, counted with the vote on left running
fastest, then down, then right, then up: (0, 0, 0, 0) is place 0, (0, 0,
0, 1) place 1, (0, 0, 1, 0) place 7, (6, 0, 0, 0) place 209. Place 0 goes
out as 255 (`kNoValue`, no vote). `src/game/Votes.h` encodes and decodes
it; the bridge in `tools/buzzer-bridge` does the same.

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

## Fleet ops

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
| 21 | `forget` (give up the network key and the WiFi list from the hub, listed devices only) | #565, #585 |
| 22 | `vibration` (the vibration level 0-3, devices with the driver) | #658 |
| 23 | `trace` (send the [event memory](protocol.md#event-memory), listed devices only), after 1.0 | #602 |

## Core 1 modules

`module` in the core header ([Protocol](protocol.md)). Messages (`kind`)
of the modules 1-5 are the frame types above; core messages are listed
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
| 10 | `rekey` (#586) |
| 11 | `wifi` (#585) |
| 12 | `move` (a buzzer comes to another hub, its first byte `ask`, `seek` or `take`; #586), after 1.0 |
| 13-49 | free |
| 50-53 | mesh tree, types 50-53 above |
| 54-255 | free |

`flags` of `hub` (kind 9):

| Bit | Meaning |
|---|---|
| 0 | `channel` is the hub's WiFi channel |
| 1 | the hub has a network key |
| 2 | the hub takes in buzzers of other hubs by a tap (#586), after 1.0 |
| 3-7 | free |

### Sizes in 1.0

A sealed body holds 226 bytes. The limits that follow from it:

| Frame | 1.0 |
|---|---|
| `QuizState` | echo page 178 numbers, 226 bytes |
| `QuizMarks` | 178 numbers |
| `QuizLocal` | 9 entries, 222 bytes |
| `QuizLooks` | 29 looks, 222 bytes |
| `QuizSound` | 207 bytes of targets and steps, 226 bytes in all |
| `QuizLeds` | 35 pixels: 21 column and 8 ring places, the dot, 5 keys (owner, 2026-11-14), 121 bytes |
| `QuizState` scale | `scaleLook` and a spare byte, at most 41 values, own colours in `QuizPalette` (owner, 2026-11-14); `scaleLook` bit 3 marks the middle value, a device without it shows the scale as before (owner, 2026-12-21) |
