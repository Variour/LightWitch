#pragma once
#include <stdint.h>

// The vibration motor's driver pins. Only Buzzerboard rev 2 has one (board
// repo 729aae0, U10 TMC2300): its UART on GPIO17 through R44 (1 kOhm, R45
// pulls the line up to VIO) and its VIO from GPIO16 (U0TXD) through R46,
// low = standby. STEP and DIR sit on GND, EN on VIO. The motor goes on J8
// pins 3/4 (coil B); J8 pins 1/2 (coil A) stay free.
namespace vibration {

#if defined(BOARD_BUZZERBOARD) && defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
static constexpr int8_t kVioPin = 16;
static constexpr int8_t kUartPin = 17;
#else
static constexpr int8_t kVioPin = -1;
static constexpr int8_t kUartPin = -1;
#endif

constexpr bool hasDriver() { return kVioPin >= 0 && kUartPin >= 0; }

}  // namespace vibration
