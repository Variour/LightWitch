#pragma once
// The Schnellstart (#582, docs/hub.md "Schnellstart"): members of HubUi in a
// file of their own (included at the end of HubUi.h). Which step is due says
// HubStart; what lies on the SD card for the laptop says HubStartCard.

#include "HubUi.h"

namespace display {

inline const char* HubUi::_startName(StartPath p, bool full) {
    switch (p) {
        case StartPath::Hub:
            return full ? "Quiz hier am Hub" : "Quiz am Hub";
        case StartPath::Slides:
            return "Mit PowerPoint";
        case StartPath::Quiz:
            return full ? "Eigenes Quiz am Laptop" : "Quiz am Laptop";
        case StartPath::Devkit:
            return full ? "Selbst programmieren" : "Programmieren";
        default:
            return "Schnellstart";
    }
}

inline StartIn HubUi::_startIn(const HubView& v) const {
    StartIn in;
    in.laptop = v.laptop;
    in.atLaptop = v.cardAtLaptop;
    in.program = v.console || v.consoleWaits;
    in.session = v.session;
    in.own = v.local || !v.console;
    in.round = v.type != game::RoundType::Idle;
    in.in = v.present;
    in.out = _notIn(v);
    return in;
}

// Every frame: the guide goes on by itself, also while its sheet is closed.
inline void HubUi::_followStart(const HubView& v) {
    if (v.role == game::kHubRoleTutor) {
        _start.leave();
        if (_sheet == Sheet::Start) _closeAll();
        return;
    }
    // A program that spoke once is on the laptop.
    if (_start.running() && (v.console || v.consoleWaits)) _startHas = true;
    const HubBattery::State bat = _ownBattery();
    if (v.laptop || !bat.known || !bat.r.usb)
        _startUsbAt = 0;
    else if (!_startUsbAt)
        _startUsbAt = _now ? _now : 1;
    if (_start.tick(_startIn(v), _now) == HubStart::Move::End) _startEnds();
}

// The first question is on, or "Fertig": Jetzt shows what comes.
inline void HubUi::_startEnds() {
    uint8_t n = 0;
    for (uint8_t i = 0; i < _depth; i++)
        if (_stack[i] != Sheet::Start) _stack[n++] = _stack[i];
    _depth = n;
    if (_sheet != Sheet::Start) return;
    _closeAll();
    _makeBig(Zone::Now);
}

inline void HubUi::_startAct(const HubView& v, StartDo d, uint8_t a) {
    const StartIn in = _startIn(v);
    HubStart::Move m = HubStart::Move::None;
    switch (d) {
        case StartDo::Pick:
            _startHas = _startOut = false;
            _start.pick((StartPath)a, in);
            break;
        case StartDo::Back:
            if (!_start.back(in)) _start.leave();
            _startHas = false;
            break;
        case StartDo::Has:  // the files are at the laptop from the last time
            _startHas = true;
            m = _start.next(in);
            break;
        case StartDo::Out:  // C5: the card is in the laptop's reader
            _startOut = true;
            m = _start.next(in);
            break;
        case StartDo::In:  // C5: and back, which the hub does not notice
            _startOut = false;
            _push(_cmd(HubCmd::Kind::SdRemount));
            break;
        case StartDo::Next:
            m = _start.next(in);
            break;
    }
    if (m == HubStart::Move::End) _startEnds();
}

// ── The way in ───────────────────────────────────────────────────────────────

// The row on Bereit and in Einstellungen: the path taken up again at its step.
inline void HubUi::_startTile(const HubView& v, int16_t y) {
    char buf[64];
    const int16_t w = (int16_t)(W - 2 * kPad);
    const bool on = !v.session || _start.running();
    if (v.role == game::kHubRoleTutor)
        strlcpy(buf, "am Haupt-Hub", sizeof(buf));
    else if (!on)
        strlcpy(buf, "nach der Sitzung", sizeof(buf));
    else if (_start.running())
        snprintf(buf, sizeof(buf), "%s, Schritt %u von %u", _startName(_start.path(), false),
                 _start.index() + 1, _start.count());
    else
        strlcpy(buf, "Mit oder ohne Laptop", sizeof(buf));
    if (!on || v.role == game::kHubRoleTutor) {
        _panel(kPad, y, w, kRowH);
        _label(kPad + 12, y + 17, "SCHNELLSTART");
        _textL(kFontSmall, kPad + 12, y + 34, buf, _c.muted);
        return;
    }
    _tileGround(kPad, y, w);
    _tileText(kPad, y, w, kPad + 12, "SCHNELLSTART", buf, _c.muted, _c.text, Act::Sheet,
              (uint8_t)Sheet::Start);
}

// ── The sheet ────────────────────────────────────────────────────────────────

inline void HubUi::_drawStart(const HubView& v) {
    if (_start.running()) return _drawStartStep(v);
    _title(_startName(StartPath::None, true), true);
    const bool side = W > HubBoard::kWidth;
    _textL(kFontBody, kPad, kBodyY + 62, "Was hast du vor?", _c.text2);
    static const char* const kWhat[kStartPaths] = {
        "Ohne Laptop, in drei Schritten", "Fragen in deinen Folien",
        "Mit Fragen, die du selbst schreibst", "DevKit für dein Programm"};
    const int16_t w = side ? (int16_t)((W - 2 * kPad - 8) / 2) : (int16_t)(W - 2 * kPad),
                  h = side ? 74 : 72, y0 = (int16_t)(kBodyY + 78);
    for (uint8_t i = 0; i < kStartPaths; i++) {
        const StartPath p = (StartPath)(i + 1);
        const int16_t x = side ? (int16_t)(kPad + i % 2 * (w + 8)) : kPad,
                      y = (int16_t)(y0 + (side ? i / 2 : i) * (h + 8));
        const int16_t cy = (int16_t)(y + h / 2), tx = (int16_t)(x + 64);
        _panel(x, y, w, h, _pressed(x, y, w, h));
        _startGlyph((int16_t)(x + 34), cy, p);
        char what[48];
        strlcpy(what, kWhat[i], sizeof(what));
        const char* name = _startName(p, !side);
        const int16_t tw = (int16_t)(x + w - 24 - tx);
        const bool two = _w(kFontSmall, what) > tw;
        _textL(kFontBodyBold, tx, (int16_t)(cy - (two ? 13 : 4)), name, _c.text);
        _wrap(kFontSmall, tx, (int16_t)(cy + (two ? 5 : 16)), tw, 17, what, _c.text2);
        _tri((int16_t)(x + w - 12), cy, 1, 8, _c.muted);
        _hit(x, y, w, h, Act::Start, (uint8_t)((uint8_t)StartDo::Pick << 4 | (uint8_t)p));
    }
}

// What a path is about, 44 px wide: the hub, slides, a list, brackets.
inline void HubUi::_startGlyph(int16_t cx, int16_t cy, StartPath p) {
    if (p == StartPath::Hub) return _startHub(cx, cy, 44);
    if (p == StartPath::Devkit) {
        for (int8_t s = -1; s <= 1; s += 2) {
            _stroke(cx + s * 9, cy - 10, cx + s * 18, cy, 2.6f, _c.text2);
            _stroke(cx + s * 18, cy, cx + s * 9, cy + 10, 2.6f, _c.text2);
        }
        return _stroke(cx + 4, cy - 12, cx - 4, cy + 12, 2.6f, _c.text2);
    }
    _startLaptop(cx, cy, 44);
    if (p == StartPath::Slides) return _tri(cx, cy - 5, 1, 13, _c.text2);
    for (int8_t i = 0; i < 3; i++) {
        _fill(cx - 10, cy - 13 + i * 7, 3, 3, _c.text2);
        _fill(cx - 4, cy - 13 + i * 7, 14, 3, _c.text2);
    }
}

// The hub from the front, h px high, and a laptop, w px wide.
inline void HubUi::_startHub(int16_t cx, int16_t cy, int16_t h) {
    const int16_t w = (int16_t)(h * 2 / 3), x = (int16_t)(cx - w / 2), y = (int16_t)(cy - h / 2);
    _frame->fillRoundRect(x, y, w, h, 5, _c.text2);
    _fill(x + 3, y + 4, w - 6, h - 8, _c.bg);
    _fill(x + 6, y + 8, w - 12, h / 4, _c.line2);
    _fill(x + 6, y + h - 14, w - 12, 6, _c.muted);
}
inline void HubUi::_startLaptop(int16_t cx, int16_t cy, int16_t w) {
    const int16_t sw = (int16_t)(w * 4 / 5), sh = (int16_t)(w * 11 / 20),
                  x = (int16_t)(cx - sw / 2), y = (int16_t)(cy - sh / 2 - w / 10);
    _frame->fillRoundRect(x, y, sw, sh, 4, _c.text2);
    _fill(x + 3, y + 3, sw - 6, sh - 6, _c.bg);
    _frame->fillRoundRect(cx - w / 2, y + sh + 2, w, w / 11 + 1, 2, _c.text2);
}
// An SD card, 26 x 34.
inline void HubUi::_startCardPic(int16_t cx, int16_t cy, uint16_t c) {
    const float x = cx - 13, y = cy - 17;
    const float p[10] = {x, y + 9, x + 9, y, x + 26, y, x + 26, y + 34, x, y + 34};
    _poly(p, 5, c);
    for (uint8_t i = 0; i < 4; i++) _fill((int16_t)(x + 9 + i * 4), (int16_t)(y + 3), 2, 7, _c.bg);
}

// The hub and the laptop with what goes between them, in the middle of the
// box; done: the laptop shows the tick.
inline void HubUi::_startScene(StartStep s, bool done, int16_t x, int16_t y, int16_t w, int16_t h) {
    static constexpr uint16_t kCable = hex565(0x3f7fe0);
    const bool program = s == StartStep::Program || s == StartStep::Begin;
    const int16_t cy = (int16_t)(y + h / 2), hx = (int16_t)(x + w / 2 - 88),
                  lx = (int16_t)(x + w / 2 + 62);
    if (h < 74) return;  // no room beside the words
    if (program) {
        _startLaptop((int16_t)(x + w / 2), cy, 118);
        const int16_t sy = (int16_t)(cy - 12);
        if (done)
            _disc((int16_t)(x + w / 2), sy, 17, _c.right),
                _check((int16_t)(x + w / 2), sy, 20, _c.text);
        else
            _tri((int16_t)(x + w / 2), sy, 1, 26, _c.text2);
        return;
    }
    _startHub(hx, cy, 74);
    _startLaptop(lx, cy, 104);
    if (done)
        _disc(lx, (int16_t)(cy - 10), 15, _c.right), _check(lx, (int16_t)(cy - 10), 18, _c.text);
    const int16_t x0 = (int16_t)(hx + 25), x1 = (int16_t)(lx - 52);
    if (s == StartStep::Cable) {
        // From the hub's USB port at the bottom to the laptop's side.
        const int16_t by = (int16_t)(cy + 24);
        _frame->fillRoundRect(x0, by - 5, 10, 10, 2, kCable);
        _stroke(x0 + 10, by, x1 - 14, by, 4, kCable);
        _frame->fillRoundRect(x1 - 16, by - 5, 12, 10, 2, kCable);
        if (!done) _tri((int16_t)(x1 - 14), (int16_t)(by - 18), 1, 10, _c.muted);
    } else {
        const int16_t mx = (int16_t)((x0 + x1) / 2);
        _startCardPic((int16_t)(mx - 8), cy, kCable);
        _tri((int16_t)(mx + 18), cy, 1, 11, _c.muted);
    }
}

// The files to double-click, one a system; in a narrow box the name under it.
inline void HubUi::_startFiles(const StartCard& c, int16_t x, int16_t y, int16_t w) {
    static const char* const kSys[StartCard::kSystems] = {"Mac", "Windows", "Linux"};
    const bool under = w < 240;
    const int16_t row = under ? 35 : 26, nx = (int16_t)(x + (under ? 12 : 82)),
                  nw = (int16_t)(x + w - 10 - nx);
    uint8_t n = 0;
    for (uint8_t i = 0; i < StartCard::kSystems; i++) n = (uint8_t)(n + (c.start[i][0] != 0));
    _panel(x, y, w, (int16_t)(n * row + 12));
    int16_t ry = (int16_t)(y + (under ? 18 : 25));
    for (uint8_t i = 0; i < StartCard::kSystems; i++) {
        if (!c.start[i][0]) continue;
        char f[sizeof(c.start[0]) + 3];
        strlcpy(f, c.start[i], sizeof(f) - 3);
        const AaFont& font = _w(kFontBodyBold, f) <= nw ? kFontBodyBold : kFontSmall;
        _fitText(font, f, nw);
        _textL(kFontSmall, x + 12, ry, kSys[i], _c.muted);
        _textL(font, nx, (int16_t)(ry + (under ? 17 : 0)), f, _c.text);
        ry = (int16_t)(ry + row);
    }
}

inline void HubUi::_drawStartStep(const HubView& v) {
    static const StartCard kNone;
    const StartCard& card = _look ? _look->start() : kNone;
    const StartIn in = _startIn(v);
    const StartPath path = _start.path();
    const StartStep s = _start.step();
    const bool side = W > HubBoard::kWidth, done = _start.done(in);
    const bool runs = v.session && in.own;
    uint16_t awake = 0;
    const uint16_t near = _nearCount(v, awake);

    // What the step says and its key.
    enum class Pic : uint8_t { None, Scene, Wake, Press, Keys, Files };
    Pic pic = Pic::Scene;
    char head[64] = "", text[320] = "", key[32] = "Weiter";
    Btn style = Btn::Secondary;
    Act act = Act::Start;
    uint8_t arg = (uint8_t)((uint8_t)StartDo::Next << 4);
    HubCmd cmd = {};
    auto say = [&](const char* h, const char* t) {
        strlcpy(head, h, sizeof(head));
        strlcpy(text, t, sizeof(text));
    };
    auto send = [&](const char* k, const HubCmd& c, bool on = true) {
        strlcpy(key, k, sizeof(key));
        style = on ? Btn::Primary : Btn::Off;
        act = Act::Cmd;
        cmd = c;
    };
    auto go = [&](const char* k, StartDo d, Btn b = Btn::Primary) {
        strlcpy(key, k, sizeof(key));
        style = b;
        arg = (uint8_t)((uint8_t)d << 4);
    };
    // A second way beside the step's key.
    const char* also = nullptr;
    StartDo alsoDo = StartDo::Next;
    bool laptopKey = false;

    switch (s) {
        case StartStep::Wake:
            pic = Pic::Wake;
            if (done) {
                say("Die Sitzung läuft", "");
                go("Weiter", StartDo::Next, Btn::Secondary);
                pic = Pic::None;
            } else if (_noKey(v)) {
                say("Erst das Funknetz",
                    v.netOther ? "In der Nähe funkt schon ein Netz. Nimm diesen Hub dort auf: am "
                                 "anderen Hub unter Geräte, Gerät aufnehmen."
                               : "Die Buzzer hören auf diesen Hub, sobald er ein Netz hat.");
                pic = Pic::None;
                if (v.netOther) {
                    strlcpy(key, "Mehr zum Netz", sizeof(key));
                    act = Act::Sheet, arg = (uint8_t)Sheet::Net;
                } else {
                    send("Netz einrichten", _cmd(HubCmd::Kind::NetSetup));
                }
            } else if (v.updating) {
                say("Update läuft",
                    "Der Hub startet danach neu. Öffne den Schnellstart dann noch einmal.");
                pic = Pic::None;
                send("Sitzung starten", _cmd(HubCmd::Kind::SessionStart), false);
            } else if (v.otherMain) {
                say("Zwei Haupt-Hubs", "In Jetzt legst du fest, welcher Hub führt.");
                pic = Pic::None;
                strlcpy(key, "Zu Jetzt", sizeof(key));
                style = Btn::Primary, act = Act::Zone, arg = (uint8_t)Zone::Now;
            } else {
                if (near)
                    hubknown::awake(near, awake, v.known, head, sizeof(head));
                else
                    strlcpy(head, "Buzzer wecken", sizeof(head));
                if (near) strlcpy(text, "Sind alle wach? Dann starte die Sitzung.", sizeof(text));
                send("Sitzung starten", _cmd(HubCmd::Kind::SessionStart), near > 0);
            }
            break;
        case StartStep::Join: {
            const uint16_t all = (uint16_t)(in.in + in.out);
            if (!all) {
                say("Buzzer wecken", "");
                pic = Pic::Wake;
            } else {
                pic = Pic::Press;
                say(done ? "Alle sind dabei" : "Alle drücken den Großen Knopf",
                    _start.last()
                        ? "Die erste Frage kommt vom Laptop. Dann zeigt der Hub die Runde."
                    : done ? ""
                           : "So kommt jeder Buzzer in die Sitzung, auch später noch.");
            }
            // Waiting is the step: a key to go on early, no more.
            go(_start.last() ? "Fertig" : "Weiter", StartDo::Next,
               in.in ? Btn::Secondary : Btn::Off);
            break;
        }
        case StartStep::Ask:
            pic = Pic::Keys;
            if (v.quizState == 2) {
                say("Die erste Frage",
                    "Der Hub nimmt eine von der SD-Karte. Lies sie vor, alle antworten am Kreuz.");
                send("Frage stellen", _cmd(HubCmd::Kind::QuizStart, v.quizCat));
            } else {
                say("Die erste Frage",
                    "Stell eine Frage mit vier Antworten: Hoch, Rechts, Runter und Links. Alle "
                    "antworten am Kreuz.");
                send("Frage starten", _startCmd(v, HubPreset::Choice4, true));
            }
            if (!v.leads && !v.local) style = Btn::Off;
            break;
        case StartStep::Cable: {
            if (done)
                say("Laptop gefunden", "");
            else if (_startUsbAt && _now - _startUsbAt > 5000)
                say("Es kommt nur Strom an",
                    "Nimm das blaue Datenkabel und steck es direkt in den Laptop.");
            else
                say("Hub an den Laptop stecken",
                    "Nimm das blaue Datenkabel. Sobald der Laptop den Hub findet, geht es hier "
                    "weiter.");
            break;
        }
        case StartStep::Files:
            also = "Schon kopiert", alsoDo = StartDo::Has;
            if (done) {
                say("Der Laptop hat die SD-Karte", "");
                also = nullptr;
            } else if (runs) {
                say("Dateien für den Laptop",
                    "Sie liegen auf der SD-Karte. Der Laptop bekommt sie nach der Sitzung.");
                go("An Laptop", StartDo::Next, Btn::Off);
            } else if (!_usbDrive) {
                say("SD-Karte in den Laptop",
                    "Nimm sie aus dem Hub und steck sie am Laptop in einen Kartenleser. Darauf "
                    "liegen die Dateien.");
                go("Sie steckt", StartDo::Out);
            } else if (v.cardOffer) {
                say("Dateien für den Laptop",
                    "Sie liegen auf der SD-Karte. Der Laptop zeigt sie gleich als Laufwerk und "
                    "kann nur lesen.");
                laptopKey = true;
            } else if (!v.groupCard && !v.sdState) {
                say("Keine SD-Karte im Hub",
                    "Darauf liegen die Dateien für den Laptop. Steck sie in den Hub.");
                send("Neu einlesen", _cmd(HubCmd::Kind::SdRemount));
            } else {
                say("Dateien für den Laptop", "Einen Moment, der Hub sucht den Laptop.");
                go("An Laptop", StartDo::Next, Btn::Off);
            }
            break;
        case StartStep::Program: {
            const bool drive = (v.cardAtLaptop || _startOut) && !_startHas;
            char where[56] = "";
            if (done) {
                say("Verbunden", "Das Programm am Laptop spricht mit dem Hub.");
            } else if (const char* fit = _fitWords(v)) {
                say("Die Versionen passen nicht", fit);
            } else if (!_startHas && card.files()) {
                if (card.folder[0]) snprintf(where, sizeof(where), ", Ordner %s", card.folder);
                snprintf(text, sizeof(text),
                         "Am Laptop im Laufwerk der SD-Karte%s. Lass das Kabel "
                         "stecken, bis es hier weitergeht.",
                         where);
                strlcpy(head, "Datei doppelklicken", sizeof(head));
                pic = Pic::Files;
            } else if (card.again[0]) {
                snprintf(text, sizeof(text),
                         "Am Laptop: %s. Sobald es den Hub findet, geht es hier weiter.",
                         card.again);
                strlcpy(head, "Programm starten", sizeof(head));
            } else if (path == StartPath::Devkit) {
                say("Brücke starten",
                    "Sie verbindet dein Programm mit den Buzzern. Sobald sie den Hub findet, geht "
                    "es hier weiter.");
            } else {
                say("Programm starten",
                    drive ? "Du findest es am Laptop im Laufwerk der SD-Karte. Sobald es den Hub "
                            "findet, geht es hier weiter."
                          : "Sobald das Programm am Laptop den Hub findet, geht es hier weiter.");
            }
            break;
        }
        case StartStep::Begin: {
            const char* then = card.after(path);
            if (done && !_start.last()) {
                say("Die Sitzung läuft", "Der Laptop führt sie.");
            } else if (path == StartPath::Slides) {
                say("Präsentation starten",
                    then[0] ? then
                            : "Öffne deine Folien am Laptop und starte sie. Der Laptop startet "
                              "dann die Sitzung.");
            } else if (path == StartPath::Quiz) {
                say("Quiz am Laptop starten",
                    then[0] ? then
                            : "Schreib deine Fragen am Laptop oder wähle fertige. Starte dort "
                              "die Sitzung.");
            } else {
                say("Spielwiese öffnen",
                    then[0] ? then : "Öffne am Laptop im Browser http://127.0.0.1:8737.");
                strlcat(text, " Sie zeigt jeden Tastendruck, dein Programm bekommt dasselbe.",
                        sizeof(text));
                go("Fertig", StartDo::Next);
            }
            // C5: the card comes back, and only the hand says so.
            if (_startOut) {
                strlcat(text, " Die SD-Karte kann zurück in den Hub.", sizeof(text));
                also = "SD-Karte ist zurück", alsoDo = StartDo::In;
            }
            break;
        }
        default:
            break;
    }

    // The path and where it stands: a mark a step.
    char num[24];
    _title(_startName(path, false), true);
    snprintf(num, sizeof(num), "SCHRITT %u VON %u", _start.index() + 1, _start.count());
    const int16_t ny = (int16_t)(kBodyY + 58), mx = (int16_t)(kPad + _w(kFontLabel, num, 1) + 12),
                  mw = (int16_t)((W - kPad - mx + 6) / _start.count());
    _label(kPad, ny, num);
    for (uint8_t i = 0; i < _start.count(); i++)
        _fill((int16_t)(mx + i * mw), ny - 7, mw - 6, 4,
              i < _start.index()    ? _c.right
              : i == _start.index() ? _c.text
                                    : _c.line2);

    // The words; in Querformat the picture beside them.
    const int16_t bh = side ? 46 : 52, by = (int16_t)(_tabY - bh - 10);
    const bool tall = pic == Pic::Wake && !near;
    const int16_t tw = side && !tall && pic != Pic::None ? 226 : (int16_t)(W - 2 * kPad);
    int16_t y = (int16_t)(kBodyY + (side ? 86 : 92));
    if (done) {
        _disc(kPad + 11, y - 7, 11, _c.right);
        _check(kPad + 11, y - 7, 13, _c.text);
    }
    const int16_t hx = done ? (int16_t)(kPad + 30) : kPad, hw = (int16_t)(tw - (hx - kPad));
    y = _wrap(kFontHead, hx, y, hw, 22, head, _c.text);
    if (text[0]) y = _wrap(kFontBody, kPad, (int16_t)(y + 4), tw, 21, text, _c.text2);
    const int16_t px = side && tw < 300 ? (int16_t)(kPad + tw + 12) : kPad,
                  pw = (int16_t)(W - kPad - px),
                  py = px > kPad ? (int16_t)(kBodyY + 68) : (int16_t)(y - 10),
                  ph = (int16_t)(by - 8 - py);
    switch (pic) {
        case Pic::Scene:
            _startScene(s, done, px, py, pw, ph);
            break;
        case Pic::Files:
            _startFiles(card, px, px > kPad ? (int16_t)(py + 4) : py, pw);
            break;
        case Pic::Wake:
            _wakeHelp(v, px, py, pw, ph);
            break;
        case Pic::Press:
        case Pic::Keys: {
            // The buzzer with the keys that count, beside it how many are in.
            const bool press = pic == Pic::Press;
            float k = ph / 122.0f;
            if (k > 1.4f) k = 1.4f;
            const int16_t bw = (int16_t)(66 * k), bx = (int16_t)(px + (press ? 14 : (pw - bw) / 2));
            _buzzerPic(bx, (int16_t)(py + (ph - 120 * k) / 2), k, press ? 0 : 0x0F, press);
            if (!press) break;
            char n[16];
            const int16_t cx = (int16_t)((bx + bw + px + pw) / 2), cy = (int16_t)(py + ph / 2);
            snprintf(n, sizeof(n), "%u", in.in);
            _textC(kFontHuge, cx, (int16_t)(cy + 10), n, done ? _c.rightHi : _c.text);
            snprintf(n, sizeof(n), "von %u dabei", (unsigned)(in.in + in.out));
            _textC(kFontBody, cx, (int16_t)(cy + 36), n, _c.text2);
            break;
        }
        case Pic::None:
            break;
    }

    // Zurück, perhaps a second way, the step's key.
    const bool down = _pressed(kPad, by, 48, bh);
    _frame->fillRoundRect(kPad, by, 48, bh, kRadius, down ? _c.line2 : _c.line);
    _tri(kPad + 23, by + bh / 2, 3, 13, _c.text);
    _hit(kPad, by, 48, bh, Act::Start, (uint8_t)((uint8_t)StartDo::Back << 4));
    int16_t x = kPad + 56, w = (int16_t)(W - kPad - x);
    if (also) {
        const int16_t aw = (int16_t)((w - 8) / 2);
        _button(x, by, aw, bh, also, Btn::Secondary, Act::Start, (uint8_t)((uint8_t)alsoDo << 4));
        x = (int16_t)(x + aw + 8), w = (int16_t)(w - aw - 8);
    }
    if (laptopKey) return _laptopButton(v, x, by, w, bh, Btn::Primary);
    if (done && !_start.last()) style = Btn::Secondary;
    if (Hit* t = _button(x, by, w, bh, key, style, act, arg))
        if (act == Act::Cmd) t->cmd = cmd;
}

}  // namespace display
