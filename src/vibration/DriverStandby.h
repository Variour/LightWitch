#pragma once
#include <driver/gpio.h>
#include <stdint.h>

#include "VibrationPins.h"

// Keeps the vibration motor's driver (VibrationPins.h) in standby: VIO low,
// both coils without current. The UART pin is an input without pull and
// feeds nothing into VIO through R44/R45.
//
// The pad hold keeps VIO low through esp_restart(), panic and watchdog
// resets and deep sleep, until setup() runs again. Only a power-on clears it;
// from power-on until setup() the ROM drives GPIO16 (U0TXD) high
// (docs/known-issues.md, "Buzzerboard rev 2: motor driver awake until
// setup()").
namespace vibration {

// First thing in setup(), before anything that sleeps or restarts.
inline void holdStandby(int8_t vio, int8_t uart) {
    if (vio < 0 || uart < 0) return;
    gpio_config_t in = {};
    in.pin_bit_mask = 1ULL << uart;
    in.mode = GPIO_MODE_INPUT;
    gpio_config(&in);
    gpio_config_t out = {};
    out.pin_bit_mask = 1ULL << vio;
    out.mode = GPIO_MODE_OUTPUT;
    gpio_config(&out);
    gpio_set_level((gpio_num_t)vio, 0);
    gpio_hold_en((gpio_num_t)vio);
}

}  // namespace vibration
