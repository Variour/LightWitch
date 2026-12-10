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
| I2C SDA / SCL | 27 / 26 | touch, IO expander, AXP2101 |
| SPI SCLK / MOSI / MISO | 6 / 7 / 2 | display and microSD share the bus |
| Display CS / DC | 8 / 5 | ST7796, 320 × 480 |
| microSD CS | 9 | SPI mode; the ESP32-C5 has no SDMMC host |
| Touch interrupt | 3 | FT6336 at 0x38 |
| BOOT key | 28 | page key of the hub display |

The CH32V003 IO expander (0x24) drives the panel and touch resets, a power
switch and the backlight PWM (`src/display/HubBoard.h`).

## Display and SD card

`src/display/HubBoard.h` drives the panel with ESP-IDF's SPI master on SPI2
at 48 MHz, from the 48 MHz crystal undivided. The frames sit in PSRAM in the
panel's byte order. The changed rows go out through two buffers of four rows
in internal RAM: the CPU copies the next rows into one while DMA sends the
other. A frame goes out as one write: the display holds the bus and keeps its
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

The log shows the values read back: `[pmu] AXP2101 set: power-off 3000 mV, …`.

## Flash

Over USB: `pio run -e esp32c5-hub -t upload`. Afterwards the hub updates
from its SD card or over the internet ([Hub](../hub.md)).
