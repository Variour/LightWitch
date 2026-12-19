#pragma once
#include <Arduino.h>
#include <esp_attr.h>
#include <esp_system.h>

namespace display {

// The hub's last panic, kept in RTC memory over the restart (owner,
// 2026-12-12: find the S3 hub's crashes). HubTechLog writes it to the card
// at the next start. The handler runs through Arduino's
// set_arduino_panic_handler(); the env links with
// -Wl,--wrap=esp_panic_handler (esp32s3-hub).
struct HubCrash {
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

extern HubCrash hubCrash;  // RTC_NOINIT_ATTR, main.cpp

// Panic context: IRAM, no flash access besides the reason text.
inline void IRAM_ATTR hubCrashStore(arduino_panic_info_t* info, void*) {
    HubCrash& c = hubCrash;
    c.core = info->core;
    c.pc = (uint32_t)(uintptr_t)info->pc;
    size_t i = 0;
    if (info->reason)
        for (; i < sizeof(c.reason) - 1 && info->reason[i]; i++) c.reason[i] = info->reason[i];
    c.reason[i] = 0;
    c.depth =
        (uint8_t)(info->backtrace_len < HubCrash::kDepth ? info->backtrace_len : HubCrash::kDepth);
    for (uint8_t k = 0; k < c.depth; k++) c.bt[k] = info->backtrace[k];
    c.corrupt = info->backtrace_corrupt;
    c.magic = HubCrash::kMagic;
}

inline void hubCrashBegin() { set_arduino_panic_handler(hubCrashStore, nullptr); }

// The record of a panic before this start; nullptr without one. It stays
// until hubCrashDone(), so a restart before the card has it keeps it.
inline const HubCrash* hubCrashTake() {
    const esp_reset_reason_t r = esp_reset_reason();
    const bool crashed =
        r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
    if (!crashed || hubCrash.magic != HubCrash::kMagic) {
        hubCrash.magic = 0;
        return nullptr;
    }
    if (hubCrash.depth > HubCrash::kDepth) hubCrash.depth = HubCrash::kDepth;
    hubCrash.reason[sizeof(hubCrash.reason) - 1] = 0;
    return &hubCrash;
}

// The record is on the card.
inline void hubCrashDone() { hubCrash.magic = 0; }

}  // namespace display
