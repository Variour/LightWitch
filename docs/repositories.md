---
title: Repositories
description: What belongs in LightWitch, what belongs in an application, and how both share numbers and code.
audience: developer
---

# Repositories

LightWitch is the platform: the firmware, the interfaces to it and their
documentation. Applications such as a quiz console or a game live in their
own repositories and reach the devices only through these interfaces. They
bring their own content.

## LightWitch

- Firmware for every board in `src/`: buzzers, hubs, lights.
- The interfaces and their docs: the radio protocol
  ([protocol](protocol.md), [compatibility registry](compatibility.md)), the
  [USB link](usb-link.md), the [Buzzer API v1](buzzer-api/README.md) with
  bridge, simulator and the JavaScript and Python clients in `tools/`, and
  the docs website.
- The hardware rules an application builds on: what a device shows for a
  colour, an avatar look or a sound, and which capabilities a board and a
  single device have (see [compatibility registry](compatibility.md)).
- A neutral look: without content from an application the devices and the
  hub show numbers, neutral colours and the built-in fonts.

Keep out of LightWitch: question catalogs, figures (names, pictures,
pictograms, stat blocks), logos, the colours and fonts of an organisation,
game rules and event data. The firmware knows numbers and generic fields
only: device number, avatar 1-250, figure numbers on the SD card. To let an
application change something the firmware shows, add a generic field or
file format and document it.

## Applications

An application:

- talks to the devices through the Buzzer API v1 (or the USB link);
- brings its content and puts it on the hub's SD card in the formats of the
  [hub page](hub.md); [Figures, icons and look](buzzer-api/customizing.md)
  lists what an application can bring and where it shows;
- asks the bridge for `features` and the devices for their capabilities and
  uses only what they report;
- keeps the Buzzer API client, the bridge or the
  buzzer picture (`tools/buzzer-picture`) as a vendored copy
  with a sync script and a `SOURCE` line that names the LightWitch commit.
  Change the copy only by syncing; make changes in LightWitch. The clients,
  the bridge and the picture are GPL-3.0-or-later;
- draws the buzzer only with the buzzer picture, its look from the
  application's design.

Firmware changes that an application needs go into LightWitch as their own
pull request, with the interface and its docs.

## Shared numbers

- Radio frame types, modules, fleet operations, capability words and board
  profiles: take the next free number from the
  [compatibility registry](compatibility.md), check the open pull requests
  for numbers already in use, and register the number in the pull request
  that uses it.
- Radio frames of the buzzer family follow [protocol](protocol.md); the
  light mesh of the lamps follows [mesh compatibility](mesh-compatibility.md).

## Branches and pull requests

- Base a pull request on another one only when it needs that code, and name
  the base in its description.
- Work that goes into the same release meets on one collector branch.
  Merge the collector into `main` once it is tested on hardware, then close
  the pull requests it contains.
