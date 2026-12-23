#pragma once
// Kennenlernfragen and the Proberunde (owner, 2026-12-21, docs/hub.md):
// members of HubUi in a file of their own (included at the end of HubUi.h).
// The questions come from HubMeet, the rounds from HubGame.

#include "HubUi.h"

namespace display {

// ── Aktion wählen ────────────────────────────────────────────────────────────
// The row under the Zufallsfrage: opens the sheet, starts nothing.
inline void HubUi::_meetRow(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    // The main hub asks them: a Tutor-Hub knows neither its card nor its deck.
    const bool tutor = v.role == game::kHubRoleTutor;
    const bool ok = v.meetState == 2 && !v.console && !tutor, down = ok && _pressed(x, y, w, h);
    const uint16_t fill = down ? _c.line2 : ok ? _c.line : _c.panel, ink = ok ? _c.text : _c.grey;
    _frame->fillRoundRect(x, y, w, h, kRadius, fill);
    // Two heads: people, not knowledge.
    const int16_t cy = y + h / 2;
    for (int8_t k = 0; k < 2; k++) {
        const int16_t cx = x + 15 + k * 10;
        _disc(cx, cy - 5, 4, ink);
        _frame->fillRoundRect(cx - 5, cy + 1, 10, 7, 3, ink);
    }
    char what[64];
    if (tutor)
        strlcpy(what, "nur am Haupt-Hub", sizeof(what));
    else if (v.meetState == 2)
        snprintf(what, sizeof(what), "%s, %u Fragen", kMeetWhenName[v.meetWhen % kMeetWhens],
                 v.meetAll.total);
    else
        strlcpy(what,
                v.meetState == 1   ? "wird gelesen"
                : v.meetState == 3 ? "Keine auf dieser SD-Karte"
                : v.cardAtLaptop   ? "SD-Karte am Laptop"
                                   : "Keine SD-Karte",
                sizeof(what));
    _textL(kFontLabel, x + 38, cy - 1, "Kennenlernfrage", ink);
    _fitText(kFontSmall, what, w - 38 - 26);
    _textL(kFontSmall, x + 38, cy + 15, what, ok ? _c.text2 : _c.grey);
    if (!ok) return;
    _tri(x + w - 14, cy, 1, 9, _c.text2);
    _hit(x, y, w, h, Act::Sheet, (uint8_t)Sheet::Meet);
}

// Zuletzt after a Kennenlernfrage: how many answered, and the next one.
inline void HubUi::_meetLast(const HubView& v, int16_t y, int16_t h) {
    char buf[48];
    _label(kPad, y, "ZULETZT");
    const int16_t ry = y + 6, x = kPad, w = W - 2 * kPad, bw = 86;
    _panel(x, ry, w, h);
    _textL(kFontSmall, x + 12, ry + h / 2 - 4, "Kennenlernfrage", _c.text);
    snprintf(buf, sizeof(buf), _last.answered == 1 ? "1 Antwort" : "%u Antworten", _last.answered);
    _textL(kFontSmall, x + 12, ry + h / 2 + 14, buf, _c.text2);
    if (v.role == game::kHubRoleTutor || !v.leads) return;
    _button(x + w - bw - 6, ry + 4, bw, h - 8, "Nächste",
            v.meetState == 2 ? Btn::Secondary : Btn::Off, Act::Sheet, (uint8_t)Sheet::Meet);
}

// ── The sheet: Anlass, Kategorie, preview ────────────────────────────────────
inline void HubUi::_drawMeet(const HubView& v) {
    if (!v.session || !v.leads || v.role == game::kHubRoleTutor) {
        _sheet = Sheet::None;
        _depth = 0;
        return _drawPage(v);
    }
    if (_meetList && v.meetState == 2) return _drawMeetCats(v);
    _title("Kennenlernfragen", true);
    // Querformat: the choice at the left, the preview at the right.
    const bool side = W > HubBoard::kWidth;
    const int16_t lw = side ? 176 : (int16_t)(W - 2 * kPad), by = _tabY - 54;
    int16_t y = kBodyY + 52;
    char buf[80];
    if (v.meetState != 2) {
        _wrap(kFontBody, kPad, y + 24, W - 2 * kPad, 22,
              v.meetState == 1   ? "Die Fragen werden gelesen."
              : v.meetState == 3 ? "Auf dieser SD-Karte sind keine Kennenlernfragen. Der Hub sucht "
                                   "sie im Ordner „kennenlernen“."
              : v.cardAtLaptop   ? "Die SD-Karte ist am Laptop. Dort auswerfen, dann liest der Hub "
                                   "die Fragen."
                                 : "Keine SD-Karte im Hub.",
              _c.text2);
        return;
    }
    // Anlass: what the group is here for.
    const int16_t seg = lw / kMeetWhens;
    for (uint8_t i = 0; i < kMeetWhens; i++) {
        const int16_t sx = kPad + i * seg, sw = i + 1 == kMeetWhens ? lw - i * seg : seg;
        const bool on = v.meetWhen == i, down = !on && _pressed(sx, y, sw, 40);
        _fill(sx, y, sw, 40, on ? _c.text2 : down ? _c.line2 : _c.panel);
        _rect(sx, y, sw, 40, on ? _c.text2 : _c.line2);
        _textC(side ? kFontSmall : kFontLabel, sx + sw / 2, y + 26, kMeetWhenName[i],
               on ? _c.ink : _c.text2);
        if (on) continue;
        if (Hit* t = _hit(sx, y, sw, 40, Act::Cmd))
            t->cmd = _cmd(HubCmd::Kind::MeetPick, i, HubView::kQuizAll);
    }
    y += 46;
    // Kategorie: a field that opens the list.
    const HubView::QuizCat* cat = &v.meetAll;
    for (uint8_t i = 0; i < v.meetCatCount; i++)
        if (v.meetCats[i].id == v.meetCat) cat = &v.meetCats[i];
    const int16_t ch = side ? 58 : 42;
    _panel(kPad, y, lw, ch, _pressed(kPad, y, lw, ch));
    _textL(kFontSmall, kPad + 10, y + 16, "Kategorie", _c.muted);
    strlcpy(buf, cat->id == HubView::kQuizAll ? "Alle" : cat->name, sizeof(buf) - 3);
    _fitText(kFontLabel, buf, lw - 34);
    _textL(kFontLabel, kPad + 10, y + 34, buf, _c.text);
    snprintf(buf, sizeof(buf), cat->open ? "noch %u" : "alle gestellt", cat->open);
    if (side)
        _textL(kFontSmall, kPad + 10, y + 51, buf, _c.muted);
    else
        _textR(kFontSmall, kPad + lw - 10, y + 16, buf, _c.muted);
    _tri(kPad + lw - 14, y + (side ? 29 : 30), 1, 9, _c.text2);
    _hit(kPad, y, lw, ch, Act::MeetCats, 1);
    y += ch + 8;
    const int16_t px = side ? kPad + lw + 10 : kPad, pw = W - kPad - px,
                  py = side ? kBodyY + 52 : y;
    const bool open =
        v.type != game::RoundType::Idle && v.phase != game::Phase::Closed && !v.practice;
    if (v.meetQ) {
        _meetPreview(*v.meetQ, v.anonLevel || v.meetQ->anonymous, px, py, pw, by - 8 - py);
    } else {
        _panel(px, py, pw, by - 8 - py);
        _wrap(
            kFontBody, px + 12, py + 30, pw - 24, 22,
            cat->total ? "Die Frage wird geladen." : "Für diesen Anlass gibt es hier keine Frage.",
            _c.text2);
    }
    const int16_t bw = side ? lw : 132, gx = kPad + bw + (side ? 10 : 8);
    _cmdButton(kPad, by, bw, 48, "Andere Frage", v.meetQ ? Btn::Secondary : Btn::Off,
               _cmd(HubCmd::Kind::MeetOther));
    _cmdButton(gx, by, W - kPad - gx, 48, "Stellen", v.meetQ && !open ? Btn::Primary : Btn::Off,
               _cmd(HubCmd::Kind::MeetAsk, 0));
}

// The question as it will be asked: its text, its answers with their keys or
// its scale with the poles, and what the presenter should know before.
inline void HubUi::_meetPreview(const MeetQuestion& m, bool anon, int16_t x, int16_t y, int16_t w,
                                int16_t h) {
    const QuizQuestion& q = m.q;
    char buf[96];
    _panel(x, y, w, h);
    const int16_t tx = x + 12, tw = w - 24;
    strlcpy(buf, q.category, sizeof(buf) - 3);
    _fitText(kFontSmall, buf, tw);
    _textL(kFontSmall, tx, y + 20, buf, _c.accent);
    // From the foot up: what follows, Anonym, the answers.
    int16_t end = y + h - 10;
    if (m.after) {
        _textL(kFontSmall, tx, end, "Danach passt eine Anschlussfrage.", _c.text2);
        end -= 18;
    }
    if (anon) {
        _textL(kFontSmall, tx, end, "Anonym: Der Hub zeigt nur Summen.", _c.accent);
        end -= 18;
    }
    if (m.scale) {
        end -= q.count ? 46 : 28;
        _meetSteps(m, tx, end, tw);
        if (q.count) _meetPoles(q, tx, end + 44, tw);
    } else {
        const int16_t rh = h < 200 && q.count > 2 ? 20 : 24;
        end -= q.count * rh;
        for (uint8_t k = 0; k < q.count; k++) {
            const int16_t ry = end + k * rh + rh / 2;
            const uint8_t d = (uint8_t)(quizSlot(q.count, (uint8_t)(k + 1)) - 1);
            _tri(tx + 8, ry, d, 9, _keyCol[d]);
            strlcpy(buf, q.answers[k], sizeof(buf) - 3);
            const AaFont& f = rh == 24 && _w(kFontBody, buf) <= tw - 24 ? kFontBody : kFontSmall;
            _fitText(f, buf, tw - 24);
            _textL(f, tx + 24, ry + 6, buf, _c.text);
        }
    }
    static const AaFont* const kQ[4] = {&kFontTitle, &kFontHead, &kFontBodyBold, &kFontSmall};
    static const int16_t kQH[4] = {32, 25, 20, 16};
    _textBox(q.question, tx, y + 30, tw, end - 4 - (y + 30), _c.text, false, kQ, kQH, 4);
}

// The scale's values as the buzzers show them, the first and the last named,
// the middle one higher.
inline void HubUi::_meetSteps(const MeetQuestion& m, int16_t x, int16_t y, int16_t w) {
    const uint8_t steps = (uint8_t)(m.max - m.min + 1);
    const int16_t bw = w / steps;
    char buf[8];
    for (uint8_t i = 0; i < steps; i++) {
        const game::Rgb c = game::scaleDefaultRgb(m.min == 0, steps, i);
        const int16_t bx = x + i * bw;
        _fill(bx + 1, y, bw - 2, 8, rgb565(c.r, c.g, c.b));
        snprintf(buf, sizeof(buf), "%u", m.min + i);
        if (steps <= 11 || !i || i + 1 == steps)
            _textC(kFontSmall, bx + bw / 2, y + 24, buf, _c.text2);
    }
}

// The poles under a scale: the lower end at the left, the upper one right.
inline void HubUi::_meetPoles(const QuizQuestion& q, int16_t x, int16_t base, int16_t w) {
    if (q.count != 2) return;
    char lo[84], hi[84];
    strlcpy(lo, q.answers[0], sizeof(lo) - 3);
    strlcpy(hi, q.answers[1], sizeof(hi) - 3);
    // The room goes to the longer one, half each at least.
    const int16_t room = w - 12, wl = _w(kFontSmall, lo), wh = _w(kFontSmall, hi);
    if (wl + wh > room) {
        _fitText(kFontSmall, lo, wh < room / 2 ? room - wh : room / 2);
        _fitText(kFontSmall, hi, wl < room / 2 ? room - wl : room / 2);
    }
    _textL(kFontSmall, x, base, lo, _c.text);
    _textR(kFontSmall, x + w, base, hi, _c.text);
}

// The Kategorien of the Anlass with the questions not asked yet; a tap picks
// one and goes back to its preview.
inline void HubUi::_drawMeetCats(const HubView& v) {
    const int16_t x0 = _back();
    _textL(kFontTitle, x0, kBodyY + 36, "Kategorie", _c.text);
    _textR(kFontSmall, W - kPad, kBodyY + 34, kMeetWhenName[v.meetWhen % kMeetWhens], _c.muted);
    const bool side = W > HubBoard::kWidth;
    const uint8_t cols = side ? 2 : 1;
    const int16_t top = kBodyY + 54, rh = 42, step = 46;
    const uint8_t all = (uint8_t)(v.meetCatCount + 1);
    uint8_t rows = (uint8_t)((_tabY - 6 - top + step - rh) / step);
    // The pager takes the last row.
    if (all > rows * cols) rows--;
    const uint8_t per = (uint8_t)(rows * cols), pages = (uint8_t)((all + per - 1) / per);
    if (_meetPage >= pages) _meetPage = 0;
    const int16_t cw = (int16_t)((W - 2 * kPad - 8 * (cols - 1)) / cols);
    char buf[48];
    for (uint8_t k = 0; k < per; k++) {
        const uint8_t i = (uint8_t)(_meetPage * per + k);
        if (i >= all) break;
        const HubView::QuizCat& c = i ? v.meetCats[i - 1] : v.meetAll;
        const int16_t x = kPad + k / rows * (cw + 8), y = top + k % rows * step;
        const bool on = c.id == v.meetCat;
        _panel(x, y, cw, rh, _pressed(x, y, cw, rh));
        if (on) _frameRect(x, y, cw, rh, _c.accent);
        snprintf(buf, sizeof(buf), "%u", c.open);
        const int16_t nw = _w(kFontLabel, buf);
        _textR(kFontLabel, x + cw - 10, y + 27, buf, c.open ? _c.text2 : _c.grey);
        // The names differ at their end: a long one takes two lines.
        const char* name = i ? c.name : "Alle";
        const int16_t room = cw - 34 - nw;
        if (_w(kFontLabel, name) <= room) {
            _textL(kFontLabel, x + 12, y + 27, name, _c.text);
        } else {
            static const AaFont* const kN[1] = {&kFontSmall};
            static const int16_t kNH[1] = {17};
            const bool one = _w(kFontSmall, name) <= room;
            _textBox(name, x + 12, y + (one ? 16 : 7), room, 34, _c.text, false, kN, kNH, 1);
        }
        if (Hit* t = _hit(x, y, cw, rh, Act::Cmd))
            t->cmd = _cmd(HubCmd::Kind::MeetPick, v.meetWhen, c.id);
    }
    if (pages > 1) _pager(_tabY - 44, 40, _meetPage, pages, Act::MeetPage);
}

// ── The question in Jetzt ────────────────────────────────────────────────────
// Its text over its answers around the ring or over its scale with the poles;
// closed it shows how the answers are spread, none of them right or wrong.
inline void HubUi::_drawMeetRound(const HubView& v) {
    const QuizQuestion& q = *v.roundQ;
    const bool closed = v.phase == game::Phase::Closed, scale = v.type == game::RoundType::Scale;
    const bool anon = !closed && v.anonymous;
    const int16_t by = _tabY - 56;
    char buf[48];
    // Row 1: what it is, or that it closes; the round's number.
    snprintf(buf, sizeof(buf), "Runde %u", v.roundNo);
    const int16_t nw = _w(kFontSmall, buf) + 10;
    _textR(kFontSmall, W - kPad, kBodyY + 20, buf, _c.muted);
    if (v.closesIn) {
        _closingLine(v, kPad, kBodyY + 20, W - 2 * kPad - nw);
    } else {
        const int16_t lx = kPad + _label(kPad, kBodyY + 20, "KENNENLERNFRAGE") + 10;
        strlcpy(buf, anon ? "Stand alle 5 s" : q.category, sizeof(buf) - 3);
        if (_w(kFontSmall, buf) <= W - kPad - nw - lx)
            _textL(kFontSmall, lx, kBodyY + 20, buf, anon ? _c.accent : _c.muted);
    }
    // The question that follows, above its button "Anschlussfrage".
    const bool next = closed && v.meetNext && v.role != game::kHubRoleTutor;
    const int16_t nh = next ? 38 : 0;
    static const AaFont* const kQ[3] = {&kFontHead, &kFontBodyBold, &kFontSmall};
    static const int16_t kQH[3] = {25, 20, 16};
    int16_t y = kBodyY + 30;
    // Three or four answers stand as rows, the ring beside the question.
    const bool rows = !scale && q.count > 2;
    const int16_t r = 23, qw = W - 2 * kPad - (rows ? 2 * r + 10 : 0);
    if (rows) {
        const int16_t cx = W - kPad - r, cy = y + r;
        _roundRing(v, cx, cy, r, closed, false, 0);
        _ansAt(0, cx, cy);
        snprintf(buf, sizeof(buf), "%u/%u", v.answered, v.inRound());
        _textC(kFontLabel, cx, cy + AaText::capHeight(kFontLabel) / 2, buf, _c.text);
    }
    const int16_t qh = _cols ? by - nh - 8 - y : next ? 40 : 50;
    const int16_t used = _textBox(q.question, kPad, y, qw, qh, _c.text, false, kQ, kQH, 3);
    y += rows && used < 2 * r ? 2 * r : used;
    if (next) {
        const int16_t ny = by - nh - 2;
        _hline(kPad, ny, W - 2 * kPad, _c.line2);
        static const AaFont* const kN[2] = {&kFontSmall, &kFontLabel};
        static const int16_t kNH[2] = {16, 16};
        _textBox(v.meetNext->q.question, kPad, ny + 6, W - 2 * kPad, 33, _c.accent, false, kN, kNH,
                 2);
    }
    _colRight();
    const int16_t y0 = _cols ? kBodyY + 26 : y + 6, y1 = _cols ? _tabY - 4 : by - nh - 8;
    if (rows) {
        _meetRows(v, q, _cols ? kBodyY + 6 : y0, y1);
    } else if (!scale) {
        _quizCross(v, q, y0, y1, true);
    } else {
        // The ring small at the left, the average beside it, the bars below.
        const int16_t cx = kPad + r, cy = y0 + r, ph = q.count == 2 ? 16 : 0;
        _roundRing(v, cx, cy, r, closed, false, 0);
        _ansAt(0, cx, cy);
        snprintf(buf, sizeof(buf), "%u/%u", v.answered, v.inRound());
        _textC(kFontLabel, cx, cy + AaText::capHeight(kFontLabel) / 2, buf, _c.text);
        _drawScale(v, kPad, cy + r + 2, W - 2 * kPad, y1 - ph - (cy + r + 2), cy);
        _meetPoles(q, kPad, y1 - 2, W - 2 * kPad);
    }
    _colLeft();
    if (closed)
        _meetAfter(v, by);
    else
        _closeRound(v, by);
}

// Its three or four answers as rows, each with its text in full, who chose it
// (never in an anonymous round), the count and its share as a bar.
inline void HubUi::_meetRows(const HubView& v, const QuizQuestion& q, int16_t y0, int16_t y1) {
    const int16_t gap = 4, w = W - 2 * kPad, fr = 8, p = 2 * fr + 3;
    int16_t rh = (int16_t)((y1 - y0 - gap * (q.count - 1)) / q.count);
    if (rh > 48) rh = 48;
    char buf[96];
    for (uint8_t k = 0; k < q.count; k++) {
        const uint8_t value = quizSlot(q.count, (uint8_t)(k + 1)), d = (uint8_t)(value - 1);
        const int16_t y = y0 + k * (rh + gap);
        const uint16_t n = _count(v, value);
        _frame->fillRoundRect(kPad, y, w, rh, kRadius, _c.panel);
        _ansAt(value, (int16_t)(kPad + w / 2), (int16_t)(y + rh / 2));
        const int16_t bh = v.anonymous ? 9 : 3, room = w - 16;
        const int16_t bar = v.answered ? (int16_t)((int32_t)room * n / v.answered) : 0;
        _fill(kPad + 8, y + rh - bh - 2, room, bh, _c.line);
        if (bar) _fill(kPad + 8, y + rh - bh - 2, bar < room ? bar : room, bh, _keyCol[d]);
        const int16_t line = y + (rh < 42 ? 9 : 11);
        _tri(kPad + 15, line, d, 9, _keyCol[d]);
        snprintf(buf, sizeof(buf), "%u", n);
        const int16_t end = W - kPad - 8 - _w(kFontHead, buf) - 8;
        _textR(kFontHead, W - kPad - 8, y + rh - bh - 6, buf, _c.text);
        strlcpy(buf, q.answers[k], sizeof(buf) - 3);
        const int16_t tx = kPad + 26, tw = W - kPad - 5 - tx;
        const int8_t tr = _w(kFontLabel, buf) <= tw ? 0 : -1;  // a long one a little closer
        _fitText(kFontLabel, buf, tw, tr);
        _textL(kFontLabel, tx, line + AaText::capHeight(kFontLabel) / 2, buf, _c.text, tr);
        if (v.anonymous) continue;
        const uint8_t fit = (uint8_t)((end - tx) / p);
        const int16_t fy = y + rh - bh - 4 - fr;
        for (uint16_t i = 0, at = 0; i < v.devCount && at < fit; i++) {
            const HubDev& dv = v.dev[i];
            if (!dv.inSession || !dv.answered || dv.value != value) continue;
            const int16_t fx = tx + fr + at * p;
            if (++at == fit && n > fit) {
                snprintf(buf, sizeof(buf), "+%u", n - fit + 1);
                _textC(kFontLabel, fx, fy + AaText::capHeight(kFontLabel) / 2, buf, _c.text2);
                break;
            }
            _figureDisc(fx, fy, fr, _figureNo(dv), dv.n, false, kFontSmall);
        }
    }
}

// After it: the question that follows an estimate, else Weiter as after every
// round, with the next Kennenlernfrage in place of Nochmal.
inline void HubUi::_meetAfter(const HubView& v, int16_t by) {
    if (v.console) return _afterRound(v, by);
    // A Tutor-Hub cannot ask one: Weiter alone.
    if (v.role == game::kHubRoleTutor) return _weiter(v, kPad, by, W - 2 * kPad, 48, Btn::Primary);
    const int16_t lw = v.meetNext ? 68 : 108, x = kPad + lw + 8, w = W - kPad - x;
    if (v.meetNext) {
        _cmdButton(kPad, by, lw, 48, "Fertig", Btn::Secondary, _cmd(HubCmd::Kind::Ready));
        _tagRoom(v, PresenterDo::Weiter);
        _cmdButton(x, by, w, 48, "Anschlussfrage", Btn::Primary, _cmd(HubCmd::Kind::MeetAsk, 1));
        _buzzTag(v, PresenterDo::Weiter, x, by, w, 48);
        return;
    }
    _button(kPad, by, lw, 48, "Nächste Frage", v.meetState == 2 ? Btn::Secondary : Btn::Off,
            Act::Sheet, (uint8_t)Sheet::Meet);
    _weiter(v, x, by, w, 48, Btn::Primary);
}

// ── Proberunde ───────────────────────────────────────────────────────────────
// The entry before the first round, where Zuletzt stands later.
inline void HubUi::_practiceRow(const HubView& v, int16_t y, int16_t h) {
    _label(kPad, y, "PROBERUNDE");
    const int16_t ry = y + 6, x = kPad, w = W - 2 * kPad, bw = 86;
    _panel(x, ry, w, h);
    const char* ask = "Können alle antworten?";
    if (_w(kFontSmall, ask) > w - bw - 24) ask = "Antworten alle?";
    _textL(kFontSmall, x + 12, ry + h / 2 - 4, ask, _c.text);
    _textL(kFontSmall, x + 12, ry + h / 2 + 14, "Zählt nicht", _c.text2);
    _cmdButton(x + w - bw - 6, ry + 4, bw, h - 8, "Starten", v.present ? Btn::Secondary : Btn::Off,
               _cmd(HubCmd::Kind::Practice, 1));
}

// One press each on a harmless question: who can answer, who cannot and why.
inline void HubUi::_drawPractice(const HubView& v) {
    char buf[96], who[64];
    const int16_t by = _tabY - 56;
    // The pill says that nothing counts here.
    const int16_t pw = _w(kFontLabel, "PROBE", 1) + 16;
    _frame->fillRoundRect(kPad, kBodyY + 6, pw, 22, 4, _c.accent);
    _textL(kFontLabel, kPad + 8, kBodyY + 22, "PROBE", _c.ink, 1);
    _textL(kFontSmall, kPad + pw + 10, kBodyY + 22,
           _cols ? "Zählt nicht" : "Zählt nicht, steht nicht im Protokoll", _c.muted);
    static const AaFont* const kQ[2] = {&kFontTitle, &kFontHead};
    static const int16_t kQH[2] = {30, 24};
    int16_t y = kBodyY + 36;
    y += _textBox(kPracticeQ.question, kPad, y, W - 2 * kPad, _cols ? 52 : 32, _c.text, false, kQ,
                  kQH, 2);
    // Ja and Nein with their keys.
    y += 14;
    int16_t x = kPad;
    for (uint8_t k = 0; k < 2; k++) {
        const uint8_t d = (uint8_t)(quizSlot(2, (uint8_t)(k + 1)) - 1);
        _tri(x + 7, y - 5, d, 9, _keyCol[d]);
        x += 20 + _textL(kFontBody, x + 20, y, kPracticeQ.answers[k], _c.text) + 18;
    }
    if (!_cols) _textL(kFontSmall, x, y, "Eine Taste drücken", _c.text2);
    y += 10;
    _colRight();
    // Who has answered, in the ring; who has not and why beside or below it.
    const uint16_t of = v.inRound();
    const int16_t y0 = _cols ? kBodyY + 8 : y, y1 = _cols ? _tabY - 6 : by - 8;
    int16_t r = (int16_t)((y1 - y0 - 44) / 2);
    r = r > 48 ? 48 : r < 26 ? 26 : r;
    const int16_t cx = W / 2, cy = y0 + r + 2;
    _roundRing(v, cx, cy, r, false, false, 0);
    for (uint8_t a = 0; a < 6; a++) _ansAt(a, cx, cy);
    snprintf(buf, sizeof(buf), "%u/%u", v.answered, of);
    _countIn(cx, cy, r, buf, r >= 40 ? "antworten" : "", _c.muted);
    // Names in two lines at most: in reach without a press, then out of it.
    y = cy + r + 20;
    uint16_t open = 0, away = 0;
    for (uint8_t pass = 0; pass < 2; pass++) {
        size_t at = 0;
        who[0] = 0;
        uint16_t n = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (!d.inSession || d.teacher || (pass ? _reach(d) : !_reach(d) || d.answered))
                continue;
            n++;
            char name[24];
            _shortName(d, name, sizeof(name));
            if (d.anonymous || !name[0]) snprintf(name, sizeof(name), "Anonym");
            if (at < sizeof(who))
                at += snprintf(who + at, sizeof(who) - at, "%s%s", at ? ", " : "", name);
        }
        (pass ? away : open) = n;
        if (!n) continue;
        snprintf(buf, sizeof(buf), pass ? "Nicht erreichbar: %s" : "Noch nichts gedrückt: %s", who);
        _fitText(kFontSmall, buf, W - 2 * kPad);
        _textC(kFontSmall, W / 2, y, buf, pass ? _c.accent : _c.text);
        y += 18;
    }
    if (!open && v.answered) {
        strlcpy(buf, away ? "Alle anderen können antworten" : "Alle können antworten", sizeof(buf));
        const AaFont& f = _w(kFontBodyBold, buf) <= W - 2 * kPad ? kFontBodyBold : kFontSmall;
        _textC(f, W / 2, y + 2, buf, _c.rightHi);
    }
    _colLeft();
    if (v.role == game::kHubRoleTutor || !v.leads) {
        const int16_t half = (W - 2 * kPad - 8) / 2;
        _cmdButton(kPad, by, half, 48, "Beenden", Btn::Secondary, _cmd(HubCmd::Kind::RoundClose));
        _missingButton(v, kPad + half + 8, by, half, 48);
        return;
    }
    // Straight to the first round: the flow's, the quiz's, else a choice.
    _cmdButton(kPad, by, 108, 48, "Beenden", Btn::Secondary, _cmd(HubCmd::Kind::Practice, 0));
    const int16_t bx = kPad + 116, bw = W - 2 * kPad - 116;
    if (!v.planCount && !(v.quizOn && !v.quizOnce)) {
        _button(bx, by, bw, 48, "Erste Runde", Btn::Primary, Act::Sheet, (uint8_t)Sheet::RoundPick);
        return;
    }
    _tagRoom(v, PresenterDo::Weiter);
    if (v.planCount)
        _nextButton(v, bx, by, bw, 48, "Erste Runde", _cmd(HubCmd::Kind::PlanGo));
    else
        _cmdButton(bx, by, bw, 48, "Erste Frage", Btn::Primary, _cmd(HubCmd::Kind::QuizNext));
    _buzzTag(v, PresenterDo::Weiter, bx, by, bw, 48);
}

}  // namespace display
