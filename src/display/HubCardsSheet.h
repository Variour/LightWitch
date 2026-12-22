#pragma once
// The Ablauf the console leads (#593, docs/hub.md "With a console"): members
// of HubUi in a file of their own (included at the end of HubUi.h). The cards
// come from HubCards, on a Tutor-Hub by radio; every tap goes to the console
// as a CardTap and the list it sends back is what shows.

#include "HubUi.h"

namespace display {

// ── Taps ─────────────────────────────────────────────────────────────────────
inline HubCmd HubUi::_cardCmd(CardDo act, uint8_t value) const {
    CardTap t;
    t.act = act;
    t.key = act == CardDo::Undo ? 0 : _cardSel;
    t.value = value;
    HubCmd c = _cmd(HubCmd::Kind::CardDo);
    CardAct::pack(t, c.a, c.b, c.mac);
    return c;
}
// Something new, where the sheet In den Ablauf was opened for.
inline HubCmd HubUi::_cardAddCmd(CardAdd what, uint8_t value) const {
    CardTap t;
    t.act = CardDo::Add;
    t.what = what;
    t.value = value;
    t.placed = _cardAddAt != 0;
    t.after = _cardAddAt == 1 ? _cardAfter : 0;
    HubCmd c = _cmd(HubCmd::Kind::CardDo);
    CardAct::pack(t, c.a, c.b, c.mac);
    return c;
}

// A tap that goes to the console went out: what the screen does with it.
inline void HubUi::_cardTapped(const HubView& v, const HubCmd& c) {
    const CardTap t = CardAct::parse(c.a, c.b, c.mac);
    _cardFrom = 0;
    switch (t.act) {
        case CardDo::Redraw:
        case CardDo::Category:
        case CardDo::Style:
            // The sheet stays open and shows the new question.
            _cardAskAt = 0;
            return;
        case CardDo::Skip:
        case CardDo::Remove:
            _cardUndoAt = _cardPlace;
            break;
        case CardDo::Add:
        case CardDo::Undo:
            // The Zeitstrahl goes to the card that comes in.
            _cardHadN = v.cards ? v.cards->count : 0;
            for (uint8_t i = 0; i < _cardHadN; i++) _cardHad[i] = v.cards->card[i].key;
            break;
        default:
            return;  // Früher, Später: the card stays picked
    }
    _cardSel = 0;
    if (_sheet == Sheet::CardOpen || _sheet == Sheet::CardAdd) {
        _sheet = Sheet::None;
        _depth = 0;
        _makeBig(Zone::Flow);
    }
}

inline void HubUi::_cardAct(const HubView& v, Act act, uint8_t a) {
    if (!v.cards) return;
    switch (act) {
        case Act::CardSel:
            _cardSel = _cardSel == a ? 0 : a;
            _pastSel = 0xFF;
            return;
        case Act::CardOpen:
            _cardFrom = 0;
            _cardAskAt = 0;
            _open(Sheet::CardOpen);
            return;
        case Act::CardAsk:
            _cardAskAt = 0;
            return;
        case Act::CardAdd:
            _cardAddAt = a;
            _cardAfter = a == 1 ? _cardSel : 0;
            _cardFrom = 0;
            _open(Sheet::CardAdd);
            return;
        case Act::CardPick:
            _cardFrom = a;
            _cardPage = 0;
            return;
        case Act::CardPage:
            _cardPage = a;
            return;
        default:
            return;
    }
}

// The card picked and the sheets go with the list; an open card asks for its
// text.
inline void HubUi::_followCards(const HubView& v) {
    const bool sheet = _sheet == Sheet::CardOpen || _sheet == Sheet::CardAdd;
    if (!_cardsOn) {
        _cardSel = _cardFrom = _cardNew = 0;
        _cardHadN = kNoneSought;
        if (sheet) _closeSheet();
        return;
    }
    const HubCards& l = *v.cards;
    if (_cardHadN != kNoneSought && !l.waiting) {
        _cardNew = 0;
        for (uint8_t i = 0; i < l.count && !_cardNew; i++)
            if (!memchr(_cardHad, l.card[i].key, _cardHadN)) _cardNew = l.card[i].key;
        _cardHadN = kNoneSought;
    }
    const uint8_t at = l.find(_cardSel);
    if (_cardSel && (at >= l.count || l.card[at].now())) {
        _cardSel = _cardFrom = 0;
        if (sheet) _closeSheet();
        return;
    }
    if (_cardSel) _cardPlace = (uint8_t)(at - l.first());
    if (_sheet == Sheet::CardAdd && l.why[0]) return _closeSheet();
    if (_sheet != Sheet::CardOpen || v.operating || l.waiting) return;
    const bool mine = l.state != HubCards::Text::None && l.text.key == _cardSel;
    // Asked anew for every opening, as its text of before may be an old one,
    // and once more when the card changed.
    if (!_cardAskAt || (!mine && _now - _cardAskAt > 500)) {
        _cardAskAt = _now ? _now : 1;
        _push(_cardCmd(CardDo::Open));
    }
}

// ── Ablauf ───────────────────────────────────────────────────────────────────
// The Zeitstrahl as in the hub's own Ablauf (_flowZone): the past rounds, on
// the Marke the card that runs, then the ones that come. A tap on one shows
// what it allows; Play is Weiter.
inline void HubUi::_cardsZone(const HubView& v, bool big) {
    const HubCards& l = *v.cards;
    char buf[112];
    const int16_t top = kBodyY;
    const bool low = _land && !big;
    const int16_t ly = (int16_t)(top + (big ? 22 : low ? 12 : 14));
    const uint8_t first = l.first(), n = (uint8_t)(l.count - first);
    const char* asked = _cardsWho(v);
    // At the right of "ABLAUF": what is wrong, what it waits for, else how
    // much comes.
    const bool lost = l.lost;
    if (lost)
        snprintf(buf, sizeof(buf), "%s antwortet nicht", asked);
    else if (l.waiting)
        snprintf(buf, sizeof(buf), "wartet auf %s", asked);
    else if (n + l.more)
        snprintf(buf, sizeof(buf), l.free ? "%s, noch %u, dann Zufallsfragen" : "%s, noch %u",
                 l.title, n + l.more);
    else
        snprintf(buf, sizeof(buf), l.free ? "%s, Zufallsfragen" : "%s", l.title);
    const bool side = big && _land, playR = !big && _land;
    const int16_t lx = !big && !_land ? (int16_t)(kPad + kPlayW + 6) : 0;
    const int16_t vw = (int16_t)(W - lx -
                                 (side    ? kFlowSideW + kPad + 8
                                  : playR ? kPlayW + kPad + 6
                                          : 0));
    const int16_t nx = side ? (int16_t)(vw - 4) : (int16_t)(W - kPad);
    _fitText(kFontSmall, buf, (int16_t)(nx - kPad - 64));
    _textR(kFontSmall, nx, ly, buf, lost ? _c.accent : _c.muted);

    const int16_t vx = _vx, vy = _vy, x0 = _v0x, y0 = _v0y, x1 = _v1x, y1 = _v1y;
    if (lx || side || playR)
        _view((int16_t)(vx + lx), vy, x0 > vx + lx ? x0 : (int16_t)(vx + lx), y0,
              side || playR ? (int16_t)(vx + lx + vw) : x1, y1);
    const uint8_t pastN = _pastN(v);
    const uint8_t sel = big && _cardSel ? l.find(_cardSel) : HubCards::kMax;
    const uint8_t pick = sel < l.count ? (uint8_t)(sel - first) : 0xFF;
    const bool tail = l.more || l.free;
    Timeline& tl = _tl;
    tl.s = big ? Timeline::Sizes{36, 40, 128, 128, 8} : Timeline::Sizes{32, 36, 134, 134, 6};
    tl.past = pastN;
    tl.next = (uint8_t)(n + (tail ? 1 : 0));
    tl.viewW = vw;
    tl.nowW = !first ? 0 : big ? 140 : 108;
    // The + that puts something in as the next one, and behind the card
    // picked; while nothing is picked, Rückgängig where a card left.
    const bool add = big && l.add && !l.waiting && !l.why[0];
    tl.plusW = add ? 32 : 0;
    const bool behind = pick < n && l.card[sel].after() && !l.waiting && !l.why[0];
    const bool undo = big && pick >= n && l.undo[0] && !l.waiting;
    tl.gapAt = behind ? (uint8_t)(pick + 1) : undo ? (_cardUndoAt < n ? _cardUndoAt : n) : 0xFF;
    tl.gapW = behind ? 28 : undo ? 112 : 0;
    int16_t sh = big && _tlShift >= 0 ? tl.clamp(_tlShift) : tl.anchor();
    if (tl.next && (!big || _tlShift < 0)) sh = tl.keep(0, sh);
    if (first && (!big || _tlShift < 0)) sh = tl.keepNow(sh);
    if (pick < n) sh = tl.keep(pick, sh);
    if (behind || (undo && _tlShift < 0)) sh = tl.keepGap(sh);
    if (big && _cardNew) {
        const uint8_t at = l.find(_cardNew);
        if (at < l.count && at >= first) _tlShift = sh = tl.keep((uint8_t)(at - first), sh);
        _cardNew = 0;
    }
    if (big) _tlShown = sh;
    const int16_t cy0 = (int16_t)(top + (side  ? 24
                                         : big ? 32
                                         : low ? 16
                                               : 20)),
                  ch = side  ? 134
                       : big ? 150
                       : low ? 42
                             : 48;
    const int16_t axis = (int16_t)(cy0 + ch + (side ? 6 : big ? 10 : low ? 4 : 5));
    if (big) _swipeArea(0, cy0, vw, (int16_t)(axis + 8 - cy0), Swipe::Flow);
    _hline(0, axis, vw, _c.line2);
    if (_pastSel >= pastN) _pastSel = 0xFF;
    for (uint8_t i = 0; i < pastN; i++) {
        const int16_t x = (int16_t)(tl.pastX(i) - sh), w = tl.s.pastW;
        if (x + w < 0 || x >= vw) continue;
        _pastCard(v.past[i], x, cy0, w, big ? 64 : ch, big);
        if (big && _pastSel == i) _frameRect(x, cy0, w, 64, _c.text);
        if (big) _hit(x, cy0, w, 64, Act::PastSel, i);
        _disc((int16_t)(x + w / 2), axis, 2, _c.line2);
    }
    const int16_t mx = (int16_t)(tl.marker() - sh);
    if (mx > -8 && mx < vw + 8) {
        _fill((int16_t)(mx - 1), (int16_t)(cy0 - 4), 3, (int16_t)(axis - cy0 + 4), _c.accent);
        _disc(mx, axis, first ? 7 : 5, _c.accent);
        if (first) _disc(mx, axis, 3, _c.bg);
    }
    if (first) _cardBox(v, l.card[0], (int16_t)(tl.nowX() - sh), cy0, tl.nowW, ch, big);
    if (add) _plusDisc((int16_t)(tl.plusX() - sh), (int16_t)(cy0 + 22), 2);
    for (uint8_t j = 0; j < n; j++) {
        const int16_t x = (int16_t)(tl.nextX(j) - sh), w = tl.nextWidth(j);
        if (x + w < 0 || x >= vw) continue;
        _cardBox(v, l.card[first + j], x, cy0, w, ch, big);
        _disc((int16_t)(x + w / 2), axis, 3, !first && j == 0 ? _c.accent : _c.text2);
    }
    if (tail) {
        // What the list does not name any more.
        const int16_t x = (int16_t)(tl.nextX(n) - sh), w = tl.nextWidth(n);
        if (x + w > 0 && x < vw) {
            if (l.more)
                snprintf(buf, sizeof(buf),
                         l.free ? "und %u weitere, dann Zufallsfragen" : "und %u weitere", l.more);
            else
                strlcpy(buf, "danach Zufallsfragen", sizeof(buf));
            static const AaFont* const kF[1] = {&kFontSmall};
            static const int16_t kFH[1] = {16};
            _textBox(buf, (int16_t)(x + 2), (int16_t)(cy0 + (big ? 14 : 8)), (int16_t)(w - 4),
                     (int16_t)(ch - 8), _c.muted, false, kF, kFH, 1);
        }
    }
    if (undo) {
        const int16_t ux = (int16_t)(tl.gapX() - sh);
        if (ux + tl.gapW > 0 && ux < vw) _cardUndo(v, ux, cy0, tl.gapW, 92);
    }
    if (behind) _plusDisc((int16_t)(tl.gapX() - sh + tl.gapW / 2), (int16_t)(cy0 + ch / 2), 1);
    if (!tl.next && !undo) {
        const int16_t tx = (int16_t)(tl.after() - sh + 2);
        static const AaFont* const kF[1] = {&kFontSmall};
        static const int16_t kFH[1] = {16};
        _textBox("Noch nichts geplant", tx, (int16_t)(cy0 + (big ? 34 : 8)), (int16_t)(vw - 4 - tx),
                 (int16_t)(ch - 8), _c.muted, false, kF, kFH, 1);
    }
    if (lx || side || playR) _view(vx, vy, x0, y0, x1, y1);
    if (!big) return _drawPlay();
    if (side) return _cardsSide(v, axis, tl.dot(sh), tl.dots(), pastN, vw);
    _dots((int16_t)(axis + 16), tl.dot(sh), tl.dots(), Act::TlPage, true);

    const int16_t by = (int16_t)(axis + 32), bh = 42, gap = 8;
    const int16_t cx = (int16_t)(kPad + kPlayW + 6), ry = (int16_t)(by + bh + 6),
                  rw = (int16_t)(W - kPad - cx);
    const int16_t half2 = (int16_t)((rw - gap) / 2), half = (int16_t)((W - 2 * kPad - gap) / 2);
    if (_cardsSay(v, kPad, (int16_t)(by - 4), (int16_t)(W - 2 * kPad), 50)) {
        _cardsRow(v, cx, ry, rw, 44);
    } else if (pick < n) {
        const HubCard& c = l.card[sel];
        static const char* const kMoves[3] = {"Früher", "Später", "Entfernen"};
        static constexpr CardDo kDo[3] = {CardDo::Up, CardDo::Down, CardDo::Remove};
        const int16_t bw = (int16_t)((W - 2 * kPad - 2 * gap) / 3);
        for (uint8_t k = 0; k < 3; k++)
            _cmdButton((int16_t)(kPad + k * (bw + gap)), by, bw, bh, kMoves[k],
                       c.allows(kDo[k]) && !l.waiting ? Btn::Secondary : Btn::Off,
                       _cardCmd(kDo[k]));
        const bool open = c.kind == HubCard::Kind::Question;
        _cmdButton(cx, ry, open ? half2 : rw, 44, "Überspringen",
                   c.allows(CardDo::Skip) && !l.waiting ? Btn::Secondary : Btn::Off,
                   _cardCmd(CardDo::Skip));
        if (open)
            _button((int16_t)(cx + half2 + gap), ry, (int16_t)(rw - half2 - gap), 44, "Öffnen",
                    Btn::Secondary, Act::CardOpen);
    } else if (_pastSel < pastN) {
        const int16_t kw = 132;
        _pastWords(v, v.past[_pastSel], kPad, by, (int16_t)(W - 2 * kPad - kw - gap), bh);
        _button((int16_t)(W - kPad - kw), by, kw, bh, "Korrigieren", Btn::Secondary, Act::PastFix,
                _pastSel);
        _cardsRow(v, cx, ry, rw, 44);
    } else {
        const bool can = !l.waiting;
        _cardAddAt = 0;
        _cmdButton(kPad, by, half, bh, "+ Zufallsfrage", can ? Btn::Secondary : Btn::Off,
                   _cardAddCmd(CardAdd::Question));
        _button((int16_t)(kPad + half + gap), by, (int16_t)(W - 2 * kPad - half - gap), bh,
                "+ Anderes", can ? Btn::Secondary : Btn::Off, Act::CardAdd, 0);
        _cardsRow(v, cx, ry, rw, 44);
    }
    _drawPlay();
}

// Querformat: the same in the column at the right (_flowSide).
inline void HubUi::_cardsSide(const HubView& v, int16_t axis, uint16_t dot, uint16_t dots,
                              uint8_t pastN, int16_t vw) {
    {
        const int16_t keepW = W;
        const int16_t vx = _vx, vy = _vy, x0 = _v0x, y0 = _v0y, x1 = _v1x, y1 = _v1y;
        _view(vx, vy, x0, y0, (int16_t)(vx + vw), y1);
        W = vw;
        _dots((int16_t)(axis + 16), dot, dots, Act::TlPage, true);
        W = keepW;
        _view(vx, vy, x0, y0, x1, y1);
    }
    const HubCards& l = *v.cards;
    const int16_t cx = (int16_t)(W - kPad - kFlowSideW), cw = kFlowSideW, gap = 8;
    const int16_t half = (int16_t)((cw - gap) / 2), bh = 40;
    const int16_t r1 = kBodyY + 4, r2 = (int16_t)(r1 + bh + 4), r3 = (int16_t)(r2 + bh + 4);
    const uint8_t sel = _cardSel ? l.find(_cardSel) : HubCards::kMax;
    const int16_t x2 = (int16_t)(cx + half + gap);
    if (_cardsSay(v, cx, r1, cw, (int16_t)(2 * bh + 4))) {
        _cardsRow(v, cx, r3, cw, bh);
    } else if (sel < l.count) {
        const HubCard& c = l.card[sel];
        auto on = [&](CardDo d) { return c.allows(d) && !l.waiting ? Btn::Secondary : Btn::Off; };
        _cmdButton(cx, r1, half, bh, "Früher", on(CardDo::Up), _cardCmd(CardDo::Up));
        _cmdButton(x2, r1, half, bh, "Später", on(CardDo::Down), _cardCmd(CardDo::Down));
        const bool open = c.kind == HubCard::Kind::Question;
        _cmdButton(cx, r2, open ? half : cw, bh, "Entfernen", on(CardDo::Remove),
                   _cardCmd(CardDo::Remove));
        if (open) _button(x2, r2, half, bh, "Öffnen", Btn::Secondary, Act::CardOpen);
        _cmdButton(cx, r3, cw, bh, "Überspringen", on(CardDo::Skip), _cardCmd(CardDo::Skip));
    } else if (_pastSel < pastN) {
        _pastWords(v, v.past[_pastSel], cx, r1, cw, bh);
        _button(cx, r2, cw, bh, "Korrigieren", Btn::Secondary, Act::PastFix, _pastSel);
        _cardsRow(v, cx, r3, cw, bh);
    } else {
        const Btn can = l.waiting ? Btn::Off : Btn::Secondary;
        _cardAddAt = 0;
        _cmdButton(cx, r1, cw, bh, "+ Zufallsfrage", can, _cardAddCmd(CardAdd::Question));
        _button(cx, r2, cw, bh, "+ Anderes", can, Act::CardAdd, 0);
        _cardsRow(v, cx, r3, cw, bh);
    }
    _drawPlay(kFlowSideW);
}

// Zurück, and on the main hub the console's settings.
inline void HubUi::_cardsRow(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    const bool sets = _consoleSettings(v);
    const int16_t bw = sets ? (int16_t)((w - 8) / 2) : w;
    _cmdButton(x, y, bw, h, "Zurück", Btn::Secondary, _cmd(HubCmd::Kind::Back));
    if (!sets) return;
    const int16_t sx = (int16_t)(x + bw + 8), sw = (int16_t)(w - bw - 8);
    const bool down = _pressed(sx, y, sw, h);
    _panel(sx, y, sw, h, down);
    const int16_t tw = (int16_t)(28 + _w(kFontSmall, "Konsole")),
                  tx = (int16_t)(sx + (sw - tw) / 2);
    _sliders(tx, y + h / 2 - 7, _c.text2);
    _textL(kFontSmall, tx + 28, (int16_t)(y + (h + AaText::capHeight(kFontSmall)) / 2), "Konsole",
           _c.text);
    _hit(sx, y, sw, h, Act::Sheet, (uint8_t)Sheet::Console);
}

// Why the console did not take a tap, or why nothing can be changed now, in
// place of the buttons that change the list; false: neither.
inline bool HubUi::_cardsSay(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    const HubCards& l = *v.cards;
    if (!l.note[0] && !l.why[0]) return false;
    _sayPanel(l.note[0] ? l.note : l.why, l.note[0] != 0, x, y, w, h);
    return true;
}

// The sentence in a panel, in the accent's frame when it answers a tap.
inline void HubUi::_sayPanel(const char* s, bool answer, int16_t x, int16_t y, int16_t w,
                             int16_t h) {
    _panel(x, y, w, h);
    if (answer) _frameRect(x, y, w, h, _c.accent);
    static const AaFont* const kF[1] = {&kFontSmall};
    static const int16_t kFH[1] = {16};
    const int16_t tw = (int16_t)(w - 20);
    uint16_t at[8], len[8];
    const uint8_t most = (uint8_t)(h / kFH[0]), n = _wrap(kFontSmall, s, tw, most, at, len);
    const int16_t th = (int16_t)((n ? n : most) * kFH[0]);
    _textBox(s, (int16_t)(x + 10), (int16_t)(y + (h - th) / 2 + 2), tw, th,
             answer ? _c.text : _c.text2, false, kF, kFH, 1);
}

// Who answers the taps made here.
inline const char* HubUi::_cardsWho(const HubView& v) {
    return v.role == game::kHubRoleTutor && v.mainName[0] ? v.mainName : "Konsole";
}

// A card: its kind, its title and, groß, its line. The one that runs is in
// Jetzt's colour in the accent's frame and makes Jetzt groß.
inline void HubUi::_cardBox(const HubView& v, const HubCard& c, int16_t x, int16_t y, int16_t w,
                            int16_t h, bool big) {
    const HubCards& l = *v.cards;
    const bool now = c.now(), sel = big && _cardSel == c.key;
    const bool down = big && !now && _pressed(x, y, w, h);
    const uint16_t bg = now ? _zoneCol[1 + (uint8_t)Zone::Now] : down ? _c.line : _c.panel;
    _frame->fillRoundRect(x, y, w, h, kRadius, bg);
    if (sel)
        _frameRect(x, y, w, h, _c.text);
    else if (now || (!l.first() && l.card[0].key == c.key))
        _frameRect(x, y, w, h, _c.accent);
    // Its content is on its way.
    if (!c.here) return;
    const bool grey = l.waiting && l.waitKey == c.key;
    const uint16_t ink = grey ? _c.grey : _c.text, ink2 = grey ? _c.grey : _c.text2;
    static const AaFont* const kT[2] = {&kFontBodyBold, &kFontSmall};
    static const int16_t kTH[2] = {20, 16};
    if (!big) {
        _cardGlyph(c.kind, (int16_t)(x + 15), (int16_t)(y + h / 2), ink2, bg);
        const int16_t tw = (int16_t)(w - 33);
        uint16_t at[3], len[3];
        const uint8_t lines = _wrap(kFontSmall, c.title, tw, 2, at, len);
        const int16_t th = (int16_t)((lines == 1 ? 1 : 2) * 16);
        _textBox(c.title, (int16_t)(x + 31), (int16_t)(y + (h - th) / 2 + 2), tw, th, ink, false,
                 kT + 1, kTH + 1, 1);
        if (now) _hit(x, y, w, h, Act::Zone, (uint8_t)Zone::Now);
        return;
    }
    _cardGlyph(c.kind, (int16_t)(x + 20), (int16_t)(y + 20), ink2, bg);
    if (now)
        _textR(kFontSmall, (int16_t)(x + w - 8), (int16_t)(y + 24), "JETZT", _c.accent);
    else if (c.locked())
        _lock((int16_t)(x + w - 18), (int16_t)(y + 20), _c.muted, bg);
    const int16_t ty = (int16_t)(y + 42), lh = 36;
    _textBox(c.title, (int16_t)(x + 10), ty, (int16_t)(w - 16), (int16_t)(y + h - lh - 4 - ty), ink,
             false, kT, kTH, 2);
    // While a round runs, how far it is.
    char title[40], sub[64];
    strlcpy(sub, c.line, sizeof(sub));
    if (now && _nowRound(v)) {
        float frac = 0;
        uint16_t col = 0;
        _nowWords(v, title, sub, sizeof(title), frac, col);
    }
    _textBox(sub, (int16_t)(x + 10), (int16_t)(y + h - lh), (int16_t)(w - 16), 32, ink2, false,
             kT + 1, kTH + 1, 1);
    if (now)
        _hit(x, y, w, h, Act::Zone, (uint8_t)Zone::Now);
    else
        _hit(x, y, w, h, Act::CardSel, c.key);
}

// What a card is: a question's bubble, a game's pad, the steps of the
// Zwischenstand, the bars of a pause, else a step on.
inline void HubUi::_cardGlyph(HubCard::Kind kind, int16_t cx, int16_t cy, uint16_t ink,
                              uint16_t bg) {
    switch (kind) {
        case HubCard::Kind::Question: {
            _frame->fillRoundRect(cx - 12, cy - 11, 24, 18, 6, ink);
            const float t[6] = {(float)cx - 8, (float)cy + 5, (float)cx - 2,
                                (float)cy + 5, (float)cx - 9, (float)cy + 12};
            _poly(t, 3, ink);
            _textC(kFontLabel, cx, (int16_t)(cy - 2 + AaText::capHeight(kFontLabel) / 2), "?", bg);
            return;
        }
        case HubCard::Kind::Game:
            _frame->fillRoundRect(cx - 13, cy - 8, 26, 16, 7, ink);
            _fill(cx - 10, cy - 1, 8, 2, bg);
            _fill(cx - 7, cy - 4, 2, 8, bg);
            _disc(cx + 5, cy + 2, 2, bg);
            _disc(cx + 9, cy - 2, 2, bg);
            return;
        case HubCard::Kind::Standings:
            _fill(cx - 12, cy, 7, 10, ink);
            _fill(cx - 4, cy - 9, 7, 19, ink);
            _fill(cx + 4, cy - 4, 7, 14, ink);
            return;
        case HubCard::Kind::Break:
            _frame->fillRoundRect(cx - 7, cy - 9, 5, 18, 2, ink);
            _frame->fillRoundRect(cx + 2, cy - 9, 5, 18, 2, ink);
            return;
        case HubCard::Kind::Step:
            _ring(cx, cy, 10, 8, ink);
            _disc(cx, cy, 4, ink);
            return;
    }
}

// Rückgängig with what comes back.
inline void HubUi::_cardUndo(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    const bool down = _pressed(x, y, w, h);
    const uint16_t bg = down ? _c.line : _c.bg;
    _frame->fillRoundRect(x, y, w, h, kRadius, bg);
    _frame->drawRoundRect(x, y, w, h, kRadius, _c.text2);
    const int16_t cx = (int16_t)(x + w / 2), cy = (int16_t)(y + 20);
    const float ends[2] = {90.0f, 360.0f};
    const uint16_t cols[2] = {bg, _c.text};
    _ringParts(cx, cy, 11, 8, ends, cols, 2);
    _tri((float)(cx + 9), (float)(cy - 8), 3, 9, _c.text);
    _textC(kFontLabel, cx, (int16_t)(y + 50), "Rückgängig", _c.text);
    static const AaFont* const kF[1] = {&kFontSmall};
    static const int16_t kFH[1] = {15};
    _textBox(v.cards->undo, (int16_t)(x + 5), (int16_t)(y + 58), (int16_t)(w - 10), 30, _c.text2,
             true, kF, kFH, 1);
    if (Hit* t = _hit(x, y, w, h, Act::Cmd)) t->cmd = _cardCmd(CardDo::Undo);
}

// The + on the Zeitstrahl; how as in Act::CardAdd.
inline void HubUi::_plusDisc(int16_t x, int16_t y, uint8_t how) {
    const bool down = _pressed((int16_t)(x - 16), (int16_t)(y - 16), 32, 32);
    _disc(x, y, 13, down ? _c.text2 : _c.line2);
    _fill((int16_t)(x - 6), (int16_t)(y - 1), 12, 3, _c.text);
    _fill((int16_t)(x - 1), (int16_t)(y - 6), 3, 12, _c.text);
    _hit((int16_t)(x - 16), (int16_t)(y - 16), 32, 32, Act::CardAdd, how);
}

// ── A card opened ────────────────────────────────────────────────────────────
// The question to read before it is asked, never its solution; below what can
// be changed on it.
inline void HubUi::_drawCardOpen(const HubView& v) {
    const HubCards& l = *v.cards;
    const HubCard& c = l.card[l.find(_cardSel)];
    if (_cardFrom)
        return _drawCardList(v, (CardList)(_cardFrom - 1),
                             _cardFrom - 1 == (uint8_t)CardList::Style ? c.styles : 0xFFFFFFFFu,
                             _cardFrom - 1 == (uint8_t)CardList::Style ? c.style : c.category);
    _title("", true);
    static const AaFont* const kH[3] = {&kFontTitle, &kFontHead, &kFontBodyBold};
    static const int16_t kHH[3] = {28, 24, 19};
    const int16_t hw = (int16_t)(W - 2 * kPad - 48);
    const int16_t used = _textBox(c.title, kPad, kBodyY + 14, hw, 42, _c.text, false, kH, kHH, 3);
    int16_t y = (int16_t)(kBodyY + 14 + used);
    if (c.line[0]) {
        char buf[HubCard::kLine + 4];
        strlcpy(buf, c.line, sizeof(buf) - 3);
        _fitText(kFontSmall, buf, W - 2 * kPad);
        _textL(kFontSmall, kPad, y + 12, buf, _c.muted);
        y += 18;
    }
    y += 6;
    auto on = [&](CardDo d) { return c.allows(d) && !l.waiting; };
    auto btn = [&](CardDo d) { return on(d) ? Btn::Secondary : Btn::Off; };
    const CardChoices &cats = l.choices(CardList::Category), &kinds = l.choices(CardList::Style);
    const char* cat = c.category < cats.have ? cats.label[c.category] : "";
    const char* kind = c.style < kinds.have ? kinds.label[c.style] : "";
    const bool byCat = on(CardDo::Category) && cats.have > 1,
               byKind = on(CardDo::Style) && (c.styles & (c.styles - 1)) != 0;
    if (W > HubBoard::kWidth) {
        const int16_t rw = 176, rx = (int16_t)(W - kPad - rw), bh = 42, g = 6;
        const int16_t r4 = (int16_t)(_tabY - 8 - bh), r3 = (int16_t)(r4 - g - bh),
                      r2 = (int16_t)(r3 - g - bh), r1 = (int16_t)(r2 - g - bh);
        _cardText(v, c, kPad, y, (int16_t)(rx - 10 - kPad), (int16_t)(_tabY - 8 - y));
        _cardField(rx, r1, rw, bh, "Kategorie", cat, byCat, CardList::Category);
        _cardField(rx, r2, rw, bh, "Art der Frage", kind, byKind, CardList::Style);
        _cmdButton(rx, r3, rw, bh, "Andere Frage", btn(CardDo::Redraw), _cardCmd(CardDo::Redraw));
        _cmdButton(rx, r4, rw, bh, "Überspringen", btn(CardDo::Skip), _cardCmd(CardDo::Skip));
        return;
    }
    const int16_t bh = 46, half = (int16_t)((W - 2 * kPad - 8) / 2);
    const int16_t x2 = (int16_t)(kPad + half + 8), r2 = (int16_t)(_tabY - 10 - bh),
                  r1 = (int16_t)(r2 - 8 - bh);
    _cardText(v, c, kPad, y, (int16_t)(W - 2 * kPad), (int16_t)(r1 - 8 - y));
    _cardField(kPad, r1, half, bh, "Kategorie", cat, byCat, CardList::Category);
    _cardField(x2, r1, half, bh, "Art der Frage", kind, byKind, CardList::Style);
    _cmdButton(kPad, r2, half, bh, "Andere Frage", btn(CardDo::Redraw), _cardCmd(CardDo::Redraw));
    _cmdButton(x2, r2, half, bh, "Überspringen", btn(CardDo::Skip), _cardCmd(CardDo::Skip));
}

// The question and its answers, or where they are.
inline void HubUi::_cardText(const HubView& v, const HubCard& c, int16_t x, int16_t y, int16_t w,
                             int16_t h) {
    const HubCards& l = *v.cards;
    const bool mine = l.text.key == c.key && !l.waiting && _cardAskAt;
    const bool lostText = !v.operating && mine && l.state == HubCards::Text::Lost;
    // Why a change did not go, above the question.
    if (!lostText && (l.note[0] || l.lost)) {
        char say[HubCards::kNote + 8];
        if (l.note[0])
            strlcpy(say, l.note, sizeof(say));
        else
            snprintf(say, sizeof(say), "%s antwortet nicht.", _cardsWho(v));
        uint16_t at[8], len[8];
        const uint8_t n = _wrap(kFontSmall, say, (int16_t)(w - 20), 6, at, len);
        const int16_t nh = (int16_t)((n ? n : 1) * 16 + 10);
        _sayPanel(say, true, x, y, w, nh);
        y = (int16_t)(y + nh + 6);
        h = (int16_t)(h - nh - 6);
    }
    _panel(x, y, w, h);
    const int16_t tx = (int16_t)(x + 12), tw = (int16_t)(w - 24);
    static const AaFont* const kS[2] = {&kFontBody, &kFontSmall};
    static const int16_t kSH[2] = {21, 16};
    if (v.operating || !mine || l.state != HubCards::Text::Here) {
        char buf[HubCards::kNote + 8];
        if (v.operating)
            strlcpy(buf, "Die Frage zeigt der Hub, sobald sie läuft.", sizeof(buf));
        else if (lostText && l.note[0])
            strlcpy(buf, l.note, sizeof(buf));
        else if (lostText)
            snprintf(buf, sizeof(buf), "%s antwortet nicht.", _cardsWho(v));
        else
            strlcpy(buf, l.waiting ? "Die Konsole sucht die Frage aus." : "Der Text kommt.",
                    sizeof(buf));
        const int16_t used = _textBox(buf, tx, (int16_t)(y + 14), tw, (int16_t)(h - 20), _c.text2,
                                      false, kS, kSH, 2);
        if (lostText)
            _button(tx, (int16_t)(y + 24 + used), 130, 40, "Noch einmal", Btn::Secondary,
                    Act::CardAsk);
        return;
    }
    const CardText& t = l.text;
    if (!t.question[0]) {
        _textBox("Diese Karte hat keinen Text.", tx, (int16_t)(y + 14), tw, (int16_t)(h - 20),
                 _c.text2, false, kS, kSH, 2);
        return;
    }
    // The largest type both fit in whole: first with the question at least
    // bold, then small; the last way cuts the answers to a line each.
    struct Way {
        const AaFont* f;
        int16_t lh, gap;
        uint8_t lines;
    };
    static const Way kWays[4] = {{&kFontBody, 20, 5, 3},
                                 {&kFontSmall, 16, 5, 3},
                                 {&kFontSmall, 16, 4, 2},
                                 {&kFontSmall, 16, 2, 1}};
    static const AaFont* const kQ[4] = {&kFontTitle, &kFontHead, &kFontBodyBold, &kFontSmall};
    static const int16_t kQH[4] = {30, 25, 20, 16};
    const int16_t aw = (int16_t)(tw - 14), room = (int16_t)(h - 26);
    uint16_t at[8], len[8];
    uint8_t lines[CardText::kAnswers] = {}, way = 0;
    int16_t need = 0;
    for (uint8_t k = 0; k < 8; k++) {
        way = k % 4;
        const Way& y1 = kWays[way];
        bool fits = true;
        need = 0;
        for (uint8_t i = 0; i < t.count; i++) {
            lines[i] = _wrap(*y1.f, t.answers[i], aw, y1.lines, at, len);
            if (!lines[i]) fits = false, lines[i] = 1;
            need = (int16_t)(need + lines[i] * y1.lh + y1.gap);
        }
        const uint8_t q = k < 4 ? 2 : 3;
        const int16_t most = (int16_t)((room - need) / kQH[q]);
        if ((fits || k == 7) &&
            (most > 0 && _wrap(*kQ[q], t.question, tw, most > 8 ? 8 : (uint8_t)most, at, len)))
            break;
    }
    const Way& a1 = kWays[way];
    const int16_t qy = (int16_t)(y + 12);
    const int16_t used =
        _textBox(t.question, tx, qy, tw, (int16_t)(room - need), _c.text, false, kQ, kQH, 4);
    int16_t ay = (int16_t)(qy + used + 10);
    for (uint8_t i = 0; i < t.count; i++) {
        _disc((int16_t)(tx + 3), (int16_t)(ay + AaText::capHeight(*a1.f) / 2), 3, _c.accent);
        if (lines[i] == 1) {
            char a[CardText::kAnswer + 4];
            strlcpy(a, t.answers[i], sizeof(a) - 3);
            _fitText(*a1.f, a, aw);
            _textL(*a1.f, (int16_t)(tx + 14), (int16_t)(ay + AaText::capHeight(*a1.f)), a,
                   _c.text2);
        } else {
            _textBox(t.answers[i], (int16_t)(tx + 14), ay, aw, (int16_t)(lines[i] * a1.lh),
                     _c.text2, false, &a1.f, &a1.lh, 1);
        }
        ay = (int16_t)(ay + lines[i] * a1.lh + a1.gap);
    }
}

// A field that opens a list: its name above its value.
inline void HubUi::_cardField(int16_t x, int16_t y, int16_t w, int16_t h, const char* name,
                              const char* value, bool on, CardList list) {
    _panel(x, y, w, h, on && _pressed(x, y, w, h));
    char buf[CardChoices::kLabel + 4];
    strlcpy(buf, value[0] ? value : "keine Wahl", sizeof(buf) - 3);
    _textL(kFontSmall, x + 10, y + h / 2 - 5, name, on ? _c.muted : _c.grey);
    _fitText(kFontSmall, buf, (int16_t)(w - (on ? 34 : 18)));
    _textL(kFontSmall, x + 10, y + h / 2 + 13, buf, on ? _c.text : _c.grey);
    if (!on) return;
    _tri(x + w - 14, y + h / 2, 1, 9, _c.text2);
    _hit(x, y, w, h, Act::CardPick, (uint8_t)(1 + (uint8_t)list));
}

// ── In den Ablauf ────────────────────────────────────────────────────────────
// Any question at once, or one of a Kategorie, a Minispiel, the
// Zwischenstand, a pause.
inline void HubUi::_drawCardAdd(const HubView& v) {
    const HubCards& l = *v.cards;
    if (_cardFrom) return _drawCardList(v, (CardList)(_cardFrom - 1), 0xFFFFFFFFu, 0xFF);
    _title("In den Ablauf", true);
    char buf[HubCard::kTitle + 32];
    const uint8_t at = _cardAddAt == 1 ? l.find(_cardAfter) : HubCards::kMax;
    if (at < l.count)
        snprintf(buf, sizeof(buf), "Hinter „%s“", l.card[at].title);
    else
        strlcpy(buf, _cardAddAt == 2 ? "Kommt als Nächstes." : "Die Konsole sucht den Platz dafür.",
                sizeof(buf));
    _fitText(kFontSmall, buf, W - 2 * kPad);
    _textL(kFontSmall, kPad, kSubY, buf, _c.muted);
    const bool ok = !l.waiting, side = W > HubBoard::kWidth;
    // Row k of what is offered: its glyph, its name and what a tap does.
    struct Row {
        HubCard::Kind kind;
        const char* name;
        CardAdd what;
        uint8_t list;  // 1 + CardList that a tap opens, 0 = it goes in at once
    };
    Row rows[5];
    uint8_t n = 0;
    rows[n++] = {HubCard::Kind::Question, "Zufallsfrage", CardAdd::Question, 0};
    if (l.choices(CardList::Category).have)
        rows[n++] = {HubCard::Kind::Question, "Kategorie wählen", CardAdd::Question,
                     1 + (uint8_t)CardList::Category};
    if (l.choices(CardList::Game).have)
        rows[n++] = {HubCard::Kind::Game, "Minispiel", CardAdd::Game, 1 + (uint8_t)CardList::Game};
    rows[n++] = {HubCard::Kind::Standings, "Zwischenstand", CardAdd::Standings, 0};
    rows[n++] = {HubCard::Kind::Break, "Pause", CardAdd::Break,
                 (uint8_t)(l.choices(CardList::Break).have ? 1 + (uint8_t)CardList::Break : 0)};
    const uint8_t cols = side ? 2 : 1;
    const int16_t top = kTopY, cw = (int16_t)((W - 2 * kPad - 8 * (cols - 1)) / cols),
                  big = side ? 58 : 64, rh = 52, step = 58;
    int16_t y = top;
    for (uint8_t k = 0; k < n; k++) {
        const Row& r = rows[k];
        // The first one as wide as the page; the rest below, in columns.
        const int16_t x = k ? (int16_t)(kPad + (k - 1) % cols * (cw + 8)) : kPad,
                      w = k ? cw : (int16_t)(W - 2 * kPad), h = k ? rh : big;
        if (k) y = (int16_t)(top + big + 8 + (k - 1) / cols * step);
        const bool down = ok && _pressed(x, y, w, h);
        _panel(x, y, w, h, down);
        const uint16_t ink = ok ? _c.text : _c.grey;
        _cardGlyph(r.kind, (int16_t)(x + 26), (int16_t)(y + h / 2), ok ? _c.text2 : _c.grey,
                   down ? _c.line : _c.panel);
        const int16_t tx = (int16_t)(x + 50), tw = (int16_t)(x + w - 28 - tx);
        if (!k) {
            _textL(kFontHead, tx, (int16_t)(y + h / 2 - 1), r.name, ink);
            _textL(kFontSmall, tx, (int16_t)(y + h / 2 + 18), "aus allen erlaubten Kategorien",
                   ok ? _c.text2 : _c.grey);
        } else {
            strlcpy(buf, r.name, sizeof(buf) - 3);
            const AaFont& f = _typeFor(buf, tw, kFontBodyBold, kFontLabel);
            _fitText(f, buf, tw);
            _textL(f, tx, (int16_t)(y + (h + AaText::capHeight(f)) / 2), buf, ink);
        }
        if (!ok) continue;
        if (r.list) {
            _tri(x + w - 16, y + h / 2, 1, 9, _c.text2);
            _hit(x, y, w, h, Act::CardPick, r.list);
        } else if (Hit* t = _hit(x, y, w, h, Act::Cmd)) {
            t->cmd = _cardAddCmd(r.what);
        }
    }
}

// A list of the console to pick from; mask: the entries that go, at: the one
// the card has now.
inline void HubUi::_drawCardList(const HubView& v, CardList list, uint32_t mask, uint8_t at) {
    static const char* const kName[kCardLists] = {"Kategorie", "Minispiel", "Art der Frage",
                                                  "Pause"};
    const CardChoices& c = v.cards->choices(list);
    const bool add = _sheet == Sheet::CardAdd;
    const int16_t x0 = _back();
    _textL(kFontTitle, x0, kBodyY + 36, kName[(uint8_t)list], _c.text);
    uint8_t idx[CardChoices::kMax + 1], all = 0;
    // A Minispiel without a choice: the console picks it.
    if (add && list == CardList::Game) idx[all++] = CardTap::kNoValue;
    for (uint8_t i = 0; i < c.have; i++)
        if ((mask >> i) & 1) idx[all++] = i;
    const uint8_t cols = W > HubBoard::kWidth ? 2 : 1;
    const int16_t top = kBodyY + 54, rh = 42, step = 46;
    uint8_t rows = (uint8_t)((_tabY - 6 - top + step - rh) / step);
    if (all > rows * cols) rows--;
    const uint8_t per = (uint8_t)(rows * cols), pages = (uint8_t)((all + per - 1) / per);
    if (_cardPage >= pages) _cardPage = 0;
    const int16_t cw = (int16_t)((W - 2 * kPad - 8 * (cols - 1)) / cols);
    char buf[CardChoices::kLabel + 4];
    for (uint8_t k = 0; k < per; k++) {
        const uint8_t i = (uint8_t)(_cardPage * per + k);
        if (i >= all) break;
        const uint8_t e = idx[i];
        const int16_t x = (int16_t)(kPad + k / rows * (cw + 8)),
                      y = (int16_t)(top + k % rows * step);
        _panel(x, y, cw, rh, _pressed(x, y, cw, rh));
        if (e == at && !add) _frameRect(x, y, cw, rh, _c.accent);
        strlcpy(buf, e == CardTap::kNoValue ? "Die Konsole sucht eins aus" : c.label[e],
                sizeof(buf) - 3);
        const AaFont& f = _typeFor(buf, (int16_t)(cw - 24), kFontBodyBold, kFontSmall);
        _fitText(f, buf, (int16_t)(cw - 24));
        _textL(f, x + 12, (int16_t)(y + (rh + AaText::capHeight(f)) / 2), buf, _c.text);
        Hit* t = v.cards->waiting ? nullptr : _hit(x, y, cw, rh, Act::Cmd);
        if (!t) continue;
        t->cmd = !add ? _cardCmd(list == CardList::Style ? CardDo::Style : CardDo::Category, e)
                      : _cardAddCmd(list == CardList::Game    ? CardAdd::Game
                                    : list == CardList::Break ? CardAdd::Break
                                                              : CardAdd::Question,
                                    e);
    }
    if (pages > 1) _pager(_tabY - 44, 40, _cardPage, pages, Act::CardPage);
}

}  // namespace display
