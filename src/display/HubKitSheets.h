#pragma once
// The hub in a lent kit (docs/hub.md): no buzzer awake, dim and off by
// itself, Ausschalten, Einstellungen > Mehr with Datum und Uhrzeit and
// Diagnose speichern. Members of HubUi in a file of their own (included at
// the end of HubUi.h); what they decide and say comes from HubKnown.h,
// HubSleep.h, HubDate.h and HubDiag.h.

#include "HubUi.h"

namespace display {

// ── Kein Buzzer wach ─────────────────────────────────────────────────────────

// A device this hub can start with; the hubs in reach are not in v.dev.
inline uint16_t HubUi::_nearCount(const HubView& v, uint16_t& buzzers) {
    uint16_t near = 0;
    buzzers = 0;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const HubDev& d = v.dev[i];
        if (d.state == HubDev::State::Gone || d.state == HubDev::State::Elsewhere || d.feedback())
            continue;
        near++;
        if (!d.reported || d.ident.board == caps::kBoardBuzzerRev1 ||
            d.ident.board == caps::kBoardBuzzerRev2)
            buzzers++;
    }
    return near;
}

// A buzzer upright, k px per mm, with its Ein-Taste in the accent and an
// arrow to it: at the right edge on Rev 1, at the top beside the USB-C port
// on Rev 2. x/y: the body's top left; shaft: the arrow's, 0 = its head only.
inline void HubUi::_wakePic(int16_t x, int16_t y, float k, bool rev2, int16_t shaft) {
    constexpr float kW = 65.2f;
    _buzzerPose(x, y, k, false, 0, false, rev2 ? (uint8_t)(kSideHelp | kSideBright) : 0);
    const int16_t len = (int16_t)lroundf(fmaxf(13 * k, 12)),
                  thick = (int16_t)lroundf(fmaxf(4 * k, 4)), head = 11;
    if (rev2) {
        const int16_t cx = (int16_t)lroundf(x + 45.9f * k), tip = (int16_t)(y - thick / 2 - 4);
        _frame->fillRoundRect((int16_t)(cx - len / 2), (int16_t)(y - thick / 2 - 1), len,
                              (int16_t)(thick + 1), 1, _c.accent);
        _tri(cx, tip - head / 2.0f, 2, head, _c.accent);
        _fill((int16_t)(cx - 2), (int16_t)(tip - head - shaft), 4, shaft, _c.accent);
    } else {
        const int16_t cy = (int16_t)lroundf(y + 42 * k), ex = (int16_t)lroundf(x + kW * k),
                      tip = (int16_t)(ex + thick / 2 + 4);
        _frame->fillRoundRect((int16_t)(ex - thick / 2), (int16_t)(cy - len / 2),
                              (int16_t)(thick + 1), len, 1, _c.accent);
        _tri(tip + head / 2.0f, cy, 3, head, _c.accent);
        _fill((int16_t)(tip + head), (int16_t)(cy - 2), shaft, 4, _c.accent);
    }
}

// How a buzzer wakes, in x/y/w/h: the sentence and the picture of the build
// this hub knows, of both without one; beside each other where it is wide.
// A low box gets the small type and the upper half of the buzzer. foot: px
// under the sentence beside the picture that stay free for a button.
inline void HubUi::_wakeHelp(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                             int16_t foot) {
    const bool wide = w > h * 2, small = h < (wide ? 110 + foot : 200);
    const AaFont& f = small ? kFontSmall : kFontBody;
    const int16_t tw = wide ? (int16_t)(w * 9 / 20) : w, line = small ? 18 : 22;
    int16_t ty = y;
    if (wide)  // in the middle beside the picture
        ty = (int16_t)(y + (h - foot - line * _wrapN(f, tw, hubknown::kWake)) / 2);
    const int16_t end =
        (int16_t)(_wrap(f, x, (int16_t)(ty + 16), tw, line, hubknown::kWake, _c.text2) - 10);
    if (wide)
        x = (int16_t)(x + tw + 12), w = (int16_t)(w - tw - 12);
    else
        h = (int16_t)(h - (end - y)), y = end;
    _wakePics(v, x, y, w, h);
}

// The pictures alone.
inline void HubUi::_wakePics(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    constexpr float kW = 65.2f, kH = 118.2f, kHalf = 62;
    const uint8_t boards = v.knownBoards ? v.knownBoards : HubKnown::kRev1 | HubKnown::kRev2;
    const uint8_t n = boards == (HubKnown::kRev1 | HubKnown::kRev2) ? 2 : 1;
    const int16_t caption = 20, cw = (int16_t)(w / n), shaft = h < 120 ? 0 : 9,
                  arrow = (int16_t)(19 + shaft);  // px beside it
    const float across = (cw - 2 * arrow) / kW;
    float k = fminf((h - caption - arrow) / (kH + 3), across), show = kH + 3;
    if (k < 0.55f) show = kHalf, k = fminf((h - caption - arrow) / kHalf, across);
    if (k > 1.5f) k = 1.5f;
    const int16_t ph = (int16_t)(show * k),
                  top = (int16_t)(y + (h - ph - arrow - caption) / 2 + arrow);
    const int16_t vx = _vx, vy = _vy, x0 = _v0x, y0 = _v0y, x1 = _v1x, y1 = _v1y;
    const int16_t cut = (int16_t)(top + ph + vy);
    for (uint8_t i = 0; i < n; i++) {
        const bool rev2 = n == 2 ? i == 1 : boards == HubKnown::kRev2;
        const int16_t cx = (int16_t)(x + i * cw + cw / 2);
        _view(vx, vy, x0, y0, x1, cut < y1 ? cut : y1);
        _wakePic((int16_t)(cx - kW * k / 2), top, k, rev2, shaft);
        _view(vx, vy, x0, y0, x1, y1);
        _textC(kFontSmall, cx, (int16_t)(top + ph + 16),
               rev2 ? hubknown::kKeyRev2 : hubknown::kKeyRev1, _c.text);
    }
}

// Jetzt without a session and without a device in reach: what to do first.
// "Sitzung starten" comes with the first device.
inline void HubUi::_drawNoBuzzer(const HubView& v) {
    _colsEnd();
    const bool wide = W > HubBoard::kWidth;
    // Feedback-Buzzers may be awake: they are in the strip, but not free.
    bool taken = false;
    for (uint8_t i = 0; i < v.devCount; i++)
        taken |= v.dev[i].feedback() && v.dev[i].state != HubDev::State::Gone;
    _textL(kFontTitle, kPad, (int16_t)(kBodyY + (wide ? 34 : 40)),
           taken && !v.searching ? "Kein freier Buzzer" : hubknown::title(v.searching), _c.text);
    // The SD card's ways stay: Protokoll, and "An Laptop" on the cable;
    // without a laptop the Schnellstart (#582).
    int16_t end = (int16_t)(_tabY - 8);
    const bool drive = v.cardOffer || !v.laptop, log = v.groupCard;
    auto second = [&](int16_t x, int16_t y, int16_t w, int16_t h) {
        if (v.cardOffer) return _laptopButton(v, x, y, w, h);
        _button(x, y, w, h, "Schnellstart", Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Start);
    };
    if (wide && (drive || log)) {
        const int16_t bw = 112, bx = (int16_t)(W - kPad - bw), by = (int16_t)(kBodyY + 8);
        if (log) _button(bx, by, bw, 40, "Protokoll", Btn::Secondary, Act::Log);
        if (drive) second(log ? (int16_t)(bx - bw - 8) : bx, by, bw, 40);
    } else if (drive || log) {
        const int16_t by = (int16_t)(_tabY - kRowH - 8), full = (int16_t)(W - 2 * kPad),
                      half = (int16_t)((full - 8) / 2);
        end = (int16_t)(by - 8);
        if (log)
            _button(kPad, by, drive ? half : full, kRowH, "Protokoll", Btn::Secondary, Act::Log);
        if (drive) second(log ? (int16_t)(kPad + half + 8) : kPad, by, log ? half : full, kRowH);
    }
    // Feedback counts on: its buzzers may be the only ones awake. Else the
    // way for a kit that comes without its hub (#586): under the sentence,
    // in Hochformat under the pictures.
    const bool aside = _asideOn(v), under = wide && !aside;
    const int16_t top = (int16_t)(kBodyY + (wide ? 56 : 50)), full = (int16_t)(W - 2 * kPad);
    if (!under) end = (int16_t)(end - kRowH - 8);
    _wakeHelp(v, kPad, top, full, (int16_t)(end - top), under ? kRowH + 6 : 0);
    if (aside)
        _asideTile(v, kPad, (int16_t)(end + 8), full);
    else
        _moveButton(v, kPad, wide ? (int16_t)(end - kRowH) : (int16_t)(end + 8),
                    wide ? (int16_t)(full * 9 / 20) : full, kRowH);
}

// ── Dimmen und von selbst aus (HubSleep.h) ───────────────────────────────────

// From the loop (publish): what keeps the hub awake.
inline void HubUi::_sleepFeed(const HubView& v) {
    HubSleep::In in;
    in.session = v.session;
    in.round = _roundRuns(v);
    in.busy = v.laptop || v.console || v.consoleWaits || v.cardAtLaptop || v.updating ||
              v.resetting() || v.diag == (uint8_t)diag::State::Busy || (v.upd && v.upd->active()) ||
              v.aside.game == HubAsideView::Game::Crash;
    for (uint8_t i = 0; i < v.devCount && !in.busy; i++)
        in.busy = v.dev[i].state == HubDev::State::Updating;
    in.calls = (uint8_t)(v.helpCount + v.callNo);
    portENTER_CRITICAL(&_mux);
    _sleepIn = in;
    portEXIT_CRITICAL(&_mux);
}

// Input task: a finger or a key. true: the display was dark or counted
// down, this touch only wakes it.
inline bool HubUi::_sleepTouch(uint32_t now) {
    const bool woke = _sleep.touch(now);
    if (woke) _sleepShow(now);
    return woke;
}

// Input task, every poll.
inline void HubUi::_sampleSleep(uint32_t now) {
    if (_touchDown || _sleepAgain) _sleep.touch(now);
    _sleepAgain = false;
    portENTER_CRITICAL(&_mux);
    HubSleep::In in = _sleepIn;
    portEXIT_CRITICAL(&_mux);
    const HubBattery::State bat = _ownBattery();
    in.usb = !_usbLost;
    in.cell = bat.known && bat.r.present;
    if (_sleep.tick(in, now) == HubSleep::State::Off && !_pwrOffSent) {
        _pwrOffSent = true;
        _pwrSeq = _pwrSeq + 1;
        _push(_cmd(HubCmd::Kind::PowerOff));
        Logger::i("[hub] nobody used it for %lu min: switching off",
                  (unsigned long)(HubSleep::kOffMs / 60000));
    }
    _sleepShow(now);
}

// Input task: the backlight and what the UI task shows of it.
inline void HubUi::_sleepShow(uint32_t now) {
    using S = HubSleep::State;
    const S s = _sleep.state();
    const uint8_t left = s == S::Last ? _sleep.left(now) : 0;
    if (s == _sleepShown && left == _sleepLeft) return;
    if ((s == S::Dim) != (_sleepShown == S::Dim))
        _board.setBacklight(s == S::Dim ? kDimLight : kBrightness[_brightness]);
    _sleepShown = s;
    _sleepLeft = left;
    _pwrSeq = _pwrSeq + 1;
}

// A ring that runs out over every page and sheet: PWR held, or the last
// minute before the hub goes off by itself.
inline void HubUi::_drawOffRing(const char* title, uint32_t left, uint32_t of, const char* hint,
                                uint16_t ink) {
    const bool wide = W > H;
    // One closed ring, as on the buzzer (owner, 2026-12-15).
    const int16_t cy = wide ? 166 : 250, out = wide ? 80 : 84;
    _textC(kFontTitle, W / 2, wide ? 52 : 120, title, _c.text);
    _arc(W / 2, cy, out, (int16_t)(out - 10), (float)left / of, _c.accent, _c.line);
    char buf[8];
    snprintf(buf, sizeof(buf), "%u", (unsigned)((left + 999) / 1000));
    _textC(kFontHuge, W / 2, (int16_t)(cy + 30), buf, _c.text);
    _textC(kFontBody, W / 2, wide ? 288 : 390, hint, ink);
}

// ── Ausschalten ──────────────────────────────────────────────────────────────

// Alle bedienen > Ausschalten: the devices, and the hub itself, each with
// how it goes on again. The sheet is the question, a tap switches off.
inline void HubUi::_drawSwitchOff(const HubView& v) {
    _title("Ausschalten", true);
    const bool side = W > HubBoard::kWidth;
    const int16_t y0 = (int16_t)(kBodyY + (side ? 52 : 58)), step = 174, bh = 48;
    uint16_t buzzers = 0;
    const bool any = _nearCount(v, buzzers) > 0;
    auto block = [&](int16_t y, const char* head, const char* text, const char* label, bool on,
                     HubCmd::Kind kind) {
        _label(kPad, (int16_t)(y + 18), head);
        _wrap(kFontBody, kPad, (int16_t)(y + 44), (int16_t)(W - 2 * kPad), 22, text, _c.text2);
        _cmdButton(kPad, side ? (int16_t)(_tabY - bh - 10) : (int16_t)(y + step - bh - 16),
                   (int16_t)(W - 2 * kPad), bh, label, on ? Btn::Secondary : Btn::Off, _cmd(kind));
    };
    if (side) _colsBegin(y0);
    block(y0, "ALLE GERÄTE",
          any ? "Geräte auf Akku gehen aus. Zum Einschalten die Ein-Taste etwa 1 Sekunde lang "
                "halten."
              : "Kein Gerät ist wach.",
          "Alle ausschalten", any && !v.session, HubCmd::Kind::AllOff);
    _colRight();
    block(side ? y0 : (int16_t)(y0 + step), "DIESER HUB",
          "Zum Einschalten die PWR-Taste am Hub drücken.", "Hub ausschalten",
          _board.canPowerOff() && !v.session, HubCmd::Kind::PowerOff);
    _colsEnd();
}

// ── Einstellungen > Mehr ─────────────────────────────────────────────────────

inline void HubUi::_drawSettingsMore(const HubView& v, int16_t y) {
    const int16_t y0 = y;
    _startTile(v, y);
    y = (int16_t)(y + kRowStep);
    char buf[40];
    const bool dated = v.clock != (uint8_t)timesync::Source::None;
    if (dated)
        hubdate::shortText(hubdate::local(time(nullptr)), buf, sizeof(buf));
    else
        strlcpy(buf, "fehlt", sizeof(buf));
    _choiceRow(y, "DATUM UND UHRZEIT", buf, dated ? _c.text : _c.accent, RowIcon::Pencil, true,
               Act::Sheet, (uint8_t)Sheet::Clock);
    y = (int16_t)(y + kRowStep + 16);
    _label(kPad, y, "OHNE BERÜHRUNG");
    const HubBattery::State bat = _ownBattery();
    y = _wrap(
        kFontSmall, kPad, (int16_t)(y + 20), (int16_t)(W - 2 * kPad), 18,
        bat.known && bat.r.present
            ? "Nach 10 Minuten wird der Bildschirm dunkel, nach 2 Stunden geht der Hub auf Akku "
              "aus. In einer Sitzung bleibt er an."
            : "Nach 10 Minuten wird der Bildschirm dunkel. Ein Antippen macht ihn wieder hell.",
        _c.text2);
    if (_cols)
        _colRight(), y = (int16_t)(y0 + 14);
    else
        y = (int16_t)(y + 14);
    _label(kPad, y, "ETWAS GEHT NICHT?");
    y = _wrap(kFontSmall, kPad, (int16_t)(y + 20), (int16_t)(W - 2 * kPad), 18,
              "Die Diagnose ist eine Datei für die Fehlersuche, zum Mailen vom Laptop aus. "
              "Antworten, Gruppen und Passwörter stehen nicht darin.",
              _c.text2);
    _button(kPad, (int16_t)(y - 4), (int16_t)(W - 2 * kPad), 44, "Diagnose speichern",
            v.session ? Btn::Off : Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Diag);
    if (v.session) _textL(kFontSmall, kPad, (int16_t)(y + 60), "Erst nach der Sitzung.", _c.muted);
}

// ── Datum und Uhrzeit ────────────────────────────────────────────────────────

// The sheet opens on the hub's time, without one on the day of its firmware.
// ask: over the session that starts, with "Überspringen".
inline void HubUi::_clockOpens(const HubView& v, bool ask) {
    _clkAsk = ask;
    _clkHoldAt = 0;
    _clk = v.clock ? hubdate::local(time(nullptr)) : hubdate::built(__DATE__);
    _clk.second = 0;
}

inline void HubUi::_clockStep(uint8_t a) {
    hubdate::step(_clk, (hubdate::Field)(a >> 1), a & 1 ? 1 : -1);
    _dirty = true;
}

// UI task, every pass: a finger held on + or - goes on.
inline void HubUi::_clockHold() {
    if (!_clkHoldAt) return;
    if (_sheet != Sheet::Clock || !_touchDown) {
        _clkHoldAt = 0;
        return;
    }
    if ((int32_t)(_now - _clkHoldAt) < 0) return;
    _clkHoldAt = _now + kClockRepeatMs;
    if (!_clkHoldAt) _clkHoldAt = 1;
    _clockStep(_clkHeld);
}

inline void HubUi::_clockSend() {
    const uint32_t t = hubdate::epoch(_clk);
    HubCmd c = _cmd(HubCmd::Kind::ClockSet);
    for (uint8_t i = 0; i < 4; i++) c.mac[i] = (uint8_t)(t >> (8 * i));
    _push(c);
    _say("ÜBERNOMMEN");
    _closeSheet();
}

inline void HubUi::_drawClock(const HubView& v) {
    using timesync::Source;
    const Source from = (Source)v.clock;
    const bool side = W > HubBoard::kWidth;
    // Asked at the start, and the laptop has brought the date meanwhile.
    if (_clkAsk && from != Source::None) return _drawPage(v);
    _title("Datum und Uhrzeit", true);
    const int16_t w = (int16_t)(W - 2 * kPad);
    char buf[48];
    if (from >= Source::Peer) {
        const timesync::Civil c = hubdate::local(time(nullptr));
        hubdate::longText(c, buf, sizeof(buf));
        _textL(kFontHead, kPad, kBodyY + 84, buf, _c.text);
        snprintf(buf, sizeof(buf), "%u:%02u Uhr", c.hour, c.minute);
        _textL(kFontHead, kPad, kBodyY + 112, buf, _c.text);
        _wrap(kFontBody, kPad, kBodyY + 148, w, 22,
              from == Source::Ntp ? "Kommt aus dem WLAN und stimmt von selbst."
                                  : "Kommt über das Funknetz von einem Gerät im WLAN.",
              _c.text2);
        return;
    }
    const int16_t y0 = (int16_t)(kBodyY + (side ? 74 : 92));
    _wrap(kFontSmall, kPad, kBodyY + 58, w, 17,
          _clkAsk                ? "Der Hub kennt das Datum nicht. Es steht später im Protokoll."
          : from == Source::None ? "Fehlt noch. Die Konsole am Laptop oder das WLAN stellt es auch."
          : from == Source::Laptop ? "Kommt vom Laptop."
          : from == Source::Hand   ? "Von Hand gestellt. Der Hub merkt es sich."
                                   : "Aus dem Uhr-Chip im Hub.",
          _c.text2);
    if (side) _colsBegin(y0);
    int16_t y = y0;
    for (uint8_t i = 0; i < hubdate::kFields; i++) {
        if (side && i == 3) _colRight(), y = y0;
        _clockRow(y, (hubdate::Field)i);
        y = (int16_t)(y + kRowStep);
    }
    const int16_t bh = side ? 44 : 48, by = side ? (int16_t)(y + 4) : (int16_t)(_tabY - bh - 8);
    const int16_t cw = (int16_t)(W - 2 * kPad), skip = _clkAsk ? (int16_t)(cw / 2) : 0;
    if (_clkAsk) _button(kPad, by, skip, bh, "Überspringen", Btn::Secondary, Act::Close);
    _button((int16_t)(kPad + (skip ? skip + 8 : 0)), by, (int16_t)(skip ? cw - skip - 8 : cw), bh,
            "Übernehmen", Btn::Primary, Act::ClockSet);
    _colsEnd();
}

// One field: its name over its value, minus and plus at the right.
inline void HubUi::_clockRow(int16_t y, hubdate::Field f) {
    static const char* const kName[hubdate::kFields] = {"TAG", "MONAT", "JAHR", "STUNDE", "MINUTE"};
    const int16_t bw = 46, xp = (int16_t)(W - kPad - bw), xm = (int16_t)(xp - 6 - bw);
    char buf[24];
    _panel(kPad, y, (int16_t)(xm - 6 - kPad), kRowH);
    _label(kPad + 10, (int16_t)(y + 16), kName[(uint8_t)f]);
    hubdate::fieldText(_clk, f, buf, sizeof(buf));
    _fitText(kFontBodyBold, buf, (int16_t)(xm - 6 - kPad - 14));
    _textL(kFontBodyBold, kPad + 10, (int16_t)(y + 33), buf, _c.text);
    for (uint8_t up = 0; up < 2; up++) {
        const int16_t x = up ? xp : xm, cx = (int16_t)(x + bw / 2), cy = (int16_t)(y + kRowH / 2);
        _button(x, y, bw, kRowH, "", Btn::Secondary, Act::ClockStep,
                (uint8_t)((uint8_t)f << 1 | up));
        _stroke(cx - 7, cy, cx + 7, cy, 2.6f, _c.text);
        if (up) _stroke(cx, cy - 7, cx, cy + 7, 2.6f, _c.text);
    }
}

// ── Diagnose speichern ───────────────────────────────────────────────────────

// The tap that opens the sheet writes the file, also "Noch einmal".
inline void HubUi::_diagGoes(const HubView& v) {
    _diagRun = !v.session && v.sdState == 1 && !v.cardAtLaptop;
    _diagAt = _now;
    if (_diagRun) _push(_cmd(HubCmd::Kind::DiagSave));
}

inline void HubUi::_drawDiag(const HubView& v) {
    const bool side = W > HubBoard::kWidth;
    const int16_t w = (int16_t)(W - 2 * kPad);
    _title("Diagnose", true);
    int16_t y = (int16_t)(kBodyY + 74);
    // The loop starts right after the tap: until then the state is an old
    // one's.
    const diag::State s = _now - _diagAt < kDiagWaitMs ? diag::State::Busy : (diag::State)v.diag;
    if (_diagRun && s == diag::State::Busy) {
        const uint8_t pct = v.diag == (uint8_t)diag::State::Busy ? v.diagPct : 0;
        const int16_t done = (int16_t)((int32_t)w * pct / 100);
        _textL(kFontBody, kPad, y, "Wird gespeichert …", _c.text);
        _frame->fillRoundRect(kPad, (int16_t)(y + 18), w, 20, 6, _c.line);
        if (done > 12) _frame->fillRoundRect(kPad, (int16_t)(y + 18), done, 20, 6, _c.accent);
        _wrap(kFontSmall, kPad, (int16_t)(y + 64), w, 18, "Lass die SD-Karte so lange stecken.",
              _c.muted);
        return;
    }
    if (!_diagRun || s != diag::State::Done) {
        _wrap(kFontBody, kPad, y, w, 22,
              v.session        ? "Das geht erst nach der Sitzung."
              : v.cardAtLaptop ? "Die SD-Karte ist am Laptop. Wirf dort das Laufwerk aus, dann "
                                 "noch einmal."
              : v.sdState != 1 ? "Keine SD-Karte. Die Diagnose ist eine Datei auf der SD-Karte: "
                                 "Steck eine in den Hub, dann noch einmal."
              : _diagRun       ? "Das Speichern hat nicht geklappt. Ist die SD-Karte voll?"
                               : "Die SD-Karte ist wieder da.",
              _c.text2);
        _button(kPad, (int16_t)(_tabY - 56), w, 48, "Noch einmal",
                v.session || v.cardAtLaptop || v.sdState != 1 ? Btn::Off : Btn::Primary, Act::Sheet,
                (uint8_t)Sheet::Diag);
        return;
    }
    // Written: how it gets into a mail.
#if defined(FEATURE_USB_DRIVE) && FEATURE_USB_DRIVE
    static const char* const kSteps[3] = {"Laptop mit dem USB-Kabel anstecken.",
                                          "Hier „An Laptop“ antippen.",
                                          "Im Laufwerk liegt diagnose.txt: an die Mail hängen."};
#else
    static const char* const kSteps[3] = {"Hub ausschalten und die SD-Karte herausnehmen.",
                                          "Im Kartenleser an den Laptop stecken.",
                                          "Darauf liegt diagnose.txt: an die Mail hängen."};
#endif
    const int16_t y0 = (int16_t)(kBodyY + 52);
    if (side) _colsBegin(y0);
    const int16_t cw = (int16_t)(W - 2 * kPad);
    y = (int16_t)(y0 + 18);
    _textL(kFontBodyBold, kPad, y, "Gespeichert. Und jetzt:", _c.text);
    y = (int16_t)(y + 32);
    for (uint8_t i = 0; i < 3; i++) {
        const char no[2] = {(char)('1' + i), 0};
        _disc(kPad + 11, (int16_t)(y - 5), 11, _c.line);
        _textC(kFontLabel, kPad + 11, (int16_t)(y - 5 + AaText::capHeight(kFontLabel) / 2), no,
               _c.text);
        y = (int16_t)(_wrap(kFontBody, kPad + 32, y, (int16_t)(cw - 32), 20, kSteps[i], _c.text2) +
                      12);
    }
    if (side)
        _colRight(), y = (int16_t)(y0 + 18);
    else
        y = (int16_t)(y + 8);
    _label(kPad, y, "DAS STEHT DRIN");
    y = _wrap(kFontSmall, kPad, (int16_t)(y + 20), (int16_t)(W - 2 * kPad), 17,
              "Firmware, Kennungen und Zustand von Hub und Geräten, die letzten technischen Tage, "
              "Abstürze. Antworten, Sitzungen, Gruppen, WLAN und Passwörter bleiben draußen.",
              _c.muted);
    if (v.cardOffer) _laptopButton(v, kPad, (int16_t)(_tabY - 52), (int16_t)(W - 2 * kPad), 44);
    _colsEnd();
}

}  // namespace display
