---
title: Protocol
description: Radio protocol of the buzzer family from firmware 1.0, a stable core with versioned modules, and how devices describe their hardware.
audience: developer
---

# Protocol

From firmware 1.0 every radio frame of the buzzer family (buzzers, hubs, the
bridge) is a core frame: a fixed 16-byte header, a module body and a check
value. Forwarding, duplicate detection, replay protection and encryption
work on the header alone, so every device forwards frames of modules it
does not know. Modules carry their own versions, and devices describe their
hardware as capabilities. A device on 1.0 keeps taking part when the rest of
the family has moved on.

Numbers and names (modules, messages, capabilities, boards, release files)
are assigned in the [compatibility registry](compatibility.md). Frames
before 1.0 are described in [Mesh compatibility](mesh-compatibility.md);
they are a same-firmware protocol.

Status: specification, owner decision 2026-12-08. Implementation follows in
#522 in the order of "Migration" below. The core frame (header, sealing,
replay window, duplicate filter, sequence numbers) is in
`src/core/CoreFrame.h`, tested by `test/host/core_frame_test.cpp`; the radio
path does not use it yet.

## Layers

| Layer | Holds | Knows about hardware |
|---|---|---|
| Radio | ESP-NOW v1, at most 250 bytes per frame, broadcast and unicast | no |
| Core | header, forwarding, security, device info, "unsupported" | no |
| Modules | `fleet`, `quiz`, `direct`, `scene`, `sound`, each with its own version | only through capabilities |
| Board profile and equipment | pins, sensors, keys, LEDs, extra hardware of one device | yes |

Modules speak of logical keys (`up`, `right`, `down`, `left`, `enter`,
`buzz`, `l1`, `l2`, `r1`, `r2`) and logical outputs (`ring`, `column`,
`dot`, `display`, `sound`, `vibration`, `motor`). Pins and board revisions
never appear in a frame.

## Core frame

Little endian, packed.

| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 1 | `magic` | 0xC1, core 1. Pre-1.0 frames start with 1-64. |
| 1 | 1 | `flags` | bit 0 `up`: forward toward the root. Bit 1 `down`: forward away from the root. Bit 2 `sealed`: body encrypted, check value follows. Bit 3 `reply`: the sender wants an answer if the receiver cannot handle it. Bits 4-7: 0, receivers ignore them. |
| 2 | 1 | `module` | module id |
| 3 | 1 | `major` | major version of the module |
| 4 | 1 | `kind` | message within the module |
| 5 | 1 | `hops` | forwards so far |
| 6 | 2 | `net` | network id: first two bytes of SHA-256 over the network key; 0 = no key |
| 8 | 4 | `origin` | sender: the last four bytes of its station MAC |
| 12 | 4 | `seq` | sender's counter, see "Sequence numbers" |
| 16 | n | body | module message |
| 16 + n | 8 | check | AES-GCM tag, only with `sealed` |

The body holds at most 226 bytes in a sealed frame and 234 bytes in an
unsealed one.

A receiver drops a frame when `magic` is not 0xC1, the frame is shorter
than 16 bytes (24 with `sealed`), `net` is neither its own nor 0, or the
check fails. Everything else in the header is passed on as it is.

### Sequence numbers

`seq` is `epoch << 16 | counter`. A device counts `epoch` up in NVS at
every start and whenever `counter` wraps, and starts `counter` at 1. Within
one network key a pair (`origin`, `seq`) never repeats. A device whose
`epoch` reaches 0xFFFF sends no sealed frames until the network key is
renewed.

### Forwarding

- `down`: a device that has children in the mesh tree sends each new frame
  on once as a broadcast, `hops` + 1. This is how the root reaches every
  device.
- `up`: a device sends the frame on by unicast to its parent, `hops` + 1;
  without a parent, or after a failed unicast, as a broadcast.
- New is a frame whose (`origin`, `seq`) the device has not seen in the
  last 4 s. A frame with `hops` above 6 is not sent on.
- A device sends on every valid frame with `up` or `down`, whatever its
  module, major or kind, and also when it is in a game session. It checks
  a sealed frame before it sends it on.
- The mesh tree itself (beacon, topology, trace) is part of the core, see
  "Core messages". Frames without `up` and `down` reach only direct
  neighbours.

### Security

All devices of one owner form a network with a 16-byte network key, kept
in NVS. It survives updates.

- Every frame of a device that has a key is sealed. The body is encrypted
  with AES-128-GCM under the network key. The nonce is `origin`, `seq` and
  the bytes 0, 2, 3, 4 of the header (12 bytes). The additional
  authenticated data is the header with `hops` set to 0. The tag is cut to
  8 bytes.
- Replay protection: a receiver keeps, for each of the last 64 origins, the
  highest `seq` and a 64-bit window below it, and drops a frame it has
  already taken.
- A device without a key sends and takes only unsealed core messages with
  `net` 0: `info`, `keyOffer` and the pairing messages. It takes `update`
  only over USB.
- `keyOffer` (migration to 1.0, owner decision 2026-12-08): the bridge sends
  the network key once, unsealed, to all devices. A device takes it only
  while it has no key.
- Pairing a later device: the hub and the device exchange X25519 keys
  (`pairHello`, `pairReply`), both derive the same sequence of four
  directions from the shared secret and show it, the person presses it on
  the device, and the hub sends the network key sealed under the shared
  secret (`pairKey`).
- Renewing the key: the hub sends `keyRenew` sealed under the current key
  with the new key. Devices switch after 10 s. A device that missed it
  needs pairing again.

The USB link and the Buzzer API are not encrypted; the API has its token.

## Core messages

Module 0, major 1.

| Kind | Name | Direction | Body |
|---|---|---|---|
| 0 | `info` | device, `up` | device info, below |
| 1 | `infoRequest` | root, `down` | `targetCount` (1 byte), `targetCount` × `origin` (0 = every device) |
| 2 | `unsupported` | device, `up` | `module`, `major`, `kind` of the frame, `reason` (1 unknown module, 2 unknown major, 3 unknown kind, 4 missing capability) |
| 3 | `beacon` | neighbours | mesh beacon ([Mesh routing](mesh-routing.md)) |
| 4 | `topo` | device, `up` | mesh topology report |
| 5 | `trace` | root, `down` | mesh test trace |
| 6 | `keyOffer` | bridge, `down`, unsealed | `key` (16 bytes) |
| 7 | `pairHello` | hub, unsealed | hub's X25519 public key (32 bytes) |
| 8 | `pairReply` | device, unsealed | device's X25519 public key (32 bytes) |
| 9 | `pairKey` | hub, unsealed | network key sealed under the shared secret (16 bytes + 8 bytes tag) |
| 10 | `keyRenew` | hub, `down` | new key (16 bytes) |

A device answers `unsupported` only to a frame with `reply` that names it,
never to a broadcast to every device.

### Device info

Sent after the start, after a change of firmware, equipment or number, on
`infoRequest`, and at most every 30 s.

| Offset | Size | Field |
|---|---|---|
| 0 | 3 | firmware `major`, `minor`, `patch` |
| 3 | 1 | firmware channel: 0 release, 1 PR build, 2 local build |
| 4 | 2 | PR number of a PR build, else 0 |
| 6 | 4 | CI run number, 0 for a local build |
| 10 | 4 | build id: first 4 bytes of the app's SHA-256 |
| 14 | 1 | `board` id |
| 15 | 4 | capability mask |
| 19 | 2 | game number, 0 = none |
| 21 | 1 | battery percent, 255 = unknown |
| 22 | 1 | flags: bit 0 on USB, bit 1 teacher, bit 2 parked, bit 3 in a session, bit 4 auto-update on |
| 23 | 1 | `moduleCount` |
| 24 | 3 each | per module: `id`, `major`, `minor` |
| then | rest | entries `type`, `len`, value: 1 name (UTF-8, at most 16 bytes), 2 equipment (below) |

Receivers skip entries of unknown `type`.

## Modules

A module has a major and a minor version. The device info lists every
module a device has.

- Same major means compatible. A minor version adds messages, fields at the
  end of a fixed message, or entries in a list of `type`, `len`, value.
- A receiver takes a fixed message of at least its first released length,
  reads the fields it knows and skips the rest. A field that is missing
  counts as 0, and 0 always means the behaviour before the field existed.
- A message with a counted array ends with that array, or with a list of
  `type`, `len`, value after it. It never gets fixed fields after the array.
  New data goes into a new kind or a new list entry.
- A frame of a kind the receiver does not know is skipped. With `reply` and
  addressed to the receiver it answers `unsupported`.
- A frame of a module or major the receiver does not have is only sent on.
- A new major is a new protocol. The bridge speaks the old major as long as
  devices with it are in use; a device may implement several majors.
- The bridge sends every device only what its module version can handle,
  and tells games through the Buzzer API what each player has.

Messages of each module are listed in the registry. The pre-1.0 frames map
to them as listed there: the body is the old frame without the fields the
core header now carries (`type`, `proto`; for quiz frames also `origin`,
`msgId`, `ttl`, `hops`).

## Capabilities and equipment

A device reports `board` and a capability mask (words and bits in the
[registry](compatibility.md)). The mask is the board profile plus the
device's equipment. The firmware is one version for every board; each board
gets its own file in the release.

Equipment is what one device has on top of its board, stored in NVS, kept
across updates, and set from the hub, the fleet module or the USB link
(`config equip`). The device sends a new `info` after a change.

| Entry | Values | Capability |
|---|---|---|
| `side` | 0 not fitted, 1 fitted | `side` (rev 1 default 0, rev 2 always 1) |
| `vibration` | none, or driver and pin | `vibration` |
| `motor` | none, or driver and pins | `motor` |

The keys keep their names on every board; the rev 2 layout is the
reference, and rev 1 keys that are fitted later sit at the same places. The
maintenance key combinations (`l1` + `r1` access point, `r2` battery) work
on every device where those keys are fitted.

Drivers for `vibration` and `motor` are specified when the first devices
are wired.

## Buzzer API

`players[]` in `state.get` and `player.joined` carry `version` (firmware
version), `board` and `caps` (list of capability words); `firmware` stays
the build id. With the core frames they also carry `modules`
(`{"quiz":"1.0", …}`). `player.changed` reports a change. The bridge
rejects a command that needs a capability a player lacks, with the error
`unsupported` that names the player. A player with `caps` `null` runs
firmware before 1.0: games treat it as `buzzerboard-rev1` without `side`.
`sim.add` takes `board` and `caps`.

## Versions and updates

- Firmware versions are `MAJOR.MINOR.PATCH` from `version.txt`. Raise it
  before each release; a manual run of the firmware workflow on `main`
  publishes the release `vMAJOR.MINOR.PATCH`. PR builds are
  `MAJOR.MINOR.PATCH-pr.N.RUN`, other builds `MAJOR.MINOR.PATCH-dev`. Versions compare as semantic
  versions; PR builds of one version compare by run number.
- The hub shows each device's version and marks it outdated when it is
  older than the newest version the hub knows: its own or the newest one a
  device reports. A device that reports no version runs firmware before
  1.0 and counts as outdated. "Update all" on the hub sends `update` to
  every outdated device, from the source of the newest version (release or
  PR build), and the hub updates itself after it.
- Auto-update is a setting per Buzzerboard (on by default, set from the
  hub or with `config autoupdate`). It applies to devices that run a
  release. When it is on, the device looks for a newer release 10 minutes
  after the start and then every 24 h, and installs it only when it is not
  in a session, standby or a test, is not the bridge, has had no key press
  for 10 minutes, runs on USB or above 3.5 V, has a known 2.4 GHz network in
  range, and the release has the same major version. It never installs PR
  builds. The firmware major version is the core protocol's major
  version.

## Migration from pre-1.0

1. Firmware 1.0 speaks only core frames. The bridge keeps one pre-1.0
   frame: `FleetCommand` with op `update`, to bring older devices to 1.0,
   and it lists devices it hears only through pre-1.0 frames as outdated.
2. Every device gets firmware 1.0 in one update round (owner go needed).
3. The bridge sends `keyOffer` once at home; from then on every frame is
   sealed.

There are no mixed sessions of devices before and after 1.0.

## Tests

Each released version adds sample frames of every message to
`test/compat/<version>/`. The host tests read the frames of every older
version with the current code, and read the current frames with the rules
of older receivers (shorter fixed messages, unknown kinds and entries). The
bridge tests run sessions with simulated devices of older module versions.
