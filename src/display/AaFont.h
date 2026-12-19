#pragma once
#include <stddef.h>
#include <stdint.h>

// At -O2 like HubUi.h: blending runs per pixel.
#pragma GCC push_options
#pragma GCC optimize("O2")

namespace display {

// Anti-aliased bitmap fonts for the hub display (fonts/HubFonts.h, made by
// scripts/hub_fonts.py): 4 bits of coverage per pixel, two pixels per byte,
// row by row, every glyph starting on a byte.
struct AaGlyph {
    uint32_t offset;  // into bits
    uint8_t w, h;
    int8_t left;  // from the pen position to the bitmap's left edge
    int8_t top;   // from the baseline up to the bitmap's top row
    uint8_t advance;
};

struct AaFont {
    const uint8_t* bits;
    const AaGlyph* glyphs;
    const uint16_t* codes;  // ascending, one per glyph
    uint16_t count;
    uint8_t ascent, descent;
};

// Draws UTF-8 text into an RGB565 frame in the panel's byte order (big-endian,
// HubBoard), blending each glyph's coverage into what is there; colours come
// in native order. Plain C++ so the hub pages render on the host as well.
class AaText {
   public:
    void begin(uint16_t* frame, int16_t w, int16_t h) {
        _px = frame;
        _w = w;
        _h = h;
        setView(0, 0, 0, 0, w, h);
    }

    // Text moves by (ox, oy) and stays inside [x0, x1) x [y0, y1) of the
    // frame (the hub's zones).
    void setView(int16_t ox, int16_t oy, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
        _ox = ox;
        _oy = oy;
        _x0 = x0 < 0 ? 0 : x0;
        _y0 = y0 < 0 ? 0 : y0;
        _x1 = x1 > _w ? _w : x1;
        _y1 = y1 > _h ? _h : y1;
    }

    // Pen at x, baseline y; tracking adds px between letters. Returns the advance.
    int16_t draw(const AaFont& f, int16_t x, int16_t y, const char* s, uint16_t color,
                 int8_t tracking = 0) {
        int16_t x0 = x;
        uint32_t cp;
        bool first = true;
        while ((cp = _next(s)) != 0) {
            const AaGlyph* g = _find(f, cp);
            if (!g) continue;
            if (!first) x += tracking;
            first = false;
            _glyph(f, *g, x, y, color);
            x += g->advance;
        }
        return x - x0;
    }

    static int16_t width(const AaFont& f, const char* s, int8_t tracking = 0) {
        int16_t w = 0;
        uint32_t cp;
        bool first = true;
        while ((cp = _next(s)) != 0) {
            const AaGlyph* g = _find(f, cp);
            if (!g) continue;
            if (!first) w += tracking;
            first = false;
            w += g->advance;
        }
        return w;
    }

    // Height of a capital letter: the top of 'H'.
    static int16_t capHeight(const AaFont& f) {
        const AaGlyph* g = _find(f, 'H');
        if (!g) g = _find(f, '0');
        return g ? g->top : f.ascent;
    }

    static uint16_t blend(uint16_t dst, uint16_t src, uint8_t a) {  // a 0-15
        if (a >= 15) return src;
        if (a == 0) return dst;
        uint32_t r = ((src >> 11) * a + (dst >> 11) * (15 - a)) / 15;
        uint32_t g = (((src >> 5) & 0x3F) * a + ((dst >> 5) & 0x3F) * (15 - a)) / 15;
        uint32_t b = ((src & 0x1F) * a + (dst & 0x1F) * (15 - a)) / 15;
        return (uint16_t)((r << 11) | (g << 5) | b);
    }

   private:
    uint16_t* _px = nullptr;

    static uint16_t _swap(uint16_t c) { return (uint16_t)((c << 8) | (c >> 8)); }
    int16_t _w = 0, _h = 0;
    int16_t _ox = 0, _oy = 0, _x0 = 0, _y0 = 0, _x1 = 0, _y1 = 0;

    static uint32_t _next(const char*& s) {
        const uint8_t* p = (const uint8_t*)s;
        if (!*p) return 0;
        uint32_t cp;
        uint8_t n;
        if (p[0] < 0x80) {
            cp = p[0];
            n = 1;
        } else if ((p[0] & 0xE0) == 0xC0 && p[1]) {
            cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu);
            n = 2;
        } else if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) {
            cp = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
            n = 3;
        } else {
            cp = '?';
            n = 1;
        }
        s += n;
        return cp;
    }

    static const AaGlyph* _find(const AaFont& f, uint32_t cp) {
        int lo = 0, hi = (int)f.count - 1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            if (f.codes[mid] == cp) return &f.glyphs[mid];
            if (f.codes[mid] < cp)
                lo = mid + 1;
            else
                hi = mid - 1;
        }
        return nullptr;
    }

    void _glyph(const AaFont& f, const AaGlyph& g, int16_t x, int16_t y, uint16_t color) {
        const uint8_t* b = f.bits + g.offset;
        int16_t gx = x + g.left + _ox, gy = y - g.top + _oy;
        if (gy >= _y1 || gy + g.h <= _y0 || gx >= _x1 || gx + g.w <= _x0) return;
        uint32_t i = 0;
        for (uint8_t r = 0; r < g.h; r++) {
            int16_t py = gy + r;
            for (uint8_t c = 0; c < g.w; c++, i++) {
                uint8_t a = (i & 1) ? (b[i >> 1] >> 4) : (b[i >> 1] & 0x0F);
                if (!a) continue;
                int16_t px = gx + c;
                if (px < _x0 || py < _y0 || px >= _x1 || py >= _y1) continue;
                uint16_t& d = _px[(size_t)py * _w + px];
                d = _swap(blend(_swap(d), color, a));
            }
        }
    }
};

}  // namespace display

#pragma GCC pop_options
