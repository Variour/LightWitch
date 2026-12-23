#pragma once
// Which part is older, the hub or the program on its cable: from the `link
// hello` of the program, said only where something does not fit
// (docs/usb-link.md, "Which part is older").
#include <ArduinoJson.h>
#include <string.h>

#include "GameTypes.h"

namespace game {

// What the hub's own keys put into a program's session: a program that lists
// its words has to know these.
static constexpr const char* kHubNeeds[] = {"pause", "share"};

inline bool linkHasWord(JsonArrayConst words, const char* word) {
    for (JsonVariantConst w : words)
        if (w.is<const char*>() && strcmp(w.as<const char*>(), word) == 0) return true;
    return false;
}

// `needs` and `caps` as the program's hello names them, both optional; own:
// the caps of the hub's reply. The hub's age first: the program stops on it.
inline LinkFit linkFit(JsonVariantConst needs, JsonVariantConst caps, JsonArrayConst own) {
    for (JsonVariantConst w : needs.as<JsonArrayConst>())
        if (w.is<const char*>() && !linkHasWord(own, w.as<const char*>())) return LinkFit::HubOld;
    if (!caps.is<JsonArrayConst>()) return LinkFit::Ok;
    for (const char* w : kHubNeeds)
        if (!linkHasWord(caps.as<JsonArrayConst>(), w)) return LinkFit::ProgramOld;
    return LinkFit::Ok;
}

}  // namespace game
