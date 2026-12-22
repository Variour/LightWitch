---
title: Mesh routing
description: Multi-hop forwarding, transmit power and the mesh test of the game session.
audience: developer
---

# Mesh routing for the game session

`src/mesh/MeshRoute.h` carries the game session's radio frames over several
hops, sets the transmit power per device and runs the mesh test.
It is plain C++ (no Arduino); `main.cpp` wires it to ESP-NOW through
`MeshManager`. It runs in every build with `FEATURE_GAME=1`.

## Tree

- Every device sends a beacon (`MeshBeacon`, 31 bytes) to its neighbours:
  root, hops and path cost to the root, its parent, the transmit power of this
  very beacon, number of children, battery, the mesh test state and the
  session of its route (a root: its own session; else its parent's; 0 =
  none).
- Period: trickle from 0.5 s, doubling to 4 s while nothing changes; back to
  0.5 s when the device's route changes, it takes over a new test state or a
  neighbour without route shows up. 1 s during the mesh test, 4 s while a
  round is open.
- Root: the device whose USB link to the console is open (`link hello`),
  or the device that started the mesh test, for the test's duration.
- Parent: the neighbour with the cheapest path. Link cost in 1/16 ETX from the
  path loss as if sent at full power (1 down to -65 dBm, 2 at -80 dBm, 6 at
  -92 dBm), divided by the share of its beacons received; +2 ETX for a
  neighbour below 15 % battery off USB or saving power (fleet op `save`,
  [Technical log](techlog.md)), +4 ETX for 5 s after 3 unanswered
  unicasts. A new parent must be 0.75 ETX cheaper, at most one change per 2 s.
- Never a parent: a device flagged mobile (Presenter-Buzzer), a device whose
  parent is this one, a route of 6 hops or more, and for a device in a
  session a neighbour whose route belongs to another session (owner,
  2026-12-10: two rooms of one kit side by side). A device outside a session
  and a neighbour without a session take any route.
- A route ends when the parent is not heard for 3 beacon periods (at least
  3 s), when session frames flow but the parent stayed silent for 2.5 s, or
  when the root's beacon counter did not move for 20 s.

## Forwarding

- Quiz frames with `origin` 0 (bridge to devices) go out as a broadcast.
  A device with children sends each new one on once, `hops` + 1, and adds the
  time the frame spent on the device to `openOffsetMs` of `QuizState`.
  The game gets these frames in `msgId` order only, per session: a frame not
  newer than the last one of its session is dropped, a step back of 256 or
  more or 3 s without a frame counts as a restarted bridge. A device in a
  session sends on only frames of the session of its route; the frames of
  another session it hears pass it by.
- Quiz frames with another `origin` (devices to the bridge) and topology
  reports go to the parent as an ESP-NOW unicast (acknowledged and repeated by
  the radio). Without a parent, or when the unicast stays unanswered, the
  frame goes out as a broadcast; a parent also sends on broadcasts of its
  children. Copies are recognised by a hash over the frame without the hop
  counters and dropped for 4 s.
- Fleet commands (`FleetCommand`, bridge to devices): every device with a
  route sends each command on as a broadcast, also without children, so it
  reaches devices in charging mode and standby (they send no beacons and
  are in no tree). A device with children sends the first copy it hears and
  then each repeat of the bridge that comes from its parent, three times at
  most. A device without children sends the first copy only, and none while
  a round is open.
- Fleet status (`FleetStatus`, device to bridge): the device broadcasts it
  as before. Its parent adds the device's MAC (`MeshFleetUp`, type 52)
  and sends it toward the root like a topology report. The root
  hands it to the fleet package with that MAC and the level the parent
  received it with, and drops a copy it already heard directly. The status
  of a device in charging mode or standby reaches the bridge directly only.
- LightWitch messages are not forwarded.

## Finding a hub

`src/mesh/HubSeek.h`, run by `ChannelManager` outside a game session in
every build with `FEATURE_GAME=1`: the hubs decide the radio channel of
buzzers and hubs. The lamps keep the channel search of `ChannelManager`.

- A hub sends its beacon (core message `hub`, [Protocol](protocol.md),
  "Hub beacon") once per second on its channel. A hub without WiFi also
  calls on the other channels in turn, one per second: it tunes to the
  channel for 60 ms and sends the beacon there, naming its own channel.
  It reaches all 12 other channels in 24 s.
- A device that hears a beacon naming its own channel has a hub. A device
  without a hub follows a beacon naming another channel at once and stores
  that channel. A device follows its own hub when the hub's beacon names a
  new channel.
- A device that heard no hub for 20 s (3 s after the start) listens on each
  other channel for 1.5 s until it hears a beacon. Without one it goes
  back to its channel and searches again after 60 s, 120 s, then every
  240 s, each plus up to a quarter at random. **Search devices** (web UI)
  and the mesh-wide search start a search at once on a device without a
  hub.
- Hub ranking: a network key first, then a WiFi connection, then the lower
  `origin`. A hub follows a better hub like a device follows a hub. It
  answers a worse hub's call from another channel at once with its beacon,
  so the calling hub hears it before it tunes back. Hubs never search.
- Network: a device with a network key follows only sealed beacons, that is
  hubs of its own network. A device without a key follows the unsealed copy
  of any hub. A hub with a key also answers the calls of hubs without one.
- WiFi (owner, 2026-12-16): buzzers and hubs start without a WiFi
  connection; a hub is enough for them. An update connects for its
  duration and disconnects after it. A device whose search ends without a
  hub tries its stored networks once, until it has a hub again; a network
  the scan does not find gets two tries. While a device stays connected,
  the WiFi channel is its channel. A device that hears a hub turns WiFi
  off and connects again to the same access point once a search ends
  without a hub. A search turns WiFi off the same way. A hub with WiFi
  does not call. A hub that follows a better hub turns WiFi off and
  connects again once it heard no better hub for 20 s.
- Hub WiFi in the background (owner, 2026-12-17, `src/mesh/HubWifi.h`): a
  hub that leads its channel tries its stored networks 5 s after start,
  then after pauses of 30 s, 30 s, 1, 2 and 5 min, then every 10 min; each
  pause counts from the end of a round. A dropped connection starts the
  pauses again. No round in a game session, during an update or channel
  sweep, in standby, or while the hub follows a better hub. A connected hub
  stays connected outside a session and gets its time by NTP.
- The radio leaves its channel only while nothing else needs it: no WiFi
  connection attempt or temporary connection, no update or ArduinoOTA
  transfer, no mesh test, no maintenance AP and no station on the AP. A
  device whose USB link to the console is open (`link hello`) keeps its
  channel; a hub follows a better hub also then.
- In a mesh tree the sealed beacon goes on with `down`, so devices out of
  the hub's reach have a hub too.
- A buzzer on its way to another hub ([Protocol](protocol.md), "Moving to
  another hub") has the radio to itself: this search rests until it stays with
  its old hub or has the new key. It stores the new hub's channel.
- A hub's fallback AP opens on the current channel.

## Transmit power

- Wanted level at the far end: -67 dBm. A device sends with
  `path loss + (-67)` dB for the weakest of its parent and children, between
  2 dBm and the build's `WIFI_TX_POWER`; +6 dB for 15 s after an unanswered
  unicast. Up at once, down by 1 dB per second.
- Full power: outside a session (also whenever WiFi is connected), without a
  route, for 5 s after hearing a neighbour without route, on the root while
  the session's login is open and on a root without children, and in the
  whole mesh after `mesh power max`.

## Radio discipline

- While a round is open (seen in the `QuizState` passing through): beacons
  every 4 s, no topology reports, no trickle resets for lost neighbours.
- Topology reports every 30 s outside the test, only from devices with a route.

## Mesh test

Started from the hub's Funk page, or with `mesh test` on any device's USB
link (docs/usb-link.md). The starting device becomes the root, sets the test
in its beacons, every device in reach takes it over (the newer nonce wins)
and passes it on. The test ends after its time (default 300 s) or with `off`.

On a Buzzerboard the test takes over all LEDs (`MeshTestRender.h`):

| Zone | Shows |
|---|---|
| Ring | place in the tree: white root, green 1 hop, cyan 2, blue 3, violet 4, magenta 5+; red blinking = no route |
| Column | level of the parent's beacons as a bar from red (-95 dBm) to green (-40 dBm); white dot = own transmit power (bottom 2 dBm, top full power). Root: one LED per child. Without route: one red LED per neighbour heard |
| Key LEDs Up, Right, Down, Left | number of children |
| Status dot | white flash: own frame sent; hop colour flash: frame from the parent |
| Column comet | a frame passed on: downward toward the children, upward toward the root |
| Ring flash | the root's trace wave (every 3 s, slow motion every 6 s) |

Slow motion (`slow`): every relay holds the trace and topology reports for
0.8 s per hop, so the wave walks visibly through the room. Game frames are
never held.

During the test every device reports every 2 s (slow motion 4 s); the root
keeps the table for the hub display and `mesh nodes`.
