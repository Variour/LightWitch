---
title: Waveshare ESP32-C5-Touch-LCD-3.5 (hub)
description: Pins, peripherals and build of the ESP32-C5 hub board.
audience: developer
---

# Waveshare ESP32-C5-Touch-LCD-3.5 (hub)

Build: `pio run -e esp32c5-hub`. Release asset: `firmware-esp32c5-hub.bin`.
Module ESP32-C5-WROOM-1U-N32R8 (32 MB flash, 8 MB PSRAM); the env uses the
8 MB layout of `partitions-esp32c5.csv`. User guide: [Hub](../hub.md).

Sources: Waveshare's board support package and Arduino examples
([waveshareteam/ESP32-C5-Touch-LCD-3.5](https://github.com/waveshareteam/ESP32-C5-Touch-LCD-3.5):
`examples/esp-idf/*/components/waveshare__esp32_c5_touch_lcd_3_5`,
`examples/arduino/examples/03_SD_Card`, `06_axp2101_example`, `07_lvgl_demo`).

## Pins

| Function | GPIO | Notes |
|---|---|---|
| I2C SDA / SCL | 27 / 26 | touch, IO expander, AXP2101, clock chip |
| SPI SCLK / MOSI / MISO | 6 / 7 / 2 | display and microSD share the bus |
| Display CS / DC | 8 / 5 | ST7796, 320 × 480 |
| microSD CS | 9 | SPI mode; the ESP32-C5 has no SDMMC host |
| Touch interrupt | 3 | FT6336 at 0x38 |
| BOOT key | 28 | page key of the hub display |

The CH32V003 IO expander (0x24) drives the panel and touch resets, a power
switch and the backlight PWM (`src/display/HubBoard.h`).

## Display and SD card

`src/display/HubBoard.h` drives the panel with ESP-IDF's SPI master on SPI2
at 40 MHz (PLL_F160M / 4). The frames sit in PSRAM in the panel's byte
order. The changed rows go out through two buffers of two rows in internal
RAM: the CPU copies the next rows into one while DMA sends the other. A frame goes out as one write: the display holds the bus and keeps its
chip select low from the first command to the last row. Every 100 ms the next 48 rows go out
again as they are, so the panel gets every row once a second.

`SdCardManager` mounts the card with ESP-IDF's `sdspi` driver at 20 MHz as a
second device on that bus, set by `SD_CARD_SPI_*` in `env:esp32c5-hub`. The
display starts first. The driver gives each device the bus in turn, so web
uploads from the async web server task and the display take turns on it; the
card waits while a frame goes out.

## Power

AXP2101 at 0x34 on the I2C bus. `src/power/Axp2101.h` sets at every start:

| Register | Setting |
|---|---|
| 0x24 VOFF | 3.0 V |
| 0x62 charge current | 1000 mA (code 16) |
| 0x64 charge voltage | 4.2 V (code 3) |
| 0x50, 0x30 bit 1 | TS pin as external input, TS measurement off (as in `06_axp2101_example`) |
| 0x30 bit 0, 0x68 bit 0 | battery voltage measurement and battery detection on |
| 0x27 bits 3:2 | PWR held 10 s switches the board off in hardware (code 3) |
| 0x41 bits 1:0 | PWRON edges latched in 0x49 |

The log shows the values read back: `[pmu] AXP2101 set: power-off 3000 mV, …, key off 10 s`.

The PWR key is the AXP2101's PWRON; its interrupt line goes to EXIO3, so
the hub polls the key in 0x49 every 50 ms (falling edge: pressed, rising
edge: let go). After 3 s held it switches off through 0x10 bit 0. The hub
reads its battery every 5 s: 0x00 (bit 5 USB power, bit 3 cell present),
0x01 bits 6:5 (01 charging), 0xA4 (fuel gauge in %), 0x34/0x35 (cell
voltage in mV).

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

Over USB: `pio run -e esp32c5-hub -t upload`. Afterwards the hub updates
from its SD card or over the internet ([Hub](../hub.md)).
