#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <esp_heap_caps.h>

#include "../game/Link.h"
#include "../logging/Logger.h"
#include "HubName.h"
#include "HubStartCard.h"
#include "PsramJson.h"

namespace display {

// The hub's look and figures from the SD card (owner, 2026-12-08): the
// firmware brings a neutral look, the card brings colours, symbols and the
// figures (colour and pictogram per number). See docs/hub.md, "Look and
// figures from the SD card".
//
//   /stil/stil.json          colours of the screen and the keys, hub names (hub-stil/1)
//   /stil/logo.bin           logo for the header (owner, 2026-12-19: back in its corner)
//   /stil/symbole.bin        the design's Ja, Nein, Richtig, Falsch (owner, 2026-12-19)
//   /figuren/figuren.json    colour, ink and LED look per figure (buzzer-figuren-sd/1)
//   /figuren/icons-<d>.bin   the figures' pictograms at diameter d
//
// Read with them: /schnellstart/schnellstart.json (HubStartCard.h, #582).
class HubLook {
   public:
    using FsFn = fs::FS* (*)();
    static constexpr uint16_t kMaxFigures = 200;
    static constexpr uint8_t kMaxSizes = 4;
    static constexpr uint8_t kMaxNames = 64;
    static constexpr uint8_t kMaxLogoColours = 15;
    static constexpr uint16_t kLogoMaxW[2] = {280, 60};
    static constexpr uint16_t kLogoMaxH[2] = {120, 30};
    // The keys in stil.json "tasten": up, right, down, left, enter.
    static constexpr uint8_t kKeyCount = 5;
    using KeyRgb = uint8_t[3];

    // The screen's colours, in the order of kColourKeys.
    enum Colour : uint8_t {
        Bg,
        Panel,
        Line,
        Line2,
        Text,
        Text2,
        Muted,
        Grey,
        Accent,
        Ink,
        Right,
        Wrong,
        RightHi,
        // The hub's header and its three zones (owner, 2026-12-19); without
        // them HubUi takes Tinte, Hintergrund, Linie and Fläche.
        Head,
        ZoneDevices,
        ZoneNow,
        ZoneFlow,
        kColourCount
    };

    struct Figure {
        bool set;
        uint16_t colour;  // the disc
        uint16_t ink;     // number and pictogram on the disc
        char name[24];
        bool hasLook;         // the card gives its LED look
        game::QuizLook look;  // colours and pattern on the devices (game::Link::parseLook)
    };
    struct Logo {
        uint16_t w, h;
        const uint8_t* px;  // per pixel: colour index << 4 | coverage 0-15
    };
    // The design's symbols in the order of /stil/symbole.bin. Operating
    // icons (arrows, gear, the check of a chosen option) stay in the firmware.
    enum class Symbol : uint8_t { Ja, Nein, Richtig, Falsch, kCount };
    static constexpr uint8_t kSymbolCount = (uint8_t)Symbol::kCount;
    static constexpr uint8_t kMaxSymbolSizes = 4;

    void begin(FsFn fs) { _fs = fs; }

    // Every loop: reads the card again when it comes back, not while a round
    // is open (busy). The look stays while the card is away (on the S3 hub
    // while the laptop has the drive).
    void tick(bool busy) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        bool present = fs != nullptr;
        if (present == _present || busy) return;
        _present = present;
        if (!present) return;
        _clear();
        _loadStyle(*fs);
        _loadLogo(*fs);
        _loadSymbols(*fs);
        _loadFigures(*fs);
        _loadStart(*fs);
        Logger::i(
            "[look] %u colours, key colours %s, %u names, %u logos, %u symbol sizes, %u figures, "
            "%u icon sizes",
            _colourCount(), _keyLedSet ? "yes" : "no", _nameCount, _logoCount, _symbolSizeCount,
            _figureCount, _sizeCount);
        _gen++;
    }

    // Changes whenever the look changes.
    uint16_t generation() const { return _gen; }

    // The card's value for colour i; false: the firmware's own.
    bool colour(uint8_t i, uint16_t& out) const {
        if (i >= kColourCount || !(_colourSet & (1u << i))) return false;
        out = _colours[i];
        return true;
    }

    // The keys' LED colours on the devices (stil.json "tasten" "led"), up,
    // right, down, left, enter; nullptr unless the card gives all five.
    const KeyRgb* keyLed() const { return _keyLedSet ? _keyLed : nullptr; }

    // The card's screen colour of key i (stil.json "tasten" "anzeige", same
    // order); false: the firmware's own.
    bool keyColour(uint8_t i, uint16_t& out) const {
        if (i >= kKeyCount || !(_keyScreenSet & (1u << i))) return false;
        out = _keyScreen[i];
        return true;
    }

    // What the card says for the Schnellstart, empty without its file.
    const StartCard& start() const { return _start; }

    // The hub names of the card (stil.json "namen"), valid ones only;
    // nameCount() 0 = the card has none.
    const char* const* names() const { return _namePtrs; }
    uint8_t nameCount() const { return _nameCount; }

    // Figure nr (1 = first), nullptr when the card has none.
    const Figure* figure(uint16_t nr) const {
        if (!nr || nr > _figureCount || !_figures || !_figures[nr - 1].set) return nullptr;
        return &_figures[nr - 1];
    }

    // The highest figure number on the card, 0 = none.
    uint16_t figureCount() const { return _figureCount; }

    // The pictogram of figure nr at diameter d (one byte per pixel,
    // coverage 0-15), nullptr when there is none at that size.
    const uint8_t* icon(uint16_t nr, uint8_t d) const {
        for (uint8_t s = 0; s < _sizeCount; s++) {
            const Size& z = _sizes[s];
            if (z.d != d || !nr || nr > z.count || !z.px) continue;
            if (!(z.has[(nr - 1) / 8] & (1u << ((nr - 1) % 8)))) return nullptr;
            return z.px + (size_t)(nr - 1) * d * d;
        }
        return nullptr;
    }

    // 0: the large logo (shown nowhere), 1: the header's; nullptr when the
    // card has none.
    const Logo* logo(uint8_t i) const { return i < _logoCount ? &_logos[i] : nullptr; }
    // Colour index 1-15 of the logo file.
    uint16_t logoColour(uint8_t index) const {
        return index >= 1 && index <= _logoColourCount ? _logoColours[index - 1] : 0;
    }

    // The design's symbol s at size d (one byte per pixel, coverage 0-15),
    // nullptr when the card has none at that size.
    const uint8_t* symbol(Symbol s, uint8_t d) const {
        if (s >= Symbol::kCount) return nullptr;
        for (uint8_t i = 0; i < _symbolSizeCount; i++)
            if (_symbolSizes[i] == d) return _symbolPx[i] + (size_t)s * d * d;
        return nullptr;
    }

   private:
    static constexpr const char* kColourKeys[kColourCount] = {
        "hintergrund", "flaeche", "linie",   "linie2", "text",    "text2",
        "gedaempft",   "grau",    "akzent",  "tinte",  "richtig", "falsch",
        "richtig2",    "kopf",    "geraete", "jetzt",  "ablauf"};
    static constexpr const char* kKeyKeys[kKeyCount] = {"hoch", "rechts", "runter", "links",
                                                        "mitte"};

    struct Size {
        uint8_t d;
        uint16_t count;
        uint8_t* px;
        uint8_t has[(kMaxFigures + 7) / 8];
    };

    FsFn _fs = nullptr;
    bool _present = false;
    StartCard _start;
    uint16_t _gen = 0;
    uint16_t _colours[kColourCount] = {};
    uint16_t _colourSet = 0;
    uint8_t _keyLed[kKeyCount][3] = {};
    bool _keyLedSet = false;
    uint16_t _keyScreen[kKeyCount] = {};
    uint8_t _keyScreenSet = 0;
    char _names[kMaxNames][hubname::kMax + 1] = {};
    const char* _namePtrs[kMaxNames] = {};
    uint8_t _nameCount = 0;
    Logo _logos[2] = {};
    uint8_t _logoCount = 0;
    uint16_t _logoColours[kMaxLogoColours] = {};
    uint8_t _logoColourCount = 0;
    uint8_t* _symbolBuf = nullptr;
    uint8_t _symbolSizes[kMaxSymbolSizes] = {};
    const uint8_t* _symbolPx[kMaxSymbolSizes] = {};
    uint8_t _symbolSizeCount = 0;
    Figure* _figures = nullptr;
    uint16_t _figureCount = 0;
    Size _sizes[kMaxSizes] = {};
    uint8_t _sizeCount = 0;

    static void* _big(size_t n) {
        void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
    }

    static uint16_t _rgb565(uint8_t r, uint8_t g, uint8_t b) {
        return (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
    }

    // "#rrggbb"; false for anything else.
    static bool _hex(const char* s, uint16_t& out) {
        uint8_t rgb[3];
        if (!_hexRgb(s, rgb)) return false;
        out = _rgb565(rgb[0], rgb[1], rgb[2]);
        return true;
    }
    static bool _hexRgb(const char* s, uint8_t* rgb) {
        if (!s || s[0] != '#' || strlen(s) != 7) return false;
        char* end = nullptr;
        unsigned long v = strtoul(s + 1, &end, 16);
        if (!end || *end) return false;
        rgb[0] = (uint8_t)(v >> 16);
        rgb[1] = (uint8_t)(v >> 8);
        rgb[2] = (uint8_t)v;
        return true;
    }

    uint8_t _colourCount() const {
        uint8_t n = 0;
        for (uint8_t i = 0; i < kColourCount; i++) n += (_colourSet >> i) & 1;
        return n;
    }

    void _clear() {
        _colourSet = 0;
        _keyLedSet = false;
        _keyScreenSet = 0;
        _nameCount = 0;
        for (uint8_t i = 0; i < _logoCount; i++) heap_caps_free((void*)_logos[i].px);
        _logoCount = 0;
        _logoColourCount = 0;
        heap_caps_free(_symbolBuf);
        _symbolBuf = nullptr;
        _symbolSizeCount = 0;
        heap_caps_free(_figures);
        _figures = nullptr;
        _figureCount = 0;
        for (uint8_t s = 0; s < _sizeCount; s++) heap_caps_free(_sizes[s].px);
        _sizeCount = 0;
        _start = StartCard{};
    }

    void _loadStart(fs::FS& fs) {
        size_t size = 0;
        uint8_t* buf = _readAll(fs, StartCard::kPath, size, StartCard::kMaxBytes);
        if (!buf) return;
        PsramAllocator alloc;
        if (!StartCard::parse((const char*)buf, size, _start, &alloc))
            Logger::w("[look] %s: no %s", StartCard::kPath, StartCard::kFormat);
        heap_caps_free(buf);
    }

    // A whole small file into a PSRAM buffer; nullptr when missing or too big.
    static uint8_t* _readAll(fs::FS& fs, const char* path, size_t& size, size_t max) {
        if (!fs.exists(path)) return nullptr;
        File f = fs.open(path, FILE_READ);
        if (!f) return nullptr;
        size = f.size();
        if (size == 0 || size > max) {
            Logger::w("[look] %s: %u bytes", path, (unsigned)size);
            f.close();
            return nullptr;
        }
        uint8_t* buf = (uint8_t*)_big(size);
        size_t got = buf ? f.read(buf, size) : 0;
        f.close();
        if (got != size) {
            heap_caps_free(buf);
            return nullptr;
        }
        return buf;
    }

    void _loadStyle(fs::FS& fs) {
        size_t size = 0;
        uint8_t* buf = _readAll(fs, "/stil/stil.json", size, 8192);
        if (!buf) return;
        PsramAllocator alloc;
        JsonDocument doc(&alloc);
        DeserializationError err = deserializeJson(doc, (const char*)buf, size);
        heap_caps_free(buf);
        if (err || strcmp(doc["format"] | "", "hub-stil/1") != 0) {
            Logger::w("[look] /stil/stil.json: %s", err ? err.c_str() : "no hub-stil/1");
            return;
        }
        JsonObjectConst c = doc["farben"];
        for (uint8_t i = 0; i < kColourCount; i++)
            if (_hex(c[kColourKeys[i]] | "", _colours[i])) _colourSet |= 1u << i;
        JsonObjectConst led = doc["tasten"]["led"];
        JsonObjectConst screen = doc["tasten"]["anzeige"];
        uint8_t ledSet = 0;
        for (uint8_t i = 0; i < kKeyCount; i++) {
            if (_hexRgb(led[kKeyKeys[i]] | "", _keyLed[i])) ledSet |= 1u << i;
            if (_hex(screen[kKeyKeys[i]] | "", _keyScreen[i])) _keyScreenSet |= 1u << i;
        }
        _keyLedSet = ledSet == (1u << kKeyCount) - 1;
        if (ledSet && !_keyLedSet)
            Logger::w("[look] /stil/stil.json: tasten.led needs all five keys");
        for (JsonVariantConst v : doc["namen"].as<JsonArrayConst>()) {
            const char* n = v | "";
            if (_nameCount >= kMaxNames || !hubname::valid(n)) continue;
            strlcpy(_names[_nameCount], n, sizeof(_names[0]));
            _namePtrs[_nameCount] = _names[_nameCount];
            _nameCount++;
        }
    }

    // "LWLG", version 1, colour count, image count, 0; the colours as RGB;
    // per image u16 width, u16 height and one byte per pixel.
    void _loadLogo(fs::FS& fs) {
        size_t size = 0;
        uint8_t* buf = _readAll(fs, "/stil/logo.bin", size, 128 * 1024);
        if (!buf) return;
        const uint8_t* p = buf;
        const uint8_t* end = buf + size;
        if (size < 8 || memcmp(p, "LWLG", 4) != 0 || p[4] != 1 || p[5] > kMaxLogoColours ||
            p[6] < 1 || p[6] > 2) {
            Logger::w("[look] /stil/logo.bin: no LWLG version 1");
            heap_caps_free(buf);
            return;
        }
        uint8_t colours = p[5], images = p[6];
        p += 8;
        if (end - p < colours * 3) images = 0;
        for (uint8_t i = 0; i < colours && images; i++, p += 3)
            _logoColours[i] = _rgb565(p[0], p[1], p[2]);
        _logoColourCount = images ? colours : 0;
        for (uint8_t i = 0; i < images; i++) {
            if (end - p < 4) break;
            uint16_t w = (uint16_t)(p[0] | p[1] << 8), h = (uint16_t)(p[2] | p[3] << 8);
            p += 4;
            size_t n = (size_t)w * h;
            if (!w || !h || w > kLogoMaxW[i] || h > kLogoMaxH[i] || (size_t)(end - p) < n) break;
            uint8_t* px = (uint8_t*)_big(n);
            if (!px) break;
            memcpy(px, p, n);
            p += n;
            _logos[_logoCount++] = {w, h, px};
        }
        heap_caps_free(buf);
    }

    // "BZSY", version 1, size count n, 0; then per size its diameter d and
    // d*d bytes for each symbol in the order of Symbol.
    void _loadSymbols(fs::FS& fs) {
        size_t size = 0;
        uint8_t* buf = _readAll(fs, "/stil/symbole.bin", size, 64 * 1024);
        if (!buf) return;
        if (size < 8 || memcmp(buf, "BZSY", 4) != 0 || buf[4] != 1) {
            Logger::w("[look] /stil/symbole.bin: no BZSY version 1");
            heap_caps_free(buf);
            return;
        }
        size_t at = 8;
        for (uint8_t i = 0; i < buf[5] && _symbolSizeCount < kMaxSymbolSizes; i++) {
            if (at >= size) break;
            uint8_t d = buf[at++];
            size_t n = (size_t)d * d * kSymbolCount;
            if (d < 8 || d > 64 || size - at < n) break;
            _symbolSizes[_symbolSizeCount] = d;
            _symbolPx[_symbolSizeCount++] = buf + at;
            at += n;
        }
        if (_symbolSizeCount)
            _symbolBuf = buf;
        else
            heap_caps_free(buf);
    }

    // The pictograms are read once the document is gone.
    void _loadFigures(fs::FS& fs) {
        uint8_t sizes[kMaxSizes];
        uint8_t n = _readFigures(fs, sizes);
        for (uint8_t i = 0; i < n; i++) _loadIcons(fs, sizes[i]);
    }

    // figuren.json; the pictogram sizes it names into `sizes`, their count.
    uint8_t _readFigures(fs::FS& fs, uint8_t (&sizes)[kMaxSizes]) {
        size_t size = 0;
        uint8_t* buf = _readAll(fs, "/figuren/figuren.json", size, 64 * 1024);
        if (!buf) return 0;
        PsramAllocator alloc;
        JsonDocument doc(&alloc);
        DeserializationError err = deserializeJson(doc, (const char*)buf, size);
        heap_caps_free(buf);
        if (err || strcmp(doc["format"] | "", "buzzer-figuren-sd/1") != 0) {
            Logger::w("[look] /figuren/figuren.json: %s",
                      err ? err.c_str() : "no buzzer-figuren-sd/1");
            return 0;
        }
        _figures = (Figure*)_big(sizeof(Figure) * kMaxFigures);
        if (!_figures) return 0;
        memset(_figures, 0, sizeof(Figure) * kMaxFigures);
        for (JsonObjectConst f : doc["figuren"].as<JsonArrayConst>()) {
            int nr = f["nr"] | 0;
            if (nr < 1 || nr > kMaxFigures) continue;
            Figure& x = _figures[nr - 1];
            if (!_hex(f["farbe"] | "", x.colour)) continue;
            if (!_hex(f["tinte"] | "", x.ink)) x.ink = 0xFFFF;
            const char* name = f["name"] | "";
            strlcpy(x.name, name, sizeof(x.name));
            if (!f["look"].isNull() && !(x.hasLook = game::Link::parseLook(f["look"], x.look)))
                Logger::w("[look] figure %d: look not read", nr);
            x.set = true;
            if (nr > _figureCount) _figureCount = (uint16_t)nr;
        }
        uint8_t n = 0;
        for (JsonVariantConst g : doc["groessen"].as<JsonArrayConst>()) {
            int d = g | 0;
            if (d >= 8 && d <= 64 && n < kMaxSizes) sizes[n++] = (uint8_t)d;
        }
        return n;
    }

    // "BZFI", version 1, d, u16 count; then d*d bytes per figure 1..count.
    void _loadIcons(fs::FS& fs, uint8_t d) {
        char path[32];
        snprintf(path, sizeof(path), "/figuren/icons-%u.bin", d);
        size_t size = 0;
        uint8_t* buf = _readAll(fs, path, size, 8 + (size_t)kMaxFigures * 64 * 64);
        if (!buf) return;
        uint16_t count = size >= 8 ? (uint16_t)(buf[6] | buf[7] << 8) : 0;
        size_t block = (size_t)d * d;
        if (size < 8 || memcmp(buf, "BZFI", 4) != 0 || buf[4] != 1 || buf[5] != d ||
            count > kMaxFigures || size < 8 + block * count) {
            Logger::w("[look] %s: no BZFI version 1 at %u px", path, d);
            heap_caps_free(buf);
            return;
        }
        Size& z = _sizes[_sizeCount];
        memset(&z, 0, sizeof(z));
        z.d = d;
        z.count = count;
        // The pictograms stay in the read buffer, behind the 8-byte head.
        memmove(buf, buf + 8, block * count);
        z.px = buf;
        for (uint16_t k = 0; k < count; k++) {
            const uint8_t* b = z.px + k * block;
            for (size_t i = 0; i < block; i++)
                if (b[i]) {
                    z.has[k / 8] |= (uint8_t)(1u << (k % 8));
                    break;
                }
        }
        _sizeCount++;
    }
};

}  // namespace display
