#pragma once

// Flash operations and the LED output task (Ws2812bDriver temporal
// dithering) take turns while that task sends through the RMT; through SPI
// with DMA (SpiLedOutput.h) it needs no turn. A flash operation disables
// the cache and with it the RMT interrupt that refills a frame longer than
// the RMT memory (34 LEDs = 816 symbols, 48 per refill on the C3 and C5); a
// frame on the wire during a flash operation reaches the LEDs garbled. begin() wraps the main
// flash chip's start and end hooks (esp_flash_os_functions_t, meant for
// such replacement): an operation starts once the frame on the wire is out
// and holds the next one back until it ends.
namespace flashguard {

// Installs the hooks once. False without them.
bool begin();

// Around one frame on the wire, on the LED output task. take() returns false
// while a flash operation holds the turn: skip that frame.
bool take();
void give();

}  // namespace flashguard
