#include "SpiLedOutput.h"

#include <driver/spi_master.h>
#include <esp_heap_caps.h>

#include "SpiWire.h"

bool SpiLedOutput::begin(int pin, size_t dataBytes) {
    if (_dev) return true;
    size_t n = spiwire::frameBytes(dataBytes);
    auto* buf = (uint8_t*)heap_caps_calloc(1, n, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!buf) return false;

    // MOSI only: no clock, chip select or input pin.
    spi_bus_config_t bus = {};
    bus.mosi_io_num = pin;
    bus.miso_io_num = -1;
    bus.sclk_io_num = -1;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.data4_io_num = -1;
    bus.data5_io_num = -1;
    bus.data6_io_num = -1;
    bus.data7_io_num = -1;
    bus.max_transfer_sz = (int)n;
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) {
        heap_caps_free(buf);
        return false;
    }
    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = (int)spiwire::kClockHz;
    dev.mode = 0;
    dev.spics_io_num = -1;
    dev.queue_size = 1;
    spi_device_handle_t h = nullptr;
    int khz = 0;
    if (spi_bus_add_device(SPI2_HOST, &dev, &h) != ESP_OK ||
        spi_device_get_actual_freq(h, &khz) != ESP_OK ||
        (uint32_t)khz != spiwire::kClockHz / 1000) {
        if (h) spi_bus_remove_device(h);
        spi_bus_free(SPI2_HOST);
        heap_caps_free(buf);
        return false;
    }
    _dev = h;
    _buf = buf;
    _dataBytes = dataBytes;
    return true;
}

bool SpiLedOutput::send(const uint8_t* data) {
    if (!_dev) return false;
    spiwire::encode(data, _dataBytes, _buf);
    spi_transaction_t t = {};
    t.length = spiwire::frameBytes(_dataBytes) * 8;
    t.tx_buffer = _buf;
    return spi_device_transmit((spi_device_handle_t)_dev, &t) == ESP_OK;
}

void SpiLedOutput::end() {
    if (!_dev) return;
    spi_bus_remove_device((spi_device_handle_t)_dev);
    spi_bus_free(SPI2_HOST);
    heap_caps_free(_buf);
    _dev = nullptr;
    _buf = nullptr;
}
