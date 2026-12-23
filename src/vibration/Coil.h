#pragma once
#include <stdint.h>
#include <string.h>

// The TMC2300's two coils and the motors on them (docs/vibration.md, "Two
// motors"). Every rev 2 buzzer has its motor on coil B; a second motor on
// coil A is optional, and the patterns alternate between the two only on a
// device set to two motors (USB `config vibration` `motors` 2). AB drives
// both at once, each at 71 % of the sine table's peak; the USB test uses it.
namespace vibration {

enum class Coil : uint8_t {
    B = 0,   // J8 pins 3/4: the motor of every rev 2 buzzer
    A = 1,   // J8 pins 1/2: the second motor
    AB = 2,  // both motors at once
};

static constexpr uint8_t kMotorsMin = 1;
static constexpr uint8_t kMotorsMax = 2;
static constexpr uint8_t kMotorsDefault = 1;

inline const char* coilName(Coil c) { return c == Coil::A ? "A" : c == Coil::AB ? "AB" : "B"; }

// "A", "B" or "AB"; false for anything else.
inline bool coilByName(const char* s, Coil& c) {
    if (!s) return false;
    if (strcmp(s, "B") == 0) return c = Coil::B, true;
    if (strcmp(s, "A") == 0) return c = Coil::A, true;
    if (strcmp(s, "AB") == 0) return c = Coil::AB, true;
    return false;
}

}  // namespace vibration
