#pragma once
// Ohne Sitzung (docs/room-games.md): members of HubUi in a file of their own
// (included at the end of HubUi.h). The buzzers are HubAside's.

#include "../fleet/AsideRender.h"
#include "HubAsideWords.h"
#include "HubUi.h"

namespace display {

namespace {
// The colours of the buzzers as this screen shows them.
inline uint16_t asideFbInk(uint8_t i) {
    static constexpr game::Color kColor[3] = {game::Color::Red, game::Color::Yellow,
                                              game::Color::Green};
    return hex565(game::room::screenRgb((uint8_t)kColor[i % 3]));
}
inline uint16_t asideMarkInk(uint8_t i) {
    return hex565(game::room::screenRgb(game::kMarkColors[i % sizeof(game::kMarkColors)]));
}
}  // namespace

// ── Bereit ───────────────────────────────────────────────────────────────────
inline bool HubUi::_asideOn(const HubView& v) {
    return v.aside.fb != HubAsideView::Fb::None || v.aside.game != HubAsideView::Game::None;
}

// The way in, a small key beside the one that starts the session: the page
// gets no row more. Returns the width left for that one.
inline int16_t HubUi::_asideBeside(const HubView& v, int16_t y) {
    const int16_t bw = _cols ? 70 : 84;
    char label[24];
    asideKey(v.aside, label, sizeof(label));
    _button((int16_t)(W - kPad - bw), y, bw, 56, label, _asideOn(v) ? Btn::Secondary : Btn::Quiet,
            Act::Sheet, (uint8_t)Sheet::Aside);
    return (int16_t)(W - 2 * kPad - bw - 8);
}

// What runs, as a row of its own: where no session can start.
inline void HubUi::_asideTile(const HubView& v, int16_t x, int16_t y, int16_t w) {
    char val[64];
    const char* label;
    asideTile(v.aside, label, val, sizeof(val));
    _tileGround(x, y, w);
    for (uint8_t i = 0; i < 3; i++)
        _disc((int16_t)(x + 14 + i * 8), (int16_t)(y + 26 - i * 6), 4, asideFbInk(i));
    _tileText(x, y, w, (int16_t)(x + 42), label, val, _c.muted, _c.text, Act::Sheet,
              (uint8_t)Sheet::Aside);
}

// ── The sheet ────────────────────────────────────────────────────────────────
// Opened from Bereit: at what runs, else at the choice.
inline void HubUi::_asideOpens(const HubView& v) {
    using Game = HubAsideView::Game;
    const HubAsideView& a = v.aside;
    const Game g = a.game == Game::Call || a.game == Game::Few ? a.next : a.game;
    if (g == Game::Groups)
        _asidePage = AsidePage::Groups;
    else if (g == Game::Crash || g == Game::Over)
        _asidePage = AsidePage::Crash;
    else if (a.fb != HubAsideView::Fb::None)
        _asideTo(v, AsidePage::Feedback);
    else
        _asidePage = AsidePage::Menu;
}

inline void HubUi::_asideTo(const HubView& v, AsidePage p) {
    _asidePage = p;
    if (p != AsidePage::Feedback) return;
    // Three buzzers are the usual case: they are asked for at once.
    if (v.aside.fb == HubAsideView::Fb::None)
        _push(_cmd(HubCmd::Kind::AsidePick, HubAsideView::kBuzzers));
    else
        _push(_cmd(HubCmd::Kind::AsideAsk));
}

// Setting up ends with its page.
inline void HubUi::_asideLeave() {
    if (_asidePage == AsidePage::Feedback) _push(_cmd(HubCmd::Kind::AsidePick, 0));
}

inline void HubUi::_drawAside(const HubView& v) {
    if (v.session || v.role == game::kHubRoleTutor) {
        _sheet = Sheet::None;
        _depth = 0;
        return _drawPage(v);
    }
    switch (_asidePage) {
        case AsidePage::Feedback:
            if (v.aside.fb == HubAsideView::Fb::None || v.aside.fb == HubAsideView::Fb::Pick)
                return _drawFeedbackSetup(v);
            return _drawFeedback(v);
        case AsidePage::Groups:
            return _drawGroups(v);
        case AsidePage::Crash:
            return _drawCrash(v);
        default:
            break;
    }
    _title("Ohne Sitzung", true);
    struct Row {
        const char* name;
        const char* text;
        AsidePage page;
    };
    static const Row kRows[3] = {
        {"Feedback", "Aufhängen, drücken, ablesen", AsidePage::Feedback},
        {"Finde deine Gruppe", "Gleiche Farbe, eine Gruppe", AsidePage::Groups},
        {"Farben-Crash", "Gleiche Farben treffen sich", AsidePage::Crash},
    };
    const bool side = W > HubBoard::kWidth;
    const int16_t w = W - 2 * kPad, h = side ? 56 : 72, step = h + 8;
    int16_t y = kBodyY + 54;
    char buf[64];
    for (uint8_t i = 0; i < 3; i++, y += step) {
        const Row& r = kRows[i];
        _panel(kPad, y, w, h, _pressed(kPad, y, w, h));
        const int16_t cy = y + h / 2, ix = kPad + 30;
        if (i == 0) {
            for (uint8_t k = 0; k < 3; k++)
                _disc((int16_t)(ix - 12 + k * 12), cy, 5, asideFbInk(k));
        } else if (i == 1) {
            for (uint8_t k = 0; k < 6; k++)
                _disc((int16_t)(ix - (k < 3 ? 14 : -4) + (k % 3 == 2 ? 5 : k % 3 * 10)),
                      (int16_t)(cy + (k % 3 == 2 ? -6 : 4)), 4, asideMarkInk(k < 3 ? 3 : 2));
        } else {
            _disc((int16_t)(ix - 8), cy, 8, asideMarkInk(4));
            _disc((int16_t)(ix + 8), cy, 8, asideMarkInk(4));
        }
        strlcpy(buf, r.text, sizeof(buf));
        if (i == 0 && v.aside.fb == HubAsideView::Fb::Run) {
            char c[48];
            asideCounts(v.aside, c, sizeof(c));
            snprintf(buf, sizeof(buf), "Läuft: %s", c);
        }
        if (i == 1 && v.aside.game == HubAsideView::Game::Groups)
            snprintf(buf, sizeof(buf), "Läuft: %u Gruppen", v.aside.groups);
        if (i == 2 && v.aside.game == HubAsideView::Game::Crash)
            snprintf(buf, sizeof(buf), "Läuft, noch %u:%02u", v.aside.leftS / 60,
                     v.aside.leftS % 60);
        const int16_t tx = kPad + 62;
        _textL(kFontHead, tx, cy - 2, r.name, _c.text);
        _fitText(kFontSmall, buf, kPad + w - 22 - tx);
        _textL(kFontSmall, tx, cy + 18, buf, _c.text2);
        _tri(kPad + w - 14, cy, 1, 9, _c.text2);
        _hit(kPad, y, w, h, Act::AsidePage, (uint8_t)r.page);
    }
}

// A page's head: back to the choice.
inline void HubUi::_asideHead(const char* title) {
    const int16_t x = _back();
    _textL(_w(kFontTitle, title) <= W - kPad - x ? kFontTitle : kFontHead, x, kBodyY + 36, title,
           _c.text);
}

// n fields side by side, the picked one filled; on: its index, n = none.
// Each sends act with first + its index.
inline void HubUi::_asideFields(int16_t y, int16_t w, uint8_t n, uint8_t on,
                                const char* const* names, Act act, uint8_t first) {
    const int16_t seg = w / n;
    for (uint8_t i = 0; i < n; i++) {
        const int16_t x = kPad + i * seg, sw = i + 1 == n ? w - i * seg : seg;
        const bool is = i == on, down = !is && _pressed(x, y, sw, 40);
        _fill(x, y, sw, 40, is ? _c.text2 : down ? _c.line2 : _c.panel);
        _rect(x, y, sw, 40, is ? _c.text2 : _c.line2);
        _textC(_w(kFontLabel, names[i]) <= sw - 6 ? kFontLabel : kFontSmall, x + sw / 2, y + 26,
               names[i], is ? _c.ink : _c.text2);
        if (!is) _hit(x, y, sw, 40, act, (uint8_t)(first + i));
    }
}

inline const char* HubUi::_asideName(const HubView& v, const uint8_t* mac, char* buf, size_t len) {
    for (uint8_t i = 0; i < v.devCount; i++)
        if (memcmp(v.dev[i].mac, mac, 6) == 0) {
            _shortName(v.dev[i], buf, len);
            return buf;
        }
    strlcpy(buf, "Buzzer", len);
    return buf;
}

// ── Feedback ─────────────────────────────────────────────────────────────────
inline void HubUi::_drawFeedbackSetup(const HubView& v) {
    static const char* const kNames[3] = {"1 Buzzer", "2 Buzzer", "3 Buzzer"};
    static const char* const kColors[3] = {"Rot", "Gelb", "Grün"};
    const HubAsideView& a = v.aside;
    const bool side = W > HubBoard::kWidth, pick = a.fb == HubAsideView::Fb::Pick;
    const int16_t w = W - 2 * kPad, lw = side ? (int16_t)((w - 12) / 2) : w, by = _tabY - 54;
    const uint8_t want = pick ? a.want : 0;
    _asideHead("Feedback");
    int16_t y = kBodyY + 52;
    _asideFields(y, lw, 3, pick ? (uint8_t)(want - 1) : 3, kNames, Act::AsidePick, 1);
    // One row per buzzer: its colour and who has it.
    const int16_t rx = side ? (int16_t)(kPad + lw + 12) : kPad;
    int16_t ry = side ? y : (int16_t)(y + 50);
    char buf[160];
    for (uint8_t i = 0; i < want; i++, ry += kRowStep) {
        _panel(rx, ry, lw, kRowH);
        const int16_t cy = ry + kRowH / 2, base = ry + 26;
        const uint8_t c = want == 2 && i ? 2 : i;
        if (want == 1) {
            for (uint8_t k = 0; k < 3; k++)
                _disc((int16_t)(rx + 14 + k * 14), cy, 6, asideFbInk(k));
        } else {
            _disc((int16_t)(rx + 18), cy, 8, asideFbInk(c));
            _textL(kFontBodyBold, rx + 36, base, kColors[c], _c.text);
        }
        if (i < a.count)
            _textR(kFontBody, rx + lw - 12, base, _asideName(v, a.one[i].mac, buf, 24), _c.text);
        else if (i == a.count)
            _textR(kFontBody, rx + lw - 12, base, "jetzt drücken", _c.accent);
    }
    const bool all = pick && a.count == want;
    if (!pick)
        strlcpy(buf, "Wie viele Buzzer hängst du auf?", sizeof(buf));
    else if (all)
        strlcpy(buf,
                want == 1 ? "Schreib deine Frage auf ein Blatt und häng den Buzzer daneben."
                          : "Schreib deine Frage auf ein Blatt und häng die Buzzer daneben.",
                sizeof(buf));
    else if (want == 1)
        strlcpy(buf,
                "Drück den Großen Knopf an dem Buzzer, den du aufhängst. Danach zählt Hoch grün, "
                "Links gelb und Runter rot.",
                sizeof(buf));
    else {
        static const char* const kLit[3] = {"rot", "gelb", "grün"};
        const char* c = kLit[want == 2 && a.count ? 2 : a.count];
        snprintf(buf, sizeof(buf),
                 "Freie Buzzer leuchten jetzt %s. Drück den Großen Knopf an dem, der %s werden "
                 "soll.",
                 c, c);
    }
    _wrap(kFontBody, kPad, side ? (int16_t)(y + 66) : (int16_t)(ry + 24), lw, 22, buf, _c.text2);
    _cmdButton(kPad, by, lw, 48, "Starten", all ? Btn::Primary : Btn::Off,
               _cmd(HubCmd::Kind::AsideStart));
}

inline void HubUi::_drawFeedback(const HubView& v) {
    using Fb = HubAsideView::Fb;
    const HubAsideView& a = v.aside;
    const bool side = W > HubBoard::kWidth, done = a.fb == Fb::Done,
               saved = a.saved == HubAsideView::Saved::Yes;
    const int16_t w = W - 2 * kPad, by = _tabY - 54;
    char buf[160];
    _asideHead(!done ? "Feedback läuft" : saved ? "Gespeichert" : "Nicht gespeichert");
    // The counts as large as they get, red, yellow, green.
    static const char* const kColors[3] = {"Rot", "Gelb", "Grün"};
    uint8_t n = 0;
    uint32_t sum = 0;
    for (uint8_t i = 0; i < 3; i++) {
        n = (uint8_t)(n + ((a.colors >> i) & 1));
        sum += a.counts[i];
    }
    const int16_t lw = side ? (int16_t)((w - 12) / 2) : w, y0 = kBodyY + 52, ch = 86,
                  cw = n ? (int16_t)((lw - (n - 1) * 8) / n) : lw;
    int16_t x = kPad;
    for (uint8_t i = 0; i < 3; i++) {
        if (!(a.colors & (1u << i))) continue;
        _panel(x, y0, cw, ch);
        _fill(x, y0, cw, 5, asideFbInk(i));
        snprintf(buf, sizeof(buf), "%u", a.counts[i]);
        _textC(_w(kFontNum, buf) <= cw - 8 ? kFontNum : kFontHead, x + cw / 2, y0 + 52, buf,
               _c.text);
        _textC(kFontSmall, x + cw / 2, y0 + 74, kColors[i], _c.text2);
        x += cw + 8;
    }
    // Who counts, and how old that is.
    const int16_t rx = side ? (int16_t)(kPad + lw + 12) : kPad;
    int16_t y = side ? (int16_t)(y0 + 14) : (int16_t)(y0 + ch + 24);
    snprintf(buf, sizeof(buf), sum == 1 ? "%lu Rückmeldung" : "%lu Rückmeldungen",
             (unsigned long)sum);
    x = (int16_t)(rx + _textL(kFontBody, rx, y, buf, _c.text) + 5);
    if (a.start) {
        const time_t t = (time_t)a.start;
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(buf, sizeof(buf), "seit %d.%m., %H:%M", &tm);
        // Querformat's half: on a line of its own.
        if (side) x = rx, y += 21;
        _textL(side ? kFontSmall : kFontBody, x, y, buf, side ? _c.text2 : _c.text);
    }
    y += 24;
    if (!done)
        for (uint8_t i = 0; i < a.count; i++, y += 21) {
            const HubAsideView::One& o = a.one[i];
            int16_t tx = rx;
            if (o.value < 3) {
                _disc((int16_t)(rx + 5), (int16_t)(y - 5), 5, asideFbInk(o.value));
                tx += 18;
            }
            asideRead(o, buf, sizeof(buf));
            // Its colour names it where the line is too long.
            char name[24];
            _asideName(v, o.mac, name, sizeof(name));
            if (tx + _w(kFontSmall, name) + 10 + _w(kFontSmall, buf) <= rx + lw)
                tx = (int16_t)(tx + _textL(kFontSmall, tx, y, name, _c.text2) + 10);
            _fitText(kFontSmall, buf, rx + lw - tx);
            _textL(kFontSmall, tx, y, buf, o.near ? _c.muted : _c.accent);
        }
    const bool card = v.sdState == 1 && !v.cardAtLaptop, laptop = v.sdState == 2 || v.cardAtLaptop;
    const char* text = "Die Buzzer zählen weiter, auch wenn der Hub aus ist.";
    if (done && saved)
        text = "Du findest es unter Protokoll. Die Buzzer sind wieder frei.";
    else if (laptop)
        text = "Die SD-Karte ist am Laptop. Wirf sie dort aus, dann kannst du speichern.";
    else if (!card)
        text = "Steck zum Speichern eine SD-Karte in den Hub.";
    else if (done)
        text = "Die SD-Karte nimmt nichts an. Ist sie voll oder gesperrt?";
    _wrap(kFontSmall, rx, (int16_t)(y + 4), lw, 18, text,
          (done && !saved) || !card ? _c.accent : _c.muted);
    const int16_t bw = (int16_t)((w - 8) * 2 / 5), gx = kPad + bw + 8, gw = W - kPad - gx;
    if (a.fb == Fb::Ending) {
        _textC(kFontBody, W / 2, by + 30, "Die letzten Stände kommen …", _c.text2);
    } else if (!done) {
        _confirmButton(kPad, by, bw, 48, "Verwerfen", Btn::Quiet, _cmd(HubCmd::Kind::AsideEnd, 0));
        _cmdButton(gx, by, gw, 48, "Beenden und speichern", Btn::Primary,
                   _cmd(HubCmd::Kind::AsideEnd, 1));
    } else if (saved) {
        _button(kPad, by, bw, 48, "Protokoll", Btn::Secondary, Act::Log);
        _button(gx, by, gw, 48, "Fertig", Btn::Primary, Act::AsideDone);
    } else {
        _confirmButton(kPad, by, bw, 48, "Verwerfen", Btn::Quiet, _cmd(HubCmd::Kind::AsideEnd, 0));
        _cmdButton(gx, by, gw, 48, "Nochmal speichern", Btn::Primary,
                   _cmd(HubCmd::Kind::AsideEnd, 1));
    }
}

// ── The games ────────────────────────────────────────────────────────────────
// The buzzers are called, or too few answered; false: neither.
inline bool HubUi::_asideCalls(const HubView& v, HubAsideView::Game game, const HubCmd& again) {
    using Game = HubAsideView::Game;
    const HubAsideView& a = v.aside;
    if (a.next != game || (a.game != Game::Call && a.game != Game::Few)) return false;
    const int16_t y = kBodyY + 84;
    if (a.game == Game::Call) {
        _wrap(kFontBody, kPad, y, W - 2 * kPad, 22, "Die Buzzer melden sich …", _c.text2);
        return true;
    }
    _wrap(kFontBody, kPad, y, W - 2 * kPad, 22,
          "Dafür braucht es mindestens zwei wache Buzzer. Schalte sie mit der Ein-Taste ein und "
          "versuch es nochmal.",
          _c.text2);
    _cmdButton(kPad, _tabY - 54, W - 2 * kPad, 48, "Nochmal", Btn::Primary, again);
    return true;
}

inline void HubUi::_drawGroups(const HubView& v) {
    using Game = HubAsideView::Game;
    const HubAsideView& a = v.aside;
    const bool side = W > HubBoard::kWidth;
    const int16_t w = W - 2 * kPad, by = _tabY - 54, y0 = kBodyY + 52;
    const HubCmd deal = _cmd(HubCmd::Kind::AsideGroups, _asideGroups);
    char buf[64];
    if (a.game == Game::Groups) {
        snprintf(buf, sizeof(buf), "%u Gruppen", a.groups);
        _asideHead(buf);
        uint8_t in[8] = {};
        for (uint8_t i = 0; i < v.devCount; i++)
            if ((v.dev[i].aside & 0xF0) == HubDev::kAsideGroup) in[v.dev[i].asideNo() & 7]++;
        const uint8_t cols = side ? 2 : 1;
        const int16_t cw = (int16_t)((w - (cols - 1) * 12) / cols);
        for (uint8_t i = 0; i < a.groups && i < 6; i++) {
            const int16_t x = (int16_t)(kPad + i % cols * (cw + 12)),
                          y = (int16_t)(y0 + i / cols * 44);
            _panel(x, y, cw, 38);
            _disc((int16_t)(x + 20), (int16_t)(y + 19), 9, asideMarkInk(i));
            snprintf(buf, sizeof(buf), "Gruppe %u", i + 1);
            _textL(kFontBodyBold, x + 40, y + 25, buf, _c.text);
            snprintf(buf, sizeof(buf), "%u Buzzer", in[i + 1]);
            _textR(kFontBody, x + cw - 12, y + 25, buf, _c.text2);
        }
        const int16_t bw = (int16_t)((w - 8) / 2);
        _cmdButton(kPad, by, bw, 48, "Neu mischen", Btn::Secondary, deal);
        _button((int16_t)(kPad + bw + 8), by, bw, 48, "Fertig", Btn::Primary, Act::AsideDone, 1);
        return;
    }
    _asideHead("Finde deine Gruppe");
    if (_asideCalls(v, Game::Groups, deal)) return;
    static const char* const kNames[5] = {"2", "3", "4", "5", "6"};
    _label(kPad, y0 + 12, "WIE VIELE GRUPPEN?");
    _asideFields(y0 + 22, w, 5, (uint8_t)(_asideGroups - 2), kNames, Act::AsideSet, 2);
    int16_t y = _wrap(kFontBody, kPad, y0 + 92, w, 22,
                      "Jeder wache Buzzer zeigt die Farbe seiner Gruppe. Die Striche in der Säule "
                      "sind ihre Nummer, so geht es auch ohne Farben.",
                      _c.text2);
    if (y + 20 < by - 8)
        for (uint8_t i = 0; i < _asideGroups; i++) {
            const int16_t cx = (int16_t)(kPad + 20 + i * 46);
            _disc(cx, (int16_t)(y + 14), 11, asideMarkInk(i));
            for (uint8_t k = 0; k <= i && y + 78 < by; k++)
                _fill((int16_t)(cx - 7), (int16_t)(y + 32 + k * 7), 14, 5, asideMarkInk(i));
        }
    _cmdButton(kPad, by, w, 48, "Einteilen", Btn::Primary, deal);
}

inline void HubUi::_drawCrash(const HubView& v) {
    using Game = HubAsideView::Game;
    const HubAsideView& a = v.aside;
    const bool side = W > HubBoard::kWidth;
    const int16_t w = W - 2 * kPad, by = _tabY - 54, y0 = kBodyY + 52;
    const HubCmd go = _cmd(HubCmd::Kind::AsideCrash, _asideMin);
    char buf[64];
    _asideHead("Farben-Crash");
    if (a.game == Game::Crash || a.game == Game::Over) {
        // Halfway between the head and the button.
        const int16_t cy = (int16_t)((y0 + by) / 2 + 6), ty = (int16_t)(y0 + (side ? 14 : 30));
        snprintf(buf, sizeof(buf), "%u", a.total);
        _textC(kFontHuge, W / 2, cy + 20, buf, _c.text);
        _textC(kFontHead, W / 2, cy + 50, "Treffer", _c.text2);
        if (a.game == Game::Crash) {
            snprintf(buf, sizeof(buf), "noch %u:%02u", a.leftS / 60, a.leftS % 60);
            _textC(kFontHead, W / 2, ty, buf, _c.text2);
            _cmdButton(kPad, by, w, 48, "Beenden", Btn::Secondary, _cmd(HubCmd::Kind::AsideStop));
            return;
        }
        snprintf(buf, sizeof(buf),
                 a.minutes == 1 ? "%u Buzzer, %u Minute" : "%u Buzzer, %u Minuten", a.players,
                 a.minutes);
        _textC(kFontBody, W / 2, ty, buf, _c.text2);
        const int16_t bw = (int16_t)((w - 8) / 2);
        _cmdButton(kPad, by, bw, 48, "Nochmal", Btn::Secondary, go);
        _button((int16_t)(kPad + bw + 8), by, bw, 48, "Fertig", Btn::Primary, Act::AsideDone);
        return;
    }
    if (_asideCalls(v, Game::Crash, go)) return;
    static const char* const kNames[3] = {"1 Minute", "2 Minuten", "3 Minuten"};
    _label(kPad, y0 + 12, "WIE LANGE?");
    _asideFields(y0 + 22, w, 3, (uint8_t)(_asideMin - 1), kNames, Act::AsideSet, 0x11);
    _wrap(kFontBody, kPad, y0 + 92, w, 22,
          "Zwei mit derselben Farbe stoßen ihre Buzzer sanft aneinander und bekommen beide eine "
          "neue. Wie viele Treffer schafft ihr zusammen?",
          _c.text2);
    _cmdButton(kPad, by, w, 48, "Starten", Btn::Primary, go);
}

}  // namespace display
