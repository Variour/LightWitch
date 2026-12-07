---
title: Hub
description: The display hub between the presenter's laptop and the buzzers, its SD card, firmware updates and battery.
audience: user
---

# Hub

The hub is a touch display that sits between the presenter's laptop and the
buzzers. The laptop runs the quiz console and talks to the hub over one USB
cable; the hub talks to the buzzers by radio and shows the session, the
devices and the radio state on its screen.

Two boards run the hub firmware:

| Board | Firmware file | USB drive | Status |
|---|---|---|---|
| Waveshare ESP32-C5-Touch-LCD-3.5 | `firmware-esp32c5-hub.bin` | no | in use |
| Waveshare ESP32-S3-Touch-LCD-3.5 (not the 3.5B) | `firmware-esp32s3-hub.bin` | yes | built, not yet tested on the board |

Board details for developers: [ESP32-C5 hub](boards/waveshare-esp32-c5-touch-lcd-3.5.md),
[ESP32-S3 hub](boards/waveshare-esp32-s3-touch-lcd-3.5.md).

## SD card

Both boards have a microSD slot. Use a card formatted as FAT32 or exFAT and
insert it before switching the hub on: the hub looks for the card at start.

## Update the firmware from the SD card

1. Download the hub's firmware file from the release (table above). Keep its
   name exactly as it is.
2. Copy it into the top folder of the SD card.
3. ESP32-C5 hub: insert the card and switch the hub on.
   ESP32-S3 hub: copy the file onto the hub's USB drive, then eject the
   drive (or unplug the cable). The hub also installs it when it starts
   with the file on the card.
4. The display shows "Update von der SD-Karte" with the progress. Leave the
   hub on until it restarts and for 20 s after that. The hub deletes the
   file afterwards.

Eject the drive outside a quiz session: during a session the file waits for
the next start. The hub installs the firmware only; its web interface files
come with the internet update.

## Update over the internet

The update in the hub's web interface downloads `firmware-esp32c5-hub.bin`
or `firmware-esp32s3-hub.bin` from the release. It needs a WiFi network with
internet access on 2.4 GHz.

The console's update for all devices updates the hub too when the hub is
the bridge: the hub sends the update to the buzzers, then installs its own
file and restarts. Enter the hub's WiFi over USB with `config wifi`
([usb-link.md](usb-link.md)), the same as on a buzzer.

## USB drive (ESP32-S3 hub)

Plug the ESP32-S3 hub into the laptop with one USB-C cable. The laptop sees
two things on that cable:

- a serial port: the quiz console finds the hub there by itself
- a drive with the contents of the SD card, for example the console for Mac
  and Windows and the hub's firmware file

The drive belongs to the laptop while it is mounted. The hub takes the card
back when you eject the drive or unplug the cable, and checks it for a
firmware file. To get the drive back on the laptop, unplug the cable and plug
it in again.

The drive runs at USB full speed, about 1 MB/s. Copy large programs to the
laptop and start them there.

## Battery

The hub boards charge a single Li-ion cell (18650) through their AXP2101
power chip. The hub firmware sets at every start:

| Setting | Value |
|---|---|
| Charge current | 1000 mA |
| Charge voltage | 4.2 V |
| Switch-off when the cell is empty | 3.0 V |

Use a cell with a protection circuit, or put a 1S protection board
(DW01A + FS8205A) between an unprotected cell and the hub. A switch in the
positive lead keeps the cell full in storage. Measure the polarity of the
battery plug before the first connection.
