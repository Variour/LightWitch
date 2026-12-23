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
are assigned in the [compatibility registry](compatibility.md). The light
mesh of the lamps is described in [Mesh compatibility](mesh-compatibility.md);
it is a same-firmware protocol.

Status: owner decision 2026-12-08; firmware 1.0 sends and takes only core
frames. The code: `src/core/CoreFrame.h` (header, sealing, replay window,
sequence numbers), `src/core/CoreLink.h` (one device's side: wrap, check,
sort, send on), `src/core/CorePair.h` (pairing) and
`src/core/CoreManager.h` (key in NVS, device info, key offer, pairing,
USB namespace `core`), tested by `test/host/core_*_test.cpp`.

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
| 0 | 1 | `magic` | 0xC1, core 1. Light mesh frames start with 1-36. |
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
unsealed one. Every module message of 1.0 fits a sealed frame.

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

- Module messages (see "Modules") go through the mesh tree
  ([Mesh routing](mesh-routing.md)): the router
  changes fields in the body (hops, the clock of the quiz frames), so each
  transmission is a frame of the device that sends it, with its own
  `origin` and `seq`, sealed anew.
- Every other sealed frame with `up` or `down` goes on as it came in, only
  `hops` + 1 (`hops` is outside the authenticated data): frames of modules,
  majors and kinds the device does not know, and core messages such as
  `info` and `unsupported`. `origin`, `seq` and the check stay the
  sender's, so a receiver drops every further copy with its replay window.
- `down`: a device that has children in the mesh tree sends each new frame
  on once as a broadcast. This is how the root reaches every device.
- `up`: a device sends the frame on by unicast to its parent; without a
  parent, or after a failed unicast, as a broadcast.
- A device sends on frames whatever their module, major or kind, also in a
  game session, and only after the check. A frame with `hops` 6 or more is
  not sent on. A device drops its own frames when it hears them back.
- Unsealed frames and frames without `up` and `down` reach only direct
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
  already taken. Unsealed frames go through a filter that drops the same
  (`origin`, `seq`) within 4 s.
- A device without a key sends and takes only unsealed core messages with
  `net` 0: `info`, `keyOffer`, the pairing messages, `hub` and `move`. It takes
  `update` only over USB. A device with a key also takes these unsealed messages,
  from devices without one.
- `keyOffer` (migration to 1.0, owner decision 2026-12-08): the gateway
  sends the network key unsealed, every 500 ms for 10 s (USB `core offer`,
  Buzzer API `network.offer`). A device takes it only while it has no key,
  and only in radio range of the gateway. A gateway without a key creates
  one first, unless it heard another network in the last minute.
- Pairing a later device, see "Pairing". A buzzer whose hub is gone, see
  "Moving to another hub".
- Changing the key: the hub's "Neues Netz für alle" sends `rekey` (see
  "Core messages"); devices it does not reach keep the old key. Without
  it: delete the key on every device (USB `core forget`), then offer the
  new one.

The USB link and the Buzzer API are not encrypted; the API has its token.

### Pairing

The hub (or a gateway whose console shows the directions) pairs one device
without a key in its radio range. All messages are unsealed core messages
without `up` and `down`.

1. The hub makes an X25519 key pair and a random `session`, and sends
   `pairHello` every second: `session` and the commitment, the first 16
   bytes of SHA-256 over its public key.
2. Every device without a key answers with `pairReply`: `session` and its
   own X25519 public key. The hub takes the first answer.
3. The hub sends `pairOpen` every second: `session`, the device's
   `origin` as `target`, and its public key. The device checks it against
   the commitment.
4. Both compute SHA-256 over "buzzer pair 1", the X25519 shared secret, the
   hub's and the device's public key and `session`. Bytes 0-15 are the
   pairing key, the two-bit fields of byte 16 from bit 0 the four
   directions (0 up, 1 right, 2 down, 3 left).
5. The hub shows the device's name and the directions. The person presses
   the centre key and then the directions on the device (in the key
   mapping the device uses now), as for the fleet's `pair`. A hub being
   paired shows Mitte and the four directions as buttons on its screen.
6. The device sends `pairConfirm` every second: `session` and an AES-GCM
   tag under the pairing key over nothing (nonce `session`, `origin`,
   "CONF").
7. The hub checks the tag and answers each confirmation with `pairKey`:
   `session`, `target` and the network key encrypted under the pairing key
   (nonce `session`, `target`, "KEYS"), with its tag. The device stores the
   key and sends its `info` sealed.

The hub searches for 60 s. The device waits 90 s for the directions. The
commitment keeps an attacker from choosing a key that gives a wanted
sequence.

### Moving to another hub

`src/core/CoreMove.h`, `src/fleet/MoveKey.h` (owner, 2026-12-22, #586): a
buzzer whose hub is gone comes into the network of another one, without a
cable and without its old hub. It takes a person at the buzzer and a tap at
the new hub ([Hub](hub.md#buzzers-of-another-hub)). The messages are core
messages of kind 12 `move`.

1. Outside a session someone holds Großer Knopf and Mitte for 5 s. A buzzer
   without a key goes on at 3.
2. The buzzer looks for a hub of its own network: 4 s on its channel, 1.5 s
   on each of the 12 other channels and 2 s on its own again, 24 s in all. It
   sends `ask` every 500 ms, sealed with `up`, so relays carry it on. A hub
   of the network answers with its `hub` beacon at once, also in a session.
   That beacon, a `HubSync`, `QuizState` or `QuizInvite` of the network ends
   it: the buzzer stays. Other buzzers of the network are no hub. While
   something else needs the radio (an update, a WiFi connection) the search
   waits and then starts again, for 90 s at most.
3. The buzzer is open for 5 min. It makes an X25519 key pair and a random
   `session`, goes through the channels, 1.5 s each, and sends `seek` every
   2.0 to 2.4 s, unsealed. It stays on the channel of a hub whose unsealed beacon
   carries bit 2 in `flags`, until it has not heard it for 8 s.
4. The hub lists the buzzers that send `seek`. After the presenter's tap it
   sends each of them `take` every 400 ms for at most 12 s. Both compute
   SHA-256 as in "Pairing", over "buzzer move 1", the X25519 shared secret,
   the hub's and the buzzer's public key and `session`; bytes 0-15 encrypt the
   network key as in `pairKey` (nonce `session`, `target`, "KEYS").
5. The buzzer takes the first `take` with its `session` and `target` whose tag
   is right. It stores the new key, then deletes what belonged to the old
   network: the session, its number, the Presenter role, how many people share
   it, parking and the hub's WiFi list. It sends its `info` sealed under
   the new key, which tells the hub that it arrived, and restarts after 2 s.

Until step 5 the buzzer works with its old key and answers its old network.
The time over, its old hub heard at any moment, a session or a restart end the
search, and nothing has changed. If the power goes during step 5, the buzzer
has either the old key and everything with it, or the new key; what is left of
the old network then goes at the next start (NVS `core`/`moved`).

A hub or gateway that pairs without the flag, such as firmware from before,
takes an open buzzer in with the four directions ("Pairing").

What this means for the protection against theft: the network key keeps
strangers out of the radio, it does not lock a buzzer to its owner. Whoever
holds a buzzer in the hand, out of reach of its hub, and has a hub of their own
can use it with that hub. They get neither the old network's key nor its WiFi
list, and nothing opens without the keys held at the buzzer. The way has no
code to compare: in the minutes in which both sides are open, a transmitter in
radio range could offer itself as a buzzer or as a hub. Compare the names and
the number on the hub's sheet with the buzzers on the table before the tap.

## Core messages

Module 0, major 1.

| Kind | Name | Direction | Body |
|---|---|---|---|
| 0 | `info` | device, `up` | device info, below |
| 1 | `infoRequest` | root, `down` | `targetCount` (1 byte), `targetCount` × `origin` (0 = every device) |
| 2 | `unsupported` | device, `up` | `module`, `major`, `kind` of the frame, `reason` (1 unknown module, 2 unknown major, 3 unknown kind, 4 missing capability) |
| 3 | `keyOffer` | gateway, unsealed | `key` (16 bytes) |
| 4 | `pairHello` | hub, unsealed | `session` (4 bytes), commitment (16 bytes) |
| 5 | `pairReply` | device, unsealed | `session`, device's X25519 public key (32 bytes) |
| 6 | `pairOpen` | hub, unsealed | `session`, `target` (the device's `origin`), hub's X25519 public key |
| 7 | `pairConfirm` | device, unsealed | `session`, tag (8 bytes) |
| 8 | `pairKey` | hub, unsealed | `session`, `target`, network key encrypted (16 bytes), tag (8 bytes) |
| 9 | `hub` | hub, `down`, and unsealed | `channel` (the hub's own channel), `flags` (bit 0: `channel` is the hub's WiFi channel, bit 1: the hub has a network key, bit 2: it takes in buzzers of other hubs by a tap) |
| 10 | `rekey` | hub, `down`, sealed | the new network key (16 bytes), `inMs` (2 bytes): ms from this frame to the switch |
| 11 | `wifi` | hub, `down`, and device, `up`; sealed only | the WiFi list for every device: `rev`, `tag`, `part`, `parts`, `flags`, then a piece of the list, below |
| 12 | `move` | device, `up`, sealed (`ask`); device and hub, unsealed (`seek`, `take`) | a buzzer comes to another hub, below |
| 50 | `beacon` | neighbours | mesh beacon ([Mesh routing](mesh-routing.md)) |
| 51 | `topo` | device | mesh topology report |
| 52 | `fleetUp` | device | fleet status on its way to the root |
| 53 | `trace` | root | mesh test trace |

The mesh tree's messages 50-53 are module messages in the sense of
"Modules": their body starts with the type byte (`src/mesh/MeshRoute.h`).

A device answers `unsupported` only to a frame with `reply` that was sent
to it alone (unicast), never to a broadcast.

### New key for every device

The hub sends `rekey` every 500 ms for 10 s, sealed under the current key
with `down`, so the mesh tree carries it on, and switches 11 s after its
first frame. A device with a key takes the first sealed `rekey` while no
change runs and `inMs` is at most 11000, stops key offers and pairing, and
`inMs` after that frame stores the new key, uses it and sends its `info`.
A device that restarts before the switch keeps the old key.

### WiFi list for every device

`src/core/WifiShare.h`, `src/fleet/WifiStore.h`. The hub's "An alle Geräte
geben" sends its WiFi networks to every device and hub with its network key
([hub.md](hub.md#wlan-for-updates)). `wifi` travels sealed only; a frame
without the seal is dropped.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `rev`: counts up with every list handed out |
| 4 | 1 | `tag`: 128-255, random for every list handed out; names it in `FleetStatus` |
| 5 | 1 | `part`: 0 to `parts` - 1 |
| 6 | 1 | `parts`: 1-3; 0 in an answer |
| 7 | 1 | `flags`: bit 0 someone tapped (`asked`) |
| 8 | rest | piece `part` of the list, 218 bytes in every piece but the last |

The list: the number of networks (1 byte, 1-5), then per network the length
of its name (1 byte, 1-32), the name, the length of its password (1 byte,
0-63, 0 for an open network) and the password.

- After the tap the hub sends all parts every 500 ms for 10 s with `asked`
  and `down`, so the mesh tree carries them on. It waits while it tries a
  WiFi network itself. In a session no `wifi` goes out, and devices leave
  what they hear.
- A device takes a list with a higher `rev` than its own, at the same `rev`
  one with a higher `tag`, puts the parts of one sender together, replaces
  its whole list within 0.8 s and stores it. Its next `FleetStatus` carries
  the `tag`.
- A device whose list was changed over USB or the web interface takes the
  hub's list back when it hears it. A hub with such a list keeps it until
  someone taps.
- To a frame with `asked` and an older list a device answers with its own
  `rev` and `tag`, `parts` 0 and `up`. The hub then goes on above that `rev`.
- A device that reports another `tag` later gets the list four times without
  `asked`: at once when the hub hears it, then 15 s, 30 s, 60 s, 5 min and
  every 10 min after the last time, while it is still heard.

Firmware without `wifi` leaves it alone and sends it on like any sealed frame
with `down`.

### Buzzer to another hub

`move`, see "Moving to another hub". The first byte is `msg`.

| `msg` | Name | Body after `msg` |
|---|---|---|
| 0 | `ask` | empty |
| 1 | `seek` | `board` (1 byte), `session` (4 bytes), the buzzer's X25519 public key (32 bytes), device name (16 bytes, zero-padded) |
| 2 | `take` | `session` (4 bytes), `target` (the buzzer's `origin`, 4 bytes), the hub's X25519 public key (32 bytes), network key encrypted (16 bytes), tag (8 bytes) |

Firmware without `move` leaves it alone and sends `ask` on like any sealed
frame with `up`. A hub without it does not answer `ask`; its beacon, sent
every second outside a session, keeps its buzzers all the same.

### Hub beacon

A hub sends `hub` once per second on its channel: sealed with `down` when
it has a network key, so a mesh tree carries it on, and always an unsealed
copy for devices without a key. A hub without WiFi also sends it on one
other channel per second, in turn on channels 1-13. Buzzers and hubs find
the hub's channel with it ([Mesh routing](mesh-routing.md), "Finding a
hub"). Firmware without `hub` ignores it and sends the sealed copy on like
any sealed frame with `down`.

### Device info

Sent sealed after the start and on `infoRequest` that names the device;
without a key unsealed, every 30 s, to direct neighbours only.

| Offset | Size | Field |
|---|---|---|
| 0 | 3 | firmware `major`, `minor`, `patch` |
| 3 | 1 | firmware channel: 0 release, 1 PR build, 2 local build |
| 4 | 2 | PR number of a PR build, else 0 |
| 6 | 4 | CI run number of a PR build, else 0 |
| 10 | 1 | `board` id |
| 11 | 4 | capability mask |
| 15 | 4 | build id: first 4 bytes of the app's SHA-256 |
| 19 | 2 | game number, 0 = none |
| 21 | 1 | battery percent, 255 = unknown |
| 22 | 1 | flags: bit 0 on USB, bit 1 teacher, bit 2 parked, bit 3 in a session, bit 4 auto-update on, bit 5 has the network key |
| 23 | 1 | `moduleCount` |
| 24 | 3 each | per module: `id`, `major`, `minor` |
| then | rest | entries `type`, `len`, value: 1 name (UTF-8, at most 16 bytes) |

Bytes 0-14 are the identity that QuizStatus and FleetInfo also carry.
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

Messages of each module are listed in the registry. Every module message
starts with its type byte, and `kind` is that type (37-70). A message fits
a sealed body (registry, "Sizes in 1.0"). A receiver takes a frame that is
longer than the layout it knows and reads the fields it knows.

### Event memory

`FleetTrace` (type 69, `src/fleet/FleetFrames.h`) carries the
[event memory](techlog.md#event-memory) of a buzzer to the hub, in parts of
up to 220 bytes: on fleet op `trace` all of it, with a help mark the last
60 s. A device sends it only then. Each part goes out twice, the parts
150 ms apart, as a sealed frame with the flag `up`: relays pass it on without
knowing it, so also relays with release 1.0.

| Field | Bytes | |
|---|---|---|
| `type`, `proto` | 2 | 69, 1 |
| `mac`, `number` | 8 | the device |
| `id` | 1 | the same in every part of one answer |
| `mark` | 1 | running number of the help mark, 0 = fetched |
| `part`, `parts` | 2 | from 0 |
| `now` | 4 | the device's clock when it sent this part |
| `flags` | 1 | bit 0: this part holds the last panic |
| `count` | 1 | entries (up to 25), or addresses of the backtrace (up to 24) |
| entries | 8 each | `time << 5 \| kind`, `value`; a panic: time, PC, reason (48), backtrace (4 each) |

Times count 0.1 s in 27 bits. `value` by kind:

| Kind | Value |
|---|---|
| 1 start | the reset reason (`esp_reset_reason_t`) |
| 2 crash | PC of the panic before this start |
| 3 battery | lowest mV of the minute, percent << 16, bit 24 on USB power |
| 4 parent | the last three bytes of its MAC, its RSSI << 24; 0 for none |
| 5 radio | sends without an ACK, frames sent again << 8, RSSI of the parent << 16, channel << 24 |
| 6 keys | presses per second, 4 bits each for up to 7 s, the seconds << 28 |
| 7 orientation | 0 unknown, 1 upright, 2 sideways, 3 sideways left, 4 flat |
| 8 rest state | as in `diag` ([registry](compatibility.md#fields-added-at-the-end-of-frames)) |
| 9 help mark | its running number |

While a device is in an anonymous round, or plays anonymously, it records
and sends the kinds 1-5 only.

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
`unsupported` that names the player. `sim.add` takes `board` and `caps`.

## Versions and updates

- Firmware versions are `MAJOR.MINOR.PATCH` from `version.txt`. Raise it
  before each release; a manual run of the firmware workflow on `main`
  publishes the release `vMAJOR.MINOR.PATCH`. PR builds are
  `MAJOR.MINOR.PATCH-pr.N.RUN`, other builds `MAJOR.MINOR.PATCH-dev`. Versions compare as semantic
  versions; PR builds of one version compare by run number.
- A release and a PR release carry their version in the file `version.txt`.
  Devices read it from the public download address
  (`releases/latest/download/version.txt`,
  `releases/download/pr-N/version.txt`), which does not count against
  GitHub's 60 API calls per hour and address. For a release without the
  file, and with a GitHub token, they ask the API. The workflow uploads the
  file of a PR release last, after the binaries.
- The hub shows each device's version and marks it outdated when it is
  older than the newest version the hub knows: its own, the newest one a
  device reports or the one it found in its own source (a release for a
  release build, the same PR for a PR build). It looks once a day while it
  is in a WiFi network, outside a session ([Hub](hub.md#look-for-a-new-version)).
- "Alle aktualisieren" on the hub sends `update` to the outdated devices from
  the source of the newest version, to at most three at a time, and starts
  the hub's own update last ([Hub](hub.md#update-every-device)). It follows
  each device by its FleetStatus and FleetInfo, sends a lost command again
  and repeats a broken download twice.
- Auto-update is a setting per Buzzerboard (on by default, set from the
  hub or with `config autoupdate`). It applies to devices that run a
  release. When it is on, the device looks for a newer release 10 to 30
  minutes after the start (each device at its own moment) and then every
  24 h, and installs it only when it is not
  in a session, standby or a test, is not the bridge, has had no key press
  for 10 minutes, runs on USB or above 3.5 V, has a known 2.4 GHz network in
  range, and the release has the same major version. It never installs PR
  builds. The firmware major version is the core protocol's major
  version.

## Release 1.0 as the baseline

No firmware of the buzzer family was handed out before release 1.0, so 1.0
reads nothing of earlier builds (owner, 2026-12-18): it takes only core
frames and the lengths of 1.0 ([registry](compatibility.md), "Lengths in
1.0").

1. Every device gets the first release in one update round, devices out of
   reach by cable (owner go needed).
2. The gateway sends `keyOffer` once at home (`network.offer`); from then
   on every frame is sealed.

There are no mixed sessions of devices before and after the first release.

## Tests

Each released version adds sample frames of every message to
`test/compat/<version>/`. The host tests read the frames of every older
version with the current code, and read the current frames with the rules
of older receivers (shorter fixed messages, unknown kinds and entries). The
bridge tests run sessions with simulated devices of older module versions.
