#pragma once
#include <Arduino.h>
#include <FS.h>
#include <diskio_impl.h>
#include <diskio_sdmmc.h>
#include <esp_heap_caps.h>
#include <esp_vfs_fat.h>
#include <ff.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <sdmmc_cmd.h>
#include <vfs_api.h>

#include "../logging/Logger.h"
#include "CardLayout.h"

// The hub's card with two parts (CardLayout.h): mounts the private partition
// next to the public one that SD_MMC or SpiSdFs mounted, and gives one file
// system that puts every file on the part it belongs to. Without the private
// partition's file system its files fail like on a card that cannot be
// written, so a log never lands on the public part.
class SplitCard {
   public:
    // card, pub: as mounted. true: the card has two parts.
    bool begin(sdmmc_card_t* card, fs::FS& pub) {
        end();
        _layout = {};
        _layout.sectors = card->csd.capacity;
        const uint8_t pdrv = ff_diskio_get_pdrv_card(card);
        if (pdrv == 0xFF || card->csd.sector_size != (int)cardlayout::kSectorBytes) return false;
        uint8_t* mbr = (uint8_t*)heap_caps_malloc(cardlayout::kSectorBytes, MALLOC_CAP_DMA);
        if (!mbr) return false;
        cardlayout::Layout l;
        if (sdmmc_read_sectors(card, mbr, 0, 1) == ESP_OK)
            l = cardlayout::parse(mbr, card->csd.capacity);
        heap_caps_free(mbr);
        if (!l.split || !_publicIs(pdrv, l.pub.start)) return false;
        _layout = l;
        _card = card;
        if (!_lock) _lock = xSemaphoreCreateMutex();
        // Two volumes on one card: FatFs locks each one for itself, so the
        // card's commands get a lock of their own.
        static const ff_diskio_impl_t kDisk = {_ready, _ready, _read, _write, _ioctl};
        ff_diskio_register(pdrv, &kDisk);
        const bool ok = _mountPrivate(pdrv, l.priv.entry);
        _impl.reset(new Impl(PubAccess::of(pub), _priv));
        _fs = fs::FS(_impl);
        Logger::i("[sd] card with two parts, private part %s", ok ? "mounted" : "NOT readable");
        return true;
    }

    // Before the card itself is unmounted.
    void end() {
        if (_mounted) {
            f_mount(nullptr, kDrive, 0);
            esp_vfs_fat_unregister_path(kMountPoint);
            _priv->mountpoint(nullptr);
        }
        _mounted = false;
        _layout.split = false;
    }

    bool split() const { return _layout.split; }
    bool mounted() const { return _mounted; }  // the private part
    const cardlayout::Layout& layout() const { return _layout; }
    // Both parts as one, with split().
    fs::FS* fs() { return &_fs; }
    // The private part alone (HubWipe), nullptr while it is not mounted.
    fs::FS* priv() { return _mounted ? &_privFs : nullptr; }

   private:
    static constexpr const char* kMountPoint = "/sdpriv";
    static constexpr const char* kDrive = "1:";  // FatFs volume 1
    static constexpr BYTE kVolume = 1;
    static constexpr uint8_t kMaxFiles = 5;

    // The implementation behind a file system object.
    struct PubAccess : fs::FS {
        static fs::FSImplPtr of(fs::FS& f) { return f.*(&PubAccess::_impl); }
    };

    class Impl : public fs::FSImpl {
       public:
        Impl(fs::FSImplPtr pub, fs::FSImplPtr priv)
            : _pub(pub), _priv(priv), _both{*_pub, *_priv} {}
        fs::FileImplPtr open(const char* path, const char* mode, const bool create) override {
            if (mode && mode[0] != 'r') _both.ready(path);
            return _both.at(path).open(path, mode, create);
        }
        bool exists(const char* path) override { return _both.exists(path); }
        bool rename(const char* from, const char* to) override { return _both.rename(from, to); }
        bool remove(const char* path) override { return _both.remove(path); }
        bool mkdir(const char* path) override { return _both.mkdir(path); }
        bool rmdir(const char* path) override { return _both.rmdir(path); }

       private:
        fs::FSImplPtr _pub, _priv;
        cardlayout::Split<fs::FSImpl> _both;
    };

    inline static sdmmc_card_t* _card = nullptr;
    inline static SemaphoreHandle_t _lock = nullptr;

    cardlayout::Layout _layout;
    bool _mounted = false;
    std::shared_ptr<VFSImpl> _priv = std::make_shared<VFSImpl>();
    fs::FSImplPtr _impl;
    fs::FS _fs{fs::FSImplPtr()};
    fs::FS _privFs{_priv};

    // The volume mounted first starts at sector `start`.
    static bool _publicIs(uint8_t pdrv, uint32_t start) {
        const char drive[3] = {(char)('0' + pdrv), ':', 0};
        FATFS* f = nullptr;
        DWORD clusters = 0;
        return pdrv != kVolume && f_getfree(drive, &clusters, &f) == FR_OK && f &&
               f->volbase == start;
    }

    bool _mountPrivate(uint8_t pdrv, uint8_t entry) {
        VolToPart[kVolume].pd = pdrv;
        VolToPart[kVolume].pt = (BYTE)(entry + 1);
        FATFS* f = nullptr;
        esp_vfs_fat_conf_t conf = {};
        conf.base_path = kMountPoint;
        conf.fat_drive = kDrive;
        conf.max_files = kMaxFiles;
        if (esp_vfs_fat_register_cfg(&conf, &f) != ESP_OK) return false;
        if (f_mount(f, kDrive, 1) != FR_OK) {
            f_mount(nullptr, kDrive, 0);
            esp_vfs_fat_unregister_path(kMountPoint);
            return false;
        }
        _priv->mountpoint(kMountPoint);
        _mounted = true;
        return true;
    }

    // ── The card for FatFs ───────────────────────────────────────────────────
    static DSTATUS _ready(unsigned char) { return 0; }
    static DRESULT _read(unsigned char, unsigned char* buf, uint32_t sector, unsigned count) {
        xSemaphoreTake(_lock, portMAX_DELAY);
        esp_err_t e = sdmmc_read_sectors(_card, buf, sector, count);
        xSemaphoreGive(_lock);
        return e == ESP_OK ? RES_OK : RES_ERROR;
    }
    static DRESULT _write(unsigned char, const unsigned char* buf, uint32_t sector,
                          unsigned count) {
        xSemaphoreTake(_lock, portMAX_DELAY);
        esp_err_t e = sdmmc_write_sectors(_card, buf, sector, count);
        xSemaphoreGive(_lock);
        return e == ESP_OK ? RES_OK : RES_ERROR;
    }
    static DRESULT _ioctl(unsigned char, unsigned char cmd, void* buf) {
        switch (cmd) {
            case CTRL_SYNC:
                return RES_OK;
            case GET_SECTOR_COUNT:
                *(DWORD*)buf = _card->csd.capacity;
                return RES_OK;
            case GET_SECTOR_SIZE:
                *(WORD*)buf = (WORD)_card->csd.sector_size;
                return RES_OK;
            default:
                return RES_ERROR;
        }
    }
};
