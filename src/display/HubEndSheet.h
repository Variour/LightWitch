#pragma once
// Results at the hub (owner, 2026-12-21): "Sitzung beendet" with its
// Endstand, a round from Gespielte Runden as its result, and "Mitnehmen".
// Members of HubUi, kept in a file of their own (included at the end of
// HubUi.h). What they say comes from HubEnd.h, HubTake.h, HubRoundWords.h.

#include "HubUi.h"

namespace display {

// ── The session they are about ───────────────────────────────────────────────
inline void HubUi::_setOne(const char* name, int16_t level) {
    memset(&_one, 0, sizeof(_one));
    strlcpy(_one.name, name ? name : "", sizeof(_one.name));
    _one.level = level;
}

// Its index in the listing (HubView::sessName), -1 = not there. Asks for its
// level's listing when another one is there: a delete or a release name it.
inline int16_t HubUi::_oneAt(const HubView& v) {
    if (!_one.name[0]) return -1;
    if (!v.groupCard) {
        _one.askedAt = 0;
        _one.asks = 0;
        return -1;
    }
    if (v.sessListed && v.sessLevel == _one.level)
        for (uint8_t i = 0; i < v.sessCount; i++)
            if (v.sessName[i] && strcmp(v.sessName[i], _one.name) == 0) return i;
    if (_one.asks == 3 || (_one.askedAt && _now - _one.askedAt < kOneAskMs)) return -1;
    _one.askedAt = _now ? _now : 1;
    _one.asks++;
    _push(_cmd(HubCmd::Kind::Sessions, _one.level < 0 ? 0xFF : (uint8_t)_one.level));
    return -1;
}

// Closes every sheet about it, back to Protokoll or the page.
inline void HubUi::_leaveOne() {
    while (_sheet == Sheet::End || _sheet == Sheet::Standing || _sheet == Sheet::Take ||
           _sheet == Sheet::Rounds || _sheet == Sheet::Result || _sheet == Sheet::Round)
        _closeSheet();
}

// Gespielte Runden of session i in the listing.
inline void HubUi::_openSaved(const HubView& v, uint8_t i) {
    _push(_cmd(HubCmd::Kind::LogOpen, v.sessSerial, i));
    _fixSaved = true;
    _fixKept = false;
    _fixSess = i;
    _fixUntil = _now + kEditWaitMs;
    _roundsPage = 0;
    _open(Sheet::Rounds);
}

// ── Sitzung beendet ──────────────────────────────────────────────────────────
// Opens the page by itself once a session of this hub ended, after what is
// open to type or to pair; the next session closes it.
inline void HubUi::_followEnd(const HubView& v) {
    if (v.mainEnded && !_mainEnded) _say(width() > 320 ? "SITZUNG BEENDET" : "BEENDET");
    _mainEnded = v.mainEnded;
    auto shown = [&](bool take) {
        auto one = [take](Sheet s) {
            return s == Sheet::End || s == Sheet::Standing || (take && s == Sheet::Take);
        };
        bool is = one(_sheet) || (_sheet == Sheet::Confirm && one(_confirmBack));
        for (uint8_t i = 0; i < _depth; i++) is |= one(_stack[i]);
        return is;
    };
    if ((v.session || !v.end) && shown(v.session)) {
        _sheet = Sheet::None;
        _depth = 0;
    }
    // Ended elsewhere while the hub asked whether to: nothing left to ask.
    if (!v.session && _sheet == Sheet::Confirm && _confirmCmd.kind == HubCmd::Kind::SessionEnd) {
        _sheet = Sheet::None;
        _depth = 0;
    }
    if (v.endGen != _endSeen) {
        _endSeen = v.endGen;
        _endDue = v.end != nullptr;
    }
    if (v.session || !v.end) _endDue = false;
    if (!_endDue || _inSettings() || _sheet == Sheet::Keyboard || _sheet == Sheet::Pair ||
        _sheet == Sheet::Join)
        return;
    _endDue = false;
    _closeAll();
    _makeBig(Zone::Now);
    _setEnd(*v.end, v.endLevel);
    _open(Sheet::End);
}

// Name and figure as the hub shows a device; an anonymous one has neither.
inline void HubUi::_endName(const EndPlayer& p, char* out, size_t len) const {
    const uint16_t nr = p.avatar ? p.avatar : p.nameNo;
    const HubLook::Figure* f = nr && _look ? _look->figure(nr) : nullptr;
    if (p.anonymous)
        strlcpy(out, "Anonym", len);
    else if (f && f->name[0])
        strlcpy(out, f->name, len);
    else if (p.name[0])
        strlcpy(out, p.name, len);
    else
        snprintf(out, len, "Gerät %u", p.person > 1 ? game::share::deviceOf(p.n) : p.n);
    const size_t l = strlen(out);
    if (p.person > 1 && l < len) snprintf(out + l, len - l, " %u", p.person);
}
inline const EndPlayer* HubUi::_endPlayer(const HubView& v, uint16_t n) const {
    if (!v.end) return nullptr;
    for (uint8_t i = 0; i < v.end->count; i++)
        if (v.end->player[i].n == n) return &v.end->player[i];
    return nullptr;
}
inline void HubUi::_endFigure(const EndPlayer& p, int16_t cx, int16_t cy, int16_t r) {
    const uint16_t n = p.person > 1 ? game::share::deviceOf(p.n) : p.n;
    const uint16_t nr = p.anonymous ? 0 : p.avatar ? p.avatar : p.nameNo ? p.nameNo : n;
    _figureDisc(cx, cy, r, nr, p.anonymous ? 0 : n, false, kFontLabel);
    if (p.person)
        _personDot((int16_t)(cx + r * 7 / 10), (int16_t)(cy + r * 7 / 10), r >= 10 ? 4 : 3,
                   p.person);
}

// "Löschen" (asks once) and "Behalten", the step that leads on.
inline void HubUi::_keepOrDelete(const HubView& v, int16_t at, int16_t x, int16_t y, int16_t w,
                                 int16_t h) {
    const int16_t half = (int16_t)((w - 8) / 2);
    _confirmButton(x, y, half, h, "Löschen", at >= 0 ? Btn::Secondary : Btn::Off,
                   _cmd(HubCmd::Kind::SessionDelete, v.sessSerial, (uint16_t)(at < 0 ? 0 : at)));
    _button((int16_t)(x + half + 8), y, (int16_t)(w - half - 8), h, "Behalten", Btn::Primary,
            Act::Keep);
}

// The page after the end: how long, who, how many rounds, the Endstand; from
// here the rounds, Mitnehmen, a new session, and whether it stays. Closing it
// keeps the session. In Querformat what can be done stands at the right.
inline void HubUi::_drawEnd(const HubView& v) {
    if (!v.end) return _drawPage(v);
    const SessionEnd& e = *v.end;
    const int16_t at = _oneAt(v);
    const bool side = W > HubBoard::kWidth;
    const bool card = e.store == SessionEnd::Store::Card || e.store == SessionEnd::Store::Part;
    char buf[80];
    _title("Sitzung beendet", true);
    int16_t y = kSubY;
    if (e.points) {
        endtext::summary(e, buf, sizeof(buf));
        const AaFont& f = _w(kFontBodyBold, buf) <= W - 2 * kPad ? kFontBodyBold : kFontSmall;
        _textL(f, kPad, y, buf, _c.text);
        y += 20;
    }
    const int16_t wx = e.store == SessionEnd::Store::Card ? 0 : _warn(kPad, y);
    y = _wrap(kFontSmall, kPad + wx, y, W - 2 * kPad - wx, 17, endtext::stored(e),
              wx ? _c.text : _c.muted);

    // From the bottom up: a new session, keep or delete, what to look at.
    const int16_t bh = 40, x = side ? 250 : kPad, w = (int16_t)(W - kPad - x);
    const int16_t half = (int16_t)((w - 8) / 2);
    int16_t by = (int16_t)(_tabY - bh - 8);
    if (!v.console) {
        // With a laptop its console starts the next one.
        _cmdButton(x, by, w, bh, "Neue Sitzung", card ? Btn::Secondary : Btn::Primary,
                   _cmd(HubCmd::Kind::SessionStart));
        by -= card ? bh + 14 : bh + 8;
    }
    if (card) {
        _keepOrDelete(v, at, x, by, w, bh);
        _label(x, by - 9, "BEHALTEN ODER LÖSCHEN?");
        by -= bh + 32;
    }
    _button(x, by, card ? half : w, bh, "Runden ansehen", Btn::Secondary, Act::EndRounds,
            at >= 0 ? (uint8_t)at : 0xFF);
    if (card)
        _button((int16_t)(x + half + 8), by, (int16_t)(w - half - 8), bh, "Mitnehmen",
                at >= 0 ? Btn::Secondary : Btn::Off, Act::TakeOpen, (uint8_t)(at < 0 ? 0 : at));

    const int16_t lw = side ? (int16_t)(x - kPad - 14) : w;
    const int16_t room = (int16_t)((side ? _tabY - 8 : by - 10) - y);
    if (e.points)
        _endPlaces(v, e, kPad, y, lw, room);
    else
        _endStats(e, kPad, y, lw, room);
}

// Places 1 to 3 of the Endstand, everyone on a tap.
inline void HubUi::_endPlaces(const HubView& v, const SessionEnd& e, int16_t x, int16_t y,
                              int16_t w, int16_t h) {
    char buf[64], who[24];
    _label(x, y + 14,
           e.laptop    ? "RICHTIGE ANTWORTEN"
           : e.partial ? "SEIT DEM NEUSTART"
                       : "ENDSTAND");
    EndPlace top[3];
    const uint8_t n = endTop(e, top);
    const int16_t ry = (int16_t)(y + 22);
    if (!n) {
        _panel(x, ry, w, 48);
        _textL(kFontBody, x + 14, ry + 30, "Niemand lag richtig.", _c.text2);
        return;
    }
    snprintf(buf, sizeof(buf), "Alle %u", e.count);
    _textR(kFontBodyBold, x + w - 18, y + 14, buf, _c.text2);
    _tri(x + w - 7, y + 8, 1, 7, _c.muted);
    const int16_t gap = 5;
    int16_t rh = (int16_t)((h - 22 - (n - 1) * gap) / n);
    rh = rh > 48 ? 48 : rh;
    const bool down = _pressed(x, y - 4, w, h);
    for (uint8_t i = 0; i < n; i++) {
        const EndPlace& p = top[i];
        const int16_t py = (int16_t)(ry + i * (rh + gap)), cy = (int16_t)(py + rh / 2);
        // The sizes the SD card's pictograms come in.
        const int16_t r = rh >= 33 ? 15 : 10;
        _panel(x, py, w, rh, down);
        snprintf(buf, sizeof(buf), "%u.", p.place);
        _textL(kFontTitle, x + 10, cy + AaText::capHeight(kFontTitle) / 2, buf,
               i ? _c.text2 : _c.text);
        snprintf(buf, sizeof(buf), "%u richtig", p.score);
        _textR(kFontBody, x + w - 12, cy + 6, buf, _c.text2);
        const int16_t dx = (int16_t)(x + 42),
                      room = (int16_t)(x + w - 12 - _w(kFontBody, buf) - 8 - dx);
        // Who shares the place: the figures with the names, how many they
        // are, or in a narrow row "+2" for those without a figure.
        auto width = [r](uint8_t n) { return (int16_t)(2 * r + (n - 1) * (2 * r - 4) + 9); };
        uint8_t discs = p.count > 3 ? 3 : p.count;
        _endName(e.player[p.first], buf, sizeof(buf) - 3);
        if (p.count == 2) {
            _endName(e.player[p.first + 1], who, sizeof(who));
            strlcat(buf, " und ", sizeof(buf) - 3);
            strlcat(buf, who, sizeof(buf) - 3);
        }
        if (p.count > 2 || (p.count == 2 && _w(kFontSmall, buf) > room - width(2)))
            snprintf(buf, sizeof(buf), "%u gleichauf", p.count);
        if (p.count > 1 && _w(kFontSmall, buf) > room - width(discs)) {
            buf[0] = 0;
            for (; discs > 1; discs--) {
                if (p.count > discs) snprintf(buf, sizeof(buf), "+%u", p.count - discs);
                if (_w(kFontSmall, buf) <= room - width(discs)) break;
            }
        }
        for (uint8_t k = 0; k < discs; k++)
            _endFigure(e.player[p.first + k], dx + r + k * (2 * r - 4), cy, r);
        const int16_t tw = (int16_t)(room - width(discs));
        const AaFont& f = _w(kFontBodyBold, buf) <= tw ? kFontBodyBold : kFontSmall;
        _fitText(f, buf, tw);
        _textL(f, dx + width(discs), cy + 6, buf, _c.text);
    }
    _hit(x, y - 4, w, h, Act::Sheet, (uint8_t)Sheet::Standing);
}

// Without points: how long, how many and how many rounds in large.
inline void HubUi::_endStats(const SessionEnd& e, int16_t x, int16_t y, int16_t w, int16_t h) {
    const uint32_t min = (e.seconds + 30) / 60;
    char num[3][8];
    if (min < 60)
        snprintf(num[0], sizeof(num[0]), min ? "%lu" : "< 1", (unsigned long)min);
    else
        snprintf(num[0], sizeof(num[0]), "%lu:%02lu", (unsigned long)(min / 60 % 100),
                 (unsigned long)(min % 60));
    snprintf(num[1], sizeof(num[1]), "%u", e.members);
    snprintf(num[2], sizeof(num[2]), "%u", e.rounds);
    const char* what[3] = {min >= 60  ? "Stunden"
                           : min <= 1 ? "Minute"
                                      : "Minuten",
                           e.members == 1 ? "Person" : "Teilnehmende",
                           e.rounds == 1 ? "Runde" : "Runden"};
    // Three beside each other, in a narrow column below each other.
    const bool stack = w < 260;
    const int16_t gap = 6, bh = stack ? (int16_t)((h - 8 - 2 * gap) / 3) : 92;
    const int16_t bw = stack ? w : (int16_t)((w - 2 * gap) / 3),
                  y0 = stack ? (int16_t)(y + 4) : (int16_t)(y + (h - bh) / 2);
    for (uint8_t i = 0; i < 3; i++) {
        const int16_t bx = stack ? x : (int16_t)(x + i * (bw + gap)),
                      ty = stack ? (int16_t)(y0 + i * (bh + gap)) : y0;
        _panel(bx, ty, bw, bh);
        if (stack) {
            const int16_t cy = (int16_t)(ty + bh / 2);
            const AaFont& f = bh >= 44 ? kFontNum : kFontTitle;
            _textR(f, bx + 92, cy + AaText::capHeight(f) / 2, num[i], _c.text);
            _textL(kFontBody, bx + 104, cy + 6, what[i], _c.muted);
        } else {
            _textC(kFontNum, bx + bw / 2, ty + 50, num[i], _c.text);
            _textC(kFontSmall, bx + bw / 2, ty + 75, what[i], _c.muted);
        }
    }
}

// The whole Endstand, paged.
inline void HubUi::_drawStanding(const HubView& v) {
    if (!v.end) return _drawPage(v);
    const SessionEnd& e = *v.end;
    char buf[64];
    _title(e.laptop ? "Richtige Antworten" : "Endstand", true);
    const bool side = W > HubBoard::kWidth;
    if (e.anonymous)
        snprintf(buf, sizeof(buf),
                 e.anonymous == 1 ? "Dazu 1 anonym, ohne Punkte" : "Dazu %u anonym, ohne Punkte",
                 e.anonymous);
    else
        snprintf(buf, sizeof(buf), "%s",
                 e.partial ? "Gezählt seit dem Neustart des Hubs"
                           : "Bis zur nächsten Sitzung nur hier am Hub");
    _textL(kFontSmall, kPad, kSubY - 2, buf, _c.muted);
    const int16_t top = kTopY, step = 42, rh = 38;
    const uint8_t rows = (uint8_t)((_tabY - 44 - top) / step), cols = side ? 2 : 1,
                  per = (uint8_t)(rows * cols);
    const uint8_t pages = e.count ? (uint8_t)((e.count + per - 1) / per) : 1;
    if (_endPage >= pages) _endPage = pages - 1;
    const int16_t rw = (int16_t)((W - 2 * kPad - 8 * (cols - 1)) / cols);
    for (uint8_t k = 0; k < per && _endPage * per + k < e.count; k++) {
        const EndPlayer& p = e.player[_endPage * per + k];
        const int16_t x = (int16_t)(kPad + k / rows * (rw + 8)),
                      y = (int16_t)(top + k % rows * step), cy = (int16_t)(y + rh / 2);
        _panel(x, y, rw, rh);
        snprintf(buf, sizeof(buf), "%u.", p.place);
        _textR(kFontHead, x + 32, cy + 8, buf, p.place <= 3 ? _c.text : _c.text2);
        _endFigure(p, x + 54, cy, 15);
        snprintf(buf, sizeof(buf), "%u richtig", p.score);
        const int16_t sw = _w(kFontBody, buf);
        _textR(kFontBody, x + rw - 12, cy + 6, buf, _c.text2);
        _endName(p, buf, sizeof(buf) - 3);
        const int16_t tw = (int16_t)(rw - 76 - 18 - sw);
        const AaFont& f = _w(kFontBodyBold, buf) <= tw ? kFontBodyBold : kFontSmall;
        _fitText(f, buf, tw);
        _textL(f, x + 76, cy + 6, buf, p.anonymous ? _c.text2 : _c.text);
    }
    if (pages > 1) _pager(_tabY - 40, 36, _endPage, pages, Act::EndPage);
}

// ── A round as its result ────────────────────────────────────────────────────
// What was asked and how it went; Korrigieren and Streichen one tap further.
// The full texts come from the log (HubCmd LogRound) a moment later, until
// then what the hub has of them.
inline void HubUi::_drawResult(const HubView& v) {
    if (_fixSaved && _groupSheetsGone(v)) return _drawPage(v);
    char buf[112];
    const PastRound* at = _fixPast(v);
    if (!at) {
        _title("Runde", true);
        _wrap(kFontBody, kPad, kBodyY + 72, W - 2 * kPad, 22, "Diese Runde ist nicht mehr da.",
              _c.text2);
        return;
    }
    const PastRound& p = *at;
    const RoundDetail* d =
        v.detail && v.detail->saved == _fixSaved && v.detail->key == _fixRound ? v.detail : nullptr;
    snprintf(buf, sizeof(buf), "Runde %u", p.no);
    _title(buf, true);
    if (_pastTag(p)[0])
        _textL(kFontBody, kPad + _w(kFontTitle, buf) + 12, kBodyY + 36, _pastTag(p), _c.text2);

    // Querformat: the question and the result line left, the answers right.
    const bool side = W > HubBoard::kWidth;
    const bool race = p.type == game::RoundType::Race, scale = p.type == game::RoundType::Scale;
    // The log names a Schnellrunde's arrivals in words, the hub has them.
    const bool words = (race && !p.orderCount) || p.type == game::RoundType::Idle;
    const int16_t lw = side && !words ? 212 : (int16_t)(W - 2 * kPad);
    const int16_t by = (int16_t)(_tabY - 52);
    int16_t y = kSubY - 2;
    pastKind(p, buf, sizeof(buf));
    const int16_t kw = _textL(kFontSmall, kPad, y, buf, _c.muted);
    if (p.anonymous) {
        static const char* const kSums = "Anonym, nur Summen";
        if (kw + 16 + _w(kFontSmall, kSums) <= lw)
            _textR(kFontSmall, kPad + lw, y, kSums, _c.text);
        else
            _textL(kFontSmall, kPad, y += 18, kSums, _c.text);
    }
    y += 10;
    const bool asked = d && d->question[0];
    const char* q = asked ? d->question : race || words ? "" : p.text;
    static const AaFont* const kQ[2] = {&kFontBody, &kFontSmall};
    static const int16_t kQH[2] = {20, 17};
    if (q[0])
        y +=
            _textBox(q, kPad, y + 4, lw, side ? by - 40 - y : 102, _c.text, false, kQ, kQH, 2) + 10;

    // How it went, above the button.
    char res[80] = "";
    if (!words) _pastOutcome(v, p, p.rights, res, sizeof(res) - 3);
    const AaFont& rf = _w(kFontHead, res) <= lw ? kFontHead : kFontBodyBold;
    _fitText(rf, res, lw);
    if (res[0]) _textL(rf, kPad, by - 14, res, p.struck ? _c.muted : _c.text);
    if (p.struck && !side && _w(rf, res) + 100 < lw)
        _textR(kFontSmall, kPad + lw, by - 14, "zählt nirgends", _c.muted);

    const int16_t x = side && !words ? (int16_t)(kPad + lw + 14) : kPad,
                  w = (int16_t)(W - kPad - x);
    const int16_t y0 = side && !words ? (int16_t)(kBodyY + 54) : (int16_t)(y + 4),
                  y1 = side && !words ? (int16_t)(_tabY - 8) : (int16_t)(by - 42);
    if (words) {
        const char* s = d && d->result[0] ? d->result : p.text;
        _textBox(s[0] ? s : "Zu dieser Runde steht kein Ergebnis im Protokoll.", kPad, y0, w,
                 (int16_t)(by - 12 - y0), _c.text, false, kQ, kQH, 2);
    } else if (race) {
        const uint8_t lines = (uint8_t)((p.orderCount + 1) / 2);
        int16_t step = (int16_t)((y1 - y0) / lines);
        step = step > 50 ? 50 : step;
        const int16_t cw = (int16_t)((w - 8) / 2);
        for (uint8_t i = 0; i < p.orderCount; i++)
            _fixArrival(v, p, i, (int16_t)(x + (i & 1) * (cw + 8)), (int16_t)(y0 + i / 2 * step),
                        cw, (int16_t)(step - 6), false);
    } else if (scale) {
        if (p.answered) _fixBars(p, x, y0, w, y1 - y0 > 190 ? 190 : (int16_t)(y1 - y0));
    } else {
        _resultBars(p, d, x, y0, w, (int16_t)(y1 - y0));
    }

    // The hub's own list after the end is there to read only.
    if (_fixKept) return;
    uint8_t n;
    const PastRound* r = _fixList(v, n);
    const int16_t bw = side && !words ? lw : (int16_t)(W - 2 * kPad);
    _button(kPad, by, bw, 44, "Korrigieren", Btn::Secondary, Act::PastFix, (uint8_t)(at - r));
}

// A round's answers as the live result has them (_answerBar), each with its
// text where the log has one; the right ones framed in green.
inline void HubUi::_resultBars(const PastRound& p, const RoundDetail* d, int16_t x, int16_t y,
                               int16_t w, int16_t h) {
    uint8_t val[5], n = 0;
    uint16_t cnt[5] = {}, most = 0;
    bool text = false;
    for (uint8_t i = 0; i < 5; i++) {
        if (!(p.keys & (1u << i))) continue;
        cnt[n] = p.counts[i + 1];
        if (cnt[n] > most) most = cnt[n];
        text |= d && d->answer[i][0];
        val[n++] = (uint8_t)(i + 1);
    }
    if (!n) return;
    uint8_t pct[5];
    shares(cnt, n, pct);
    static const AaFont* const kT[1] = {&kFontSmall};
    static const int16_t kTH[1] = {16};
    const int16_t tail = 78, full = text ? 66 : 48;
    int16_t step = (int16_t)(h / n);
    step = step > full ? full : step;
    // Two lines of text where the bar keeps its height.
    const int16_t th = !text ? 0 : step >= 62 ? 34 : 18, bh = (int16_t)(step - th - 8);
    for (uint8_t i = 0; i < n; i++, y = (int16_t)(y + step)) {
        const uint8_t value = val[i];
        const bool right = p.rights & (1u << (value - 1));
        const bool lead = !p.struck && (p.rights ? right : cnt[i] && cnt[i] == most);
        // One line sits right above its bar.
        const char* s = text ? d->answer[value - 1] : "";
        const int16_t drop = th == 34 && _w(kFontSmall, s) <= w - 24 ? 16 : 0;
        if (s[0])
            _textBox(s, (int16_t)(x + 24), (int16_t)(y + drop + 2), (int16_t)(w - 24), th - drop,
                     right ? _c.text : _c.text2, false, kT, kTH, 1);
        const int16_t ty = (int16_t)(y + th);
        _answerBar(value, cnt[i], pct[i], most, lead, x, ty, w, bh, tail);
        if (!right) continue;
        const int16_t bx = (int16_t)(x + 24), bw = (int16_t)(w - 24 - tail);
        _frameRect(bx, ty, bw, bh, _c.rightHi);
        _disc(bx + bw - 14, ty + bh / 2, 8, _c.rightHi);
        _rightMark(bx + bw - 14, ty + bh / 2, 10, _c.ink);
    }
}

// ── Mitnehmen ────────────────────────────────────────────────────────────────
inline void HubUi::_openTake(const HubView& v, uint8_t i) {
    if (i >= v.sessCount) return;
    _setOne(v.sessName[i], v.sessLevel);
    _takeAt = _giveAt = 0;
    _takeAway = false;
    _open(Sheet::Take);
}

// Back to the sheet under it; its rounds are read from a card that was away,
// so they close too.
inline void HubUi::_closeTake() {
    _closeSheet();
    if (_takeAway && _sheet == Sheet::Rounds) _closeSheet();
}

inline TakeStep HubUi::_takeStep(const HubView& v, int16_t at) {
    TakeIn t = {};
    t.drive = _usbDrive;
    t.card = v.groupCard;
    t.atLaptop = v.cardAtLaptop;
    t.offer = v.cardOffer;
    t.allLogs = v.cardLogs;
    t.told = _driveTold;
    t.released = at >= 0 && v.sessReleased[at] == 1;
    t.failed = _takeAt && _now - _takeAt > kReleaseMs;
    t.away = _takeAway;
    return takeStep(t);
}

// One step after the other, each by itself as soon as it can (HubTake.h).
inline void HubUi::_drawTake(const HubView& v) {
    if (_groupSheetsGone(v)) return _drawPage(v);
    const int16_t at = _oneAt(v);
    if (v.cardAtLaptop) _takeAway = true;
    const TakeStep step = _takeStep(v, at);
    if (step == TakeStep::Release && at >= 0 && !_takeAt) {
        _takeAt = _now ? _now : 1;
        _push(_cmd(HubCmd::Kind::SessionRelease, v.sessSerial, (uint16_t)at));
    }
    if (step == TakeStep::Give && (!_giveAt || _now - _giveAt > kGiveMs)) {
        _giveAt = _now ? _now : 1;
        _push(_cmd(HubCmd::Kind::CardToLaptop));
    }
    char when[40], what[96];
    HubSessionText::label(_one.name, when, sizeof(when), what, sizeof(what));
    // Querformat: the session beside the title, so every step fits.
    const bool side = W > HubBoard::kWidth;
    _title("Mitnehmen", true);
    if (side)
        _textL(kFontBody, kPad + _w(kFontTitle, "Mitnehmen") + 14, kBodyY + 36, when, _c.muted);
    else
        _textL(kFontSmall, kPad, kSubY - 2, when, _c.muted);
    const char* head = "";
    const char* text = "";
    bool path = false;
    switch (step) {
        case TakeStep::NoCard:
            head = _takeAway ? "Einen Moment …" : "Keine SD-Karte";
            text = "Sobald der Hub die SD-Karte liest, geht es hier weiter.";
            break;
        case TakeStep::Release:
            head = "Einen Moment …";
            text = "Der Hub legt das Ergebnis in den Ordner ergebnisse.";
            break;
        case TakeStep::Failed:
            head = "Das hat nicht geklappt";
            text =
                "Der Hub konnte das Ergebnis nicht auf die SD-Karte schreiben. Vielleicht ist "
                "sie voll.";
            break;
        case TakeStep::Ask:
            head = "SD-Karte an den Laptop?";
            text =
                "Auf dieser SD-Karte sieht der Laptop auch alte Protokolle. Er kann nur lesen. "
                "Nach dem Auswerfen hat der Hub sie wieder.";
            break;
        case TakeStep::Plug:
            head = "Laptop per USB anstecken";
            text =
                "Dann geht es hier von selbst weiter. Am Laptop liegt die Tabelle im "
                "Laufwerk hier:";
            path = true;
            break;
        case TakeStep::Give:
            head = "Laptop gefunden";
            text = "Er bekommt jetzt die SD-Karte.";
            break;
        case TakeStep::There:
            head = "Der Laptop hat die SD-Karte";
            text =
                "Kopiere die Tabelle auf den Laptop, dann wirf das Laufwerk aus. Sie liegt "
                "hier:";
            path = true;
            break;
        case TakeStep::Reader:
            head = "SD-Karte in den Laptop";
            text =
                "Nimm sie aus dem Hub und steck sie am Laptop in einen Kartenleser. Dort liegt "
                "die Tabelle:";
            path = true;
            break;
        case TakeStep::Back:
            head = "Behalten oder löschen?";
            text = "Hast du die Tabelle? Dann kann die Sitzung hier weg. Behalten ändert nichts.";
            break;
    }
    int16_t y = (int16_t)(kBodyY + (side ? 72 : 100));
    _textL(kFontHead, kPad, y, head, _c.text);
    y = _wrap(kFontBody, kPad, y + 28, W - 2 * kPad, 22, text, _c.text2);
    if (path) {
        // The way to the file, a line a level.
        const int16_t py = (int16_t)(y - 8), tw = (int16_t)(W - 2 * kPad - 78);
        static const AaFont* const kF[1] = {&kFontSmall};
        static const int16_t kFH[1] = {17};
        const int16_t nh = _w(kFontSmall, _one.name) <= tw ? 17 : 34, ph = (int16_t)(78 + nh);
        _panel(kPad, py, W - 2 * kPad, ph);
        _folder(kPad + 12, py + 12, _c.text2);
        _textL(kFontBodyBold, kPad + 42, py + 26, "ergebnisse", _c.text);
        _folder(kPad + 32, py + 38, _c.text2);
        _textBox(_one.name, kPad + 62, py + 40, tw, nh, _c.text, false, kF, kFH, 1);
        _textL(kFontBodyBold, kPad + 62, py + 58 + nh, "protokoll.csv", _c.text);
        if (!side)
            _wrap(kFontSmall, kPad, py + ph + 24, W - 2 * kPad, 17,
                  "Excel und Numbers öffnen sie. Darin stehen Summen, nicht wer was gewählt hat.",
                  _c.muted);
    }
    const int16_t by = (int16_t)(_tabY - 56), fw = (int16_t)(W - 2 * kPad);
    // The C5 hub does not notice a card put back in.
    if (step == TakeStep::Reader || (step == TakeStep::NoCard && !_usbDrive))
        _button(kPad, by, fw, 48, "SD-Karte steckt wieder", Btn::Primary, Act::TakeBack);
    if (step == TakeStep::Failed)
        _button(kPad, by, fw, 48, "Nochmal versuchen", Btn::Primary, Act::TakeAgain);
    if (step == TakeStep::Ask) {
        const int16_t half = (int16_t)((fw - 8) / 2);
        _button(kPad, by, half, 48, "Abbrechen", Btn::Secondary, Act::Close);
        _button((int16_t)(kPad + half + 8), by, half, 48, "An Laptop", Btn::Primary, Act::TakeTold);
    }
    if (step == TakeStep::Back) _keepOrDelete(v, at, kPad, by, fw, 48);
}

}  // namespace display
