#pragma once
#include <Arduino.h>
#include <esp_attr.h>
#include <esp_system.h>

// The device's last panic, kept in RTC memory over the restart (owner,
// 2026-12-12: find the S3 hub's crashes; LightWitch #602: the buzzers too).
// A hub writes it to its card at the next start (HubTechLog), a buzzer keeps
// it with its event memory (src/fleet/Trace.h). The handler runs through
// Arduino's set_arduino_panic_handler(); every env with it links with
// -Wl,--wrap=esp_panic_handler (platformio.ini).
//
// The backtrace holds return addresses on the S3. On the C5 and C6 the core
// has no unwinder: the first value is the stack pointer, the others are the
// code addresses found on the first 1 KB of the stack, stale ones among them.
namespace crash {

struct Record {
    static constexpr uint32_t kMagic = 0x48435253;  // "HCRS"
    static constexpr uint8_t kDepth = 24;           // backtrace addresses kept
    uint32_t magic;
    int32_t core;
    uint32_t pc;
    uint8_t depth;
    bool corrupt;
    char reason[48];
    uint32_t bt[kDepth];
};

extern Record last;  // RTC_NOINIT_ATTR, main.cpp

// Panic context: IRAM, no flash access besides the reason text.
inline void IRAM_ATTR store(arduino_panic_info_t* info, void*) {
    Record& c = last;
    c.core = info->core;
    c.pc = (uint32_t)(uintptr_t)info->pc;
    size_t i = 0;
    if (info->reason)
        for (; i < sizeof(c.reason) - 1 && info->reason[i]; i++) c.reason[i] = info->reason[i];
    c.reason[i] = 0;
    c.depth =
        (uint8_t)(info->backtrace_len < Record::kDepth ? info->backtrace_len : Record::kDepth);
    for (uint8_t k = 0; k < c.depth; k++) c.bt[k] = info->backtrace[k];
    c.corrupt = info->backtrace_corrupt;
    c.magic = Record::kMagic;
}

inline void begin() { set_arduino_panic_handler(store, nullptr); }

// Whether this start follows a panic or a watchdog.
inline bool restarted() {
    const esp_reset_reason_t r = esp_reset_reason();
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

// The record in RTC memory, whatever restart followed it; nullptr without
// one (after a power cut the memory holds anything).
inline const Record* held() {
    if (last.magic != Record::kMagic || esp_reset_reason() == ESP_RST_POWERON) return nullptr;
    if (last.depth > Record::kDepth) last.depth = Record::kDepth;
    last.reason[sizeof(last.reason) - 1] = 0;
    return &last;
}

// The record of a panic before this start; nullptr without one. It stays
// until done(), so a restart before the card has it keeps it.
inline const Record* take() {
    if (restarted())
        if (const Record* r = held()) return r;
    last.magic = 0;
    return nullptr;
}

// The record is on the card.
inline void done() { last.magic = 0; }

}  // namespace crash
