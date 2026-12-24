---
title: Architecture
description: How the firmware in src/ is organised into modules.
audience: developer
---

# Architecture

An overview of how `src/` is organized, for anyone approaching the firmware
codebase for the first time. For build/flash/update instructions see
[development.md](development.md); for the mesh protocol see
[mesh-compatibility.md](mesh-compatibility.md).

## Module overview

| Module | Responsibility |
|---|---|
| `actions` | `ActionExecutor` turns a button press (`ButtonAction`) into a config change — brightness/color/pattern/scene — via injected callbacks, without depending on any other module directly. |
| `automations` | `AutomationManager` matches an inbound mesh `GenericEvent` against the configured `AutomationBinding` table and fires the first matching rule's actions into `ActionExecutor` — the decentralized automation engine's seed (see `mesh`'s `GenericEventMsg`). |
| `battery` | `BatteryMonitor` samples the battery ADC pin (or reads VBAT from the charger, see `power`) and derives a charge percentage plus on-battery/charging state. |
| `buttons` | `ButtonManager` debounces GPIO/TCA9555-expander buttons (short/long press, double-click), fires the matching action into `ActionExecutor`, and reports raw press/release edges. Keys carry a stable role (`ButtonRoles.h`) other modules look them up by. |
| `config` | Shared config types (`Color`, `LightConfig`, `GroupConfig`, `DeviceConfig`, ...) and the `Config` singleton that persists them to LittleFS/NVS. |
| `fleet` | Fleet package of the quiz buzzer: device states (`PowerState.h`: active, charging, standby, the dimmed LEDs before standby, and the deep sleep and ship mode of the transport protection in `DeepSleep.h`), the charge target, `FleetStatus`/`FleetCommand` frames (`FleetFrames.h`, `FleetRadio.h`), "update all", the maintenance AP key combo, the charging and update displays (`FleetRender.h`), the buzzers without a session (`AsideBuzzer.h`, `AsideRender.h`, [room-games.md](room-games.md)) and the USB namespaces `config`, `fleet` and `test` (`FleetLink.h`, `FactoryTest.h`, see [usb-link.md](usb-link.md)). `FleetManager` wires them to the charger, WiFi, mesh, keys and LEDs; every tunable is in `FleetConfig.h`. |
| `game` | Game session (quiz buzzer): `Participant` joins a session on a buzz press during an invite and runs as a quiet participant until released, `Bridge` repeats the console's session and round state over ESP-NOW, and `Link` speaks NDJSON with the presenter's laptop over USB serial (more namespaces plug in as a `Link::Extension`). `GameManager` wires them to NVS, serial, radio channel, LEDs and, on the Buzzerboard, the orientation sensor; `Lage.h` holds the orientations, the round field `hold` and the key mapping of the logical inputs. Frames are in `GameFrames.h`, every tunable in `GameConfig.h`. |
| `io` | Generic hardware building blocks not specific to one feature, currently the `Tca9555Expander` I2C GPIO expander wrapper. See `src/io/README.md`. |
| `lamp` | `Lamp` loads the lamp file (`/lamp.json`: which LED modules hang on which output, where, and how bright each channel is) and holds the physical brightness model. See [lamp/README.md](lamp/README.md). |
| `led` | `LedDriver` interface plus `Ws2801Driver`/`Ws2812bDriver` implementations that actually push pixel data to the strip/matrix. Render paths can hand over fine values with 8 fractional bits (`setPixelFine`). Elsewhere they are dithered along the chain (`Dither.h`). On the Buzzerboard `Ws2812bDriver` sends the frame from a task of its own every 5 ms (200 Hz) and spreads each channel's fraction over the frames (`TemporalDither.h`), and the brightness clamp keeps each pixel's hue. A session's picture goes through `setPixelHue`, which puts each pixel's three channels on the output's steps together, so LEDs drawn in one colour show one colour. That task sends through SPI2 with DMA (`SpiLedOutput`, `SpiWire.h`: 3 SPI bits per data bit at 2.5 MHz), so interrupts cannot stretch a frame; without the bus it falls back to the RMT and takes turns with flash operations (`FlashGuard`). `LampDriver` sits in front of a light's driver when a lamp output drives it and turns pattern colours into channel duties. `Brightness.h` is the Buzzerboard's brightness model: zone gain, the four stages Aus, Grund, Aktiv and Highlight with their floors, and the device brightness, one place for the session, the fleet's displays and the test picture `test light`. |
| `logging` | `Logger`, a static leveled logger fanning out to pluggable sinks (serial, web UI). |
| `mesh` | ESP-NOW peer mesh (no router required): message types, peer discovery, channel coordination, WiFi-connection election, and encrypted config push. `SoftAp.h` owns the device's softAP: the fallback AP on most boards, a time-limited maintenance AP on the Buzzerboard (no fallback AP). See [mesh-compatibility.md](mesh-compatibility.md). |
| `mqtt` | `MqttManager` publishes Home-Assistant-discoverable MQTT entities per group and applies incoming MQTT commands. |
| `patterns` | `Pattern` interface (one animation per light) and `PatternRunner`, which owns and ticks the active pattern for a light. Individual files (`Breathing.h`, `Candle.h`, ...) are concrete patterns. |
| `power` | `PowerManager` drives the BQ25628 charger (`Bq25628`): host mode and watchdog, charge voltage (the fleet's charge target), LED rail on battery (boost OTG, off in standby), battery ADC for `BatteryMonitor`, and ship mode on a long press of the power key, a low battery or a fleet `off`. |
| `scenes` | `SceneManager` reads/writes scene JSON files; `SceneSyncManager` syncs them between mesh peers. |
| `sound` | `SoundDriver` interface for the onboard audio codec (`Es8311Driver`). See `src/sound/README.md`. |
| `storage` | `SdCardManager` wraps the onboard microSD reader for uploaded sound files. See `src/storage/README.md`. |
| `timesync` | `TimeSync` gets wall-clock time from NTP or a mesh peer, for patterns like `TimeMatrix`. |
| `update` | `Updater`, GitHub-releases-based OTA firmware/filesystem updater, including PR-build tracking. |
| `web` | `BatteryWebServer` serves the dashboard and REST/WebSocket API, driving the rest of the system through injected callbacks. |

## Build features

`FEATURE_GAME` (0 or 1, set in every env's `build_flags` in `platformio.ini`) compiles the `game`, `fleet` and `core` modules in. It is 1 for esp32c5, esp32c6 and the hubs, and 0 for the lamp builds esp32c3, esp32dev and esp32s3, whose OTA slots have no room for them; there the firmware behaves as before the game module.

## Control flow

`main.cpp` wires all modules together through `std::function` callbacks — no
module holds a direct pointer to another except where explicitly passed
(e.g. `PeerRegistry*` into `WebServer::begin`).

Every input source — `ButtonManager`/`AutomationManager` (via `ActionExecutor`),
`MqttManager`, `WebServer`, and inbound `MeshManager` config messages — funnels through a
shared `applyAndPropagateLightConfig()` helper: it updates `Config`, pushes
the new config into the affected lights' `PatternRunner`s, then
re-broadcasts over `MeshManager` and republishes to `MqttManager`.

Each loop iteration, every light's `PatternRunner` ticks its active
`Pattern`, which renders pixels through that light's `LedDriver`. `scenes`
supplies the frame data patterns like `SceneMatrix`/`SceneString` render.

`mesh` keeps all peers on the same radio channel and elects one peer to
hold the WiFi connection; `battery` and `logging` are cross-cutting,
feeding status into mesh presence beacons/MQTT telemetry and log sinks
respectively.
