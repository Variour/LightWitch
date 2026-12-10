#pragma once
#ifndef FEATURE_USB_DRIVE
#define FEATURE_USB_DRIVE 0
#endif
#if FEATURE_USB_DRIVE
#include <Arduino.h>
#include <USB.h>
#include <USBMSC.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <atomic>

#include "../logging/Logger.h"
#include "SdCardManager.h"
#include "esp32-hal-tinyusb.h"

#if ARDUINO_USB_MODE || !ARDUINO_USB_CDC_ON_BOOT
#error \
    "FEATURE_USB_DRIVE needs TinyUSB with the serial port on it: ARDUINO_USB_MODE=0, ARDUINO_USB_CDC_ON_BOOT=1"
#endif
static_assert(SdCardManager::kRawAccess, "FEATURE_USB_DRIVE needs the SD card on SDMMC");

// The hub's SD card as a USB drive, next to the serial link on the same
// USB-C cable (ESP32-S3 hub: TinyUSB with CDC and mass storage). The
// computer sees one USB device with a serial port and a drive.
//
// Who has the card:
// - The firmware from boot until a computer has set up the USB device. It
//   reads the card first (SD update, src/update/SdUpdate.h).
// - Then the computer, until it ejects the drive or the USB power goes away
//   (AXP2101). A computer that sleeps keeps it.
// - Then the firmware again: it mounts the card afresh and calls the release
//   callback. The drive comes back with the next USB connection.
// Without a card at boot there is no drive.
class UsbDrive {
   public:
    using ReleasedFn = void (*)();
    using PowerLostFn = bool (*)();  // true: no USB power (VBUS) at the port

    void begin(SdCardManager* sd, PowerLostFn powerLost, ReleasedFn onReleased) {
        _sd = sd;
        _powerLost = powerLost;
        _onReleased = onReleased;
        _lock = xSemaphoreCreateMutex();
        _self = this;
        _msc.vendorID("LightWit");
        _msc.productID("Hub SD card");
        _msc.productRevision("1.0");
        _msc.onRead(_onRead);
        _msc.onWrite(_onWrite);
        _msc.onStartStop(_onStartStop);
        _msc.isWritable(true);
        _msc.mediaPresent(false);
    }

    // Every loop() pass.
    void tick(uint32_t now) {
        if (!_sd || !_lock) return;
        if (now - _polledAt >= kPollMs) {
            // No USB power counts after kLostPolls readings in a row that
            // say so; a failed reading says nothing (HubBoard::usbPowerLost).
            _polledAt = now;
            _lostPolls = _powerLost && _powerLost() ? (uint8_t)(_lostPolls + 1) : 0;
            _noPower = _lostPolls >= kLostPolls;
        }
        const bool connected = tud_mounted() && !_noPower;
        if (!_exposed) {
            if (!connected) _heldBack = false;
            if (connected && !_heldBack && _sd->mounted()) _expose();
            return;
        }
        if (_ejected.load() || !connected) _release(connected, _noPower);
    }

    // The computer has the card.
    bool hostHasCard() const { return _exposed; }

   private:
    static constexpr uint32_t kPollMs = 500;
    static constexpr uint8_t kLostPolls = 3;

    inline static USBMSC _msc;  // registers the drive before USB starts (core main.cpp)
    inline static UsbDrive* _self = nullptr;

    SdCardManager* _sd = nullptr;
    PowerLostFn _powerLost = nullptr;
    ReleasedFn _onReleased = nullptr;
    SemaphoreHandle_t _lock = nullptr;
    uint32_t _polledAt = 0;
    bool _noPower = false;
    uint8_t _lostPolls = 0;
    bool _exposed = false;
    bool _heldBack = false;  // released while still connected: wait for the next connection
    std::atomic<bool> _ejected{false};
    uint16_t _sectorSize = 0;

    void _expose() {
        const uint32_t sectors = _sd->sectorCount();
        _sectorSize = _sd->sectorSize();
        if (!sectors || !_sectorSize) return;
        _sd->setHostOwned(true);
        xSemaphoreTake(_lock, portMAX_DELAY);
        _ejected = false;
        _exposed = _msc.begin(sectors, _sectorSize);
        _msc.mediaPresent(_exposed);
        xSemaphoreGive(_lock);
        if (!_exposed) {
            _sd->setHostOwned(false);
            Logger::e("[usb] drive did not start");
            return;
        }
        Logger::i("[usb] SD card is a USB drive now (%lu sectors of %u bytes)",
                  (unsigned long)sectors, _sectorSize);
    }

    void _release(bool connected, bool noPower) {
        xSemaphoreTake(_lock, portMAX_DELAY);
        _msc.mediaPresent(false);
        _exposed = false;
        xSemaphoreGive(_lock);
        _heldBack = connected;
        Logger::i("[usb] drive %s, the hub has the SD card again", _ejected.load() ? "ejected"
                                                                   : noPower ? "without USB power"
                                                                             : "disconnected");
        _sd->setHostOwned(false);
        if (_onReleased) _onReleased();
    }

    // TinyUSB task. offset is 0: the class buffer holds whole sectors.
    static int32_t _onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
        return _self ? _self->_transfer(lba, offset, (uint8_t*)buffer, bufsize, false) : -1;
    }

    static int32_t _onWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
        return _self ? _self->_transfer(lba, offset, buffer, bufsize, true) : -1;
    }

    // Eject from the computer (START STOP UNIT with load/eject, stop).
    static bool _onStartStop(uint8_t, bool start, bool loadEject) {
        if (_self && loadEject && !start) _self->_ejected = true;
        return true;
    }

    int32_t _transfer(uint32_t lba, uint32_t offset, uint8_t* buf, uint32_t size, bool write) {
        if (offset != 0 || !_sectorSize || size % _sectorSize != 0) return -1;
        xSemaphoreTake(_lock, portMAX_DELAY);
        bool ok = _exposed;
        for (uint32_t i = 0; ok && i < size / _sectorSize; i++) {
            uint8_t* p = buf + i * _sectorSize;
            ok = write ? _sd->writeSector(lba + i, p) : _sd->readSector(lba + i, p);
        }
        xSemaphoreGive(_lock);
        return ok ? (int32_t)size : -1;
    }
};

#endif  // FEATURE_USB_DRIVE
