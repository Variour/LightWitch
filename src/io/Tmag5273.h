#pragma once
#include <stdint.h>

class TwoWire;

// TI TMAG5273 3-axis Hall sensor on I2C (TI SLYS045C). On Buzzerboard rev 2
// the shoulder keys: U6 TMAG5273B2 at 0x22 (L1, top left) and U7
// TMAG5273D2 at 0x44 (L2, bottom left), both on the board's I2C bus with the
// charger and the IMU (board repo 729aae0). Their INT pins are on GND, so
// the sensors are polled and MASK_INTB is set (SLYS045C table 4-1).
//
// The sensor stays in standby (0.45 mA) and converts X, Y and Z once per
// read(): the read takes the last result, then starts the next conversion
// in a frame of its own, a one-byte read of CONV_STATUS with the trigger
// bit of the register byte. Continuous conversion would draw 2.3 mA per
// sensor all the time. sleep() before the ESP deep sleep (5 nA). The caller
// begins the bus (Wire) first.
class Tmag5273 {
   public:
    struct Field {
        int16_t x = 0;  // raw, full scale +-32768 = +-rangeMt()
        int16_t y = 0;
        int16_t z = 0;
    };

    // CONV_AVG: 1, 2, 4, 8, 16 or 32 samples per axis and conversion.
    static constexpr uint8_t kAvg4 = 2;

    // Checks the manufacturer ID, runs one wake-up-and-sleep cycle (TI asks
    // for it after a supply ramp slower than 3 V/ms before sleep mode is
    // used; the board's ramp is not known), then sets standby with the
    // smallest range of its variant (x1 +-40 mT, x2 +-133 mT), avg
    // samples per axis (CONV_AVG code) and starts the first conversion.
    bool begin(TwoWire& wire, uint8_t address, uint8_t avg = kAvg4);
    bool online() const { return _online; }
    uint8_t address() const { return _address; }

    // The result of the conversion the previous read() started; then starts
    // the next one. Call it at most every ~1 ms (3 axes at 32 samples take ~2.5 ms;
    // a read during a conversion returns the result before it).
    bool read(Field& out);

    // Sleep mode until the next begin().
    bool sleep();

    // Full scale in mT: 40 or 133 (the smallest range of the variant).
    uint16_t rangeMt() const { return _rangeMt; }
    // Raw counts per mT (32768 / rangeMt()).
    float countsPerMt() const { return _rangeMt ? 32768.0f / _rangeMt : 0.0f; }

   private:
    bool _write(uint8_t reg, uint8_t value);
    bool _read(uint8_t reg, uint8_t* buf, uint8_t len);
    bool _trigger();

    TwoWire* _wire = nullptr;
    uint8_t _address = 0;
    bool _online = false;
    uint16_t _rangeMt = 0;
};
