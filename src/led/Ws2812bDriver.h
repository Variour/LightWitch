#pragma once
#include <Adafruit_NeoPixel.h>
#include <esp32-hal-rmt.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>

#include "FlashGuard.h"
#include "LedDriver.h"
#include "SpiLedOutput.h"
#include "TemporalDither.h"

class Ws2812bDriver : public LedDriver {
   public:
    // Current of one colour channel at full scale (255), the model behind the
    // optional current cap: 12 mA per channel, 36 mA per pixel at full white
    // (OPSCO SK6812MINI-E datasheet Rev. 04, §9 "SK6812MINI-E 12mA"; the part
    // also comes as a 5 mA version, for which this estimate is high). A
    // pixel's idle current is not part of the estimate.
    static constexpr uint32_t CHANNEL_FULL_SCALE_MA = 12;
    // With a cap, the estimated current rises by at most this much per shown
    // frame, so a bright frame after a dark one (or after the LED rail comes
    // up) ramps up over a few frames instead of one step.
    static constexpr uint32_t CAP_SLEW_MA_PER_FRAME = 50;
    // With temporal dithering, the same ramp per millisecond as 50 mA per
    // frame at 100 Hz.
    static constexpr uint32_t CAP_SLEW_MA_PER_MS = 5;

    void setup(uint8_t dataPin, uint16_t numLeds, ColorOrder order = ColorOrder::GRB) {
        _pin = dataPin;
        _numLeds = numLeds;
        _order = order;
    }

    void begin() override {
        // NEO_RGB: the library sends channels in raw call order with no reordering
        // of its own — applyColorOrder() below is the single place that permutes
        // r,g,b, so it isn't double-applied on top of the library's own remapping.
        _neo = std::make_unique<Adafruit_NeoPixel>(_numLeds, _pin, NEO_RGB + NEO_KHZ800);
        _neo->begin();
        _neo->clear();
        _neo->show();
    }

    // Temporal dithering (TemporalDither.h): from now on a task of its own
    // sends the frame every periodMs, each channel's fraction spread over
    // the frames, and show() only hands the drawn frame to that task. The
    // task also applies the current cap and sends again after the rail
    // comes back and every setRefreshMs(). It sends through SPI with DMA
    // (SpiLedOutput.h), so no interrupt has to refill the frame on the
    // wire; without SPI it sends through the RMT and takes turns with flash
    // operations (FlashGuard.h). Call once, after begin().
    bool startTemporalDither(uint8_t periodMs) {
        if (_task || !_neo || periodMs == 0) return false;
        // Send through SPI with DMA: the frame streams from RAM, where the
        // RMT of begin() refills one LED every 29 us from an interrupt.
        rmtDeinit(_pin);
        _spiOutput = _spi.begin(_pin, (size_t)_numLeds * 3);
        if (!_spiOutput) {
            _rmtBack();
            if (!flashguard::begin()) return false;
        }
        size_t n = (size_t)_numLeds * 3;
        _back.assign(n, 0);
        _front.assign(n, 0);
        _work.assign(n, 0);
        _acc.resize(n);
        for (uint16_t i = 0; i < _numLeds; i++)
            for (uint8_t c = 0; c < 3; c++) _acc[(size_t)i * 3 + c] = dither::temporalStart(i);
        _periodMs = periodMs;
        _fineOutput = true;
        if (xTaskCreate(_outputTask, "led_out", kOutputStack, this, kOutputPriority, &_task) !=
            pdPASS) {
            _fineOutput = false;
            _task = nullptr;
            if (_spiOutput) {
                _spi.end();
                _spiOutput = false;
                _rmtBack();
            }
            return false;
        }
        return true;
    }

    // The wire the frames go out on: "spi" (SPI with DMA) or "rmt" (the RMT
    // fallback with FlashGuard) once temporal dithering runs, otherwise
    // "direct" (show() sends through the RMT itself).
    const char* outputPath() const {
        if (!_fineOutput) return "direct";
        return _spiOutput ? "spi" : "rmt";
    }

    // While the LED rail is down, the frame stays in the buffer and goes out
    // with the show() after setRailPowered(true).
    void show() override {
        if (_fineOutput) {
            _publish();
            return;
        }
        _shownSinceService = true;
        if (!_railPowered) return;
        _syncCurrentLimit();
        if (_limitMa) _writeCappedFrame();
        _neo->show();
        _lastShowMs = millis();
    }

    void off() override {
        if (_fineOutput) {
            std::fill(_back.begin(), _back.end(), 0);
            _publish();
            return;
        }
        _syncCurrentLimit();
        if (_limitMa) memset(_frame.data(), 0, _frame.size());
        _shownCounts = 0;
        _rampPending = false;
        _neo->clear();
        if (_railPowered) _neo->show();
    }

    void setRailPowered(bool powered) override {
        _railPowered = powered;
        if (!powered && !_fineOutput) _shownCounts = 0;
    }

    // Continues a slew-limited ramp for frames that are not redrawn (static
    // patterns), one step per render tick.
    void service() override {
        if (_fineOutput) return;
        if (_rampPending && _railPowered && !_shownSinceService)
            show();
        else if (_refreshMs && _railPowered && millis() - _lastShowMs >= _refreshMs)
            show();
        _shownSinceService = false;
    }

    void setRefreshMs(uint16_t ms) override { _refreshMs = ms; }

    uint16_t pixelCount() const override { return _numLeds; }

    void setColorOrder(ColorOrder order) override {
        portENTER_CRITICAL(&_mux);
        _order = order;
        portEXIT_CRITICAL(&_mux);
    }

    // Safe to call from any task: the new cap takes effect on the next write
    // or show(), which run on the render (loop) task, or with temporal
    // dithering on the next output frame.
    void setCurrentLimitMa(uint16_t mA) override { _requestedLimitMa.store(mA); }

   protected:
    void writeColor(uint8_t r, uint8_t g, uint8_t b) override {
        uint8_t a, bb, c;
        applyColorOrder(_order, r, g, b, a, bb, c);
        _syncCurrentLimit();
        if (_limitMa) {
            for (size_t k = 0; k + 2 < _frame.size(); k += 3) {
                _frame[k] = a;
                _frame[k + 1] = bb;
                _frame[k + 2] = c;
            }
        } else {
            uint32_t col = _neo->Color(a, bb, c);
            for (uint16_t i = 0; i < _numLeds; i++) _neo->setPixelColor(i, col);
        }
        show();
    }

    void writePixel(uint16_t idx, uint8_t r, uint8_t g, uint8_t b) override {
        uint8_t a, bb, c;
        applyColorOrder(_order, r, g, b, a, bb, c);
        _syncCurrentLimit();
        if (_limitMa) {
            if (idx >= _numLeds) return;
            _frame[(size_t)idx * 3] = a;
            _frame[(size_t)idx * 3 + 1] = bb;
            _frame[(size_t)idx * 3 + 2] = c;
            return;
        }
        _neo->setPixelColor(idx, a, bb, c);
    }

    void writePixelFine(uint16_t idx, uint16_t r, uint16_t g, uint16_t b) override {
        if (!_fineOutput) {
            LedDriver::writePixelFine(idx, r, g, b);
            return;
        }
        if (idx >= _numLeds) return;
        _back[(size_t)idx * 3] = r;
        _back[(size_t)idx * 3 + 1] = g;
        _back[(size_t)idx * 3 + 2] = b;
    }

   private:
    uint8_t _pin = 25;
    uint16_t _numLeds = 1;
    ColorOrder _order = ColorOrder::GRB;
    std::unique_ptr<Adafruit_NeoPixel> _neo;

    // Current cap. With a cap, pixel writes go to _frame (the frame as
    // requested, in wire order) and show() writes a scaled copy into the
    // NeoPixel buffer; without one (0), writes go straight to the NeoPixel
    // buffer as before and _frame stays empty.
    std::atomic<uint16_t> _requestedLimitMa{0};
    uint16_t _limitMa = 0;
    std::vector<uint8_t> _frame;
    // Capped mode only: channel sum of what the LEDs show now (0 after the
    // rail went down), and whether the slew limit held the last frame back.
    uint32_t _shownCounts = 0;
    bool _rampPending = false;
    bool _shownSinceService = false;
    std::atomic<bool> _railPowered{true};
    uint16_t _refreshMs = 0;
    uint32_t _lastShowMs = 0;

    // Temporal dithering (startTemporalDither). The render task draws into
    // _back (RGB, 8.8) and show() copies it to _front; the output task copies
    // _front to _work, caps it and sends it. _mux guards _front and _order.
    static constexpr uint32_t kOutputStack = 4096;
    static constexpr UBaseType_t kOutputPriority = 3;  // above loop(): steady timing
    TaskHandle_t _task = nullptr;
    portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    uint8_t _periodMs = 0;
    std::vector<uint16_t> _back;
    std::vector<uint16_t> _front;
    std::vector<uint16_t> _work;  // output task only
    std::vector<uint8_t> _acc;    // output task only: sigma-delta error per channel
    uint32_t _shownFine = 0;      // output task only: channel sum shown, 8.8
    bool _sent = false;           // output task only: the LEDs hold the NeoPixel buffer
    SpiLedOutput _spi;            // the output task's wire (startTemporalDither)
    bool _spiOutput = false;      // the output task sends through _spi, else the RMT

    // Back to the RMT channel Adafruit NeoPixel set up in begin().
    void _rmtBack() { rmtInit(_pin, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000); }

    void _publish() {
        portENTER_CRITICAL(&_mux);
        memcpy(_front.data(), _back.data(), _back.size() * sizeof(uint16_t));
        portEXIT_CRITICAL(&_mux);
    }

    static void _outputTask(void* arg) {
        auto* self = static_cast<Ws2812bDriver*>(arg);
        TickType_t period = pdMS_TO_TICKS(self->_periodMs);
        if (period == 0) period = 1;
        TickType_t last = xTaskGetTickCount();
        for (;;) {
            self->_outputFrame();
            vTaskDelayUntil(&last, period);
        }
    }

    // One output frame: nothing while the rail is down; else the cap, one
    // sigma-delta step per channel, and a send when a value changed, after
    // the rail came back, or every _refreshMs. On the RMT, while a flash
    // operation holds the turn, the send waits for the next frame.
    void _outputFrame() {
        portENTER_CRITICAL(&_mux);
        memcpy(_work.data(), _front.data(), _front.size() * sizeof(uint16_t));
        ColorOrder order = _order;
        portEXIT_CRITICAL(&_mux);
        if (!_railPowered) {
            _shownFine = 0;
            _sent = false;
            return;
        }
        uint16_t limitMa = _requestedLimitMa.load();
        if (limitMa) {
            constexpr uint32_t kFinePerMa = 255u * 256u / CHANNEL_FULL_SCALE_MA;
            uint32_t cap = (uint32_t)limitMa * kFinePerMa;
            uint32_t slewed = _shownFine + CAP_SLEW_MA_PER_MS * _periodMs * kFinePerMa;
            _shownFine = dither::capFrame(_work.data(), _work.size(), slewed < cap ? slewed : cap);
        } else {
            _shownFine = 0;
            for (uint16_t v : _work) _shownFine += v;
        }
        uint8_t* p = _neo->getPixels();
        bool changed = !_sent;
        for (uint16_t i = 0; i < _numLeds; i++) {
            size_t k = (size_t)i * 3;
            uint8_t r = dither::temporal(_work[k], i, _acc[k]);
            uint8_t g = dither::temporal(_work[k + 1], i, _acc[k + 1]);
            uint8_t b = dither::temporal(_work[k + 2], i, _acc[k + 2]);
            uint8_t a, bb, c;
            applyColorOrder(order, r, g, b, a, bb, c);
            if (p[k] != a || p[k + 1] != bb || p[k + 2] != c) changed = true;
            p[k] = a;
            p[k + 1] = bb;
            p[k + 2] = c;
        }
        uint32_t now = millis();
        if (!changed && !(_refreshMs && now - _lastShowMs >= _refreshMs)) return;
        if (_spiOutput) {
            _sent = _spi.send(_neo->getPixels());
        } else {
            if (!flashguard::take()) {
                _sent = false;
                return;
            }
            _neo->show();
            flashguard::give();
            _sent = true;
        }
        _lastShowMs = now;
    }

    // Applies a cap change from setCurrentLimitMa() on the render task. The
    // NeoPixel buffer holds 3 bytes per pixel in call (= wire) order for
    // NEO_RGB, the same layout as _frame.
    void _syncCurrentLimit() {
        uint16_t want = _requestedLimitMa.load();
        if (want == _limitMa || !_neo) return;
        size_t bytes = (size_t)_numLeds * 3;
        if (_limitMa == 0) {
            // Cap switches on: the uncapped NeoPixel buffer becomes the
            // requested frame.
            const uint8_t* p = _neo->getPixels();
            _frame.assign(p, p + bytes);
            _shownCounts = 0;
            if (_railPowered)
                for (uint8_t v : _frame) _shownCounts += v;
        } else if (want == 0) {
            // Cap switches off: the NeoPixel buffer gets the requested frame
            // back, unscaled.
            memcpy(_neo->getPixels(), _frame.data(), bytes);
            std::vector<uint8_t>().swap(_frame);
        }
        _limitMa = want;
    }

    // Estimates the frame's current as sum(channel values) x
    // CHANNEL_FULL_SCALE_MA / 255 and, if it exceeds the budget, scales every
    // channel by the same factor (rounded down, so the result stays within
    // it). The budget is the cap, or less while the slew limit ramps up from
    // the current shown frame.
    void _writeCappedFrame() {
        uint8_t* p = _neo->getPixels();
        uint32_t sum = 0;
        for (uint8_t v : _frame) sum += v;
        uint32_t cap = (uint32_t)_limitMa * 255 / CHANNEL_FULL_SCALE_MA;
        uint32_t slewed = _shownCounts + CAP_SLEW_MA_PER_FRAME * 255 / CHANNEL_FULL_SCALE_MA;
        uint32_t budget = slewed < cap ? slewed : cap;
        uint32_t shown = 0;
        if (sum <= budget) {
            memcpy(p, _frame.data(), _frame.size());
            shown = sum;
        } else {
            for (size_t k = 0; k < _frame.size(); k++) {
                p[k] = (uint8_t)((uint32_t)_frame[k] * budget / sum);
                shown += p[k];
            }
        }
        _rampPending = sum > budget && budget < cap;
        _shownCounts = shown;
    }
};
