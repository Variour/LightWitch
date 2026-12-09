#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>

#include "../power/Axp2101.h"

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
class HubBoard {
   public:
    static constexpr uint16_t kWidth = 320;
    static constexpr uint16_t kHeight = 480;

    bool begin() {
        Wire.begin(kSda, kScl);
        Wire.setClock(400000);
        _pmu.begin(Wire);
        _ioOk = _initExpander();
        SPI.begin(kSclk, kMiso, kMosi, -1);
#if !defined(BOARD_HUB_S3_LCD35)
        pinMode(kCs, OUTPUT);
        digitalWrite(kCs, HIGH);
#endif
        pinMode(kDc, OUTPUT);
        _initPanel();
#if defined(BOARD_HUB_S3_LCD35)
        _blOk = ledcAttach(kBacklight, kBacklightHz, 8);
#else
        pinMode(kTouchInt, INPUT);
        attachInterrupt(digitalPinToInterrupt(kTouchInt), _onTouchInt, FALLING);
#endif
        pinMode(kBootKey, INPUT_PULLUP);
        Wire.beginTransmission(kTouchAddr);
        _touchOk = Wire.endTransmission() == 0;
        return _ioOk;
    }

    bool touchOk() const { return _touchOk; }

    // The AXP2101 reports no USB power at the board's USB-C port; false
    // without an AXP2101.
    bool usbPowerLost() { return _pmu.online() && !_pmu.vbusGood(); }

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

    // Rows y0..y1 of a 320-wide RGB565 frame (native byte order).
    void pushRows(const uint16_t* frame, uint16_t y0, uint16_t y1) {
        SPI.beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
        _select(true);
        _cmd(0x2A, {0, 0, (uint8_t)((kWidth - 1) >> 8), (uint8_t)(kWidth - 1)});
        _cmd(0x2B, {(uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1});
        digitalWrite(kDc, LOW);
        SPI.write(0x2C);
        digitalWrite(kDc, HIGH);
        SPI.writePixels(frame + (size_t)y0 * kWidth, (uint32_t)(y1 - y0 + 1) * kWidth * 2);
        _select(false);
        SPI.endTransaction();
    }

    // The SPI clock the panel gets, in Hz (bench).
    uint32_t spiHz() {
        SPI.beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
        uint32_t hz = spiClockDivToFrequency(SPI.bus(), SPI.getClockDivider());
        SPI.endTransaction();
        return hz;
    }

    // Touch point in panel coordinates (it can lie outside the panel); false
    // without a touch. Polled by the caller (HubUi's input task). C5: the
    // controller is read after an interrupt pulse, while INT is low and while
    // a touch is held, so both of its INT modes are caught.
    bool readTouch(uint16_t& x, uint16_t& y) {
#if defined(BOARD_HUB_S3_LCD35)
        return _readTouchPoint(x, y);
#else
        bool pulse = _touchPulse;
        _touchPulse = false;
        if (!pulse && !_touchHeld && digitalRead(kTouchInt) == HIGH) return false;
        _touchHeld = _readTouchPoint(x, y);
        return _touchHeld;
#endif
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
    static constexpr uint32_t kSpiHz = 60000000;
    static constexpr uint8_t kTouchAddr = 0x38;

    Axp2101 _pmu;
    bool _ioOk = false;
    bool _touchOk = false;
#if defined(BOARD_HUB_S3_LCD35)
    bool _blOk = false;
#else
    static inline volatile bool _touchPulse = false;
    bool _touchHeld = false;

    static void IRAM_ATTR _onTouchInt() { _touchPulse = true; }
#endif

    void _select(bool on) {
#if defined(BOARD_HUB_S3_LCD35)
        (void)on;
#else
        digitalWrite(kCs, on ? LOW : HIGH);
#endif
    }

    bool _readTouchPoint(uint16_t& x, uint16_t& y) {
        if (!_touchOk) return false;
        uint8_t d[5];
        if (!_readRegs(kTouchAddr, 0x02, d, sizeof(d))) return false;
        if ((d[0] & 0x0F) == 0) return false;
        x = (uint16_t)(((d[1] & 0x0F) << 8) | d[2]);
        y = (uint16_t)(((d[3] & 0x0F) << 8) | d[4]);
        return true;
    }

    bool _writeReg(uint8_t reg, uint8_t v) {
        Wire.beginTransmission(kIoAddr);
        Wire.write(reg);
        Wire.write(v);
        return Wire.endTransmission() == 0;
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
    // EXIO1 as output, panel reset pulse as in Waveshare's lcd_reset(): high,
    // low, high with 10/10/200 ms. The other expander lines stay inputs.
    bool _initExpander() {
        uint8_t out = 0xFF, cfg = 0xFF;
        _readRegs(kIoAddr, kRegOut, &out, 1);
        _readRegs(kIoAddr, kRegConfig, &cfg, 1);
        const uint8_t rst = (uint8_t)(1U << kLcdRst);
        if (!(_writeReg(kRegOut, out | rst) && _writeReg(kRegConfig, cfg & ~rst))) return false;
        delay(10);
        _writeReg(kRegOut, out & ~rst);
        delay(10);
        return _writeReg(kRegOut, out | rst) && (delay(200), true);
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

    void _cmd(uint8_t c, std::initializer_list<uint8_t> data = {}) {
        digitalWrite(kDc, LOW);
        SPI.write(c);
        digitalWrite(kDc, HIGH);
        for (uint8_t b : data) SPI.write(b);
    }

    void _cmdTx(uint8_t c, std::initializer_list<uint8_t> data = {}) {
        SPI.beginTransaction(SPISettings(kSpiHz, MSBFIRST, SPI_MODE0));
        _select(true);
        _cmd(c, data);
        _select(false);
        SPI.endTransaction();
    }

    // ST7796 sequence of Waveshare's C5 BSP; the S3 examples drive the same
    // panel with the same orientation (MADCTL 0x48) and inversion.
    void _initPanel() {
        _cmdTx(0x01);
        delay(20);
        _cmdTx(0x11);
        delay(100);
        _cmdTx(0x36, {0x48});
        _cmdTx(0x3A, {0x55});
        _cmdTx(0xF0, {0xC3});
        _cmdTx(0xF0, {0x96});
        _cmdTx(0xB4, {0x01});
        _cmdTx(0xB7, {0xC6});
        _cmdTx(0xE8, {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33});
        _cmdTx(0xC1, {0x06});
        _cmdTx(0xC2, {0xA7});
        _cmdTx(0xC5, {0x18});
        _cmdTx(0xE0, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54, 0x42, 0x3C, 0x17, 0x14, 0x18,
                      0x1B});
        _cmdTx(0xE1, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2D, 0x43, 0x42, 0x3B, 0x16, 0x14, 0x17,
                      0x1B});
        _cmdTx(0xF0, {0x3C});
        _cmdTx(0xF0, {0x69});
        _cmdTx(0x21);
        _cmdTx(0x29);
        delay(120);
    }
};

}  // namespace display
