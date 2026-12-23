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
// The drive is read-only (owner, 2026-12-12): the computer copies from it.
// Files go onto the card through a card reader or an update. Of a card with
// two parts it gets the public one (owner, 2026-12-12: the logs stay with the
// hub), CardLayout.h.
//
// Who has the card (owner, 2026-12-12: the cable carries the serial link,
// the drive only on request at the hub):
// - The firmware, from boot on. It reads the card first (SD update,
//   src/update/SdUpdate.h).
// - The computer after offer() (the hub's "An Laptop" while a computer is
//   connected), until it ejects the drive or the USB connection or power
//   goes away (AXP2101). A computer that sleeps keeps it.
// - Then the firmware again: it mounts the card afresh and calls the release
//   callback.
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
        _msc.isWritable(false);
        _msc.mediaPresent(false);
    }

    // Every loop() pass.
    void tick() {
        if (!_sd || !_lock) return;
        // A computer counts as connected while TinyUSB has the device mounted
        // and the port has USB power (HubUi::usbPowerLost, settled in the
        // input task): a hub on its battery keeps a pulled cable mounted.
        _noPower = _powerLost && _powerLost();
        const bool connected = tud_mounted() && !_noPower;
        // The card is offered only to a computer that is awake on the bus.
        _connected = connected && !tud_suspended();
        if (!_exposed) {
            if (_wanted && connected && _sd->present()) _expose();
            _wanted = false;
            return;
        }
        if (_ejected.load() || !connected) _release(_noPower);
    }

    // The computer has the card.
    bool hostHasCard() const { return _exposed; }
    // A computer is connected and the firmware has the card: offer() hands
    // it over.
    bool canOffer() const { return _connected && !_exposed && _sd && _sd->present(); }
    // A computer that is awake is on the cable (last tick).
    bool connected() const { return _connected; }
    // The computer gets the card at the next tick().
    void offer() { _wanted = true; }

   private:
    static constexpr uint16_t kSectorBytes = cardlayout::kSectorBytes;
    inline static USBMSC _msc;  // registers the drive before USB starts (core main.cpp)
    inline static UsbDrive* _self = nullptr;

    SdCardManager* _sd = nullptr;
    PowerLostFn _powerLost = nullptr;
    ReleasedFn _onReleased = nullptr;
    SemaphoreHandle_t _lock = nullptr;
    bool _noPower = false;
    bool _exposed = false;
    bool _connected = false;  // a computer has set up the USB device and is awake (last tick)
    bool _wanted = false;     // offer() since the last tick
    std::atomic<bool> _ejected{false};

    void _expose() {
        const uint32_t sectors = _sd->driveSectors();
        if (!sectors) return;
        _sd->setHostOwned(true);
        xSemaphoreTake(_lock, portMAX_DELAY);
        _ejected = false;
        _exposed = _msc.begin(sectors, kSectorBytes);
        _msc.mediaPresent(_exposed);
        xSemaphoreGive(_lock);
        if (!_exposed) {
            _sd->setHostOwned(false);
            Logger::e("[usb] drive did not start");
            return;
        }
        Logger::i("[usb] SD card is a USB drive now (%lu sectors)", (unsigned long)sectors);
    }

    void _release(bool noPower) {
        xSemaphoreTake(_lock, portMAX_DELAY);
        _msc.mediaPresent(false);
        _exposed = false;
        xSemaphoreGive(_lock);
        Logger::i("[usb] drive %s, the hub has the SD card again", _ejected.load() ? "ejected"
                                                                   : noPower ? "without USB power"
                                                                             : "disconnected");
        _sd->setHostOwned(false);
        if (_onReleased) _onReleased();
    }

    // TinyUSB task. offset is 0: the class buffer holds whole sectors.
    static int32_t _onRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
        return _self ? _self->_read(lba, offset, (uint8_t*)buffer, bufsize) : -1;
    }

    // USBMSC::begin() needs a write callback; the drive is read-only.
    static int32_t _onWrite(uint32_t, uint32_t, uint8_t*, uint32_t) { return -1; }

    // Eject from the computer (START STOP UNIT with load/eject, stop).
    static bool _onStartStop(uint8_t, bool start, bool loadEject) {
        if (_self && loadEject && !start) _self->_ejected = true;
        return true;
    }

    int32_t _read(uint32_t lba, uint32_t offset, uint8_t* buf, uint32_t size) {
        if (offset != 0 || size % kSectorBytes != 0) return -1;
        xSemaphoreTake(_lock, portMAX_DELAY);
        bool ok = _exposed;
        for (uint32_t i = 0; ok && i < size / kSectorBytes; i++)
            ok = _sd->readDriveSector(lba + i, buf + i * kSectorBytes);
        xSemaphoreGive(_lock);
        return ok ? (int32_t)size : -1;
    }
};

#endif  // FEATURE_USB_DRIVE
