#pragma once
#include <string.h>

#include "LedDriver.h"
#include "Rev2Layout.h"

// The driver every render path of a Buzzerboard rev 2 draws on. It takes
// the rev 1 picture (game::kLedCount LEDs) and hands it through
// led::rev2::map() to the chain's own driver (led::rev2::kWireLeds LEDs),
// which applies the current cap, dithers and sends. The brightness clamp
// applies here, on the picture; the chain's driver keeps none.
class Rev2LedDriver : public LedDriver {
   public:
    Rev2LedDriver() { _fineOutput = true; }

    // The chain's driver, set up for led::rev2::kWireLeds LEDs and begun.
    void wrap(LedDriver* wire) { _wire = wire; }
    bool wrapped() const { return _wire != nullptr; }

    void begin() override {}
    uint16_t pixelCount() const override { return game::kLedCount; }

    void show() override {
        led::rev2::map(_frame, _out);
        for (uint16_t i = 0; i < led::rev2::kWireLeds; i++)
            _wire->setPixelFine(i, _out[i * 3], _out[i * 3 + 1], _out[i * 3 + 2]);
        _wire->show();
    }

    void off() override {
        memset(_frame, 0, sizeof(_frame));
        _wire->off();
    }

    void setColorOrder(ColorOrder order) override { _wire->setColorOrder(order); }
    void setCurrentLimitMa(uint16_t mA) override { _wire->setCurrentLimitMa(mA); }
    void setRailPowered(bool powered) override { _wire->setRailPowered(powered); }
    void setRefreshMs(uint16_t ms) override { _wire->setRefreshMs(ms); }
    void service() override { _wire->service(); }

   protected:
    // Not reached: with _fineOutput every write comes as writePixelFine.
    void writeColor(uint8_t r, uint8_t g, uint8_t b) override {
        for (uint16_t i = 0; i < game::kLedCount; i++)
            writePixelFine(i, dither::fine(r), dither::fine(g), dither::fine(b));
        show();
    }

    void writePixelFine(uint16_t idx, uint16_t r, uint16_t g, uint16_t b) override {
        if (idx >= game::kLedCount) return;
        _frame[idx * 3] = r;
        _frame[idx * 3 + 1] = g;
        _frame[idx * 3 + 2] = b;
    }

   private:
    LedDriver* _wire = nullptr;
    uint16_t _frame[game::kLedCount * 3] = {};
    uint16_t _out[led::rev2::kWireLeds * 3] = {};
};
