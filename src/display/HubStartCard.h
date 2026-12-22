// What a program for the laptop brings to the Schnellstart (#582,
// docs/hub.md "Schnellstart"): /schnellstart/schnellstart.json on the SD card
// names the files to start per system and what to do then. Without the file
// the steps say it in general words.
//
// Host-testable: no Arduino, no card (test/host/hub_start_test.cpp).
#pragma once

#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

#include "HubStart.h"
#include "MeetCatalog.h"

namespace display {

struct StartCard {
    static constexpr const char* kPath = "/schnellstart/schnellstart.json";
    static constexpr const char* kFormat = "hub-schnellstart/1";
    static constexpr size_t kMaxBytes = 4096;
    static constexpr uint8_t kSystems = 3;  // Mac, Windows, Linux

    char folder[32] = {};           // "ordner": where the files lie, "" = the top level
    char start[kSystems][40] = {};  // "start": the file to double-click per system
    char again[48] = {};            // "wieder": what starts it once it is on the laptop
    char then[3][128] = {};         // "danach": the step in the program, Slides to Devkit

    bool files() const { return start[0][0] || start[1][0] || start[2][0]; }
    const char* after(StartPath p) const {
        return p >= StartPath::Slides ? then[(uint8_t)p - (uint8_t)StartPath::Slides] : "";
    }

    // false: no such file, out is empty then.
    static bool parse(const char* text, size_t len, StartCard& out,
                      ArduinoJson::Allocator* alloc = nullptr) {
        out = StartCard{};
        JsonDocument doc = alloc ? JsonDocument(alloc) : JsonDocument();
        if (deserializeJson(doc, text, len) || strcmp(doc["format"] | "", kFormat) != 0)
            return false;
        static constexpr const char* kSys[kSystems] = {"mac", "windows", "linux"};
        static constexpr const char* kThen[3] = {"powerpoint", "quiz", "devkit"};
        _copy(out.folder, sizeof(out.folder), doc["ordner"]);
        _copy(out.again, sizeof(out.again), doc["wieder"]);
        for (uint8_t i = 0; i < kSystems; i++)
            _copy(out.start[i], sizeof(out.start[i]), doc["start"][kSys[i]]);
        for (uint8_t i = 0; i < 3; i++)
            _copy(out.then[i], sizeof(out.then[i]), doc["danach"][kThen[i]]);
        return true;
    }

   private:
    // One line, without control characters.
    static void _copy(char* out, size_t cap, JsonVariantConst v) {
        meetCopy(out, cap, v | "");
        for (char* p = out; *p; p++)
            if ((uint8_t)*p < 0x20 || *p == 0x7F) *p = ' ';
    }
};

}  // namespace display
