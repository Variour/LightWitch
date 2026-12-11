#pragma once
#include <stdint.h>
#include <string.h>

namespace display {

// Settings a client on the USB link shows on the hub's screen (owner,
// 2026-12-10: the console's settings for its rounds, changed at the hub).
// The client names each setting, its type and its value (`hub settings`,
// `hub setting`, docs/usb-link.md); the hub draws them without knowing what
// they mean and reports a change as `hub setting` back. The client stays
// the owner: a value picked at the hub shows as waiting until the client
// sends it back, and falls back to the client's value after kWaitMs.
struct HubSetting {
    enum class Type : uint8_t { Switch, Number, Choice };
    static constexpr uint8_t kKey = 24, kLabel = 32, kUnit = 8, kHelp = 192;
    static constexpr uint8_t kOptions = 16, kOption = 16;
    char key[kKey];
    char label[kLabel];
    char unit[kUnit];  // after a number ("s", "min"), may be empty
    // What the setting does, in a sentence or two (owner, 2026-12-11); a tap
    // on the label shows it. May be empty.
    char help[kHelp];
    // Shown on the first page beside the session too (owner, 2026-12-11:
    // anonymity, turning there); the hub shows the first kPinned of them.
    bool pin;
    char options[kOptions][kOption];
    Type type;
    uint8_t optCount;
    int16_t value;  // as the client sent it: 0/1, the number, the option's index
    int16_t min, max, step;
    bool waiting;    // picked at the hub, the client has not answered yet
    int16_t picked;  // waiting: the value picked
    uint32_t pickedAt;
};

struct HubSettings {
    static constexpr uint8_t kMax = 16;
    static constexpr uint8_t kTitle = 32;
    static constexpr uint8_t kPinned = 2;
    static constexpr uint32_t kWaitMs = 3000;
    // A list is shown: the client sent `hub settings` with a title.
    bool on = false;
    char title[kTitle] = {};
    uint8_t count = 0;
    // Counts up when the list or one of its settings changes shape (not with
    // a value), so a change picked on an older list goes nowhere.
    uint16_t gen = 0;
    HubSetting item[kMax] = {};

    // The value the screen shows.
    int16_t shown(uint8_t i) const { return item[i].waiting ? item[i].picked : item[i].value; }

    void clear() {
        on = false;
        title[0] = 0;
        count = 0;
        gen++;
    }

    int16_t indexOf(const char* key) const {
        for (uint8_t i = 0; i < count; i++)
            if (strcmp(item[i].key, key) == 0) return i;
        return -1;
    }

    // v within the setting's range.
    static int16_t clamp(const HubSetting& s, int32_t v) {
        int32_t lo = 0, hi = 1;
        if (s.type == HubSetting::Type::Number) {
            lo = s.min;
            hi = s.max;
        } else if (s.type == HubSetting::Type::Choice) {
            hi = s.optCount ? s.optCount - 1 : 0;
        }
        return (int16_t)(v < lo ? lo : v > hi ? hi : v);
    }

    // The value of the next or previous step from what the screen shows
    // (dir +1 or -1; a switch flips).
    int16_t stepped(uint8_t i, int8_t dir) const {
        const HubSetting& s = item[i];
        int16_t now = shown(i);
        if (s.type == HubSetting::Type::Switch) return now ? 0 : 1;
        int32_t step = s.type == HubSetting::Type::Number && s.step > 0 ? s.step : 1;
        return clamp(s, (int32_t)now + dir * step);
    }

    // A value picked at the hub; false when it changes nothing.
    bool pick(uint8_t i, int16_t v, uint32_t now) {
        if (i >= count) return false;
        HubSetting& s = item[i];
        v = clamp(s, v);
        if (v == shown(i)) return false;
        s.waiting = v != s.value;
        s.picked = v;
        s.pickedAt = now;
        return true;
    }

    // The client sent the value: it shows from now on.
    void confirm(uint8_t i, int16_t v) {
        item[i].value = clamp(item[i], v);
        item[i].waiting = false;
    }

    // Picks the client did not answer go back to its value.
    bool expire(uint32_t now) {
        bool any = false;
        for (uint8_t i = 0; i < count; i++)
            if (item[i].waiting && now - item[i].pickedAt >= kWaitMs) {
                item[i].waiting = false;
                any = true;
            }
        return any;
    }
};

}  // namespace display
