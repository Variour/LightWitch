---
title: Downloads
description: Firmware for every device, the buzzer bridge and the Buzzer API playground.
audience: user
---

# Downloads

<LatestRelease />

## Firmware

Every release holds the firmware for all devices. Download the files for your
device, open the web flasher at <https://esp.huhn.me> in Chrome or Edge,
connect the device by USB, add each file at its address and click
**Program**. Step by step:
[First install from a GitHub release](../README.md#first-install-from-a-github-release-no-tools-required).
A device that runs LightWitch already updates itself over WiFi from its web UI.

### Buzzerboard rev 1 (quiz buzzer)

ESP32-C5. Erase the flash once before the first install.

| Address | File |
|---|---|
| `0x2000` | [bootloader-esp32c5.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32c5.bin) |
| `0x8000` | [partitions-esp32c5.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions-esp32c5.bin) |
| `0x10000` | [firmware-esp32c5.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32c5.bin) |
| `0x7B0000` | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) |

### Buzzerboard rev 2 (quiz buzzer)

ESP32-C6. Erase the flash once before the first install.

| Address | File |
|---|---|
| `0x0` | [bootloader-esp32c6.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32c6.bin) |
| `0x8000` | [partitions-esp32c5.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions-esp32c5.bin) |
| `0x10000` | [firmware-esp32c6.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32c6.bin) |
| `0x7B0000` | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) |

### Hub with ESP32-C5

Waveshare ESP32-C5-Touch-LCD-3.5.

| Address | File |
|---|---|
| `0x2000` | [bootloader-esp32c5-hub.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32c5-hub.bin) |
| `0x8000` | [partitions-esp32c5.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions-esp32c5.bin) |
| `0x10000` | [firmware-esp32c5-hub.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32c5-hub.bin) |
| `0x7B0000` | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) |

### Hub with ESP32-S3

Waveshare ESP32-S3-Touch-LCD-3.5.

| Address | File |
|---|---|
| `0x0` | [bootloader-esp32s3-hub.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32s3-hub.bin) |
| `0x8000` | [partitions-esp32c5.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions-esp32c5.bin) |
| `0x10000` | [firmware-esp32s3-hub.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32s3-hub.bin) |
| `0x7B0000` | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) |

### Other ESP32-C3 and ESP32-S3 boards

| Address | ESP32-C3 | ESP32-S3 |
|---|---|---|
| `0x0` | [bootloader-esp32c3.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32c3.bin) | [bootloader-esp32s3.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32s3.bin) |
| `0x8000` | [partitions.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions.bin) | [partitions.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions.bin) |
| `0x10000` | [firmware-esp32c3.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32c3.bin) | [firmware-esp32s3.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32s3.bin) |
| `0x3B0000` | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) |

### Other ESP32 boards (ESP32-WROOM-32)

| Address | File |
|---|---|
| `0x1000` | [bootloader-esp32dev.bin](https://github.com/Variour/LightWitch/releases/latest/download/bootloader-esp32dev.bin) |
| `0x8000` | [partitions.bin](https://github.com/Variour/LightWitch/releases/latest/download/partitions.bin) |
| `0x10000` | [firmware-esp32dev.bin](https://github.com/Variour/LightWitch/releases/latest/download/firmware-esp32dev.bin) |
| `0x3B0000` | [littlefs.bin](https://github.com/Variour/LightWitch/releases/latest/download/littlefs.bin) |

### Test builds

Each open pull request has a test build on the
[releases page](https://github.com/Variour/LightWitch/releases), marked as
prerelease and named `pr-<number>`.

## Tools

### Buzzer bridge

Serves the [Buzzer API](buzzer-api/README.md) on your computer and talks to
the gateway, the hub or one buzzer on a USB cable. Needs
[Node.js](https://nodejs.org/) 20 or newer.

Download [lightwitch-buzzer-bridge.tgz](/downloads/lightwitch-buzzer-bridge.tgz), then:

```sh
npm install -g ./lightwitch-buzzer-bridge.tgz
buzzer-bridge --simulate 12   # virtual gateway and 12 buzzers
buzzer-bridge                 # the gateway on USB
```

Open <http://127.0.0.1:8737/> for the playground. More in the
[quick start](buzzer-api/quickstart.md).

### Playground

The [playground](/playground/web/index.html) runs the bridge and the simulator
inside the browser: virtual buzzers, the common commands and the live event
log, without hardware or installation.

### AsyncAPI description

[asyncapi.yaml](buzzer-api/asyncapi.yaml) describes the Buzzer API in
AsyncAPI 3.0 for code generators and API tools.
