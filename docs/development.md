---
title: Development
description: Build the firmware from source, flash it, update devices over WiFi and run the web UI on a laptop.
audience: developer
---

# Development

For building from source and updating devices over WiFi with PlatformIO installed.

---

## Initial installation (USB)

Do this once per device, with a USB cable connected.

**1. Flash firmware**
```bash
pio run -e esp32c3 -t upload    # For ESP32-C3 devices (e.g., lightwitch1)
pio run -e esp32dev -t upload   # For ESP32-WROOM-32 devices
pio run -e esp32s3 -t upload    # For ESP32-S3 devices
pio run -e esp32c5 -t upload    # For ESP32-C5 devices
pio run -e esp32c6 -t upload    # For ESP32-C6 devices (Buzzerboard rev 2)
```

**2. Flash the web UI filesystem**
```bash
pio run -e esp32c3 -t uploadfs    # For ESP32-C3 devices (e.g., lightwitch1)
pio run -e esp32dev -t uploadfs   # For ESP32-WROOM-32 devices
pio run -e esp32s3 -t uploadfs    # For ESP32-S3 devices
pio run -e esp32c5 -t uploadfs    # For ESP32-C5 devices
pio run -e esp32c6 -t uploadfs    # For ESP32-C6 devices (Buzzerboard rev 2)
```

Both steps are required on a fresh device. Use the environment matching your device type. After this, all further updates can be done over WiFi.

---

## Updating all devices (OTA)

Use this for routine updates once all devices are on WiFi.

**Firmware + filesystem (most common):**
```bash
pio run -t upload_all
```
Uploads firmware to all devices in parallel, waits 15 s for reboots, then uploads the filesystem in parallel. Settings are preserved automatically.

**Filesystem only** (when only `data/` files changed):
```bash
pio run -t upload_all_fs
```

---

## Updating a specific device (OTA)

Replace `lightwitch1` with the target device name configured in the web UI.

**Firmware only:**
```bash
pio run -e lightwitch1_ota -t upload
```

**Filesystem only:**
```bash
pio run -e lightwitch1_ota -t uploadfs
```

**Firmware + filesystem:**
```bash
pio run -e lightwitch1_ota -t upload && pio run -e lightwitch1_ota -t uploadfs
```

> Settings (`config.json`) are never affected by firmware updates. Filesystem updates preserve settings automatically via NVS backup.

---

## Installing PR firmware builds (experimental)

CI publishes every open PR's `esp32dev`, `esp32s3`, `esp32c5`, `esp32c6`, `esp32c5-hub` and `esp32s3-hub` builds as a GitHub prerelease (tag `pr-<number>`), so a device can install and track it directly over the air — no PlatformIO needed. For flashing a hub or a Buzzerboard rev 2 over USB the prerelease also holds `bootloader-esp32c5-hub.bin`, `bootloader-esp32s3-hub.bin`, `bootloader-esp32c6.bin` and `partitions-esp32c5.bin` (both hubs and rev 2 use the ESP32-C5 partition table; addresses as for ESP32-C5 in the [README](../README.md#first-install-from-a-github-release-no-tools-required), with the bootloader of the S3 hub and of rev 2 at `0x0`). `esp32c3` is built for PRs as a check but not published, so PR installs stay unsupported there.

1. In the web UI, **Settings → Updates**: set `Repository` and a GitHub PAT, enable **"Allow installing PR builds"**, then click **Save** — none of these need a reboot to take effect. See [README: Firmware updates from GitHub releases](../README.md#firmware-updates-from-github-releases-device-web-ui) for the required token permissions.
2. In **Firmware update**, click **"Load open PRs"**, pick the PR from the dropdown, then **"Install selected build"**.
3. The device flashes firmware + filesystem, preserves scenes, and reboots. It now tracks that PR — the normal "Check"/"Install update" flow follows new pushes to it instead of official releases.
4. To go back to official releases, click **"Back to stable"** next to the tracking badge — it installs the latest release directly, without loading the PR list.

---

## Local web UI development

Run the web interface locally without hardware:

```bash
npm install
npm run dev
```

Open **http://localhost:8080** in a browser. The mock server (`server/index.js`) handles all REST endpoints and WebSocket, with scenes stored in memory for the duration of the process. Auth is skipped entirely when no environment variables are configured.

> Requires Node.js.

---

## Linting & formatting

**JavaScript** (`server/`, the inline script in `data/index.html`):
```bash
npm install
npm run lint
```
Config: `eslint.config.js`. Checked in CI on every PR that touches JS.

**C++ firmware** (`src/`): formatted per `.clang-format` (based on the Google style), checked as a whole file in CI:
```bash
clang-format -i path/to/file.cpp
```
Note that the existing codebase isn't reformatted to this style yet, so CI on `src/**` changes may fail on pre-existing code until it is.
