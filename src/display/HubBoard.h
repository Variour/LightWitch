#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>

#include "../power/Axp2101.h"
#include "../timesync/ClockChip.h"
#include "HubBattery.h"

namespace display {

// Hub board: ST7796 panel on SPI, FT6336 touch, AXP2101 power management and
// an I2C IO expander for the panel reset. Two boards with the same panel,
// touch and PMU:
//
// - BOARD_HUB_C5_LCD35, Waveshare ESP32-C5-Touch-LCD-3.5: CH32V003 expander
//   (also backlight PWM), touch interrupt on GPIO3, microSD on the panel's SPI
//   bus. Pins, init sequence and expander registers from Waveshare's Arduino
//   examples (waveshareteam/ESP32-C5-Touch-LCD-3.5, examples/arduino/examples/
//   07_lvgl_demo: Board_IO.*, Touch_FT6336.*, 07_lvgl_demo.ino; 03_SD_Card).
// - BOARD_HUB_S3_LCD35, Waveshare ESP32-S3-Touch-LCD-3.5: TCA9554 expander,
//   backlight on GPIO6, panel chip select fixed low, touch interrupt only on
//   the expander (the touch controller is polled). Pins from the V2
//   schematic and the Arduino examples (waveshareteam/ESP32-S3-Touch-LCD-3.5:
//   hardware/schematic/ESP32-S3-Touch-LCD-3.5-V2-Schematic.pdf,
//   examples/arduino/examples/08_gfx_helloworld, 11_lvgl_arduino_v8).
//
// The panel runs on ESP-IDF's SPI master driver at kSpiHz: frames sit in
// PSRAM in the panel's byte order (newFrame). queueRows() copies the rows,
// kBounceRows at a time, into kBounces small buffers in internal RAM, and DMA
// sends them from there; DMA never reads the panel's data from PSRAM, whose
// bus the flash and the CPU share. finish() waits until the rows are out. A
// frame holds the bus and the panel's chip select from its first row to
// finish(), as one write: the C5 hub's microSD shares the bus (it mounts
// through the same driver after begin(), SdCardManager) and waits until then.
// The S3 hub keeps the bus from its first frame on (kHoldBus).
class HubBoard {
   public:
    static constexpr uint16_t kWidth = 320;
    static constexpr uint16_t kHeight = 480;
    // PWR held this long switches the board off in hardware (AXP2101).
    static constexpr uint32_t kKeyOffMs = Axp2101::kKeyOffS * 1000UL;

    bool begin() {
        Wire.begin(kSda, kScl);
        Wire.setClock(400000);
        _pmu.begin(Wire);
        _beginClock();
        _ioOk = _initExpander();
        pinMode(kDc, OUTPUT);
        _spiOk = _initBus();
#if defined(BOARD_HUB_S3_LCD35)
        if (_ioOk) _resetPanel();
#endif
        if (_spiOk) _initPanel();
#if defined(BOARD_HUB_S3_LCD35)
        _blOk = ledcAttach(kBacklight, kBacklightHz, 8);
#else
        pinMode(kTouchInt, INPUT);
        attachInterrupt(digitalPinToInterrupt(kTouchInt), _onTouchInt, FALLING);
#endif
        pinMode(kBootKey, INPUT_PULLUP);
        Wire.beginTransmission(kTouchAddr);
        _touchOk = Wire.endTransmission() == 0;
        return _ioOk && _spiOk;
    }

    bool touchOk() const { return _touchOk; }

    // USB power at the board's USB-C port (AXP2101); false without an AXP2101
    // or when the read failed.
    bool usbPower(bool& present) { return _pmu.vbus(present); }

    // The hub's own battery (AXP2101); false without one or when the read
    // failed.
    bool battery(HubBattery::Reading& r) {
        Axp2101::Battery b;
        if (!_pmu.battery(b)) return false;
        r.present = b.present;
        r.usb = b.usb;
        r.charging = b.charging;
        r.percent = b.percent;
        r.mv = b.mv;
        return true;
    }

    // The PWR key's edges since the last call (AXP2101); false when the
    // status could not be read.
    bool powerKey(bool& pressed, bool& released) { return _pmu.keyEdges(pressed, released); }

    bool canPowerOff() const { return _pmu.online(); }
    // Switches the board off (AXP2101); false when it could not.
    bool powerOff() { return _pmu.powerOff(); }

    // The clock chip (PCF85063A on both boards, ClockChip.h) as begin() read
    // it: the UTC time with the milliseconds since then left out; false
    // without a chip or when it lost its time.
    bool clockTime(uint32_t& epoch) const {
        epoch = _clockEpoch;
        return _clockEpoch != 0;
    }
    bool hasClock() const { return _clockOk; }
    // Sets the chip. It only writes, so any task may call it beside the
    // input task, which reads the bus.
    bool setClock(uint32_t epoch) {
        namespace chip = timesync::pcf85063;
        if (!_clockOk) return false;
        uint8_t reg[chip::kTimeRegs];
        chip::encode(epoch, reg);
        // The clock stands still while its registers change.
        const uint8_t stop = (uint8_t)(_clockCtl | chip::kStop);
        const bool ok = _writeRegs(chip::kAddr, chip::kRegControl, &stop, 1) &&
                        _writeRegs(chip::kAddr, chip::kRegTime, reg, sizeof(reg));
        return _writeRegs(chip::kAddr, chip::kRegControl, &_clockCtl, 1) && ok;
    }

    // 0-100 %.
    void setBacklight(uint8_t percent) {
        if (percent > 100) percent = 100;
#if defined(BOARD_HUB_S3_LCD35)
        if (_blOk) ledcWrite(kBacklight, percent * 255U / 100U);
#else
        if (!_ioOk) return;
        _writeReg(kRegPwm, (uint8_t)(percent * 255U / 100U));
#endif
    }

    // Querformat (Einstellungen > Anzeige > Ausrichtung): the panel turned a
    // quarter, width() x height() 480 x 320; frames and touch points turn
    // with it. The panel takes the turn with the next queueRows().
    void setLandscape(bool on) {
        _land = on;
        _turnDue = true;
    }
    uint16_t width() const { return _land ? kHeight : kWidth; }
    uint16_t height() const { return _land ? kWidth : kHeight; }

    // A frame for queueRows(): kWidth x kHeight RGB565 in PSRAM, aligned for
    // DMA; nullptr without the memory. Querformat keeps its rows of width()
    // pixels in the same frame.
    static uint16_t* newFrame() {
        return (uint16_t*)heap_caps_aligned_alloc(kAlign, (size_t)kWidth * kHeight * 2,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }

    // Queues rows y0..y1 of a frame from newFrame() in the panel's byte
    // order (RGB565 big-endian). The rows are copied out before it returns.
    // Blocks while both pixel buffers are on their way or another device has
    // the bus.
    bool queueRows(const uint16_t* frame, uint16_t y0, uint16_t y1) {
        if (!_spiOk) return false;
        if (!_held) {
            if (spi_device_acquire_bus(_dev, portMAX_DELAY) != ESP_OK) return false;
            _held = true;
        }
        _open = true;
        if (_turnDue) {
            if (!_queue(0, 0x36) || !_queue(1, _land ? kMadctlLand : kMadctl)) return false;
            _turnDue = false;
        }
        const uint16_t w = width();
        const uint8_t caset[4] = {0, 0, (uint8_t)((w - 1) >> 8), (uint8_t)(w - 1)};
        const uint8_t raset[4] = {(uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1};
        return _queue(0, 0x2A) && _queue(1, caset, 4) && _queue(0, 0x2B) && _queue(1, raset, 4) &&
               _queue(0, 0x2C) &&
               _queuePixels((const uint8_t*)(frame + (size_t)y0 * w),
                            (size_t)(y1 - y0 + 1) * w * 2);
    }

    // Until every queued row is out; false after kWaitMs without progress
    // (takeDamage() is then true).
    bool finish() {
        // NOP without SPI_TRANS_CS_KEEP_ACTIVE: the chip select goes high.
        bool ok = !_open || _queue(0, 0x00, false);
        while (ok && _inflight) ok = _reclaim();
        _open = false;
        if (_held && !kHoldBus) {
            spi_device_release_bus(_dev);
            _held = false;
        }
        return ok;
    }

    // Since the last call: a transfer failed or ran late, so the panel may
    // not show the last frame. Send the next one in full.
    bool takeDamage() {
        bool d = _damage;
        _damage = false;
        return d;
    }

    // The panel's SPI clock in Hz.
    uint32_t spiHz() const {
        int khz = 0;
        if (!_spiOk || spi_device_get_actual_freq(_dev, &khz) != ESP_OK) return 0;
        return (uint32_t)khz * 1000U;
    }

    // Touch point in panel coordinates (it can lie outside the panel); false
    // without a touch. Polled by the caller (HubUi's input task). C5: the
    // controller is read after an interrupt pulse, while INT is low and while
    // a touch is held, so both of its INT modes are caught.
    bool readTouch(uint16_t& x, uint16_t& y) {
#if defined(BOARD_HUB_S3_LCD35)
        if (!_readTouchPoint(x, y)) return false;
#else
        bool pulse = _touchPulse;
        _touchPulse = false;
        if (!pulse && !_touchHeld && digitalRead(kTouchInt) == HIGH) return false;
        _touchHeld = _readTouchPoint(x, y);
        if (!_touchHeld) return false;
#endif
        if (_land) {
            // MADCTL kMadctlLand: x along the panel's long side, y from its
            // right edge in Hochformat.
            const uint16_t tx = x;
            x = y;
            y = (uint16_t)(kWidth - 1 - tx);
        }
        return true;
    }

    bool bootKeyDown() const { return digitalRead(kBootKey) == LOW; }

   private:
#if defined(BOARD_HUB_S3_LCD35)
    static constexpr uint8_t kSda = 8, kScl = 7;
    static constexpr int8_t kSclk = 5, kMosi = 1, kMiso = -1;  // panel chip select fixed low
    static constexpr uint8_t kDc = 3;
    static constexpr uint8_t kBacklight = 6;
    static constexpr uint32_t kBacklightHz = 20000;
    static constexpr uint8_t kBootKey = 0;    // V2 boards; GPIO0 is the IMU interrupt on V1
    static constexpr uint8_t kIoAddr = 0x20;  // TCA9554
    static constexpr uint8_t kRegOut = 0x01, kRegConfig = 0x03;
    static constexpr uint8_t kLcdRst = 1;  // EXIO1
#else
    static constexpr uint8_t kSda = 27, kScl = 26;
    // MISO and the card's chip select (GPIO9) belong to the microSD slot on
    // the same bus (SdCardManager); the bus starts with all three lines here
    // or there, whichever comes first.
    static constexpr int8_t kSclk = 6, kMosi = 7, kMiso = 2;
    static constexpr uint8_t kCs = 8;
    static constexpr uint8_t kDc = 5;
    static constexpr uint8_t kTouchInt = 3;
    static constexpr uint8_t kBootKey = 28;
    static constexpr uint8_t kIoAddr = 0x24;  // CH32V003
    static constexpr uint8_t kRegMode = 0x02, kRegOut = 0x03, kRegPwm = 0x05;
    static constexpr uint8_t kTouchRst = 0, kLcdRst = 1, kPower = 5;
#endif
#if defined(BOARD_HUB_S3_LCD35)
    // 80 MHz: APB / 1.
    static constexpr int kSpiHz = 80000000;
#else
    // 40 MHz: PLL_F160M / 2 (ESP-IDF's fixed pre-divider) / 2. ESP-IDF takes
    // at most source / 2 into the SPI peripheral, so the C5's 48 MHz crystal
    // gives 24 MHz at most and the PLL 80 or 40 MHz. Keep the C5 hub's panel
    // at or below the 48 MHz it ran on with Arduino's SPI before #554.
    static constexpr int kSpiHz = 40000000;
#endif
    static constexpr uint8_t kTouchAddr = 0x38;
    // Pixels go out through kBounces buffers of kBounceRows rows in internal
    // RAM, one transfer each: the CPU fills one while DMA sends the other.
    static constexpr uint16_t kBounceRows = 2;
    static constexpr uint8_t kBounces = 2;
    static constexpr size_t kBounceBytes = (size_t)kBounceRows * kWidth * 2;
    // Frame start: a multiple of the PSRAM cache line.
    static constexpr size_t kAlign = 64;
    static constexpr uint8_t kSlots = 16;  // transactions in the queue
    // The S3 hub's panel is the only device on its bus: it keeps the bus from
    // the first frame on. On two cores, release the bus only with an ESP-IDF
    // whose spi_bus_lock.c bg_exit_core reads the bus owner once (master
    // does, 5.5 reads it twice; S3 hub crash in spi_intr, 2026-12-15). The C5
    // has one core and shares its bus with the microSD.
#if defined(BOARD_HUB_S3_LCD35)
    static constexpr bool kHoldBus = true;
#else
    static constexpr bool kHoldBus = false;
#endif
    static constexpr uint32_t kWaitMs = 500;

    Axp2101 _pmu;
    bool _clockOk = false;     // the clock chip answered
    uint8_t _clockCtl = 0;     // its Control_1, running
    uint32_t _clockEpoch = 0;  // its time at begin(), 0 = none
    bool _ioOk = false;
    bool _spiOk = false;
    bool _touchOk = false;
    // The panel's orientation (MADCTL): Hochformat as Waveshare's examples,
    // Querformat the same with rows and columns swapped.
    static constexpr uint8_t kMadctl = 0x48, kMadctlLand = 0x28;
    volatile bool _land = false;
    bool _turnDue = false;
    spi_device_handle_t _dev = nullptr;
    // Queued transactions: a ring, oldest at (_head - _inflight).
    spi_transaction_t _trans[kSlots] = {};
    uint8_t _head = 0, _inflight = 0;
    uint8_t* _bounce[kBounces] = {};
    bool _bounceBusy[kBounces] = {};  // queued, not back yet
    uint8_t _bounceNext = 0;
    bool _damage = false;
    bool _held = false;  // this device has the bus
    bool _open = false;  // a frame is under way (queueRows until finish)
#if defined(BOARD_HUB_S3_LCD35)
    bool _blOk = false;
    uint8_t _ioOut = 0xFF;  // the expander's output register
#else
    static inline volatile bool _touchPulse = false;
    bool _touchHeld = false;

    static void IRAM_ATTR _onTouchInt() { _touchPulse = true; }
#endif

    bool _readTouchPoint(uint16_t& x, uint16_t& y) {
        if (!_touchOk) return false;
        uint8_t d[5];
        if (!_readRegs(kTouchAddr, 0x02, d, sizeof(d))) return false;
        if ((d[0] & 0x0F) == 0) return false;
        x = (uint16_t)(((d[1] & 0x0F) << 8) | d[2]);
        y = (uint16_t)(((d[3] & 0x0F) << 8) | d[4]);
        return true;
    }

    bool _writeReg(uint8_t reg, uint8_t v) { return _writeRegs(kIoAddr, reg, &v, 1); }

    static bool _writeRegs(uint8_t addr, uint8_t reg, const uint8_t* d, size_t n) {
        Wire.beginTransmission(addr);
        Wire.write(reg);
        Wire.write(d, n);
        return Wire.endTransmission() == 0;
    }

    void _beginClock() {
        namespace chip = timesync::pcf85063;
        uint8_t ctl = 0, reg[chip::kTimeRegs] = {};
        if (!_readRegs(chip::kAddr, chip::kRegControl, &ctl, 1)) {
            Logger::w("[clock] no PCF85063 at 0x%02X", chip::kAddr);
            return;
        }
        _clockOk = true;
        // 24 hours, running; the load capacitance stays as it is.
        _clockCtl = (uint8_t)(ctl & ~(chip::kStop | chip::kExtTest | chip::k12Hour));
        uint32_t epoch = 0;
        if (ctl == _clockCtl && _readRegs(chip::kAddr, chip::kRegTime, reg, sizeof(reg)) &&
            chip::decode(reg, epoch))
            _clockEpoch = epoch;
        Logger::i("[clock] PCF85063 %s", _clockEpoch ? "has the time" : "without a time");
    }

    static bool _readRegs(uint8_t addr, uint8_t reg, uint8_t* d, size_t n) {
        Wire.beginTransmission(addr);
        Wire.write(reg);
        if (Wire.endTransmission(false) != 0) return false;
        if (Wire.requestFrom(addr, (uint8_t)n) != n) return false;
        for (size_t i = 0; i < n; i++) d[i] = Wire.read();
        return true;
    }

#if defined(BOARD_HUB_S3_LCD35)
    // EXIO1 as output, high. The other expander lines stay inputs.
    bool _initExpander() {
        uint8_t out = 0xFF, cfg = 0xFF;
        _readRegs(kIoAddr, kRegOut, &out, 1);
        _readRegs(kIoAddr, kRegConfig, &cfg, 1);
        const uint8_t rst = (uint8_t)(1U << kLcdRst);
        _ioOut = (uint8_t)(out | rst);
        return _writeReg(kRegOut, _ioOut) && _writeReg(kRegConfig, cfg & ~rst);
    }
    // Panel reset pulse as in Waveshare's lcd_reset(): low, high with 10/200
    // ms. After the SPI pins are set up: with its chip select fixed low the
    // panel counts every clock edge, so none may come between reset and the
    // first command.
    void _resetPanel() {
        const uint8_t rst = (uint8_t)(1U << kLcdRst);
        _writeReg(kRegOut, (uint8_t)(_ioOut & ~rst));
        delay(10);
        _writeReg(kRegOut, _ioOut);
        delay(200);
    }
#else
    // Same order as Waveshare's Board_IO_Init: outputs for both resets and
    // the power switch, pulse both resets, then everything high.
    bool _initExpander() {
        const uint8_t out = (1U << kTouchRst) | (1U << kLcdRst) | (1U << kPower);
        if (!(_writeReg(kRegMode, 0xFF) && _writeReg(kRegOut, 0x00) && _writeReg(kRegPwm, 0x00) &&
              _writeReg(kRegMode, out)))
            return false;
        _writeReg(kRegOut, (1U << kTouchRst) | (1U << kLcdRst));
        delay(50);
        _writeReg(kRegOut, 0);
        delay(50);
        return _writeReg(kRegOut, out) && (delay(120), true);
    }
#endif

    // SPI2 with DMA. The C5 hub's bus also carries the microSD (MISO there).
    bool _initBus() {
        spi_bus_config_t bus = {};
        bus.mosi_io_num = kMosi;
        bus.miso_io_num = kMiso;
        bus.sclk_io_num = kSclk;
        bus.quadwp_io_num = -1;
        bus.quadhd_io_num = -1;
        bus.max_transfer_sz = kBounceBytes;
        bus.flags = SPICOMMON_BUSFLAG_MASTER;
        esp_err_t e = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
        if (e != ESP_OK) {
            log_e("hub display: SPI bus %s", esp_err_to_name(e));
            return false;
        }
        spi_device_interface_config_t dev = {};
        dev.mode = 0;
        dev.clock_source = SPI_CLK_SRC_DEFAULT;
        dev.clock_speed_hz = kSpiHz;
#if defined(BOARD_HUB_S3_LCD35)
        dev.spics_io_num = -1;
#else
        dev.spics_io_num = kCs;
#endif
        // Chip select two clocks before the first and after the last bit.
        dev.cs_ena_pretrans = 2;
        dev.cs_ena_posttrans = 2;
        dev.flags = SPI_DEVICE_HALFDUPLEX;
        dev.queue_size = kSlots;
        dev.pre_cb = _preTrans;
        e = spi_bus_add_device(SPI2_HOST, &dev, &_dev);
        if (e != ESP_OK) {
            log_e("hub display: SPI device %s", esp_err_to_name(e));
            return false;
        }
        for (uint8_t i = 0; i < kBounces; i++) {
            _bounce[i] =
                (uint8_t*)heap_caps_malloc(kBounceBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
            if (!_bounce[i]) {
                log_e("hub display: no internal RAM for the pixel buffers");
                return false;
            }
        }
        return true;
    }

    // Before each transaction (SPI interrupt): the D/C line, from .user.
    static void _preTrans(spi_transaction_t* t) {
        gpio_set_level((gpio_num_t)kDc, (uint32_t)(uintptr_t)t->user);
    }

    // Queues a command byte (dc 0) or up to 4 parameter bytes (dc 1); the
    // chip select stays low after it unless keep is false.
    bool _queue(uint8_t dc, uint8_t c, bool keep = true) { return _queue(dc, &c, 1, keep); }
    bool _queue(uint8_t dc, const uint8_t* data, size_t len, bool keep = true) {
        spi_transaction_t* t = _slot();
        if (!t) return false;
        t->flags = SPI_TRANS_USE_TXDATA | (keep ? SPI_TRANS_CS_KEEP_ACTIVE : 0);
        t->length = len * 8;
        memcpy(t->tx_data, data, len);
        t->user = (void*)(uintptr_t)dc;
        return _submit(t);
    }
    // Queues pixels from the frame, a pixel buffer at a time: each one is
    // filled once its last transfer is back.
    bool _queuePixels(const uint8_t* px, size_t len) {
        while (len) {
            const size_t n = len < kBounceBytes ? len : kBounceBytes;
            const uint8_t i = _bounceNext;
            while (_bounceBusy[i])
                if (!_reclaim()) return false;
            spi_transaction_t* t = _slot();
            if (!t) return false;
            memcpy(_bounce[i], px, n);
            t->flags = SPI_TRANS_CS_KEEP_ACTIVE;
            t->length = n * 8;
            t->tx_buffer = _bounce[i];
            t->user = (void*)(uintptr_t)1;
            if (!_submit(t)) return false;
            _bounceBusy[i] = true;
            _bounceNext = (uint8_t)((i + 1) % kBounces);
            px += n;
            len -= n;
        }
        return true;
    }

    // The next free transaction, after the oldest one is done if all are
    // queued; nullptr when none came back within kWaitMs.
    spi_transaction_t* _slot() {
        if (_inflight >= kSlots && !_reclaim()) return nullptr;
        spi_transaction_t* t = &_trans[_head];
        memset(t, 0, sizeof(*t));
        return t;
    }

    bool _submit(spi_transaction_t* t) {
        esp_err_t e = spi_device_queue_trans(_dev, t, pdMS_TO_TICKS(kWaitMs));
        if (e != ESP_OK) {
            log_e("hub display: queue %s", esp_err_to_name(e));
            _damage = true;
            return false;
        }
        _head = (uint8_t)((_head + 1) % kSlots);
        _inflight++;
        return true;
    }

    // Takes back the oldest queued transaction and its pixel buffer; false
    // after kWaitMs without one. A transaction that comes back with an error
    // is back all the same: it counts as returned and marks the damage.
    bool _reclaim() {
        spi_transaction_t* t = nullptr;
        const esp_err_t e = spi_device_get_trans_result(_dev, &t, pdMS_TO_TICKS(kWaitMs));
        if (!t) {
            log_e("hub display: no transfer done in %u ms", (unsigned)kWaitMs);
            _damage = true;
            return false;
        }
        _inflight--;
        if (!(t->flags & SPI_TRANS_USE_TXDATA))
            for (uint8_t i = 0; i < kBounces; i++)
                if (t->tx_buffer == _bounce[i]) _bounceBusy[i] = false;
        if (e != ESP_OK) {
            log_e("hub display: transfer %s", esp_err_to_name(e));
            _damage = true;
        }
        return true;
    }

    // Init sequence only (nothing queued): a command and its parameters.
    void _cmdNow(uint8_t c, std::initializer_list<uint8_t> data = {}) {
        spi_transaction_t t = {};
        t.flags = SPI_TRANS_USE_TXDATA;
        t.length = 8;
        t.tx_data[0] = c;
        t.user = (void*)(uintptr_t)0;
        spi_device_polling_transmit(_dev, &t);
        if (!data.size()) return;
        uint8_t buf[16];
        size_t n = data.size() < sizeof(buf) ? data.size() : sizeof(buf);
        memcpy(buf, data.begin(), n);
        spi_transaction_t p = {};
        p.length = n * 8;
        p.tx_buffer = buf;
        p.user = (void*)(uintptr_t)1;
        spi_device_polling_transmit(_dev, &p);
    }

    // ST7796 sequence of Waveshare's C5 BSP; the S3 examples drive the same
    // panel with the same orientation (MADCTL 0x48) and inversion.
    void _initPanel() {
        _cmdNow(0x01);
        delay(20);
        _cmdNow(0x11);
        delay(100);
        _cmdNow(0x36, {kMadctl});
        _cmdNow(0x3A, {0x55});
        _cmdNow(0xF0, {0xC3});
        _cmdNow(0xF0, {0x96});
        _cmdNow(0xB4, {0x01});
        _cmdNow(0xB7, {0xC6});
        _cmdNow(0xE8, {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33});
        _cmdNow(0xC1, {0x06});
        _cmdNow(0xC2, {0xA7});
        _cmdNow(0xC5, {0x18});
        _cmdNow(0xE0, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54, 0x42, 0x3C, 0x17, 0x14, 0x18,
                       0x1B});
        _cmdNow(0xE1, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2D, 0x43, 0x42, 0x3B, 0x16, 0x14, 0x17,
                       0x1B});
        _cmdNow(0xF0, {0x3C});
        _cmdNow(0xF0, {0x69});
        _cmdNow(0x21);
        _cmdNow(0x29);
        delay(120);
    }
};

}  // namespace display
