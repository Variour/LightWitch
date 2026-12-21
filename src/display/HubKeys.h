#pragma once
// The hub keyboard's keys (HubUi::_drawKeyboard): three rows of ten that
// type, on up to three layers. Plain C++, so the host tests in test/host run
// it.
#include <stdint.h>

namespace display {

// The letters QWERTZ with Ü Ö Ä (key 20 is Shift there), digits with the
// signs a name may have, and for a WiFi name or password (LightWitch #585)
// all signs. The letters, the digits, the signs, space and "-" of the bottom
// row together type every printable ASCII character.
enum class KeyLayer : uint8_t { Letters, Digits, Signs };
static constexpr uint8_t kKeysTyping = 30;

// The text of key code (row * 10 + column), "" for one without.
inline const char* hubKeyText(KeyLayer layer, bool shift, uint8_t code) {
    static const char* const kLow[kKeysTyping] = {"q", "w", "e", "r", "t", "z", "u", "i", "o", "p",
                                                  "a", "s", "d", "f", "g", "h", "j", "k", "l", "ü",
                                                  "",  "y", "x", "c", "v", "b", "n", "m", "ö", "ä"};
    static const char* const kUp[kKeysTyping] = {"Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P",
                                                 "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ü",
                                                 "",  "Y", "X", "C", "V", "B", "N", "M", "Ö", "Ä"};
    static const char* const kNum[kKeysTyping] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
                                                  "ß", ".", "_", "(", ")", "&", "+", "!", ",", "#",
                                                  "'", "=", "%", "$", "~", ";", "@", "[", "]", "^"};
    static const char* const kSign[kKeysTyping] = {
        "\"", "*", "/", "\\", "|", "<", ">", "{", "}", "`", ":", "?", "!", "#", "$",
        "%",  "&", "+", "=",  "@", "_", ".", ",", ";", "'", "(", ")", "[", "]", "~"};
    if (code >= kKeysTyping) return "";
    switch (layer) {
        case KeyLayer::Digits:
            return kNum[code];
        case KeyLayer::Signs:
            return kSign[code];
        default:
            return shift ? kUp[code] : kLow[code];
    }
}

}  // namespace display
