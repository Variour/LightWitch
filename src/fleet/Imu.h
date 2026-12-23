#pragma once
#include <Arduino.h>
#include <Wire.h>

// The Buzzerboard's LSM6DS3TR-C (I2C 0x6B: SA0 tied to 3V3, board
// hardware/README.md "IMU"). Registers from ST DocID030071 Rev 3. Wire must
// be begun.
//
// - read(): one accelerometer reading for `test info`; the accelerometer's
//   data rate is back to what it was afterwards.
// - tapOn(), readNew(), tapSeen(): the motion recording over USB
//   (MotionRecord.h). The built-in tap detection needs 416 Hz (ST AN5130,
//   "Single-tap"); UNVERIFIED on a board.
// - orientationOn()/Off(): the accelerometer at 26 Hz for a game session
//   (firmware spec "Lage v0"); readAccel() reads it, game::lageFromAccel()
//   turns it into the orientation (owner, 2026-11-28: a clear tilt counts,
//   the built-in 6D detection took a slanted hold for no position). Tilt
//   rounds read the same output.
//
// Both return the acceleration in the board axes game/Lage.h describes (rev
// 1's sensor axes as seen from the front in hochkant: +X toward the LED
// column, +Y toward USB-C, +Z out of the back). On rev 2, U5 sits a quarter
// turn from rev 1 (buzzerboard 729aae0, buzzerboard-rev2.kicad_pcb: B.Cu at
// (20.1, 95.825), rotation 90; rev 1 rotation 180). Pad 1 at (20.850,
// 96.987), pads 2-4 to its left in -x, pad 14 above it at y 96.325, so the
// sensor's +X points toward USB-C and +Y toward the right edge: board X is
// -Y of the sensor, board Y its +X, Z the same.
namespace fleet {

struct ImuReading {
    bool found = false;  // WHO_AM_I answered
    uint8_t id = 0;      // WHO_AM_I, 6Ah on this part (§9.12)
    bool accelValid = false;
    float g[3] = {};
};

class Imu {
   public:
    static ImuReading read(TwoWire& w = Wire) {
        ImuReading r;
        uint8_t id;
        if (!_read(w, REG_WHO_AM_I, &id, 1)) return r;
        r.found = true;
        r.id = id;
        uint8_t ctrl1 = 0;
        if (!_read(w, REG_CTRL1_XL, &ctrl1, 1)) return r;
        if (!_write(w, REG_CTRL1_XL, CTRL1_XL_104HZ_2G)) return r;
        // At 104 Hz the first sample after power-down is to be discarded
        // (ST, accelerometer turn-on time): read it, then take the next one.
        // Reading the output clears XLDA.
        uint8_t b[6];
        if (_waitSample(w) && _read(w, REG_OUTX_L_XL, b, sizeof(b)) && _waitSample(w) &&
            _read(w, REG_OUTX_L_XL, b, sizeof(b))) {
            _toG(b, r.g);
            r.accelValid = true;
        }
        // Power-down (ODR_XL = 0000) outside a game session, the 6D rate in one.
        _write(w, REG_CTRL1_XL, ctrl1);
        return r;
    }

    // Starts the accelerometer for the orientation. False if the part does
    // not answer as an LSM6DS3TR-C. The 6D interrupt of earlier builds stays
    // off (the part keeps its registers over a restart).
    static bool orientationOn(TwoWire& w = Wire) {
        uint8_t id;
        if (!_read(w, REG_WHO_AM_I, &id, 1) || id != WHO_AM_I_VALUE) return false;
        return _write(w, REG_MD1_CFG, 0) && _write(w, REG_TAP_CFG, 0) &&
               _write(w, REG_CTRL8_XL, 0) && _write(w, REG_TAP_THS_6D, 0) &&
               _write(w, REG_CTRL1_XL, CTRL1_XL_26HZ_2G);
    }

    // Back to the reset values: no interrupt, accelerometer in power-down.
    static void orientationOff(TwoWire& w = Wire) {
        _write(w, REG_MD1_CFG, 0);
        _write(w, REG_TAP_CFG, 0);
        _write(w, REG_CTRL8_XL, 0);
        _write(w, REG_TAP_THS_6D, 0);
        _write(w, REG_INT_DUR2, 0);
        _write(w, REG_CTRL1_XL, 0);
    }

    // As orientationOn() at 416 Hz with the tap detection on all three axes,
    // latched until tapSeen() reads it.
    static bool tapOn(TwoWire& w = Wire) {
        return orientationOn(w) && _write(w, REG_CTRL1_XL, CTRL1_XL_416HZ_2G) &&
               _write(w, REG_TAP_THS_6D, TAP_THS_562MG) && _write(w, REG_INT_DUR2, INT_DUR2_TAP) &&
               _write(w, REG_WAKE_UP_THS, 0) && _write(w, REG_TAP_CFG, TAP_CFG_XYZ_LATCHED);
    }
    // A knock since the last call, while tapOn() runs.
    static bool tapSeen(TwoWire& w = Wire) {
        uint8_t src = 0;
        return _read(w, REG_TAP_SRC, &src, 1) && (src & TAP_SRC_TAP_IA);
    }
    // As readAccel(), only when the sensor has a reading not read yet.
    static bool readNew(float g[3], TwoWire& w = Wire) {
        uint8_t status = 0;
        return _read(w, REG_STATUS, &status, 1) && (status & STATUS_XLDA) && readAccel(g, w);
    }

    // The latest acceleration in g (x, y, z), while orientationOn() runs.
    static bool readAccel(float g[3], TwoWire& w = Wire) {
        uint8_t b[6];
        if (!_read(w, REG_OUTX_L_XL, b, sizeof(b))) return false;
        _toG(b, g);
        return true;
    }

   private:
    static constexpr uint8_t ADDRESS = 0x6B;
    static constexpr uint8_t REG_WHO_AM_I = 0x0F;  // §9.12
    static constexpr uint8_t WHO_AM_I_VALUE = 0x6A;
    static constexpr uint8_t REG_CTRL1_XL = 0x10;  // §9.13
    static constexpr uint8_t REG_CTRL8_XL = 0x17;  // §9.20
    static constexpr uint8_t REG_TAP_SRC = 0x1C;   // §9.25, TAP_IA = bit 6
    static constexpr uint8_t REG_STATUS = 0x1E;    // §9.27, XLDA = bit 0
    // OUTX_L_XL..OUTZ_H_XL (§9.35-9.40), little endian; CTRL3_C IF_INC is 1
    // by default (reset value 04h), so one burst reads all six.
    static constexpr uint8_t REG_OUTX_L_XL = 0x28;
    static constexpr uint8_t REG_TAP_CFG = 0x58;      // §9.75
    static constexpr uint8_t REG_TAP_THS_6D = 0x59;   // §9.76
    static constexpr uint8_t REG_INT_DUR2 = 0x5A;     // §9.77
    static constexpr uint8_t REG_WAKE_UP_THS = 0x5B;  // §9.78
    static constexpr uint8_t REG_MD1_CFG = 0x5E;      // §9.81
    static constexpr uint8_t STATUS_XLDA = 1 << 0;
    static constexpr uint8_t TAP_SRC_TAP_IA = 1 << 6;
    // Interrupts on, tap on X, Y and Z, latched; threshold 9 of 32 steps of
    // the range; shock and quiet time as in AN5130.
    static constexpr uint8_t TAP_CFG_XYZ_LATCHED = 0x8F;
    static constexpr uint8_t TAP_THS_562MG = 0x09;
    static constexpr uint8_t INT_DUR2_TAP = 0x06;
    // ODR_XL = 0110 (416 Hz), FS_XL = 00.
    static constexpr uint8_t CTRL1_XL_416HZ_2G = 0x60;
    // ODR_XL = 0100 (104 Hz), FS_XL = 00 (+-2 g), Tables 51 and 52.
    static constexpr uint8_t CTRL1_XL_104HZ_2G = 0x40;
    // ODR_XL = 0010 (26 Hz, high-performance mode by default), FS_XL = 00.
    static constexpr uint8_t CTRL1_XL_26HZ_2G = 0x20;
    // LA_So at +-2 g: 0.061 mg/LSB (mechanical characteristics).
    static constexpr float MG_PER_LSB = 0.061f;
    // Turn-on time 35 ms (Ton) plus the first sample at 104 Hz.
    static constexpr uint32_t READY_TIMEOUT_MS = 100;

    // Waits for XLDA (a new set of accelerometer data).
    static bool _waitSample(TwoWire& w) {
        uint32_t t0 = millis();
        uint8_t status = 0;
        while (millis() - t0 < READY_TIMEOUT_MS) {
            delay(5);
            if (_read(w, REG_STATUS, &status, 1) && (status & STATUS_XLDA)) return true;
        }
        return false;
    }

    // OUTX_L_XL..OUTZ_H_XL as g in the board axes (see the top).
    static void _toG(const uint8_t b[6], float g[3]) {
        float s[3];
        for (uint8_t i = 0; i < 3; i++) {
            int16_t raw = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
            s[i] = raw * MG_PER_LSB / 1000.0f;
        }
#if defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
        g[0] = -s[1];
        g[1] = s[0];
#else
        g[0] = s[0];
        g[1] = s[1];
#endif
        g[2] = s[2];
    }

    static bool _read(TwoWire& w, uint8_t reg, uint8_t* buf, size_t len) {
        w.beginTransmission(ADDRESS);
        w.write(reg);
        if (w.endTransmission(false) != 0) return false;
        if (w.requestFrom((uint16_t)ADDRESS, len, true) != len) return false;
        for (size_t i = 0; i < len; i++) buf[i] = (uint8_t)w.read();
        return true;
    }

    static bool _write(TwoWire& w, uint8_t reg, uint8_t v) {
        w.beginTransmission(ADDRESS);
        w.write(reg);
        w.write(v);
        return w.endTransmission(true) == 0;
    }
};

}  // namespace fleet
