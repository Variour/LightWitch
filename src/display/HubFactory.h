#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <nvs_flash.h>

#include "../config/Config.h"
#include "../lamp/Lamp.h"
#include "../logging/Logger.h"
#include "HubGroups.h"

namespace display {

// Werkseinstellung (owner, 2026-12-12), the hub's own part: deletes what the
// hub learned and restarts. The whole NVS goes, so no key, WLAN password,
// name or standard is missed, whichever module stored it, and the settings
// files in flash with it. The firmware, its scenes and the web pages stay, as
// does everything on the SD card (HubWipe takes the logs and groups there).
[[noreturn]] inline void hubFactoryReset() {
    Logger::i("[reset] factory settings, restart");
    Config::reset();
    Config::resetWifi();
    if (LittleFS.exists(lamp::FILE_PATH)) LittleFS.remove(lamp::FILE_PATH);
    if (LittleFS.exists("/pl")) HubGroups::removeTree(LittleFS, "/pl");
    // Closes the NVS first: what another task stores from here on fails.
    const esp_err_t e = nvs_flash_erase();
    if (e != ESP_OK) Logger::e("[reset] NVS not erased: %s", esp_err_to_name(e));
    ESP.restart();
    for (;;) delay(1000);
}

}  // namespace display
