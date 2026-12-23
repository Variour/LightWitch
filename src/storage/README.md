## SD card: core `SD_MMC` or `SD`, board-fixed pins

`SdCardManager` wraps `SD_MMC`, the microSD driver bundled with `arduino-esp32`
(same tier as `LittleFS`/`WiFi` — no `platformio.ini` `lib_deps` entry needed,
unlike `src/io/Tca9555Expander` or `src/sound/Es8311Driver`).

The Waveshare ESP32-S3-AUDIO-Board's TF card slot is wired in SDMMC 1-bit
mode to GPIO40 (CLK), GPIO42 (CMD), GPIO41 (DATA/D0) — confirmed against the
board's own schematic (`ESP32-S3-AUDIO-Board_1.1.pdf`, TF Card block), which
also matches the pin numbers a third-party pin-mapping project
([jensenbox/waveshare-esp32-s3-audio](https://github.com/jensenbox/waveshare-esp32-s3-audio))
had already published — cross-checked before the schematic was in hand
because that project's other facts (TCA9555 @0x20, ES8311 @0x18, PA-enable on
EXIO8, LED on GPIO38) all matched what `docs/boards/waveshare-esp32-s3-audio.md`
already documented from real hardware.

These pins live in `platformio.ini`'s `env:esp32s3` `build_flags`
(`SD_CARD_CLK_PIN`/`SD_CARD_CMD_PIN`/`SD_CARD_D0_PIN`), the same convention as
`BATTERY_ADC_PIN` — `SdCardManager::kHwSupported` is `true` only when they're
defined. Unlike lights/sound/buttons, there's no per-device Settings entry
for this: the reader is a fixed onboard peripheral, not something wired up
differently per user, so `main.cpp` just probes it unconditionally at boot
(`SD_MMC.begin()` failing fast and harmlessly on boards without a card, or
without this peripheral at all, is enough of a "not present" signal).

The schematic also shows a card-detect line, `SD_CD_PIN`, on TCA9555 EXIO3.
`SdCardManager` doesn't use it — the schematic doesn't state its resting
polarity, and getting that wrong would be worse than not using it at all
(`SD_MMC.begin()`'s own success/failure is already a reliable, zero-guesswork
presence signal). Revisit if hot-swap detection is ever needed.

Upstream `<SD_MMC.h>` itself is guarded by `SOC_SDMMC_HOST_SUPPORTED` and
compiles to nothing on chips without an SDMMC host peripheral (ESP32-C3,
which this project also targets, is one of them) — so `SdCardManager.h` only
`#include`s it, and only calls into the `SD_MMC` global, inside the same
`SD_CARD_CLK_PIN`-guarded branches as `kHwSupported`. Every method still has
to exist unconditionally (`WebServer.h` calls them on all targets), so the
unsupported branch is a plain no-op/empty return rather than the method being
missing entirely.

## Hub boards: SDMMC on the S3 hub, SPI on the C5 hub

The Waveshare ESP32-S3-Touch-LCD-3.5 hub (`env:esp32s3-hub`) wires its slot
for SDMMC 1-bit to GPIO11 (CLK), GPIO10 (CMD), GPIO9 (D0) — V2 schematic,
`SD_CLK`/`SD_CMD`/`SD_D0`. Same `SD_CARD_*_PIN` flags as above.

The ESP32-C5 has no SDMMC host. The Waveshare ESP32-C5-Touch-LCD-3.5 hub
(`env:esp32c5-hub`) reaches its slot over SPI on the display's bus: SCK
GPIO6, MISO GPIO2, MOSI GPIO7, CS GPIO9 (Waveshare's `03_SD_Card` example,
which holds the display's CS, GPIO8, high while the card starts). The env
sets `SD_CARD_SPI_SCK_PIN`/`_MISO_PIN`/`_MOSI_PIN`/`_CS_PIN`, and
`SdCardManager` then mounts the card with ESP-IDF's `sdspi` driver
(`esp_vfs_fat_sdspi_mount`) as a second device on the bus the display set up
with ESP-IDF's SPI master (`src/display/HubBoard.h`, DMA from PSRAM), instead
of `SD_MMC`. `main.cpp` starts the card after the hub display on both hubs.

On both hubs `src/update/SdUpdate.h` installs a firmware file from the card,
and on the S3 hub `src/storage/UsbDrive.h` lends the card's raw sectors to a
computer as a read-only USB drive (`SdCardManager::setHostOwned()`,
`readDriveSector()`: SDMMC only).

## Card with two parts (hubs)

`CardLayout.h` reads the partition table (docs/hub.md, "SD card with two
parts") and decides for every path which part it belongs to; it is pure and
tested on the host (`test/host/card_layout_test.cpp`). `SplitCard.h` mounts
the second part beside the first one, which `SD_MMC` or `sdspi` mounted, and
joins them into one file system: `SdCardManager::fs()` takes the same paths
with either card. Use `publicFs()` and `privateFs()` only where a job has to
see both parts, such as `HubWipe`.

The USB drive serves the first part only: `readDriveSector()` answers the
partition table without the second entry and zeros for every sector outside
the first part.

## Scope: storage only, WAV only, flat layout

This is storage bring-up only, deliberately split from playback the same way
`src/sound/Es8311Driver` split codec bring-up from an actual playback
pipeline (see `src/sound/SoundDriver.h`) — decoding a file and streaming it
to the speaker is a separate, later step.

Uploads are restricted to `.wav` (validated in `WebServer.h` and mirrored in
`server/index.js`) since that's the only format a future playback pipeline is
currently expected to support without pulling in a decoder library — see
`src/sound/README.md` for why this project is careful about that kind of
dependency. Files sit flat in the card's root directory; no subfolder
convention has been introduced since nothing yet needs one.
