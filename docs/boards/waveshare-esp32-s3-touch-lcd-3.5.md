---
title: Waveshare ESP32-S3-Touch-LCD-3.5 (hub)
description: Pins, peripherals, USB drive and build of the ESP32-S3 hub board.
audience: developer
---

# Waveshare ESP32-S3-Touch-LCD-3.5 (hub)

Build: `pio run -e esp32s3-hub`. Release asset: `firmware-esp32s3-hub.bin`.
ESP32-S3 with 16 MB flash and 8 MB octal PSRAM (board
`esp32-s3-devkitc1-n16r8`); the env uses the 8 MB layout of
`partitions-esp32c5.csv`. Not the ESP32-S3-Touch-LCD-3.5**B**, which has a
different display. User guide: [Hub](../hub.md).

Status: built from the schematic and Waveshare's examples, not yet run on
the board.

Sources: [waveshareteam/ESP32-S3-Touch-LCD-3.5](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-3.5),
`hardware/schematic/ESP32-S3-Touch-LCD-3.5-V2-Schematic.pdf`,
`examples/arduino/examples/02_axp2101_example`, `08_gfx_helloworld`,
`11_lvgl_arduino_v8`.

## Pins (V2 board)

| Function | GPIO | Notes |
|---|---|---|
| I2C SDA / SCL | 8 / 7 | touch, TCA9554, AXP2101, ES8311, clock chip, IMU |
| SPI SCLK / MOSI / MISO | 5 / 1 / 2 | display only; MISO unused |
| Display DC | 3 | ST7796, 320 × 480, chip select fixed low |
| Backlight | 6 | PWM, 20 kHz |
| microSD CLK / CMD / D0 | 11 / 10 / 9 | SDMMC 1-bit |
| USB D− / D+ | 19 / 20 | the S3's own USB port on the USB-C socket |
| BOOT key | 0 | page key of the hub display |
| TCA9554 interrupt | 4 | unused |

TCA9554 IO expander at 0x20:

| Line | Function |
|---|---|
| EXIO0 | camera power-down |
| EXIO1 | display reset (the firmware pulses it at start) |
| EXIO2 | touch interrupt (unused: the firmware polls the touch controller every 20 ms) |
| EXIO5 | AXP2101 interrupt |
| EXIO6 | AXP2101 SYS_OUT |
| EXIO7 | speaker amplifier enable |

`src/display/HubBoard.h` drives the panel with ESP-IDF's SPI master on SPI2
at 80 MHz. The frames sit in PSRAM in the panel's byte order. The changed
rows go out through two buffers of two rows in internal RAM: the CPU copies
the next rows into one while DMA sends the other. Every 100 ms the next 48 rows go out
again as they are, so the panel gets every row once a second.
The panel's chip select is fixed low, so the firmware pulses its reset after
setting up the SPI pins.

On the V1 board GPIO0 is the IMU interrupt; the firmware reads it as the BOOT
key. The V1 schematic names the card lines MISO, MOSI and SCLK on the same
GPIO 9, 10 and 11.

## USB: serial link and drive on one cable

`env:esp32s3-hub` runs TinyUSB (`ARDUINO_USB_MODE=0`,
`ARDUINO_USB_CDC_ON_BOOT=1`). The computer sees one composite USB device,
VID 303a / PID 1001, with:

- a CDC serial port for the [USB link](../usb-link.md). The consoles find it
  by the vendor ID, as before. The link writes through its own 4 KB queue
  (`src/game/UsbCdcTx.h`) because TinyUSB's CDC send FIFO is 64 bytes on the
  ESP32-S3, and it does not need DTR.
- a read-only mass storage drive with the raw sectors of the SD card
  (`src/storage/UsbDrive.h`, `FEATURE_USB_DRIVE`), of a [card with two
  parts](../hub.md#sd-card-with-two-parts) the first part only.

Who has the card:

1. The firmware from start. It checks the card for an update first.
2. The computer after "An Laptop" in Einstellungen (`UsbDrive::offer()`,
   shown while a computer has set up the USB device), while the drive is
   mounted. The firmware leaves the card alone (`SdCardManager::present()`
   is false).
3. The firmware again after an eject (SCSI START STOP UNIT), when the
   computer goes away or when the AXP2101 reports no USB power three times
   in a row (1.5 s). It mounts the card afresh. The card stays with the
   firmware until the next "An Laptop".

Insert the card before the hub starts. The drive runs at USB full speed.

## Clock chip

PCF85063A at 0x51 on the I2C bus (`src/timesync/ClockChip.h`). The firmware
reads it once at start, before the touch polling begins, and sets it from
every better source ([Hub](../hub.md#date-and-time)). It keeps UTC.

| Register | Use |
|---|---|
| 0x00 Control_1 | bit 5 STOP while the time is written; bits 7 and 1 cleared (no test mode, 24 hours); the load capacitance stays as it is |
| 0x04 to 0x0A | seconds, minutes, hours, day, weekday, month, year, BCD |
| 0x04 bit 7 | OS: the oscillator stopped or the voltage was too low; the hub then has no time |

Address and registers are those of the Linux driver `rtc-pcf85063.c`. Check on
the board that the chip keeps the time while the hub is switched off, with and
without a cell.

## Flash

Over USB: hold the BOOT key while the board starts (ROM download mode), then
`pio run -e esp32s3-hub -t upload`. Afterwards the hub updates from its SD
card or over the internet ([Hub](../hub.md)).

## Power

AXP2101 at 0x34, same settings as on the C5 hub: 1000 mA, 4.2 V, power-off
at 3.0 V, TS measurement off, PWR off in hardware after 10 s, battery and
PWR read as on the C5 hub (`src/power/Axp2101.h`). The board also has a
10 kΩ NTC on the TS pin. The PWR key is the AXP2101's PWRON; its interrupt
line goes to EXIO5.
