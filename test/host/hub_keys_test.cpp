// Host test of the hub keyboard (src/display/HubKeys.h, LightWitch #585): the
// layers together type every character a WiFi password can hold, the umlauts
// of a network name, and the fonts draw each of them.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "display/HubKeys.h"
#include "display/fonts/HubFonts.h"

using namespace display;
using namespace display::fonts;

namespace {

bool typed(const char* c) {
    if (!strcmp(c, " ") || !strcmp(c, "-")) return true;  // the bottom row
    for (KeyLayer l : {KeyLayer::Letters, KeyLayer::Digits, KeyLayer::Signs})
        for (bool shift : {false, true})
            for (uint8_t k = 0; k < kKeysTyping; k++)
                if (!strcmp(hubKeyText(l, shift, k), c)) return true;
    return false;
}

bool drawn(const AaFont& f, uint16_t code) {
    return std::binary_search(f.codes, f.codes + f.count, code);
}

}  // namespace

int main() {
    // WPA2: printable ASCII, 0x20 to 0x7E.
    for (char c = 0x20; c < 0x7F; c++) {
        const char s[2] = {c, 0};
        if (!typed(s)) printf("no key types '%s'\n", s);
        assert(typed(s));
        assert(drawn(kFontHead, (uint8_t)c));   // the key and the field
        assert(drawn(kFontSmall, (uint8_t)c));  // a long name
    }
    for (const char* c : {"ä", "ö", "ü", "Ä", "Ö", "Ü", "ß"}) assert(typed(c));
    // One key without text, Shift; no key past the last.
    assert(!hubKeyText(KeyLayer::Letters, false, 20)[0]);
    assert(!hubKeyText(KeyLayer::Signs, false, kKeysTyping)[0]);
    for (KeyLayer l : {KeyLayer::Digits, KeyLayer::Signs})
        for (uint8_t k = 0; k < kKeysTyping; k++) assert(hubKeyText(l, false, k)[0]);
    printf("hub_keys_test: ok\n");
    return 0;
}
