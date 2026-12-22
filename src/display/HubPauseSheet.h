#pragma once
// The Pausenblatt and the buzzer picture it shares with the hub's other
// sheets: members of HubUi, kept in a file of their own (included at the end
// of HubUi.h). What it says comes from HubPause.h.

#include "HubUi.h"

namespace display {

// The buzzer from above, drawn from docs/pictures/buzzer.svg (#591): its
// units times k, the picture's top left at x/y; across: held quer, the big
// button right, the directions as the player then sees them. on: the keys in
// their colour, bit 0 Hoch, 1 Rechts, 2 Runter, 3 Links, 4 Mitte; the others
// grey in their place. side: the side keys shown (kSide*). people: the ring
// split into the parts of a shared buzzer, white in an anonymous round. The
// hub draws the file's shapes, it reads no SVG.
inline void HubUi::_buzzerPose(int16_t x, int16_t y, float k, bool across, uint8_t on, bool buzz,
                               uint8_t side, uint8_t people, bool white) {
    static constexpr uint16_t kBody = hex565(0x2b2c36), kEdge = hex565(0x45465a),
                              kOff = hex565(0x3d3e4c), kBuzz = hex565(0xe8edf8),
                              kGlyph = hex565(0x1d1e26), kHelpRed = hex565(0xd8362e),
                              kHelpRing = hex565(0xffd23c);
    static constexpr float kW = 65.2f, kH = 118.2f;
    auto L = [&](float u) { return (int16_t)lroundf(u * k); };
    // Upright units to the screen; quer turns the picture a quarter clockwise.
    auto PX = [&](float ux, float uy) { return x + (across ? kH - uy : ux) * k; };
    auto PY = [&](float ux, float uy) { return y + (across ? ux : uy) * k; };
    auto rect = [&](float ux, float uy, float w, float h, float r, uint16_t c) {
        const float sx = across ? PX(ux, uy + h) : PX(ux, uy), sy = PY(ux, uy);
        _frame->fillRoundRect((int16_t)lroundf(sx), (int16_t)lroundf(sy), L(across ? h : w),
                              L(across ? w : h), L(r), c);
    };
    // The side keys under the body's edge.
    if (side & kSideShoulders) {
        rect(-2.4f, 6, 4, 17, 1, kBuzz);
        rect(-2.4f, 95, 4, 17, 1, kBuzz);
    }
    if (side & kSideBright) rect(kW - 1.6f, 90.3f, 4, 12, 1, kBuzz);
    if (side & kSideHelp) {
        rect(40.4f, kH - 1.6f, 14, 4, 1, kHelpRing);
        rect(43.4f, kH - 1.6f, 8, 5.4f, 1, kHelpRed);
    }
    // Body with its edge and the port at the top.
    rect(28.1f, -1.6f, 9, 3, 1.2f, kEdge);
    rect(0, 0, kW, kH, 7.7f, kEdge);
    rect(0.8f, 0.8f, 63.6f, 116.6f, 6.9f, kBody);
    // Säule: 21 places from the bottom.
    for (uint8_t i = 0; i < 21; i++) rect(2.45f, 11.3f + i * 4.595f, 3, 3.6f, 0.6f, kOff);
    // Ring: 8 places around the Großer Knopf; the Punkt.
    const int16_t cx = (int16_t)lroundf(PX(39.36f, 28.35f)),
                  cy = (int16_t)lroundf(PY(39.36f, 28.35f));
    for (uint8_t i = 0; i < 8; i++) {
        uint16_t c = kOff;
        for (uint8_t p = 1; p <= people; p++)
            if ((game::share::ringPart(people, p) >> i) & 1)
                c = white ? kBuzz : hex565(game::share::personScreen(p));
        _segment(cx, cy, L(16.4f), L(14.0f), i * 45.0f - 20, i * 45.0f + 20, c);
    }
    _disc(cx, cy, L(11.6f), buzz ? kBuzz : kOff);
    _disc((int16_t)lroundf(PX(58.6f, 7.4f)), (int16_t)lroundf(PY(58.6f, 7.4f)),
          L(1.3f) > 1 ? L(1.3f) : 1, kOff);
    // Kreuz: caps with the triangle at the outer edge, Mitte with its X.
    const float mx = PX(39.36f, 84.55f), my = PY(39.36f, 84.55f), step = 16.5f * k;
    static const int8_t kAt[5][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {0, 0}};
    for (uint8_t i = 0; i < 5; i++) {
        const bool lit = on & (1 << i);
        const uint16_t cap = !lit ? kOff : _keyCol[i];
        const uint16_t ink = lit ? kGlyph : kEdge;
        const float kx = mx + kAt[i][0] * step, ky = my + kAt[i][1] * step;
        _frame->fillRoundRect((int16_t)lroundf(kx - 6.6f * k), (int16_t)lroundf(ky - 6.6f * k),
                              L(13.2f), L(13.2f), L(2.64f), cap);
        const float in = (6.6f - 3.43f) * k, s = 4.62f * k;
        if (i == 4)
            _mitte(kx, ky, 10.3f * k, ink);
        else
            _tri(kx + kAt[i][0] * in, ky + kAt[i][1] * in, i, s, ink);
    }
}

// How a buzzer is held, as a sign h px high centred on cy; returns its width.
inline int16_t HubUi::_poseSign(int16_t x, int16_t cy, int16_t h, PausePose p, uint16_t c,
                                bool draw) {
    const int16_t s = (int16_t)(h * 11 / 20);
    if (p == PausePose::Upright) {
        if (draw) {
            _frame->fillRoundRect(x, cy - h / 2, s, h, 2, c);
            _disc((int16_t)(x + s / 2), (int16_t)(cy - h / 4), (int16_t)(h * 0.17f), _c.bg);
        }
        return s;
    }
    if (p == PausePose::Across) {
        if (draw) {
            _frame->fillRoundRect(x, cy - s / 2, h, s, 2, c);
            _disc((int16_t)(x + h * 3 / 4), cy, (int16_t)(h * 0.17f), _c.bg);
        }
        return h;
    }
    // Flat: from the side, on the line of the table.
    if (draw) {
        _fill(x + 2, cy, (int16_t)(h - 4), 4, c);
        _fill((int16_t)(x + h / 2), cy - 3, 6, 3, c);
        _hline(x, cy + 5, h, c);
    }
    return h;
}

// The Hilfe-Taste: red in its yellow ring.
inline void HubUi::_helpKey(int16_t cx, int16_t cy, int16_t s) {
    _disc(cx, cy, s / 2, hex565(0xffd23c));
    _disc(cx, cy, s / 2 - 3, hex565(0xd8362e));
}
// R2 at the right edge of the body.
inline void HubUi::_brightKey(int16_t cx, int16_t cy, int16_t s) {
    const int16_t h = s / 2;
    _frame->fillRoundRect(cx - h, cy - h, s - 3, s, 3, hex565(0x45465a));
    _frame->fillRoundRect(cx + h - 4, cy - 4, 4, 8, 1, hex565(0xe8edf8));
}

// The pill at the left of the header: PAUSE in a session, filled while it
// runs; TASTEN without one, the same guide. room: up to the Insel; returns
// the x behind it.
inline int16_t HubUi::_pausePill(const HubView& v, int16_t room, int16_t base, uint16_t ground) {
    const char* word = v.session ? "PAUSE" : "TASTEN";
    const bool on = v.paused;
    const int16_t h = kHeadH - 6, y = 3, icon = 11;
    int16_t w = (int16_t)(8 + icon + 6 + _w(kFontLabel, word, 1) + 8);
    const bool full = w + (v.session ? 26 : 0) <= room;
    if (!full) w = kPillMin - 10;
    const bool down = _pressed(0, 0, (int16_t)(w + 6), kHeadH);
    _frame->fillRoundRect(4, y, w, h, h / 2, on || down ? kNeutral.accent : ground);
    if (on) _frame->fillRoundRect(4, y, w, h, h / 2, down ? _c.text2 : _c.accent);
    const uint16_t ink = on || down ? kNeutral.ink : kNeutral.text;
    const int16_t ix = (int16_t)(full ? 4 + 8 : 4 + (w - icon) / 2), cy = (int16_t)(y + h / 2);
    if (v.session) {
        _fill(ix + 1, cy - 5, 3, 11, ink);
        _fill(ix + 7, cy - 5, 3, 11, ink);
    } else {
        _textC(kFontHead, (int16_t)(ix + icon / 2), (int16_t)(cy + 8), "?", ink);
    }
    if (full) _textL(kFontLabel, (int16_t)(ix + icon + 6), base, word, ink, 1);
    _hit(0, 0, (int16_t)(w + 7), kHeadH, Act::Pause);
    return (int16_t)(4 + w + 6);
}

// A row of the guide: the key's sign, its name, what it does; two: what it
// does under the name.
inline void HubUi::_pauseRow(int16_t x, int16_t y, int16_t w, const PauseRow& r, bool two) {
    const int16_t cy = (int16_t)(y - 5 + (two ? 8 : 0));
    int16_t sign = 16;
    switch (r.key) {
        case PauseKey::Buzz:
            _bigKey(x + 8, cy, 16);
            break;
        case PauseKey::Mitte:
            _keyMark(x + 8, cy, 16, KeyMark::Mitte);
            break;
        case PauseKey::Cross:
            _crossMark(x + 8, cy, 20, r.keys ? r.keys : 0xFFFF);
            break;
        case PauseKey::UpDown:
            _keyMark(x + 8, cy, 16, KeyMark::Up);
            _keyMark(x + 26, cy, 16, KeyMark::Down);
            sign = 34;
            break;
    }
    int16_t tx = (int16_t)(x + sign + 8);
    const int16_t nw = _textL(kFontLabel, tx, y, r.name, _c.text);
    if (!two) tx = (int16_t)(tx + nw + 8);
    char does[48];
    strlcpy(does, r.does, sizeof(does));
    _fitText(kFontSmall, does, (int16_t)(x + w - tx));
    _textL(kFontSmall, tx, (int16_t)(y + (two ? 17 : 0)), does, _c.text2);
}

// The side keys: what they are for, then the key per build that plays
// along: V2 has a key for it, on V1 two keys are held together. two: the
// keys under what they are for. Returns the y of the next row.
inline int16_t HubUi::_pauseSides(const HubView& v, int16_t x, int16_t y, int16_t w, bool two) {
    const PauseBuilds b = pauseBuilds(v);
    const int16_t step = two ? 40 : 22;
    // The edges as they are when held the way the picture shows.
    const PauseHold hold = pauseHold(v);
    const bool across = !hold.choice() && hold.first() == PausePose::Across;
    const char* const where[2] = {across ? "rot, links" : "rot, unten",
                                  across ? "unten" : "rechts"};
    // The buzzer reads these keys as it is built, upright (fleet::HelpKey,
    // fleet::BrightKey): held across they lie a quarter turn further.
    const KeyMark up = across ? KeyMark::Right : KeyMark::Up;
    const KeyMark down = across ? KeyMark::Left : KeyMark::Down;
    const KeyMark left = across ? KeyMark::Up : KeyMark::Left;
    const KeyMark right = across ? KeyMark::Down : KeyMark::Right;
    for (uint8_t i = 0; i < 2; i++) {
        const int16_t nw = _textL(kFontLabel, x, y, i ? "Helligkeit" : "Hilfe holen", _c.text);
        int16_t tx = two ? x : (int16_t)(x + (nw > 70 ? nw : 70) + 7);
        const int16_t by = (int16_t)(y + (two ? 18 : 0)), cy = (int16_t)(by - 5);
        if (b.v2) {
            if (i)
                _brightKey(tx + 7, cy, 14);
            else
                _helpKey(tx + 7, cy, 14);
            tx = (int16_t)(tx + 19);
            tx = (int16_t)(tx + _textL(kFontSmall, tx, by, where[i], _c.text2) + 6);
        }
        if (b.v1) {
            if (b.v2) tx = (int16_t)(tx + _textL(kFontSmall, tx, by, "oder", _c.muted) + 5);
            _keyMark(tx + 7, cy, 14, i ? left : up);
            _keyMark(tx + 22, cy, 14, i ? right : down);
            tx = (int16_t)(tx + 33);
            const char* held = tx + _w(kFontSmall, "2 s halten") <= x + w ? "2 s halten" : "2 s";
            _textL(kFontSmall, tx, by, held, _c.text2);
        }
        y = (int16_t)(y + step);
    }
    // Helligkeit goes on with the arrows.
    int16_t tx = two ? x : (int16_t)(x + 77);
    if (two) y = (int16_t)(y - 3);
    tx = (int16_t)(tx + _textL(kFontSmall, tx, y, "dann", _c.muted) + 7);
    _keyMark(tx + 7, (int16_t)(y - 5), 14, up);
    tx = (int16_t)(tx + 19 + _textL(kFontSmall, tx + 19, y, "heller", _c.text2) + 9);
    _keyMark(tx + 7, (int16_t)(y - 5), 14, down);
    _textL(kFontSmall, tx + 19, y, "dunkler", _c.text2);
    return (int16_t)(y + 22);
}

// How the devices stand now: a sign and a number per way someone holds one,
// side by side or (down) one under the other.
inline void HubUi::_pauseHeld(const PauseHold& h, int16_t x, int16_t cy, bool down) {
    char n[8];
    for (uint8_t i = 0; i < kPausePoses; i++) {
        if (!h.held[i]) continue;
        const uint16_t c = h.ok[i] ? _c.text2 : _c.accent;
        const int16_t sw = _poseSign(x, cy, 20, (PausePose)i, c, true);
        snprintf(n, sizeof(n), "%u", h.held[i]);
        const int16_t nx = (int16_t)(x + (down ? 20 : sw) + 6);
        const int16_t nw = _textL(kFontHead, nx, cy + 8, n, c);
        if (down)
            cy = (int16_t)(cy + 26);
        else
            x = (int16_t)(nx + nw + 14);
    }
}

// Turn it: an arrow around, r px, beside "Alle drehen".
inline void HubUi::_turnSign(int16_t cx, int16_t cy, int16_t r, uint16_t c) {
    // From the right over the bottom and the left up to the top, the tip
    // there to the right.
    for (uint8_t i = 0; i < 3; i++) _segment(cx, cy, r, r - 3, 90 + i * 90, 180 + i * 90, c);
    _tri(cx + 2, cy - r + 1.5f, 1, r * 1.1f, c);
}

// The names of the devices for whom test(d) holds, "Wal, Nova +2".
template <typename Test>
inline void HubUi::_pauseNames(const HubView& v, char* out, size_t len, uint8_t most, Test test) {
    size_t at = 0;
    uint8_t shown = 0;
    uint16_t more = 0;
    out[0] = 0;
    for (uint8_t i = 0; i < v.devCount; i++) {
        if (!test(v.dev[i])) continue;
        if (shown == most) {
            more++;
            continue;
        }
        char who[20];
        _shortName(v.dev[i], who, sizeof(who));
        const int n = snprintf(out + at, len - at, shown ? ", %s" : "%s", who);
        if (n > 0) at = at + (size_t)n < len ? at + (size_t)n : len - 1;
        shown++;
    }
    if (more) snprintf(out + at, len - at, " +%u", more);
}

// Buzzer teilen: what the split ring says, with the persons' colours.
// Returns the y below.
inline int16_t HubUi::_pausePersons(const HubView& v, int16_t x, int16_t y, int16_t w,
                                    uint8_t people) {
    char buf[48];
    const char* const say =
        v.anonymous ? "Der Ring ist weiß: anonym" : "Der Ring zeigt, wer dran ist";
    const bool whole = _w(kFontSmall, say) <= w;
    strlcpy(buf, whole ? say : v.anonymous ? "Weiß: anonym" : "Ring: wer dran ist", sizeof(buf));
    _fitText(kFontSmall, buf, w);
    _textL(kFontSmall, x, (int16_t)(y + 12), buf, _c.text);
    if (v.anonymous) return (int16_t)(y + 18);
    for (uint8_t p = 1; p <= people; p++) {
        _personDot((int16_t)(x + 6), (int16_t)(y + 27), 6, p);
        snprintf(buf, sizeof(buf), "%u", p);
        x = (int16_t)(x + 16 +
                      _textL(kFontLabel, (int16_t)(x + 16), (int16_t)(y + 32), buf, _c.text) + 14);
    }
    return (int16_t)(y + 38);
}

// How to hold them: the picture large in the way the round asks for; where
// upright and across are both fine the two side by side. under: the words
// under a picture held quer. Returns the y below.
inline int16_t HubUi::_pausePoses(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                                  bool under) {
    using game::Key;
    const PauseHold hold = pauseHold(v);
    PauseRow rows[kPauseRows];
    const uint8_t n = v.direct ? 0 : pauseRows(v, rows);
    static const Key kDirs[4] = {Key::Up, Key::Right, Key::Down, Key::Left};
    uint8_t on = v.direct ? 0x1F : 0;
    bool buzz = v.direct;
    for (uint8_t i = 0; i < n; i++) {
        if (rows[i].key == PauseKey::Buzz) buzz = true;
        if (rows[i].key == PauseKey::Mitte) on |= 1u << 4;
        if (rows[i].key == PauseKey::UpDown) on |= (1u << 0) | (1u << 2);
        if (rows[i].key != PauseKey::Cross) continue;
        for (uint8_t d = 0; d < 4; d++)
            if (!rows[i].keys || (rows[i].keys & presenterKeyBit(kDirs[d]))) on |= 1u << d;
    }
    const uint8_t side = pauseBuilds(v).v2 ? (uint8_t)(kSideHelp | kSideBright) : 0;
    const uint8_t people = pausePeople(v);
    constexpr float kW = 65.2f, kH = 118.2f;
    char buf[96];
    if (hold.choice()) {
        // The keys follow the buzzer, in waehlen once Mitte takes it.
        _textL(kFontHead, x, (int16_t)(y + 16), "Halten, wie du magst", _c.text);
        const bool take = v.hold == game::Hold::Waehlen;
        if (take)
            _textL(kFontSmall, x, (int16_t)(y + 36), "Nach dem Drehen Mitte drücken", _c.text2);
        const int16_t py = (int16_t)(y + (take ? 46 : 28)), ph = (int16_t)(y + h - py - 26);
        const float gap = 26, k = fminf(ph / (kH + 4), (w - gap - 8) / (kW + kH));
        const int16_t aw = (int16_t)(kW * k), bw = (int16_t)(kH * k);
        const int16_t ax = (int16_t)(x + (w - aw - bw - gap) / 2), bx = (int16_t)(ax + aw + gap);
        const int16_t bottom = (int16_t)(py + (kH + 4) * k);
        _buzzerPose(ax, py, k, false, on, buzz, side, people, v.anonymous);
        _buzzerPose(bx, (int16_t)(bottom - (kW + 4) * k), k, true, on, buzz, side, people,
                    v.anonymous);
        char flat[20] = "";
        if (hold.held[2]) snprintf(flat, sizeof(flat), " liegend %u", hold.held[2]);
        for (uint8_t i = 0; i < 2; i++) {
            const int16_t cx = (int16_t)(i ? bx + bw / 2 : ax + aw / 2);
            snprintf(buf, sizeof(buf), "%s %u", i ? "quer" : "hochkant", hold.held[i]);
            const int16_t tw = _w(kFontHead, buf);
            int16_t tx = (int16_t)(cx - tw / 2);
            if (tx < x) tx = x;
            _textL(kFontHead, tx, (int16_t)(bottom + 18), buf, _c.text);
            if (i && flat[0] && tx + tw + _w(kFontSmall, flat) + 8 <= x + w)
                _textL(kFontSmall, (int16_t)(tx + tw + 6), (int16_t)(bottom + 18), flat, _c.text2);
        }
        return (int16_t)(bottom + 26);
    }
    const PausePose pose = hold.first();
    const bool across = pose == PausePose::Across;
    under = under && across;
    const bool turn = hold.must && hold.right < hold.known;
    // The words need their room: under the picture, else beside it.
    const float uw = across ? kH + 4 : kW + 3, uh = across ? kW + 4 : kH + 5;
    const float k = fminf((under ? h - 92 : h) / uh, w *
                                                         (under    ? 0.7f
                                                          : across ? 0.5f
                                                                   : 0.4f) /
                                                         uw);
    const int16_t pw = (int16_t)(uw * k), ph = (int16_t)(uh * k);
    // Room at the left for the Hilfe-Taste, which quer turns there.
    const int16_t left = across ? (int16_t)(4 * k) : 0;
    _buzzerPose((int16_t)(x + left), (int16_t)(y + 2), k, across, on, buzz, side, people,
                v.anonymous);
    const int16_t tx = under ? x : (int16_t)(x + pw + 14), tw = (int16_t)(x + w - tx);
    int16_t ty = under ? (int16_t)(y + ph + 8) : y;
    // What everyone does now, in large; the sign to turn while one is held
    // in a way the round does not take.
    if (hold.must) {
        if (turn) _turnSign((int16_t)(tx + 8), (int16_t)(ty + 8), 8, _c.accent);
        _label((int16_t)(tx + (turn ? 24 : 0)), (int16_t)(ty + 14),
               !turn                     ? "ALLE HALTEN"
               : pose == PausePose::Flat ? "BITTE HINLEGEN"
                                         : "BITTE DREHEN",
               _c.accent);
        ty = (int16_t)(ty + 18);
    }
    const char* say = pose == PausePose::Upright  ? "Hochkant halten"
                      : pose == PausePose::Across ? "Quer halten"
                                                  : "Auf den Tisch legen";
    const bool big = _w(kFontTitle, say) <= tw;
    _textL(big ? kFontTitle : kFontHead, tx, (int16_t)(ty + (big ? 25 : 19)), say, _c.text);
    ty = (int16_t)(ty + (big ? 44 : 38));
    const char* note = pose == PausePose::Across           ? "Großer Knopf rechts"
                       : pose == PausePose::Flat           ? "Tasten nach oben"
                       : hold.ok[(uint8_t)PausePose::Flat] ? "oder liegend auf dem Tisch"
                                                           : "Großer Knopf oben";
    if (_w(kFontSmall, note) > tw && hold.ok[(uint8_t)PausePose::Flat]) note = "oder liegend";
    _textL(kFontSmall, tx, ty, note, _c.text2);
    ty = (int16_t)(ty + 14);
    int16_t end = (int16_t)(y + ph);
    // At the foot of the picture, beside it: who is on at a shared buzzer.
    if (people && !under) _pausePersons(v, tx, (int16_t)(end - 38), tw, people);
    if (!hold.known) return (int16_t)((ty > end ? ty : end) + 6);
    if (under) {
        _pauseHeld(hold, (int16_t)(x + pw + 14), (int16_t)(y + 14), true);
        ty = (int16_t)(ty - 8);
    } else {
        _pauseHeld(hold, tx, (int16_t)(ty + 12), false);
        ty = (int16_t)(ty + 28);
    }
    if (hold.right == hold.known) {
        _textL(kFontSmall, tx, (int16_t)(ty + 12), "Alle halten richtig.", _c.rightHi);
        ty = (int16_t)(ty + 18);
    } else {
        char names[64];
        _pauseNames(v, names, sizeof(names), under ? 2 : 3, [&](const HubDev& d) {
            const uint8_t bit = game::lageBit((game::Lage)d.lage);
            if (!bit || !pauseCounts(v, d)) return false;
            for (uint8_t i = 0; i < kPausePoses; i++)
                if (hold.ok[i] && (bit & pausePoseMask((PausePose)i))) return false;
            return true;
        });
        snprintf(buf, sizeof(buf), "Noch drehen: %s", names);
        if (under) _fitText(kFontSmall, buf, tw);
        ty = (int16_t)(_wrap(kFontSmall, tx, (int16_t)(ty + 12), tw, 17, buf, _c.accent) - 10);
    }
    return (int16_t)((ty > end ? ty : end) + 6);
}

// Is everyone there: three cells, a tap opens Alle Geräte; under them who
// needs a look. Returns the y below.
inline int16_t HubUi::_pauseCells(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    const PauseCrowd c = pauseCrowd(v);
    const uint16_t bad[3] = {(uint16_t)(c.all > c.here ? c.all - c.here : 0), c.weak, c.low};
    char say[3][20];
    if (v.session)
        snprintf(say[0], sizeof(say[0]), "%u von %u", c.here, c.all);
    else
        snprintf(say[0], sizeof(say[0]), "%u", c.here);
    for (uint8_t i = 1; i < 3; i++) {
        if (bad[i])
            snprintf(say[i], sizeof(say[i]), i == 1 ? "%u schwach" : "%u niedrig", bad[i]);
        else
            strlcpy(say[i], "gut", sizeof(say[i]));
    }
    static const char* const kWhat[3] = {"dabei", "Empfang", "Akkus"};
    // Each as wide as its words, the rest shared alike.
    int16_t cw[3], rest = (int16_t)(w - 12);
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t a = _w(kFontHead, say[i]), b = _w(kFontSmall, kWhat[i]);
        cw[i] = a > b ? a : b;
        rest = (int16_t)(rest - cw[i]);
    }
    int16_t cx = x;
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t bw = i == 2 ? (int16_t)(x + w - cx) : (int16_t)(cw[i] + rest / 3);
        const int16_t mid = (int16_t)(cx + bw / 2);
        _panel(cx, y, bw, h, _pressed(x, y, w, h));
        _textC(kFontHead, mid, (int16_t)(y + h / 2 - 1), say[i], bad[i] ? _c.accent : _c.text);
        _textC(kFontSmall, mid, (int16_t)(y + h - 7), kWhat[i], _c.text2);
        cx = (int16_t)(cx + bw + 6);
    }
    _hit(x, y, w, h, Act::Sheet, (uint8_t)Sheet::DevAll);
    // Who needs a look, the ones out of reach first.
    char line[96] = "", names[64];
    size_t at = 0;
    static const PauseCare kWhy[3] = {PauseCare::Away, PauseCare::Weak, PauseCare::Battery};
    static const char* const kSay[3] = {"Es fehlt", "Empfang", "Akku"};
    for (uint8_t i = 0; i < 3 && at < sizeof(line) - 1; i++) {
        _pauseNames(v, names, sizeof(names), 3,
                    [&](const HubDev& d) { return pauseCare(v, d) == kWhy[i]; });
        if (!names[0]) continue;
        const int n =
            snprintf(line + at, sizeof(line) - at, "%s%s: %s", at ? "  " : "", kSay[i], names);
        if (n > 0) at += (size_t)n;
    }
    y = (int16_t)(y + h);
    if (!line[0]) return (int16_t)(y + 6);
    _fitText(kFontSmall, line, w);
    _textL(kFontSmall, x, (int16_t)(y + 17), line, _c.accent);
    return (int16_t)(y + 24);
}

// The Pausenblatt (owner, 2026-12-21): the session stands, everything to
// explain is on one page. As Sheet::Guide the same without a pause. In
// Querformat the picture stands left, the guide right of it.
inline void HubUi::_drawPausePage(const HubView& v) {
    const bool paused = v.paused;
    const int16_t top = kBodyY, bottom = _tabY;
    const bool wide = W > HubBoard::kWidth;
    char buf[40];
    // The title with how long it lasts and who started it.
    const char* title = paused ? "Pause" : "Tasten und Haltung";
    _textL(kFontTitle, kPad, (int16_t)(top + 30), title, _c.text);
    if (paused) {
        _mmss(buf, sizeof(buf), _now - _pauseAt);
        const int16_t x = (int16_t)(kPad + _w(kFontTitle, title) + 12);
        const int16_t e = (int16_t)(x + _textL(kFontTitle, x, (int16_t)(top + 30), buf, _c.accent));
        const char* by = v.pauseBy == (uint8_t)game::Bridge::PauseBy::Presenter
                             ? "am Presenter-Buzzer"
                         : v.pauseBy == (uint8_t)game::Bridge::PauseBy::Program ? "am Laptop"
                                                                                : "am Hub";
        const int16_t right = wide ? kPad + 240 : W - kPad;
        if (e + 10 + _w(kFontSmall, by) <= right)
            _textR(kFontSmall, right, (int16_t)(top + 29), by, _c.muted);
    } else {
        const int16_t cx = (int16_t)(_sw - kPad - 36), cy = (int16_t)(top + 6);
        _frame->fillRoundRect(cx, cy, 36, 30, kRadius, _c.line);
        _stroke(cx + 11, cy + 8, cx + 25, cy + 22, 2.6f, _c.text);
        _stroke(cx + 25, cy + 8, cx + 11, cy + 22, 2.6f, _c.text);
        _hit(cx - 8, cy - 6, 52, 44, Act::Close);
    }
    PauseRow rows[kPauseRows];
    const uint8_t n = v.direct ? 0 : pauseRows(v, rows);
    const int16_t step = wide ? 39 : 23, cellH = 44, bh = paused ? (wide ? 44 : 48) : 0;
    // What each key does, then the side keys; its height without drawing.
    const int16_t guideH = (int16_t)((v.direct ? 41 : n * step) + 6 + (wide ? 100 : 66));
    auto guide = [&](int16_t x, int16_t y, int16_t w) {
        if (v.direct)
            y = (int16_t)(_wrap(kFontSmall, x, y, w, 18,
                                "Was die Tasten im Spiel tun, steht auf der Leinwand.", _c.text) +
                          5);
        for (uint8_t i = 0; i < n; i++) _pauseRow(x, (int16_t)(y + i * step), w, rows[i], wide);
        y = (int16_t)(y + n * step);
        _hline(x, (int16_t)(y - 14), w, _c.line);
        _pauseSides(v, x, (int16_t)(y + 6), w, wide);
    };
    auto resume = [&](int16_t x, int16_t y, int16_t w) {
        _tagRoom(v, PresenterDo::Resume);
        _cmdButton(x, y, w, bh, "Weiter", Btn::Primary, _cmd(HubCmd::Kind::Pause, 0));
        _buzzTag(v, PresenterDo::Resume, x, y, w, bh);
    };
    const PauseCrowd c = pauseCrowd(v);
    const bool line = c.away || c.weak || c.low;
    if (wide) {
        const int16_t lw = 240, rx = kPad + lw + 18, rw = (int16_t)(W - kPad - rx);
        const int16_t foot = (int16_t)(bottom - 6 - cellH), cy = (int16_t)(foot - (line ? 16 : 0));
        const int16_t py = (int16_t)(top + 42);
        _pausePoses(v, kPad, py, lw, (int16_t)(cy - py - 8), true);
        _pauseCells(v, kPad, cy, lw, cellH);
        const int16_t gy = (int16_t)(top + (paused ? 0 : 36));
        const int16_t room = (int16_t)((paused ? foot : bottom) - gy);
        guide(rx, (int16_t)(gy + (room > guideH ? (room - guideH) / 2 : 0) + 14), rw);
        if (paused) resume(rx, foot, rw);
        return;
    }
    const int16_t foot = (int16_t)(bottom - (paused ? bh + 8 : 4));
    const int16_t cells = (int16_t)(foot - (line ? 24 : 6) - cellH);
    const int16_t py = (int16_t)(top + 42), room = (int16_t)(cells - guideH - py - 10);
    const int16_t y = _pausePoses(v, kPad, py, (int16_t)(W - 2 * kPad), room, false);
    const int16_t spare = (int16_t)(cells - y - guideH);
    guide(kPad, (int16_t)(y + (spare > 0 ? spare / 2 : 0) + 14), (int16_t)(W - 2 * kPad));
    _pauseCells(v, kPad, cells, (int16_t)(W - 2 * kPad), cellH);
    if (paused) resume(kPad, foot, (int16_t)(W - 2 * kPad));
}

}  // namespace display
