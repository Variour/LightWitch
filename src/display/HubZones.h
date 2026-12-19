#pragma once
#include <stdint.h>

namespace display {

// The three zones under the hub's header (owner, 2026-12-19, docs/hub.md
// "Zonen"): Geräte at the top, Jetzt in the middle, Ablauf at the bottom as
// a Zeitstrahl. One zone is groß, the other two stay schmal in their place;
// a tap on a schmal zone makes it groß. Host-testable: no Arduino.
enum class Zone : uint8_t { Devices, Now, Flow };  // Geräte, Jetzt, Ablauf
static constexpr uint8_t kZones = 3;

// A zone's rows on the screen.
struct ZoneBox {
    int16_t y, h;
};

// Hochformat (320 x 480): header 30 px, schmal Geräte 44, Jetzt 64, Ablauf
// 78, 2 px between the zones; the groß zone takes the rest (Jetzt 324,
// Geräte 304, Ablauf 338). Querformat (480 x 320): schmal Geräte 40, Jetzt
// 56, Ablauf 66 (Jetzt groß 180, Geräte 164, Ablauf 190).
struct ZoneLayout {
    static constexpr int16_t kTop = 30, kGap = 2;
    static constexpr int16_t kNarrow[kZones] = {44, 64, 78};
    static constexpr int16_t kNarrowQuer[kZones] = {40, 56, 66};

    // A schmal zone's height on a screen screenH high.
    static int16_t narrow(uint8_t z, int16_t screenH) {
        return screenH < 400 ? kNarrowQuer[z] : kNarrow[z];
    }

    // The boxes with `big` groß, top to bottom, on a screen screenH high.
    static void boxes(Zone big, int16_t screenH, ZoneBox out[kZones]) {
        int16_t rest = (int16_t)(screenH - kTop - (kZones - 1) * kGap);
        for (uint8_t z = 0; z < kZones; z++)
            if (z != (uint8_t)big) rest = (int16_t)(rest - narrow(z, screenH));
        int16_t y = kTop;
        for (uint8_t z = 0; z < kZones; z++) {
            out[z].y = y;
            out[z].h = z == (uint8_t)big ? rest : narrow(z, screenH);
            y = (int16_t)(y + out[z].h + kGap);
        }
    }

    // Between the boxes of `from` and `to` at t of 256 (0 = from, 256 = to).
    static void morph(Zone from, Zone to, uint16_t t, int16_t screenH, ZoneBox out[kZones]) {
        ZoneBox a[kZones], b[kZones];
        boxes(from, screenH, a);
        boxes(to, screenH, b);
        if (t > 256) t = 256;
        for (uint8_t z = 0; z < kZones; z++) {
            out[z].y = (int16_t)(a[z].y + ((int32_t)(b[z].y - a[z].y) * t) / 256);
            const int16_t end = (int16_t)(a[z].y + a[z].h +
                                          ((int32_t)(b[z].y + b[z].h - a[z].y - a[z].h) * t) / 256);
            out[z].h = (int16_t)(end - out[z].y);
        }
    }

    // Ease-out (cubic) over `total` ms: 0 at the start, 256 from `total` on.
    static uint16_t ease(uint32_t elapsed, uint32_t total) {
        if (!total || elapsed >= total) return 256;
        const uint32_t u = 256 - elapsed * 256 / total;  // 256 .. 1
        return (uint16_t)(256 - u * u * u / (256u * 256u));
    }
};

// A touch that moved sideways far enough (at least kSwipePx, and more
// sideways than up or down by half again): -1 to the next page (the
// finger went left), +1 to the one before, 0 a tap.
static constexpr int16_t kSwipePx = 30;
inline int8_t swipeStep(int16_t dx, int16_t dy) {
    const int16_t ax = dx < 0 ? (int16_t)-dx : dx, ay = dy < 0 ? (int16_t)-dy : dy;
    if (ax < kSwipePx || ax * 2 <= ay * 3) return 0;
    return dx < 0 ? 1 : -1;
}

// The same up or down (a sheet taller than the screen): +1 a page on (the
// finger went up), -1 a page back, 0 none.
inline int8_t swipeStepV(int16_t dx, int16_t dy) { return swipeStep(dy, dx); }

// The Zeitstrahl in a row of viewW px (owner, 2026-12-19): past rounds as
// small cards at the left, the Jetzt-Marke, then the steps that come. It
// shows from a shift in px: at first the Marke with up to kPastShown past
// rounds left of it (anchor); a swipe moves it by a page of viewW - 70 px,
// within 0 and the shift that shows the last step.
struct Timeline {
    static constexpr int16_t kLeft = 10, kRight = 12, kPageLess = 70, kInset = 8;
    static constexpr uint8_t kPastShown = 3;

    struct Sizes {
        int16_t pastW, pastStep;  // a past round's card and its pitch
        int16_t firstW, nextW;    // the next step's card, the others
        int16_t gap;              // between two steps
    };

    Sizes s{};
    uint8_t past = 0, next = 0;
    int16_t viewW = 0;
    // The round in Jetzt as a card on the Marke (owner, 2026-12-19), its
    // width; 0 = none, the Marke alone.
    int16_t nowW = 0;
    // Room for the + right of the Marke (Ablauf groß), 0 = none.
    int16_t plusW = 0;
    // A gap before step gapAt (Rückgängig where a card left, owner,
    // 2026-12-19), gapW wide; 0xFF = none.
    uint8_t gapAt = 0xFF;
    int16_t gapW = 0;

    // Where the Marke and each card sit before the shift.
    int16_t pastX(uint8_t i) const { return (int16_t)(kLeft + i * s.pastStep); }
    int16_t marker() const { return (int16_t)(kLeft + past * s.pastStep + 4 + nowW / 2); }
    int16_t nowX() const { return (int16_t)(marker() - nowW / 2); }
    // Right of the Marke, or of the card on it.
    int16_t after() const {
        return (int16_t)(marker() + (nowW ? nowW / 2 + s.gap + 4 : 14) + plusW);
    }
    // The + between the Marke (or its card) and the next step.
    int16_t plusX() const { return (int16_t)(after() - plusW / 2 - 2); }
    int16_t nextX(uint8_t j) const {
        int16_t x = after();
        for (uint8_t k = 0; k < j; k++) x = (int16_t)(x + nextWidth(k) + s.gap);
        if (gapAt <= j) x = (int16_t)(x + gapW + s.gap);
        return x;
    }
    // Where the gap starts.
    int16_t gapX() const {
        int16_t x = after();
        for (uint8_t k = 0; k < gapAt && k < next; k++) x = (int16_t)(x + nextWidth(k) + s.gap);
        return x;
    }
    int16_t nextWidth(uint8_t j) const { return j == 0 ? s.firstW : s.nextW; }
    int16_t end() const {
        int16_t e =
            next ? (int16_t)(nextX((uint8_t)(next - 1)) + nextWidth((uint8_t)(next - 1))) : after();
        if (gapAt != 0xFF && gapX() + gapW > e) e = (int16_t)(gapX() + gapW);
        return e;
    }

    int16_t pageW() const { return (int16_t)(viewW - kPageLess); }
    int16_t anchor() const {
        return past > kPastShown ? (int16_t)((past - kPastShown) * s.pastStep) : 0;
    }
    int16_t maxShift() const {
        const int16_t over = (int16_t)(end() - (viewW - kRight));
        const int16_t a = anchor();
        return over > a ? over : a;
    }
    int16_t clamp(int32_t sh) const {
        if (sh < 0) return 0;
        return sh > maxShift() ? maxShift() : (int16_t)sh;
    }
    // One page on (step 1) or back (-1) from shift sh.
    int16_t page(int16_t sh, int8_t step) const { return clamp(sh + (int32_t)step * pageW()); }
    // The shift nearest to sh that shows next step j whole; the first step
    // with the Marke and its + where both fit.
    int16_t keep(uint8_t j, int16_t sh) const {
        int16_t x = nextX(j);
        const int16_t r = (int16_t)(x + nextWidth(j));
        if (j == 0) {
            const int16_t m = (int16_t)(nowW ? nowX() : marker() - 6);
            if (r - m <= viewW - 2 * kInset) x = m;
        }
        if (x - sh < kInset) return clamp(x - kInset);
        if (r - sh > viewW - kInset) return clamp(r - (viewW - kInset));
        return clamp(sh);
    }
    // The nearest shift to sh that shows the gap whole.
    int16_t keepGap(int16_t sh) const {
        if (gapAt == 0xFF) return clamp(sh);
        const int16_t x = gapX();
        if (x - sh < kInset) return clamp(x - kInset);
        if (x + gapW - sh > viewW - kInset) return clamp(x + gapW - (viewW - kInset));
        return clamp(sh);
    }
    // The nearest shift to sh that shows the card on the Marke whole.
    int16_t keepNow(int16_t sh) const {
        if (!nowW) return clamp(sh);
        if (nowX() - sh < kInset) return clamp(nowX() - kInset);
        if (nowX() + nowW - sh > viewW - kInset) return clamp(nowX() + nowW - (viewW - kInset));
        return clamp(sh);
    }
    // Page dots: how many, and the one for shift sh.
    uint8_t dots() const { return (uint8_t)((maxShift() + pageW() - 1) / pageW() + 1); }
    uint8_t dot(int16_t sh) const {
        if (sh >= maxShift()) return (uint8_t)(dots() - 1);
        return (uint8_t)((clamp(sh) + pageW() / 2) / pageW());
    }
};

}  // namespace display
