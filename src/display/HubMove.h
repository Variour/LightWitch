#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace display {

// Buzzer eines anderen Hubs (docs/hub.md, #586): the buzzers whose hub is
// gone and that look for a new one, for the sheet and its words. main.cpp
// fills it from core::move::Hub. Plain C++, tested on the host
// (hub_move_test.cpp).
struct HubMoveDev {
    enum class State : uint8_t { Asks, Taking, Done, Failed };
    uint8_t mac[6];
    State state;
    uint16_t nr;    // number in the device name ("buzzer-12-koi": 12), 0 = none
    char name[17];  // "Koi"
};

struct HubMoveView {
    static constexpr uint8_t kMax = 32;  // core::move::kMax
    uint8_t count = 0;
    HubMoveDev dev[kMax] = {};

    void clear() { count = 0; }
    // By number, those without one after them; the order stays while their
    // states change.
    void add(const HubMoveDev& d) {
        if (count >= kMax) return;
        uint8_t at = count;
        while (at && _before(d, dev[at - 1])) {
            dev[at] = dev[at - 1];
            at--;
        }
        dev[at] = d;
        count++;
    }
    uint8_t in(HubMoveDev::State s) const {
        uint8_t n = 0;
        for (uint8_t i = 0; i < count; i++)
            if (dev[i].state == s) n++;
        return n;
    }
    // A tap takes these: they ask, or did not answer the last time.
    uint8_t open() const { return in(HubMoveDev::State::Asks) + in(HubMoveDev::State::Failed); }

   private:
    static bool _before(const HubMoveDev& a, const HubMoveDev& b) {
        if (a.nr != b.nr) return a.nr && (!b.nr || a.nr < b.nr);
        return memcmp(a.mac, b.mac, sizeof(a.mac)) < 0;
    }
};

namespace hubmove {

static constexpr const char* kTitle = "Buzzer eines anderen Hubs";
// What to do at the buzzer, in order.
static constexpr uint8_t kSteps = 3;
static constexpr const char* kStep[kSteps] = {
    "Der alte Hub ist aus oder weit weg.",
    "Am Buzzer Großen Knopf und Mitte zusammen halten, bis die Säule nach 5 Sekunden voll ist.",
    "Eine halbe Minute warten, dann erscheint er hier.",
};
// What else its lights say.
static constexpr const char* kElse =
    "Blinkt der Ring rot, ist der alte Hub noch in der Nähe. Bleibt die Säule dunkel, hat der "
    "Buzzer eine ältere Firmware: Dann braucht er seinen alten Hub oder ein Update am Kabel.";
static constexpr const char* kMore =
    "Weitere Buzzer: an jedem Großen Knopf und Mitte 5 Sekunden halten.";

inline const char* state(HubMoveDev::State s) {
    using S = HubMoveDev::State;
    return s == S::Taking   ? "wird aufgenommen …"
           : s == S::Done   ? "aufgenommen"
           : s == S::Failed ? "antwortet nicht"
                            : "sucht einen neuen Hub";
}

// "3 Buzzer suchen einen neuen Hub".
inline void asks(uint8_t n, char* out, size_t len) {
    if (n == 1)
        snprintf(out, len, "1 Buzzer sucht einen neuen Hub");
    else
        snprintf(out, len, "%u Buzzer suchen einen neuen Hub", n);
}

// The line over the list.
inline void headline(const HubMoveView& v, char* out, size_t len) {
    using S = HubMoveDev::State;
    const uint8_t asking = v.in(S::Asks), done = v.in(S::Done), failed = v.in(S::Failed);
    if (asking)
        asks(asking, out, len);
    else if (v.in(S::Taking))
        snprintf(out, len, "%u von %u aufgenommen", done, v.count);
    else if (failed)
        snprintf(out, len,
                 failed == 1 ? "%u aufgenommen, 1 antwortet nicht"
                             : "%u aufgenommen, %u antworten nicht",
                 done, failed);
    else
        snprintf(out, len, done == 1 ? "1 Buzzer ist aufgenommen" : "%u Buzzer sind aufgenommen",
                 done);
}

// The button under it. false: nothing to take, it closes the sheet.
inline bool button(const HubMoveView& v, char* out, size_t len) {
    const uint8_t n = v.open();
    if (!n) {
        snprintf(out, len, v.in(HubMoveDev::State::Taking) ? "Wird aufgenommen …" : "Fertig");
        return false;
    }
    if (!v.in(HubMoveDev::State::Asks))
        snprintf(out, len, "Noch einmal");
    else if (n == 1)
        snprintf(out, len, "Aufnehmen");
    else
        snprintf(out, len, "Alle %u aufnehmen", n);
    return true;
}

}  // namespace hubmove
}  // namespace display
