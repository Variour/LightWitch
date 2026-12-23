---
title: Technical log
description: "What the buzzers report about their battery, how the hub estimates the runtime left, and the hub's technical log on the SD card: files, columns, events."
audience: developer
---

# Technical log

The hub learns how much power each buzzer draws and writes what it sees to
its SD card. From these files you can tell how long a device lasts in a
quiz evening, a workshop day or two days in a row, per device and per
charge target.

Three parts work together:

- Each buzzer with a charger (Buzzerboard) measures its battery current and
  sends a power report with its status.
- The hub keeps a running mean of each device's drain, learns its usable
  capacity, and shows the runtime left.
- The hub writes a CSV file per day to `/technik/` on its SD card.
  `tools/techlog/techlog.py` turns the files into a forecast per use case.

## Power report

The device reads the battery current from the charger's ADC every 2 s
(`PowerManager`, BQ25628 IBAT). `energy::Meter` (`src/power/PowerReport.h`)
averages the readings between two reports and counts the charge taken out
since the charger last reported the cell full. The count stays in RTC memory
over a deep sleep and a restart; a cold start (battery out, ship mode) loses
it until the next full charge.

The report is 12 bytes at the end of `FleetStatus` (outside a session, every
30 s, over the mesh to the root) and `QuizStatus` (in a session, every 15 s,
to the bridge), see [Compatibility](compatibility.md#lengths-in-1-0).

| Field | Bytes | Meaning |
|---|---|---|
| `seq` | 1 | counts the reports 1-255; 0 = no report |
| `ibatMa` | 2 | mean battery current in mA over `spanS`, positive while charging, -32768 = unknown |
| `spanS` | 2 | seconds the mean covers |
| `usedMah` | 2 | mAh taken out since the last full charge, charging counted back; 65535 = unknown |
| `vbatMv` | 2 | battery voltage, 0 = unknown |
| `level` | 1 | brightness of light 0 after its clamp (0-255) |
| `mode` | 1 | bits below |
| `save` | 1 | power saving level 0-2 (below) |

| Bit | Mode |
|---|---|
| 0 | in a game session |
| 1 | a round is open |
| 2 | dimmed (after 10 min without input) |
| 3 | LED supply off |
| 4 | standby |
| 5 | USB power |
| 6 | a computer on the USB data lines |
| 7 | charge target event (full); clear: store (about 80 %) |

## Runtime on the hub

`display::HubEnergy` (`src/display/HubEnergy.h`) takes each report once (by
`seq` and arrival time) and keeps per device:

- **Drain**: a running mean of the discharge current over about 10 minutes,
  from reports on battery only. A second mean covers the reports from a
  session.
- **Capacity**: learned from `usedMah` once a device has used at least
  300 mAh and its battery reads at least 15 points below where the last full
  charge left it (100 % for the event target, 80 % for store):
  `capacity = used × 100 / (top − battery)`, then smoothed (7/8 old, 1/8 new).
  Until then 4500 mAh (two 2500 mAh cells, 90 % usable).
- **Runtime left**: the charge left divided by the drain. The charge left is
  the lower of the capacity times the battery percent and, once learned, the
  capacity up to the target minus `usedMah`. No runtime on USB or below 5 mA
  drain.
- **Full-charge runtime per target**: capacity (80 % of it for store) divided
  by the device's session drain, else the fleet's mean session drain, else
  170 mA (an open round at 4 % brightness, from the data sheets).

`HubView` carries the results for the display: per device `runtimeMin`,
`drainMa`, `capMah`, `chargeTarget`, `fullStoreMin`, `fullEventMin` and
`usbData`; for the hub `weakest`/`weakestMin` (the device with the least
runtime, teachers left out, in a session only its members), `storeTarget`
(devices on store) and `fleetStoreMin`/`fleetEventMin` (the weakest device's
full-charge runtime per target).

## Planning on the hub

`src/display/HubPlan.h` works on the device list. It counts devices that
are no teacher, heard and usable, and in a session only its members.

- **Need**: `HubCmd::Kind::Need` (b: minutes the event still runs, 0 = not
  set) sets `HubView::needMin` until the hub restarts.
- **"!"** (`HubDev::warn`): bit 0 when the runtime left is below the need,
  bit 1 when the learned capacity is below 75 % of the median of the
  devices with one (from three devices on). `HubView::shortCount` counts
  the devices below the need.
- **Weakest to charge**: `HubCmd::Kind::ShowWeakest` (a: count, b: seconds)
  makes the devices on battery that run out first blink (op `identify`,
  also in a session). A device without a runtime yet ranks by its battery
  percent with 4500 mAh and 170 mA.
- **Charge target**: `HubCmd::Kind::ChargeAll` (a: 0 store, 1 event) sets
  every device outside a session; one device with `HubDevOp::Charge`.
- **Power saving**: `HubDevOp::Save` (b: level) sends fleet op `save` to one
  device, also in a session. `HubDev::save` is the level from its report,
  `HubDev::saveMin` the runtime left estimated for level 1 and 2
  (`savedRuntimeMin`: 16 and 46 mA less drain, from the data sheets).
  `HubDev::saveOffer` is the level the hub offers at "!": level 1 when it
  reaches the need (or no need or estimate is there), else level 2.

## Power saving on the device

Fleet op `save` (19) sets a level until USB power comes on or the device
restarts:

| Level | On the device | Less drain (4 %, quiz) |
|---|---|---|
| 0 | as configured | |
| 1 | every LED channel at most 5/255 (2 %), dimmed 30 s after the last key, movement or round (`kSaveDimMs`), beacon flag bit 4: other devices take it as parent only without a better way (+2 ETX) | about 16 mA |
| 2 | as 1, and the LED supply off while dimmed: dark until the next round, key or movement | about 46 mA |

## Files on the SD card

One file per day, `/technik/YYYY-MM-DD.csv`, or `/technik/ohne-datum.csv`
while the hub has no clock. Semicolon-separated, UTF-8 with BOM, CRLF, like
the session log. Every hub writes it, main or tutor, with or without a
console on the cable. Lines collect in memory and go to the card every 10 s;
without a card the hub keeps the newest minutes until one is there.

On a [card with two parts](hub.md#sd-card-with-two-parts) `/technik` lies on the
second part, so a laptop at the hub's USB drive does not see it. Read it with
the card in a card reader on a computer that mounts the second part (Linux).
"Ergebnisse löschen" ([Hand the kit on](hub.md#hand-the-kit-on)) deletes the
files of every day. To hand the last days on without the card reader, use
"Diagnose speichern" ([Diagnosis](#diagnosis)).

| Column | Meaning |
|---|---|
| Uhrzeit | local time, empty without a clock; with the date before it for an event of another day |
| Laufzeit s | seconds since the hub started; negative for an event of a buzzer from before that |
| Art | `messung`, `latenz` or an event (below) |
| Gerät, Nr, MAC | the device's name and number; `anonym` for a device that plays anonymously |
| Zustand | `dabei`, `bereit`, `lädt`, `Ruhe`, `geparkt`, `Update läuft`, `nicht erreichbar`, `weg` |
| Akku % | battery percent |
| Spannung mV | battery voltage of the last report |
| Strom mA | mean battery current over the minute's reports, positive while charging |
| Spanne s | seconds the current covers |
| Verbraucht mAh | `usedMah` of the last report |
| Kapazität mAh | learned capacity, empty until learned |
| Restlaufzeit min | runtime left as the hub shows it |
| Helligkeit | `level` of the last report |
| Modus | words for the mode bits: `Runde`/`Sitzung`, `gedimmt`, `Ruhe`/`LEDs-aus`, `USB-Daten`/`USB`, `Ziel-voll`/`Ziel-80` |
| Empfang dBm | RSSI at the hub or the device's parent |
| Sprünge | mesh hops to the root |
| Über | the parent: `Hub` or the relaying device's name |
| Latenz mittel ms, Latenz max ms, Drucke | `latenz` rows only |
| Firmware | build, 8 hex digits |
| Text | the event in words |
| Verloren | `messung` rows: sends without an ACK since the device's row before, from its [radio counters](#radio-counters); empty when the device does not report them |
| Wegwechsel | `messung` rows: how often it took another parent since its row before |

The last two columns are new with the event memory. A file that an older
firmware began that day keeps its header without them; `techlog.py` reads
both.

### Rows

- `messung`: every minute, one row per device the hub heard.
- `latenz`: every minute with presses, one row per mesh depth (1-5 hops,
  `Weg unbekannt`): mean and highest time from a press to its arrival at the
  bridge, and the number of presses. The rows name no device.
- Events, at once: `hub` (hub started, reset reason, firmware), `absturz`
  (a hub or a buzzer after a panic: reason and PC, on a hub also the core,
  then the backtrace, 8 addresses a row, see [Crashes](#crashes)), `sitzung`
  (started, ended), `konsole` (connected, disconnected), `funk` (session
  channel), `neu`, `weg`, `zurück`, `zustand`, `neustart` (uptime went back,
  with the reset reason), `update` (firmware changed, update error such as
  `rolled_back`, "Weboberfläche fehlt noch"), `fehler` (charger error bits changed), `problem` (the
  device's [help key](hub.md#help-key) was pressed, with its running
  number), `marke` (a program on the cable set a marker, with its running
  number and its label, [`marker.set`](buzzer-api/commands.md#markerset)).
- `verlauf`: the [event memory](#event-memory) of a buzzer, one row that says
  where it comes from ("Letzte 60 s vor Hilfe-Taste Nr. 3, 14 Ereignisse",
  "Ereignisse geholt, 96"), then one row per event. `Uhrzeit` and
  `Laufzeit s` are those of the event, so these rows stand after later ones;
  `techlog.py --ereignisse` puts everything in order.

The log holds no answers. The latency rows are sums over all devices of a
depth.

## Event memory

A buzzer keeps its last 120 events in RTC memory (984 bytes,
`src/fleet/Trace.h`). They survive a software restart and a panic, not a
power cut. It never sends them on its own, only

- when someone fetches them at a hub: tap the device, Mehr > Details >
  "Ereignisse holen" ([hub.md](hub.md#devices)), or a program with fleet
  op `trace` ([USB link](usb-link.md#fleet-bridge));
- once with a press of the help key: the last 60 s.

| Event | What it holds |
|---|---|
| Start | the reset reason; after a panic the reason, PC and backtrace |
| Akku | the lowest voltage of the minute, percent, whether on USB power |
| Weg zum Hub | the new parent and how well it is heard |
| Funk | per minute: sends without an ACK, frames sent again, reception of the parent, channel |
| Tasten | presses per second, without which key |
| Lage, Gerät | the orientation, and the rest state (provisional, see below) |
| Hilfe-Taste | the running number of the press |

Battery and radio events go in when they say something new, at least every
10 minutes. In an anonymous round, and on a device that plays anonymously,
only starts, battery, way and radio go in; a device in such a round sends
only those, also the ones from before the round.

A buzzer with firmware before the event memory does not answer; the hub says
"keine Antwort". A Tutor-Hub gets answers only from devices near it.

### Crashes

After a panic the row `absturz` holds the reason and the program counter,
the next rows the backtrace. Decode the addresses with the ELF of the same
version: download `firmware-<env>.elf.gz` from the release or the PR release
(`gh release download v1.0.1 -p 'firmware-esp32c5.elf.gz'`) and unpack it
with `gunzip`. A PR release holds the files of its latest build only.

| Device | File | Command |
|---|---|---|
| Buzzer rev 1 | `firmware-esp32c5.elf` | `riscv32-esp-elf-addr2line -pfiaC -e firmware-esp32c5.elf 0x…` |
| Buzzer rev 2 | `firmware-esp32c6.elf` | `riscv32-esp-elf-addr2line -pfiaC -e firmware-esp32c6.elf 0x…` |
| C5 hub | `firmware-esp32c5-hub.elf` | `riscv32-esp-elf-addr2line -pfiaC -e firmware-esp32c5-hub.elf 0x…` |
| S3 hub | `firmware-esp32s3-hub.elf` | `xtensa-esp32s3-elf-addr2line -pfiaC -e firmware-esp32s3-hub.elf 0x…` |

On a buzzer and the C5 hub the first address of the backtrace is the stack
pointer; the others are the code addresses found on the stack, old ones
among them.

### Radio counters

`FleetStatus` and `QuizStatus` carry four more bytes at the end
(`src/fleet/DiagReport.h`): the rest state, the number of parent changes and
the number of sends without an ACK since the device started. A status that a
relay with release 1.0 passes on arrives without them; the columns stay
empty then.

### Rest state

What the buzzer does while nobody presses a key: `liegt still`, `liegt
unruhig`, `in der Hand`, `wird getragen`, `liegt auf der Vorderseite`. It is
provisional: every threshold in `src/fleet/Rest.h` is an estimate until
recordings of real situations exist. Record them with
[`test motion`](usb-link.md#motion-recording). It reads no sensor more often
than before and sends no frame of its own.

## Diagnosis

"Diagnose speichern" ([hub.md](hub.md#save-a-diagnosis)) writes
`/diagnose.txt` for whoever looks after the kit (`src/display/HubDiag.h`):
UTF-8 with BOM, CRLF, on a card with two parts on the first one, which the
laptop sees.

| Part | What it holds |
|---|---|
| Hub | firmware, board, MAC, uptime, reset reason, free memory, battery, size and free space of the SD card, source of the clock, time zone, network id and channel |
| Einstellungen | role, brightness, Ausrichtung, the standards for every device, Figuren, the settings line, how many WLANs are stored, automatic update |
| Letzter Absturz des Hubs | reason, PC and backtrace with the time of the start after it, kept in NVS `hubdiag`/`crash` until the next one |
| Geräte | per device number, name, MAC, board, firmware, state, battery, reception, error bits; other hubs without their name |
| Ereignisse | the [event memories](#event-memory) the hub holds: fetched with "Ereignisse holen" or sent with the help key since its start |
| Technisches Protokoll | the last three days and `ohne-datum.csv`, of each the header and the last 256 KB |

The file takes no line from a session log. Of a marker (`marke`) only its
number goes in, because the text beside it comes from the program on the
cable. A device that plays anonymously is `anonym`, as in the log.

## Forecast per use case

```
python3 tools/techlog/techlog.py /Volumes/HUB/technik/*.csv
```

prints per device the mean current per mode (session with an open round,
session, outside a session, dimmed, standby), the learned capacity, and the
hours a full charge lasts for each charge target in three cases: a quiz
evening (1 h idle, 4 h session), a workshop day (3 h rounds, 6 h session
between them, dimmed half of it) and two workshop days without charging.
Devices without enough data use the fleet's means. Below that it says how
many sends were lost, how often the way to the hub changed, and how often
the device restarted, crashed and called for help.

```
python3 tools/techlog/techlog.py --ereignisse /Volumes/HUB/technik/*.csv
```

prints every event of the files in the order it happened, the event memories
of the buzzers sorted in between.
