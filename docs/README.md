---
title: Documentation
description: Index of the LightWitch docs and how to write pages for the planned website.
audience: developer
---

# Documentation

The docs are planned to go on a website together with the tools (owner,
2026-12-04). Pages written in this shape can be published as they are by a
static site generator that reads Markdown with front matter (MkDocs,
VitePress, Docusaurus, Astro, …). Which one is open.

## Pages

For people who use the devices:

| Page | Content |
|---|---|
| [Hub](hub.md) | display hub: SD card, firmware update from the card, USB drive, battery |
| [Shared buzzers](shared-buzzers.md) | several people at one buzzer: switch it on, answer and pass on, the ring, numbers |
| [Without a session](room-games.md) | Feedback at the exit, Finde deine Gruppe and Farben-Crash, started at the hub |
| [USB link](usb-link.md) | NDJSON protocol of the USB serial port, device states of the Buzzerboard |

For developers:

| Page | Content |
|---|---|
| [Repositories](repositories.md) | what belongs in LightWitch and what in an application, shared numbers, vendored copies |
| [Architecture](architecture.md) | modules in `src/` |
| [Development](development.md) | build, flash, OTA, web UI on the laptop |
| [Hosting](hosting.md) | web UI preview on Azure |
| [Protocol](protocol.md) | radio protocol from firmware 1.0: core, modules, security, capabilities, versions |
| [Compatibility registry](compatibility.md) | frame types, modules, fleet ops, capability words, boards, release files |
| [Mesh compatibility](mesh-compatibility.md) | the lamps' light mesh, the layouts of the buzzer family's frames and their compatibility rules |
| [Mesh routing](mesh-routing.md) | multi-hop forwarding, transmit power, mesh test of the game session |
| [Technical log](techlog.md) | battery reports of the buzzers, runtime on the hub, the hub's technical log on the SD card |
| [Game building blocks](game-building-blocks.md) | what the firmware holds for game mechanics |
| [Sound](sound.md) | piezo of Buzzerboard rev 2: built-in sounds, game sounds, volume, rules |
| [Vibration](vibration.md) | vibration motor of Buzzerboard rev 2: patterns, levels, rules, TMC2300 drive, USB test |
| [Hall keys](hall-keys.md) | shoulder keys L1/L2 of Buzzerboard rev 2: Hall sensors, calibration, thresholds, magnet, USB test |
| [Remotes](remotes.md) | research on remote controls |
| [Known issues](known-issues.md) | open problems |
| [Decisions](lightwitch-decisions.md), [Rework plan](lightwitch-rework-plan.md) | direction of the project |
| [Boards](boards/) | per-board pins and settings: [ESP32-S3-AUDIO-Board](boards/waveshare-esp32-s3-audio.md), [ESP32-C5 hub](boards/waveshare-esp32-c5-touch-lcd-3.5.md), [ESP32-S3 hub](boards/waveshare-esp32-s3-touch-lcd-3.5.md) |

## Writing a page for the website

- Start the page with front matter: `title`, a one-sentence `description`,
  and `audience` (`user` or `developer`).
- One topic per page, the title as the only `#` heading.
- Link other pages relatively (`boards/…md`, `../hub.md`), never to GitHub
  URLs of this repository.
- User pages explain what to do with the device and name files as the user
  sees them (release assets, files on the SD card). Source paths, build
  flags and registers go on developer pages.
- Images next to the page in an `images/` folder, referenced relatively.
- Write in English, like the rest of the repository.
