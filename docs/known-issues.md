---
title: Known issues
description: Open problems in the firmware and how to work around them.
audience: developer
---

# Known Issues

The three channel issues below concern the lamps (`FEATURE_GAME=0`). Buzzers and hubs follow the hubs' channel instead, on channels 1-13 ([Mesh routing](mesh-routing.md), "Finding a hub").

## WiFi channel usage: non-standard channels can break peer discovery

The mesh channel logic only auto-searches the previously stored channel plus channels `1`, `6`, and `11`.

This means setups that rely on non-standard 2.4 GHz channels such as `2–5`, `7–10`, `12`, or `13` can behave unexpectedly:

- devices may fail to discover peers after boot if no channel has been stored yet
- devices can split across channels after WiFi changes or resets
- manual **Search channel** may still not find peers unless one device is already locked to the target channel and can teach it to others

In practice, the system is most reliable when the WiFi network uses channel `1`, `6`, or `11`.

## Mesh channel islands: devices not currently WiFi-connected can split across channels

A device that isn't currently connected to WiFi searches independently for a channel with no coordination from other devices. Multiple such devices can each lock onto a different channel before ever hearing each other, forming separate mesh islands that don't know about each other. A manual **Search devices** re-search can merge those islands but isn't guaranteed to do so. See #321.

## Mesh channel split: devices connected to different WiFi networks never converge

`ChannelManager::begin()` locks straight to `WiFi.channel()` whenever WiFi is already connected at boot, with no search phase at all. If two or more devices are each configured for, and successfully connected to, a *different* WiFi network whose router happens to operate on a different channel, each device locks to its own router's channel and never re-evaluates:

- a continuously-connected device only reacts to a `WL_CONNECTED` *transition* in `tick()`, which already happened once at boot — it never re-checks after that
- a manual **Search devices** click doesn't help either: it flips the device to searching, but the very next `tick()` sees `WiFi.status()` is still connected and immediately re-locks to `WiFi.channel()` before ever looking elsewhere

Unlike the mesh channel islands case above, this is a permanent, deterministic split, not a probabilistic one — there is no automatic escape hatch. Two devices legitimately, correctly connected to their own configured routers simply never share ESP-NOW airtime. See #323.

Mitigations available today, neither of which is automatic detection or reconciliation:

- The devices list shows this device's own current ESP-NOW channel (only this device's — a peer can't report its own channel over the mesh, since a split peer is by definition unreachable over ESP-NOW in the first place). Open each device's own page and compare channels by hand to confirm a split.
- WiFi networks are configured as an ordered, reorderable list and are always tried strictly first-to-last on connect (see the WiFi section of the settings panel). Giving every device in a fleet the same priority order makes them more likely to try, and land on, the same network — and therefore the same channel — without relying on which network last happened to work on each device individually. This reduces the odds of a split; it does not guarantee convergence when devices have genuinely different network reachability.

## OTA filesystem update: scene backup limited by available heap

When a firmware update includes a `littlefs.bin` asset, custom scenes are read into heap memory before the filesystem is flashed and written back afterwards. If the total size of all scene files exceeds available heap (typically ~150–200 KB free on ESP32), the backup will silently drop scenes that could not be allocated. In practice, current scenes are a few KB in total and this limit is not a concern, but very large or numerous scenes could be lost.

## Canvas zoom: leftmost gradient column narrower than other columns

When gradient buttons are visible in the scene editor, the leftmost column contains the `↕` (vertical gradient fill) button. This button uses `rowspan` to span all data rows, which causes browsers to exclude it from column-width calculation in auto table layout. As a result, the column can become narrower than all other columns at small zoom levels.

Attempted fixes:
- Adding `width`/`min-width` CSS on the cell — ignored for rowspan cells in auto layout
- Adding explicit-width non-rowspan cells in the same column in header rows — still ignored
- `<colgroup>` with `width: var(--cell-size)` on `<col>` — CSS custom properties do not cascade to `<col>` elements
- `table-layout: fixed` with `<colgroup>` — column widths worked but zoom stopped affecting cell widths for the same reason (CSS vars don't cascade to `<col>`)
- `table-layout: fixed` with inline pixel widths on `<col>`, updated via JS — JS updates to `<col>` styles do not trigger table reflow reliably

Root cause: the combination of `rowspan` on the `↕` cell and browser table layout behaviour makes it impossible to reliably enforce a minimum column width for that column without restructuring the table (e.g. removing `rowspan` and duplicating the button per row).

## Buzzerboard rev 2: motor driver awake until setup()

U10 (TMC2300, the driver on J8) takes VIO from GPIO16, the ESP32-C6's U0TXD. From power-on until `setup()` the ROM drives that pin high: U10 runs with its reset values and drives current through coil A, J8 pins 1/2. From `setup()` on, the firmware holds VIO low (`src/vibration/DriverStandby.h`) and lifts the hold only while the motor plays a pattern ([Vibration](vibration.md#drive)); the pad hold lasts through restarts, watchdog resets and deep sleep.

Each wake for a pattern starts the chip with its reset values again; coil A carries current for about 10 ms until the firmware has written its registers.

- Connect Vibrationsmotor B to J8 pins 3/4 (coil B). Fit Vibrationsmotor A on pins 1/2 only on a device set to two motors ([Vibration](vibration.md#two-motors)).
- On the next board, take VIO from a pin that the ROM does not drive, with a pull-down.
