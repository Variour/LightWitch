#include "FlashGuard.h"

#include <esp_attr.h>
#include <esp_flash.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace flashguard {
namespace {

// A frame of 34 LEDs takes about 1 ms on the wire.
constexpr TickType_t kFlashWaitTicks = pdMS_TO_TICKS(20);

SemaphoreHandle_t sTurn = nullptr;
// Read while the cache is off (the end hook): in DRAM.
DRAM_ATTR esp_flash_os_functions_t sHooks;
DRAM_ATTR const esp_flash_os_functions_t* sOrig = nullptr;
DRAM_ATTR bool sHeld = false;

// Entered with the cache on; the original start turns it off, so what
// follows that call runs from IRAM and touches only DRAM.
IRAM_ATTR esp_err_t guardedStart(void* arg, uint32_t flags) {
    bool held = false;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !xPortInIsrContext())
        held = xSemaphoreTake(sTurn, kFlashWaitTicks) == pdTRUE;
    esp_err_t err = sOrig->start(arg, flags);
    if (err != ESP_OK) {
        if (held) xSemaphoreGive(sTurn);
        return err;
    }
    // Start and end pairs run one at a time: the original start stops the
    // scheduler until its end.
    sHeld = held;
    return ESP_OK;
}

// Entered with the cache off: in IRAM, and only DRAM until the original
// end turned it back on.
IRAM_ATTR esp_err_t guardedEnd(void* arg) {
    esp_err_t err = sOrig->end(arg);
    if (sHeld) {
        sHeld = false;
        xSemaphoreGive(sTurn);
    }
    return err;
}

}  // namespace

bool begin() {
    if (sTurn) return true;
    esp_flash_t* chip = esp_flash_default_chip;
    if (!chip || !chip->os_func || !chip->os_func->start || !chip->os_func->end) return false;
    SemaphoreHandle_t turn = xSemaphoreCreateMutex();
    if (!turn) return false;
    sTurn = turn;
    sOrig = chip->os_func;
    sHooks = *sOrig;
    sHooks.start = guardedStart;
    sHooks.end = guardedEnd;
    chip->os_func = &sHooks;
    return true;
}

bool take() { return !sTurn || xSemaphoreTake(sTurn, 0) == pdTRUE; }

void give() {
    if (sTurn) xSemaphoreGive(sTurn);
}

}  // namespace flashguard
