#pragma once
#include <stddef.h>
#include <stdint.h>

// Sends WS2812/SK6812 frames through SPI2 with DMA (SpiWire.h): the whole
// frame streams from RAM without an interrupt per LED, so radio and flash
// work on the CPU leave it intact. Ws2812bDriver uses it for its temporal
// dithering output on the Buzzerboard, where SPI2 is free.
class SpiLedOutput {
   public:
    // SPI2 on pin for frames of dataBytes bytes. False if the bus, its DMA
    // buffer or the clock is not available.
    bool begin(int pin, size_t dataBytes);

    // Sends one frame (dataBytes bytes in wire order) and returns once it is
    // on the wire.
    bool send(const uint8_t* data);

    // Releases the bus, the device and the buffer.
    void end();

   private:
    void* _dev = nullptr;  // spi_device_handle_t
    uint8_t* _buf = nullptr;
    size_t _dataBytes = 0;
};
