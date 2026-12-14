#pragma once
#include <Arduino.h>
#include <FS.h>

#include <functional>

#include "../logging/Logger.h"

#if defined(SD_CARD_CLK_PIN) && defined(SD_CARD_CMD_PIN) && defined(SD_CARD_D0_PIN)
#include <SD_MMC.h>
#define BL_SD_CARD_HW 1
#define BL_SD_FS SD_MMC
#elif defined(SD_CARD_SPI_SCK_PIN) && defined(SD_CARD_SPI_MISO_PIN) && \
    defined(SD_CARD_SPI_MOSI_PIN) && defined(SD_CARD_SPI_CS_PIN)
#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <esp_private/spi_common_internal.h>
#include <esp_vfs_fat.h>
#include <vfs_api.h>

// The card on the C5 hub display's SPI bus, through ESP-IDF's sdspi driver:
// a second device on the bus the display set up (src/display/HubBoard.h,
// ESP-IDF SPI master with DMA). Same file system layer as SD and SD_MMC.
class SpiSdFs : public fs::FS {
   public:
    SpiSdFs() : fs::FS(fs::FSImplPtr(new VFSImpl())) {}

    bool begin(const char* mountpoint, uint32_t khz, uint8_t maxFiles) {
        if (_card) return true;
        // The display starts the bus first; this covers a card without it.
        if (!spi_bus_get_attr(SPI2_HOST)) {
            spi_bus_config_t bus = {};
            bus.mosi_io_num = SD_CARD_SPI_MOSI_PIN;
            bus.miso_io_num = SD_CARD_SPI_MISO_PIN;
            bus.sclk_io_num = SD_CARD_SPI_SCK_PIN;
            bus.quadwp_io_num = -1;
            bus.quadhd_io_num = -1;
            bus.max_transfer_sz = 4096;
            if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
        }
        sdmmc_host_t host = SDSPI_HOST_DEFAULT();
        host.slot = SPI2_HOST;
        host.max_freq_khz = (int)khz;
        sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
        slot.host_id = SPI2_HOST;
        slot.gpio_cs = (gpio_num_t)SD_CARD_SPI_CS_PIN;
        esp_vfs_fat_mount_config_t m = {};
        m.format_if_mount_failed = false;
        m.max_files = maxFiles;
        esp_err_t e = esp_vfs_fat_sdspi_mount(mountpoint, &host, &slot, &m, &_card);
        if (e != ESP_OK) {
            _card = nullptr;
            return false;
        }
        _impl->mountpoint(mountpoint);
        return true;
    }

    void end() {
        if (!_card) return;
        esp_vfs_fat_sdcard_unmount(_impl->mountpoint(), _card);
        _impl->mountpoint(NULL);
        _card = nullptr;
    }

    uint64_t totalBytes() {
        uint64_t total = 0, free = 0;
        if (!_card || esp_vfs_fat_info(_impl->mountpoint(), &total, &free) != ESP_OK) return 0;
        return total;
    }

    uint64_t usedBytes() {
        uint64_t total = 0, free = 0;
        if (!_card || esp_vfs_fat_info(_impl->mountpoint(), &total, &free) != ESP_OK) return 0;
        return total - free;
    }

   private:
    sdmmc_card_t* _card = nullptr;
};

inline SpiSdFs SdSpi;
#define BL_SD_CARD_HW 2
#define BL_SD_FS SdSpi
#else
#define BL_SD_CARD_HW 0
#endif

// Wraps the onboard microSD reader of the boards that have one. Unlike
// lights/sound/buttons, this is a fixed onboard peripheral wired to fixed
// pins — there's nothing for a user to configure, so it's auto-probed at boot
// instead of added via Settings (see src/storage/README.md for where the pin
// numbers came from). Two ways to reach the card, picked by the env's
// build_flags in platformio.ini:
//
// - SDMMC 1-bit (SD_CARD_CLK_PIN/SD_CARD_CMD_PIN/SD_CARD_D0_PIN): the
//   Waveshare ESP32-S3-AUDIO-Board (env:esp32s3) and the
//   ESP32-S3-Touch-LCD-3.5 hub (env:esp32s3-hub). Only this way has raw
//   sector access, for the hub's USB drive (src/storage/UsbDrive.h).
// - SPI (SD_CARD_SPI_SCK_PIN/_MISO_PIN/_MOSI_PIN/_CS_PIN): the
//   ESP32-C5-Touch-LCD-3.5 hub (env:esp32c5-hub). The ESP32-C5 has no SDMMC
//   host. The card is a second device on the hub display's SPI bus, through
//   ESP-IDF's sdspi driver (SpiSdFs); start the display first (src/main.cpp).
//
// <SD_MMC.h> itself is only meaningful on chips with an SDMMC host peripheral
// (it's guarded upstream by SOC_SDMMC_HOST_SUPPORTED and compiles to nothing
// on e.g. ESP32-C3) — every method below is guarded the same way as begin()
// so this header stays includable, and every method a harmless no-op, on
// builds that define neither pin set.
//
// While a computer has the card as a USB drive (setHostOwned(true), S3 hub
// only), the firmware leaves it alone: present() is false and every file
// method fails. setHostOwned(false) mounts the card again, so the firmware
// sees what the computer wrote.
//
// The ESP32-S3-AUDIO-Board also exposes a card-detect line (SD_CD_PIN) on
// TCA9555 EXIO3, but its polarity isn't documented and this class
// deliberately doesn't use it — begin() failing is just as reliable a
// "no card" signal and doesn't risk misreading an unverified pin.
class SdCardManager {
   public:
    static constexpr bool kHwSupported = BL_SD_CARD_HW != 0;
    // Raw sectors (readSector) are there.
    static constexpr bool kRawAccess = BL_SD_CARD_HW == 1;

    // Attempts to mount the card. Safe to call unconditionally: a no-op
    // returning false when kHwSupported is false, and a quick, harmless
    // failure (not a crash/hang) when the pins are right but no card is
    // inserted.
    bool begin() {
#if BL_SD_CARD_HW == 1
        SD_MMC.setPins(SD_CARD_CLK_PIN, SD_CARD_CMD_PIN, SD_CARD_D0_PIN);
        _mounted = SD_MMC.begin(kMountPoint, /*mode1bit=*/true, /*format_if_mount_failed=*/false);
#elif BL_SD_CARD_HW == 2
        _mounted = SdSpi.begin(kMountPoint, kSpiKhz, /*maxFiles=*/5);
#endif
#if BL_SD_CARD_HW
        if (_mounted) {
            Logger::i("[sd] card mounted: %llu MB total, %llu MB used",
                      (unsigned long long)(BL_SD_FS.totalBytes() / (1024 * 1024)),
                      (unsigned long long)(BL_SD_FS.usedBytes() / (1024 * 1024)));
        } else {
            Logger::i("[sd] no card detected");
        }
        return _mounted;
#else
        return false;
#endif
    }

    // The card is mounted and the firmware may use it.
    bool present() const { return _mounted && !_hostOwned; }

    // The card is mounted, whoever has it.
    bool mounted() const { return _mounted; }

    bool hostOwned() const { return _hostOwned; }

    // true: a computer has the card as a USB drive. false: back to the
    // firmware; mounts the card again.
    void setHostOwned(bool owned) {
        if (owned == _hostOwned) return;
        _hostOwned = owned;
        if (owned) {
            Logger::i("[sd] card handed to the USB host");
            return;
        }
#if BL_SD_CARD_HW
        BL_SD_FS.end();
#endif
        _mounted = false;
        begin();
    }

    // Mounts the card again while the firmware runs: after it was pulled or
    // put in (the hub's session log). Not while a computer has it.
    bool remount() {
        if (_hostOwned) return false;
#if BL_SD_CARD_HW
        if (_mounted) BL_SD_FS.end();
#endif
        _mounted = false;
        return begin();
    }

    // Unmounts the card before the board switches off (the hub's PWR key).
    // A card a computer has stays with it.
    void end() {
        if (_hostOwned || !_mounted) return;
#if BL_SD_CARD_HW
        BL_SD_FS.end();
#endif
        _mounted = false;
        Logger::i("[sd] card unmounted");
    }

    // The card's file system while the firmware may use it, else nullptr.
    // For folders on the card (the hub's quiz catalog in /fragen).
    fs::FS* fs() {
#if BL_SD_CARD_HW
        return present() ? &BL_SD_FS : nullptr;
#else
        return nullptr;
#endif
    }

    uint64_t totalBytes() const {
#if BL_SD_CARD_HW
        return present() ? BL_SD_FS.totalBytes() : 0;
#else
        return 0;
#endif
    }

    uint64_t usedBytes() const {
#if BL_SD_CARD_HW
        return present() ? BL_SD_FS.usedBytes() : 0;
#else
        return 0;
#endif
    }

    // Invokes fn(name, size) for every regular file in the card's root
    // directory. Flat layout only — no subdirectories are created or walked.
    void forEachFile(const std::function<void(const String&, size_t)>& fn) const {
#if BL_SD_CARD_HW
        if (!present()) return;
        File root = BL_SD_FS.open("/");
        if (!root) return;
        for (File f = root.openNextFile(); f; f = root.openNextFile()) {
            if (f.isDirectory()) continue;
            String name = f.name();
            if (name.startsWith("/")) name.remove(0, 1);
            fn(name, f.size());
        }
#else
        (void)fn;
#endif
    }

    // Whether `name` (a bare filename, no path separators) is at the SD root.
    bool exists(const String& name) {
#if BL_SD_CARD_HW
        return present() && BL_SD_FS.exists("/" + name);
#else
        (void)name;
        return false;
#endif
    }

    // Opens `name` (a bare filename, no path separators) at the SD root for
    // writing, creating/truncating it. Returns an invalid File on failure or
    // if no card is mounted.
    File openForWrite(const String& name) {
#if BL_SD_CARD_HW
        if (!present()) return File();
        return BL_SD_FS.open("/" + name, FILE_WRITE);
#else
        (void)name;
        return File();
#endif
    }

    // Opens `name` (a bare filename, no path separators) at the SD root for
    // reading. Returns an invalid File on failure or if no card is mounted.
    File openForRead(const String& name) {
#if BL_SD_CARD_HW
        if (!present()) return File();
        return BL_SD_FS.open("/" + name, FILE_READ);
#else
        (void)name;
        return File();
#endif
    }

    bool deleteFile(const String& name) {
#if BL_SD_CARD_HW
        if (!present()) return false;
        return BL_SD_FS.remove("/" + name);
#else
        (void)name;
        return false;
#endif
    }

    // Renames `from` to `to` (bare filenames) at the SD root; replaces `to`.
    bool renameFile(const String& from, const String& to) {
#if BL_SD_CARD_HW
        if (!present()) return false;
        if (BL_SD_FS.exists("/" + to)) BL_SD_FS.remove("/" + to);
        return BL_SD_FS.rename("/" + from, "/" + to);
#else
        (void)from;
        (void)to;
        return false;
#endif
    }

    // Raw sectors of the mounted card (kRawAccess only), for the USB drive.
    uint32_t sectorCount() const {
#if BL_SD_CARD_HW == 1
        return _mounted ? (uint32_t)SD_MMC.numSectors() : 0;
#else
        return 0;
#endif
    }

    uint16_t sectorSize() const {
#if BL_SD_CARD_HW == 1
        return _mounted ? (uint16_t)SD_MMC.sectorSize() : 0;
#else
        return 0;
#endif
    }

    bool readSector(uint32_t sector, uint8_t* buf) {
#if BL_SD_CARD_HW == 1
        return _mounted && SD_MMC.readRAW(buf, sector);
#else
        (void)sector;
        (void)buf;
        return false;
#endif
    }

   private:
    static constexpr const char* kMountPoint = "/sdcard";
#if BL_SD_CARD_HW == 2
    static constexpr uint32_t kSpiKhz = 20000;
#endif
    bool _mounted = false;
    bool _hostOwned = false;
};

#undef BL_SD_CARD_HW
#undef BL_SD_FS
