#pragma once
#include <Arduino.h>

#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
#include "GameConfig.h"
#include "esp32-hal-tinyusb.h"

namespace game {

// Send side of the USB link on TinyUSB builds (ARDUINO_USB_MODE=0: the S3
// hub, whose USB port also carries the SD card drive). TinyUSB's send FIFO
// holds CONFIG_TINYUSB_CDC_TX_BUFSIZE bytes (64 on the ESP32-S3), a link line
// up to kLineMax; this queue holds kUsbTxBufferBytes, like HWCDC's send
// buffer on the other builds, and hands them on as the FIFO drains. It
// writes to TinyUSB directly: USBCDC sends only while the host holds DTR.
class UsbCdcTx {
   public:
    int availableForWrite() {
        pump();
        return (int)(kSize - _count);
    }

    void write(const char* d, size_t n) {
        for (size_t i = 0; i < n && _count < kSize; i++) {
            _buf[(_head + _count) % kSize] = d[i];
            _count++;
        }
        pump();
    }

    // Moves queued bytes into TinyUSB's FIFO; call every loop() pass.
    void pump() {
        bool moved = false;
        while (_count > 0) {
            uint32_t room = tud_cdc_n_write_available(0);
            if (room == 0) break;
            size_t run = kSize - _head;  // contiguous bytes from _head
            if (run > _count) run = _count;
            if (run > room) run = room;
            uint32_t sent = tud_cdc_n_write(0, _buf + _head, run);
            if (sent == 0) break;
            _head = (_head + sent) % kSize;
            _count -= sent;
            moved = true;
        }
        if (moved) tud_cdc_n_write_flush(0);
    }

   private:
    static constexpr size_t kSize = kUsbTxBufferBytes;
    char _buf[kSize];
    size_t _head = 0;
    size_t _count = 0;
};

}  // namespace game

#endif
