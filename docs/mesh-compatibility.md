---
title: Mesh compatibility
description: Compatibility rules for the ESP-NOW mesh messages between firmware versions.
audience: developer
---

# Mesh protocol compatibility policy

This document records the current compatibility contract for ESP-NOW mesh messages in `src/mesh/MeshTypes.h` / `src/mesh/MeshManager.h`.

From firmware 1.0 the buzzer family (game session, fleet and mesh routing frames) speaks the core protocol in [Protocol](protocol.md), and numbers are assigned in the [compatibility registry](compatibility.md). This page describes the light mesh of the lamps and the layouts of the buzzer family's frames.

The buzzer-family frames in the table below travel only as the bodies of module messages. A receiver takes a frame that is at least as long as the length given (the fields of later versions follow at the end), and the limits of `QuizState`, `QuizMarks`, `QuizLocal`, `QuizLooks` and `QuizSound` are those in the registry's [Sizes in 1.0](compatibility.md#sizes-in-1-0). `QuizStatus` always carries the identity.

## Policy statement

LightWitch currently treats the mesh wire protocol as a **same-firmware protocol**.

What is supported:
- peers running the same firmware build
- normal packet loss / reordering within that build's existing message handling

What is **not** supported:
- mixed-firmware meshes across different revisions
- rolling upgrades where different mesh schemas are expected to interoperate
- additive struct changes that assume older firmware will safely ignore new fields

Right now that is acceptable because there is no released/deployed version that needs compatibility preserved.

## Why the current policy is this strict

Current mesh messages are sent as raw native C++ struct layouts from `MeshTypes.h`. With the exception of `PresenceMsg.version`, they do not have a schema version or an explicit serialization layer.

That means compatibility depends on details such as:
- field order
- struct padding / ABI layout
- enum sizes
- sender and receiver using the same interpretation of nested structs

That is acceptable for a same-firmware mesh, but it is not a durable compatibility story for staggered upgrades.

If the project ever wants mixed-firmware compatibility after a real release, the fix is not to keep tweaking `PRESENCE_MSG_VERSION` alone. The protocol would need explicit framing/serialization rules and a per-message evolution strategy.

## Presence message decision

`PresenceMsg` is the only mesh payload with an explicit version field.

Current rule:
- receiver requires `len == sizeof(PresenceMsg)`
- receiver requires `m->version == PRESENCE_MSG_VERSION`

Decision:
- **reset `PRESENCE_MSG_VERSION` to `1`** before first real deployment
- **do not keep compatibility code for older presence schemas right now**
- **shorter / older presence frames are intentionally rejected**
- **adding tail fields to `PresenceMsg` still counts as an incompatible change and requires a version bump once releases/deployments matter**

So the version field does **not** mean "best-effort backward compatibility". It is a hard schema gate for the current heartbeat frame.

## Current message inventory

All current `MsgType` payloads were audited against `MeshManager::_onRecv`.

| MsgType | Payload / framing | Current parser rule | Compatibility notes |
|---|---|---|---|
| `Presence` | `PresenceMsg` fixed-size | exact `sizeof(PresenceMsg)` and exact `PRESENCE_MSG_VERSION` | Only explicitly versioned payload. Older/newer layouts are rejected. |
| `LightConfig` | `LightConfigMsg` fixed-size | `len >= sizeof(LightConfigMsg)` | Raw nested `LightConfig` layout; no versioning. |
| `SetGroup` | `SetGroupMsg` fixed-size | `len >= sizeof(SetGroupMsg)` | Raw struct; target filtering happens after parse. |
| `GroupSync` | `GroupSyncMsg` fixed-size | `len >= sizeof(GroupSyncMsg)` | Raw nested `GroupConfig` layout; no versioning. |
| `PhaseSync` | `PhaseSyncMsg` fixed-size | `len >= sizeof(PhaseSyncMsg)` | Raw struct; no versioning. |
| `ProximityPing` | `ProximityPingMsg` fixed-size | exact `sizeof(ProximityPingMsg)` | Receiver ignores payload after framing check. |
| `SceneManifest` | `SceneManifestMsg` variable-length (`count` entries) | header must be present, `count <= MANIFEST_ENTRIES_PER_MSG`, and buffer must contain all advertised entries | Explicit count framing, but still no schema version. |
| `SceneRequest` | `SceneRequestMsg` fixed-size | `len >= sizeof(SceneRequestMsg)` | Raw fixed request with scene id. |
| `SceneChunk` | `SceneChunkMsg` variable-length (`dataLen` bytes used) | header must be present, `dataLen <= CHUNK_DATA_SIZE`, and buffer must contain all advertised bytes | Sender currently transmits full struct size, but receiver validates actual advertised payload length before handing off. |
| `SceneForceSet` | `SceneForceSetMsg` fixed-size | `len >= sizeof(SceneForceSetMsg)` | Raw fixed struct. |
| `SetSceneSync` | `SetSceneSyncMsg` fixed-size | `len >= sizeof(SetSceneSyncMsg)` | Raw fixed struct; target filtering happens after parse. |
| `ConfigChunk` | `ConfigChunkMsg` variable-length (`dataLen` bytes used) | header must be present, `dataLen <= CONFIG_CHUNK_DATA_SIZE`, and buffer must contain all advertised bytes | Sender currently transmits full struct size, but receiver validates actual advertised payload length before handing off. |
| `TriggerUpdate` | `TriggerUpdateMsg` fixed-size | `len >= sizeof(TriggerUpdateMsg)` | Raw fixed struct; no broader mixed-version guarantee is documented yet. |
| `CheckUpdate` | `CheckUpdateMsg` fixed-size | `len >= sizeof(CheckUpdateMsg)` | Raw fixed struct; no broader mixed-version guarantee is documented yet. |
| `SceneEditPush` | `SceneEditPushMsg` fixed-size | `len >= sizeof(SceneEditPushMsg)` | Raw fixed struct. |
| `RequestManifest` | `RequestManifestMsg` fixed-size | exact `sizeof(RequestManifestMsg)` | No payload beyond message type. |
| `TimeSync` | `TimeSyncMsg` fixed-size | `len >= sizeof(TimeSyncMsg)` | Raw fixed struct. |
| `KeyExchangeInit` | `KeyExchangeInitMsg` fixed-size | `len >= sizeof(KeyExchangeInitMsg)` | Raw fixed struct; target filtering happens after parse. |
| `KeyExchangeResp` | `KeyExchangeRespMsg` fixed-size | `len >= sizeof(KeyExchangeRespMsg)` | Raw fixed struct; target filtering happens after parse. |
| `MeshPolicy` | `MeshPolicyMsg` fixed-size | `len >= sizeof(MeshPolicyMsg)` | Raw fixed struct representing replicated state. |
| `WifiRetry` | `WifiRetryMsg` fixed-size | exact `sizeof(WifiRetryMsg)` | No payload beyond message type. |
| `MeshSearch` | `MeshSearchMsg` fixed-size | exact `sizeof(MeshSearchMsg)` | No payload beyond message type. |
| `AudioGroupSync` | `AudioGroupSyncMsg` fixed-size | `len >= sizeof(AudioGroupSyncMsg)` | Raw nested `AudioGroupConfig` layout; no versioning. Mirrors `GroupSync`. |
| `SetPlaylistSync` | `SetPlaylistSyncMsg` fixed-size | `len >= sizeof(SetPlaylistSyncMsg)` | Raw fixed struct; target filtering happens after parse. Mirrors `SetSceneSync`. |
| `PlaylistManifest` | `PlaylistManifestMsg` variable-length (`count` entries) | header must be present, `count <= PLAYLIST_MANIFEST_ENTRIES_PER_MSG`, and buffer must contain all advertised entries | Mirrors `SceneManifest`. |
| `PlaylistRequest` | `PlaylistRequestMsg` fixed-size | `len >= sizeof(PlaylistRequestMsg)` | Mirrors `SceneRequest`. |
| `PlaylistChunk` | `PlaylistChunkMsg` variable-length (`dataLen` bytes used) | header must be present, `dataLen <= PLAYLIST_CHUNK_DATA_SIZE`, and buffer must contain all advertised bytes | Mirrors `SceneChunk`. Playlist metadata only — the audio files a playlist references are never sent this way. |
| `PlaylistForceSet` | `PlaylistForceSetMsg` fixed-size | `len >= sizeof(PlaylistForceSetMsg)` | Mirrors `SceneForceSet`. |
| `PlaylistEditPush` | `PlaylistEditPushMsg` fixed-size | `len >= sizeof(PlaylistEditPushMsg)` | Mirrors `SceneEditPush`. |
| `RequestPlaylistManifest` | `RequestPlaylistManifestMsg` fixed-size | exact `sizeof(RequestPlaylistManifestMsg)` | No payload beyond message type. Mirrors `RequestManifest`. |
| `PlayAudio` | `PlayAudioMsg` fixed-size | `len >= sizeof(PlayAudioMsg)` | Raw fixed struct. One-shot playback trigger — see `PlayAudioMsg`'s comment for the start-sync/participation contract. |
| `StopAudio` | `StopAudioMsg` fixed-size | `len >= sizeof(StopAudioMsg)` | Raw fixed struct. |
| `GenericEvent` | `GenericEventMsg` fixed-size | `len >= sizeof(GenericEventMsg)` | Raw fixed struct. `eventType` is opaque to the mesh layer; no versioning. |
| `Hello` | `HelloMsg` fixed-size | exact `sizeof(HelloMsg)` | **The one deliberate cross-firmware exception** — see below. |
| `QuizInvite` | `QuizInviteMsg` fixed-size, 19 bytes | at least 19 bytes | Game session, see below. Bridge to all, also on foreign channels while login is open. |
| `QuizState` | `QuizStateMsg` variable-length (48-byte head + `echoCount` echo bytes) | head must be present, `echoCount <= 200`, and `len` must equal head + `echoCount` | Game session. Bridge to all; carries the round's `hold` and the race's answering device; the echo is paged by `echoFirst`/`echoCount`. |
| `QuizReport` | `QuizReportMsg` fixed-size, 25 bytes | exact `sizeof(QuizReportMsg)` | Game session. Device to bridge; carries the input's `lage`. |
| `QuizStatus` | `QuizStatusMsg` fixed-size, 63 bytes | at least 63 bytes | Game session. Device to bridge; with flag bit 1 it is a join request; carries the device's `lage`. |
| `QuizAdmit` | `QuizAdmitMsg` fixed-size, 23 bytes | at least 23 bytes | Game session. Bridge to one device, target filtering after parse. |
| `QuizRelease` | `QuizReleaseMsg` fixed-size, 20 bytes | exact `sizeof(QuizReleaseMsg)` | Game session. Bridge to one device or all (`ff:ff:ff:ff:ff:ff`). |
| `QuizChannel` | `QuizChannelMsg` fixed-size, 17 bytes | exact `sizeof(QuizChannelMsg)` | Game session. Bridge to all, announces a channel change. |
| `FleetStatus` | `FleetStatusMsg` fixed-size, 36 bytes | at least 36 bytes | Fleet package, see below. Every device to all, about every 30 s and on a change. |
| `FleetCommand` | `FleetCommandMsg` variable-length (11-byte head + `targetCount` MACs) | head must be present, `targetCount <= 32`, and `len` must equal head + 6 × `targetCount` | Fleet package. Bridge to all or to the listed MACs, three times with one nonce; `update` then also on every other channel 1-13. |
| `FleetInfo` | `FleetInfoMsg` fixed-size, 53 bytes | at least 53 bytes | Fleet package, type 60. Device to all, as the answer to a hub op; never relayed. |
| `QuizKeys` | `QuizKeysMsg` variable-length (17-byte head + 3 bytes per press) | head must be present, `count` 1-8, and `len` must equal head + 3 × `count` | Game session, move rounds. Device to bridge: every unacknowledged key press. |
| `QuizRules` | `QuizRulesMsg` fixed 37 bytes | `len` must be exactly 37 | Game session. Bridge to devices, with each `QuizState` of a burst and every 2 s after a `QuizState` of a round with link field `input`: the round's input rule. Devices without it run the preset of `roundType`. |
| `QuizTeacher` | `QuizTeacherMsg` fixed 17 bytes | `len` must be exactly 17 | Game session. Presenter-Buzzer to bridge: one key pressed or held, sent 3 times 40 ms apart with one `seq`. |
| `QuizShow` | `QuizShowMsg` variable-length (23-byte head + 7 bytes per layer) | head must be present, each of the 7 counts at most 4, and `len` must equal head + 7 × the sum of the counts | Game session. Bridge to devices, with each `QuizState` of a burst and every 2 s after a `QuizState` of a round with link field `show`: the round's display rules per device state. |
| `QuizScene` | `QuizSceneMsg` variable-length (49-byte head + `mapBytes` target bytes) | head must be present, `count <= 4`, `mapBytes <= 125`, and `len` must equal head + `mapBytes` | Game session. Bridge to devices, with each `QuizState` of a burst and every 2 s after a `QuizState` while no round other than idle runs: one scene look and the devices it is for. |
| `QuizEffect` | `QuizEffectMsg` variable-length (23-byte head + `mapBytes` target bytes) | head must be present, `mapBytes <= 125`, and `len` must equal head + `mapBytes` | Game session. Bridge to devices: a flash, sent 3 times 50 ms apart with one `seq`. |
| `QuizDirect` | `QuizDirectMsg` variable-length (15-byte head + `mapBytes` target bytes) | head must be present, `mapBytes <= 125`, and `len` must equal head + `mapBytes` | Game session. Bridge to devices, after each `QuizState`: the devices in direct mode, up to 60. |
| `QuizLeds` | `QuizLedsMsg` fixed 121 bytes | `len` must be exactly 121 | Game session. Bridge to one device in direct mode: its 35 pixels (21 column places, 8 ring places, dot, 5 keys). |
| `QuizRaw` | `QuizRawMsg` variable-length (15-byte head + 10 bytes per event) | head must be present, `count` 1-4, and `len` must equal head + 10 × `count` | Game session. Device in direct mode to bridge: its newest key edges, orientation changes and rated beat presses with each new one, once toward a parent that confirms frames, else 3 times 40 ms apart. |
| `QuizLocal` | `QuizLocalMsg` variable-length (15-byte head + 23 bytes per entry) | head must be present, `count` 1-10, and `len` must equal head + 23 × `count` | Game session. Bridge to devices in direct mode: beat, hold and tilt per device, a change once at once, all after each `QuizState`. |
| `QuizMarks` | `QuizMarksMsg` variable-length (19-byte head + `count` mark bytes) | head must be present, `count <= 200`, and `len` must equal head + `count` | Game session, type 62, move rounds. Bridge to all with each `QuizState` page of a burst and every 2 s after one, once a device of that page has a colour mark. |
| `QuizLooks` | `QuizLooksMsg` variable-length (19-byte head + `count` looks of 7 bytes) | head must be present, `count <= 32`, and `len` must equal head + 7 × `count` | Game session, type 64, idle states and pick rounds. Bridge to all once a device of that page has a look: in a pick round after each `QuizState` page, in an idle state with each page of a burst, every 2 s and after a look changed. |
| `QuizTilt` | `QuizTiltMsg` fixed 16 bytes | `len` must be exactly 16, `x` and `y` within -100..100 | Game session, type 65. Device in direct mode with tilt to bridge: its newest tilt, once per report. |
| `QuizPalette` | `QuizPaletteMsg` variable-length (17-byte head + 3 bytes per value) | head must be present, `count <= 41`, and `len` must equal head + 3 × `count` | Game session, type 67, scale rounds with colours of their own. Bridge to devices, with each `QuizState` of a burst and every 2 s after a `QuizState` of a round with link field `colors`: one colour per value, `min` first. |
| `QuizKeyColors` | `QuizKeyColorsMsg` fixed 29 bytes | at least 29 bytes | Game session, type 68. Bridge to devices, with each `QuizState` of a burst and every 2 s after one, while the bridge has key colours (the hub's `stil.json` `tasten`): r, g, b per answer key in the order up, right, down, left, enter. |
| `MeshBeacon` | `BeaconMsg` fixed-size, 31 bytes, `ver` 1 | at least 31 bytes and `ver == 1` | Mesh routing (docs/mesh-routing.md). Every game build to its neighbours, never relayed. |
| `MeshTopo` | `TopoMsg` fixed-size, 36 bytes, `ver` 1 | exact `sizeof(TopoMsg)` and `ver == 1` | Mesh routing. Device to the root over the tree. |
| `MeshFleetUp` | `FleetUpMsg` fixed-size, 46 bytes, `ver` 1 | at least 46 bytes, `ver == 1` and a `FleetStatus` inside | Mesh routing. A device's `FleetStatus` with its MAC, from its parent to the root over the tree. |
| `MeshTrace` | `TraceMsg` fixed-size, 7 bytes, `ver` 1 | exact `sizeof(TraceMsg)` and `ver == 1` | Mesh test. Root to all over the tree. |

## The `Hello` exception

Every message above is same-firmware-only, by design. `HelloMsg` is the single deliberate exception, and it exists to resolve a real conflict: onboarding a brand-new device requires it to be discoverable, receive a WiFi-config push, and be nudged to check/install a firmware update — all before it's guaranteed to run firmware compatible with `PresenceMsg`. Without a discovery path that survives a version mismatch, a new device on different firmware can never be brought up to date at all.

This does not reopen the "no compatibility code" rule for the rest of the protocol:

- `HelloMsg` carries only `name` + `fwVersion` + `wifiConnected` + `hasWifiNetworks` — enough to show a device in the dashboard, target it by MAC, and tell whether a WiFi-config push or an update check is the right next step. It never carries state that needs merging or interpreting.
- It has **no version field**. Its shape may still move during this feature's own development (mirrors `PresenceMsg`'s "reset before first real deployment" convention — see above), but once a released firmware is broadcasting a given layout, it must **never change again** — no new fields, ever, from that point on. If onboarding needs more information after that, that's a new `MsgType`, not a change to this struct. That's what keeps its exact-size check safe permanently, instead of becoming another `PRESENCE_MSG_VERSION`-style gate that itself needs versioning.
- Every device broadcasts it unconditionally (same 5 s cadence as `PresenceMsg`), regardless of onboarding state — so discovery is symmetric and doesn't depend on either side knowing it's "new".
- Receiving a `Hello` also counts as "peer heard" for `ChannelManager`'s channel-lock logic of the lamps, the same as a valid `PresenceMsg` did before — so channel convergence no longer depends on the two devices' `PresenceMsg` schemas matching either.
- Once a device starts sending a `PresenceMsg` this receiver accepts, it's treated as a full peer; `Hello` only ever represents "seen, but not yet interoperable with the full protocol."

## Game session frames (`Quiz*`)

The `Quiz*` types belong to the game session module (`src/game/`). Their layouts live in `src/game/GameFrames.h`, not in `MeshTypes.h`, so the module's protocol code builds without Arduino; `MeshTypes.h` mirrors the type numbers and `static_assert`s that both agree.

- Packed, little-endian, every frame at most 250 bytes (ESP-NOW v1). Each frame starts with a 12-byte header (`type`, `proto`, `fleet`, `origin`, `msgId`, `ttl`, `hops`, `dist`, `flags`) and the session id.
- `proto` (1 in v0, 2 since `QuizState` carries the race's answering device) is checked by the game module, not by the mesh layer. The mesh layer only checks framing, sends every framed quiz frame to `MeshManager::setOnQuizFrame` with its RSSI, and `MeshManager::broadcastQuizFrame` applies the same check before sending.
- Devices outside a session handle only `QuizInvite`, and only when they have a buzz key.
- While login is open the bridge invites once per second on its channel and visits the next foreign channel every 300 ms for about 30 ms. While a round is announced or open, or a device is in direct mode, it visits a foreign channel at most every 3 s (owner, 2026-12-10: login may stay open for the whole session).
- Orientation (firmware spec "Lage v0", USB side in [usb-link.md](usb-link.md)): `QuizStatus` and `QuizReport` end with `lage` (0 unknown, 1 `hochkant`, 2 `quer`, 3 `quer-links`, 4 `liegend`): the device's accepted orientation, and the orientation an input was read in. The high nibble of `QuizStatus.lage` carries the key mapping in use (same values). `QuizState` carries `hold` after `correct`: low nibble 0 `frei`, 1 `hochkant`, 2 `quer`, 3 `liegend`, 4 `fest`, 5 `auto`, 6 `waehlen`; high nibble the allowed orientations (bit 4 `hochkant` to bit 7 `liegend`, 0 = all).
- `QuizState` header `flags`: bit 0 says that only each device's first answer counts in the round (link `firstOnly`). Bit 1 says the quizmaster rated the race winner's answer wrong (link `verdict`), bit 2 marks a rainbow scale of 21 steps (link `display`), where `correct` is the right step. Bit 3 marks an anonymous round (link `anonymous`). Bit 4 marks the idle state after a block of the quiz ended (link `ended`). Bit 5 says the answer review is released (link `game review`); it belongs to the session, not to the round. Bit 6 marks a scale whose value comes from the device's tilt (link `via` "tilt"), with `keyMask` 0. Bit 7 marks a zone scale with a start value (link `start`), carried in `correct`. Every other header `flags` bit, and the header `flags` in every other quiz frame besides `QuizStatus`, stays 0.
- `QuizStatus` header `flags` (owner, 2026-12-10): a member says goodbye. Bit 0 (`kByeOff`): switched off with the power key or fleet `off`; it keeps its session and its number and rejoins when switched on. Bit 1 (`kByeLeave`): it left the session at the device (leave combination). The device sends such a status three times at once and then goes off or restarts; the bridge acts on the first one from the device that holds the number (link event `bye`).
- Shared buzzers (owner, 2026-12-21, [shared-buzzers.md](shared-buzzers.md)): `QuizStatus` header `flags` bits 2-4 carry the people at the buzzer (1-4, 0 = not said). `QuizState` `flags2` bit 5 says the option is on, bit 6 that the players set their number. The persons 2-4 at buzzer n have the numbers 500 + (n - 1) · 3 + (person - 1), as the origin of a `QuizReport` and in the echo; `HubState.pause` bits 2-3 carry the setting (0 off, 1 on, 2 ask).
- `QuizStatus` flag bit 4: the participant chose its animal name. Bit 6: it chose anonymous; without bit 6 it plays visibly (link `named`, `chosen`). Bit 7 stays 0.
- `QuizStatus` flag bit 5: the device is the Presenter-Buzzer (link `"teacher":true`).
- `QuizStatus` flag bit 0 (owner, 2026-12-15): the device charges, at least 20 mA flow into its battery (link `chg`). A hub reads USB power from the energy report (`mode` bit 5). Hub sync `HubMember` flags: bit 4 on USB power, bit 6 charging. Each `HubMember` ends with `value` (the answer, 0 for an anonymous device) and `score` (right answers in the session): 32 bytes per entry. Bits 2-4 of its `outcome` carry the orientation the device is held in (0 = unknown, since 2026-12-21).
- Pause (owner, 2026-12-21): `QuizState` `flags2` bit 4 says the session pauses. `QuizState` keeps `openOffsetMs` and `turnLeftMs` where they stood; a device takes both anew when the bit changes, locks its keys and sends `QuizLive` for held keys and orientation while it is set. Hub sync `HubState` ends with `hold` (as in `QuizState`) and `pause` (bits 0-1 who started it: 1 program, 2 hub, 3 Presenter-Buzzer; bit 6 a program's game in direct mode runs; bit 7 the session pauses): 144 bytes, a receiver takes frames from 142 bytes on.
- Identity: `QuizStatus` carries 15 bytes `caps::Ident` after `lage`: firmware version (`major`, `minor`, `patch`, channel 0 release / 1 PR build / 2 local build, PR number 2 bytes, CI run 4 bytes), `board` id and the 32-bit capability mask ([compatibility.md](compatibility.md)).
- `QuizInvite` `inviteFlags` bit 0: the console asks every player to choose name or anonymous (link `ask` in `game session`). Bit 1 (`kInviteAskAnon`, since 2026-12-07): the hub asks the devices that play anonymously whether they play with their name; only those devices offer the choice. Every other bit stays 0.
- Echo bit 7 (`kEchoAnswer`): in a race the value is the answer key of the device with the turn (1-5 below the bit), told apart from its buzz value 1. In every other round the echo is the device's value as it reported it, which in a votes round can be 128 or more (`kNoValue` 255 = none).
- `QuizState` carries `turn` (the number that has the turn, 0 = none), `turnMs` (its time) and `turnLeftMs` (of that left at send, 0 = over) after `hold` (proto 2). Only the device with the turn takes input with the keys the round frees for it; in a race that is the device that answers (link `game answering`). The field does not depend on the round type, so turn-based rounds can use it the same way.
- Move rounds (`roundType` 4): `QuizKeys` (type 46, after the fleet frames) carries a device's unacknowledged presses, oldest first, each as `kseq` (press counter, per device and round: 1-255, after 255 comes 1; 0 never occurs), `key` (the `Key` index of up, down, left or right: logical with a `lage`, the physical key without; or of enter or buzz, when the round's `keyMask` holds them) and `lage`. In a move round the `QuizState` echo holds per number the last `kseq` the bridge passed on (0 = none). The bridge passes each press on once: only a `kseq` newer than the last one (mod 256, 1-127 ahead); a join status from a device that holds no round (`lastRoundId` other than the bridge's round) starts that count again.
- Colour marks (owner, 2026-12-07): in a move round the bridge sends `QuizMarks` (type 62) right after a `QuizState` page (each page of a burst, then every 2 s) once any device of that page has a mark: `roundId`, `first` (first number covered), `count` (at most 200) and per number one mark byte, low nibble colour A, high nibble colour B (`Color` values; 0 = colour A alone), 0 = no mark. The device shows its mark on the ring: colour A on the lower left and upper right corner, B on the other two.
- Avatar looks (owner, 2026-12-08): in an idle state and in a pick round the bridge sends `QuizLooks` (type 64) right after a `QuizState` page once any device of that page has a look (pick round: each page; idle: each page of a burst, every 2 s and after a look changed): `roundId`, `first`, `count` (at most 32) and per number 7 bytes: colour a (r, g, b), colour b, and `style` with the pattern in bits 0-3 (0 none, 1 breathe, 2 wave, 3 sparkle, 4 flicker, 5 hop, 6 beat, 7 shimmer, 8 dash), the tempo in bits 4-5 (0 slow, 1 medium, 2 fast), bit 6 = the avatar under the device's frame in a pick round (not its own), bit 7 = its own avatar; `style` 0 = no look.
- Scale column (owner, 2026-11-14): `QuizState` carries `scaleLook`: bit 0 marks only the own value (else every value up to it), bit 1 keeps the first LED of each group dark, bit 2 says the round has colours of its own, bit 3 (owner, 2026-12-21) marks the middle value of a scale with 5 values and more at Aktiv (the 5 of 0-9, 0-10 and 1-10, the 3 of 1-5); the byte after it stays 0. With bit 2 the bridge sends `QuizPalette` (type 67): `session`, `roundId`, `count` (values, at most 41) and per value r, g, b at full strength, `min` first. A device shows the default colours until the palette of its round arrives. `scaleMax - scaleMin + 1` is at most 41.
- Key colours (owner, 2026-12-18): a design sets the LED colour of each answer key. The hub reads them from `stil.json` `tasten` `led` and its bridge sends `QuizKeyColors` (type 68) with the companions of each `QuizState`: `session` and r, g, b for up, right, down, left, enter. A device draws its answer keys in them from then on and starts every session with the built-in colours (green, blue, red, yellow, rose).
- Letgo rounds (`roundType` 5): `keyMask` holds only buzz; the device reports 0 (let go before the start), 1 (holding) or 2 (let go after the start, once) as its `QuizReport` value, `pressOffsetMs` the moment of the edge.
- Votes rounds (`roundType` 6, owner 2026-12-19, Stimmen verteilen): `keyMask` holds 2-4 directions, `scaleMax` the votes per player (2-6). The device reports its whole spread as one byte in `QuizReport.value` with a new `valueSeq` per press; the byte is the spread's place among all spreads of at most 6 votes ([compatibility.md](compatibility.md#quizstate-round-types)), 255 = no vote. The bridge echoes the byte like an answer and drops a byte that is past the last place, holds more votes than `scaleMax` or votes for a key the round does not free. There is no `QuizRules` for this round type.
- Input rules: `QuizRules` (type 47) carries `session`, `roundId`, `mode` (1 once, 2 pick, 3 counter, 4 log), `flags` (bit 0 firstOnly, bit 1 repeat, bit 2 release: Enter releases a given answer), `keyValue[10]` (per `Key` index, 0 = no input), `upKey`, `downKey`, `confirmKey` (`Key` index, 0xFF = none), `min`, `max`, `firstUp`, `firstDown` and `sendDelayMs` (uint16). A device applies it to the round with that `roundId` and falls back to the preset of `roundType` for a frame that does not fit the round's keys. A report with value 255 releases the device's answer.
- Presenter-Buzzer: `QuizTeacher` (type 48) carries `session`, `key` (`Key` index), `hold` (0 = pressed, 1 = held 1 s; a device sends 0 for every press and 1 for a hold, the bridge passes both to the hub, the console gets only 1) and `seq` (1-255, after 255 comes 1). The bridge passes a `seq` on once and only from a device it admitted as teacher.
- Scenes and direct mode: `QuizShow` (54), `QuizScene` (55), `QuizEffect` (56), `QuizDirect` (57), `QuizLeds` (58) and `QuizRaw` (59); layouts and how a device picks what it shows in [game-building-blocks.md](game-building-blocks.md#scenes-and-direct-mode-frames-54-59). Beat and hold: `QuizLocal` (61), in [game-building-blocks.md](game-building-blocks.md#beat-and-hold-frame-61). Tilt: `QuizTilt` (65), in [game-building-blocks.md](game-building-blocks.md#tilt-frame-65).

### Quiet mode and the Hello rule

While a device is in a game session (participant from join until release, bridge from the start of a session until its end), `MeshManager::setQuiet(true)` makes it send and handle only `Quiz*` frames, `FleetCommand` (so the console's `brightness` and the hub ops reach a session) and `FleetInfo`. It sends no `Presence`, no `Hello`, no `MeshPolicy`, `GroupSync`, `AudioGroupSync`, `PhaseSync` or proximity pings, and it ignores every other received type. This is a deliberate exception to the unconditional `Hello` cadence above, for the duration of a session only. A participant leaves a session by restarting into normal operation; the bridge goes back to it, WiFi included, when its session has ended.

## Fleet frames (`Fleet*`)

The `Fleet*` types belong to the fleet package (`src/fleet/`: charging mode, transport protection, "update all"). Like the quiz frames, their layouts live in `src/fleet/FleetFrames.h`; `MeshTypes.h` mirrors the type numbers and `static_assert`s that both agree. Builds with `FEATURE_GAME=0` (esp32c3) have neither the quiz nor the fleet frames and log them as unknown types.

- Packed, little-endian, at most 250 bytes. Both start with `type` and `proto` (1 in v0); the fleet package drops other `proto` values, the mesh layer only checks framing.
- `FleetStatus`: device number, state (`active`, `charging`, `standby`), battery percent and mV, charge status, charge target, USB, WiFi and parked flags (bit 2 since 2026-12-07), firmware build, fleet update state, percent and error, error bits. Only a detected Buzzerboard sends it, and not in a game session.
- `FleetCommand`: a nonce (receivers act once per nonce, for 30 s), an op (`update` with source release or PR number, `charge` with target, `off`, `ap` with minutes, `brightness` with 0-255) and 0-32 target MACs (0 = every device). A detected Buzzerboard or hub acts on it, every hub build on `update` (with its own firmware file), in a game session only on `brightness`, the hub ops below except `join` and an `off` aimed at the device; parked only on the hub ops, `update` and `off`; any device can be the bridge that sends it.
- Hub ops (2026-12-07, from the hub's device menus), `arg` and `pr` as noted: 6 `identify` (`arg` seconds of yellow blinking, 0 = stop), 7 `light` (`arg` 0 dark, 1 lit), 8 `role` (`arg` 1 teacher, 0 player, stored), 9 `anonymous` (the device plays anonymously in its session), 10 `lage` (`arg` the orientation the device counts as standing in and whose key mapping it uses, 0 = the rounds decide), 11 `park` (`arg` 1 parked, 0 back; stored: dark, no session, only hub ops and `update`), 12 `reboot`, 13 `info`, 14 `join` (`pr` session, `arg` channel: join that session without a key press), 15 `pair` (`arg` number of directions 1-8, 0 = stop; `pr` the directions after the centre key, 2 bits each from bit 0: 0 up, 1 right, 2 down, 3 left, in the device's key mapping). Firmware 1.0.0 (2026-12-08): 17 `autoupdate` (`arg` 1 on, 0 off, stored), 18 `equip` (`arg` the entry, 1 = side keys; `pr` the value, 1 fitted, 0 not fitted; stored). The device answers ops 6-11, 13, 17 and 18 with a `FleetInfo`, and sends one at each step of `pair`.
- `FleetInfo`: number, flags (bit 0 teacher, 1 plays anonymously, 2 dark, 3 parked, 4 in a session, 5 blinking, 6 USB), `lage` (low nibble the orientation it stands in, high nibble the one set with `lage`), `pair` (directions done, 255 = whole sequence, 0 outside pairing), reset reason, uptime in s, free internal heap in KB, WiFi channel, transmit power in dBm, mesh hops (255 = no route), battery percent, firmware build and the device name (16 bytes, zero-padded). Flag bit 7 says auto-update is on, and 15 bytes `caps::Ident` follow the name (as in `QuizStatus`). Sent once 20-400 ms after an op and once 2-6 s after the start.
- Buzzers and hubs find their channel through the hubs' beacon ([Mesh routing](mesh-routing.md), "Finding a hub"); "peer heard" plays no part there.
- The mesh router passes both on ([mesh-routing.md](mesh-routing.md), "Forwarding"): a `FleetCommand` unchanged as a broadcast, a `FleetStatus` wrapped in `MeshFleetUp`. It never passes on a `FleetInfo`: the hub hears it directly.
- The USB side (the bridge's `fleet` namespace) is in [usb-link.md](usb-link.md).

### Fleet-only mode and the Hello rule

In charging mode and standby, `MeshManager::setFleetOnly(true)` makes a device send only `Fleet*` frames and handle only `Fleet*` frames and `QuizInvite` (an invite wakes a device from standby). Like quiet mode it sends no `Presence`, no `Hello` and none of the periodic syncs; this is a second deliberate exception to the unconditional `Hello` cadence, for as long as the device is in charging mode or standby. Quiet mode wins while both are set. It still takes the hubs' beacon, so a device that boots on the charger finds the hubs' channel.

## Audit conclusions

1. `PresenceMsg` versioning is a hard reject gate, not a compatibility layer.
2. Most other mesh messages still rely on raw `sizeof(...)` parsing with no explicit versioning.
3. Under the current same-firmware-only policy, that is acceptable for now.
4. The unsafe part found in the review was malformed/truncated variable-length packets, not just version numbering.

This review therefore tightened receive-side framing for:
- `SceneManifest`
- `SceneChunk`
- `ConfigChunk`
- zero-payload event frames (`RequestManifest`, `WifiRetry`)
- fixed-size `PresenceMsg` exact-size enforcement

These changes prevent callbacks from reading past the received buffer when a packet advertises more entries/data than were actually delivered.

## Release / rollout policy

Current rollout assumption:
- there is no released/deployed protocol to remain compatible with yet
- mesh compatibility is defined only for devices on the same current firmware
- if cross-version behavior becomes important after a real release, it must be designed explicitly and documented per message type

## Future rule for protocol changes

Until a real versioned serialization layer exists, use this rule:
- if a mesh message layout changes incompatibly, either
  - bump that message's explicit version field if it has one, or
  - create a new message schema / message type instead of silently reusing the old one
- do not treat "older firmware will probably ignore the extra bytes" as a supported compatibility mechanism

That keeps the current policy honest: same-firmware meshes are supported; cross-version compatibility is not promised unless it is explicitly designed later.
