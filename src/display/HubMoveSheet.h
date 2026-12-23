#pragma once
// Buzzer eines anderen Hubs (docs/hub.md, #586): how a buzzer whose hub is
// gone looks for a new one, and the list of those that do. Members of HubUi
// in a file of their own (included at the end of HubUi.h); the words come
// from HubMove.h.

#include "HubUi.h"

namespace display {

// The way in, from Funknetz, Gerät aufnehmen, a hub without a network and
// the page without a buzzer. The amber one once a buzzer asks.
inline void HubUi::_moveButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
    char buf[48];
    const uint8_t n = v.move ? v.move->open() : 0;
    strlcpy(buf, hubmove::kTitle, sizeof(buf));
    if (n) hubmove::asks(n, buf, sizeof(buf));
    _button(x, y, w, h, buf, n ? Btn::Primary : Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Move);
}

// A number in a disc, then the sentence. Returns the y under it.
inline int16_t HubUi::_moveStep(int16_t x, int16_t y, int16_t w, uint8_t n, const char* text) {
    char num[4];
    snprintf(num, sizeof(num), "%u", n);
    _disc((int16_t)(x + 11), (int16_t)(y + 11), 11, _c.panel);
    _textC(kFontBodyBold, (int16_t)(x + 11), (int16_t)(y + 17), num, _c.text);
    const int16_t end = _wrap(kFontBody, (int16_t)(x + 32), (int16_t)(y + 17), (int16_t)(w - 32),
                              20, text, _c.text);
    return (int16_t)(end - 10);
}

// Nobody asks yet: the three steps beside the buzzer with both keys.
inline void HubUi::_drawMoveHelp(const HubView& v) {
    const bool side = W > HubBoard::kWidth;
    constexpr float kW = 65.2f;
    const float k = side ? 1.12f : 1.3f;
    const int16_t pw = (int16_t)lroundf(kW * k), top = (int16_t)(kBodyY + 58);
    _buzzerPic(kPad, (int16_t)(top + 2), k, 1u << 4, true);
    const int16_t x = (int16_t)(kPad + pw + 14), w = (int16_t)(W - kPad - x);
    int16_t y = top;
    for (uint8_t i = 0; i < hubmove::kSteps; i++)
        y = _moveStep(x, y, w, (uint8_t)(i + 1), hubmove::kStep[i]);
    const int16_t foot = (int16_t)(H - 12);
    _disc(kPad + 6, (int16_t)(foot - 5), 5, _c.accent);
    _textL(kFontBodyBold, kPad + 18, foot, "Wartet auf Buzzer …", _c.text);
    const int16_t tw = (int16_t)(W - 2 * kPad), lines = _wrapN(kFontSmall, tw, hubmove::kElse);
    _wrap(kFontSmall, kPad, (int16_t)(foot - 28 - 17 * (lines - 1)), tw, 17, hubmove::kElse,
          _c.muted);
    (void)v;
}

inline void HubUi::_drawMove(const HubView& v) {
    using S = HubMoveDev::State;
    // In Hochformat the name in the smaller type beside the cross.
    const bool side = W > HubBoard::kWidth;
    _title(side ? hubmove::kTitle : "", true);
    if (!side) _textL(kFontHead, kPad, kBodyY + 34, hubmove::kTitle, _c.text);
    if (v.session) {
        _wrap(kFontBody, kPad, kBodyY + 76, (int16_t)(W - 2 * kPad), 22,
              "In einer Sitzung nimmt der Hub keine Buzzer auf. Nach der Sitzung geht es hier "
              "weiter.",
              _c.text2);
        return;
    }
    if (!v.move || !v.move->count) return _drawMoveHelp(v);
    const HubMoveView& m = *v.move;
    char buf[48];
    hubmove::headline(m, buf, sizeof(buf));
    _textL(kFontBodyBold, kPad, kBodyY + 62, buf, _c.text2);
    // A few with their state in words, a whole kit in smaller tiles.
    const int16_t bh = side ? 44 : 52, by = (int16_t)(H - bh - 10), y0 = (int16_t)(kBodyY + 72),
                  step = 44, gap = 8, note = side ? 24 : 42;
    const uint8_t rows = (uint8_t)((by - note - y0) / step), wide = side ? 2 : 1;
    const bool roomy = m.count <= rows * wide;
    const uint8_t cols = roomy ? wide : (uint8_t)(wide + 1), per = (uint8_t)(rows * cols),
                  pages = (uint8_t)((m.count + per - 1) / per);
    const int16_t rw = (int16_t)((W - 2 * kPad - gap * (cols - 1)) / cols);
    if (_movePage >= pages) _movePage = (uint8_t)(pages - 1);
    for (uint8_t i = 0; i < per; i++) {
        const uint16_t at = (uint16_t)(_movePage * per + i);
        if (at >= m.count) break;
        _moveRow(m.dev[at], (int16_t)(kPad + (i % cols) * (rw + gap)),
                 (int16_t)(y0 + (i / cols) * step), rw, (int16_t)(step - 4), roomy);
    }
    if (pages > 1) {
        _swipeArea(0, y0, W, (int16_t)(rows * step), Swipe::Moves);
        _dots((int16_t)(by - note / 2 - 1), _movePage, pages, Act::MovePage);
    } else {
        _wrap(kFontSmall, kPad, (int16_t)(by - note + 14), (int16_t)(W - 2 * kPad), 17,
              hubmove::kMore, _c.muted);
    }
    const bool take = hubmove::button(m, buf, sizeof(buf));
    if (take)
        _cmdButton(kPad, by, (int16_t)(W - 2 * kPad), bh, buf,
                   v.netRekeyS ? Btn::Off : Btn::Primary, _cmd(HubCmd::Kind::MoveTake));
    else if (m.in(S::Taking))
        _button(kPad, by, (int16_t)(W - 2 * kPad), bh, buf, Btn::Off, Act::Cmd);
    else
        _button(kPad, by, (int16_t)(W - 2 * kPad), bh, buf, Btn::Primary, Act::Close);
}

// A buzzer with its figure, its name and how far it is, in words when roomy;
// a tap takes it.
inline void HubUi::_moveRow(const HubMoveDev& d, int16_t x, int16_t y, int16_t w, int16_t h,
                            bool roomy) {
    using S = HubMoveDev::State;
    const bool open = d.state == S::Asks || d.state == S::Failed, failed = d.state == S::Failed;
    _panel(x, y, w, h, open && _pressed(x, y, w, h));
    const int16_t cy = (int16_t)(y + h / 2);
    _figureDisc((int16_t)(x + 22), cy, 15, d.nr, d.nr, false, kFontLabel);
    HubDev as = {};
    as.nameNo = d.nr;
    memcpy(as.mac, d.mac, sizeof(as.mac));
    strlcpy(as.name, d.name, sizeof(as.name));
    char buf[40];
    _shortName(as, buf, sizeof(buf));
    const int16_t tx = (int16_t)(x + 44), room = (int16_t)(w - 44 - 32);
    _fitText(kFontBodyBold, buf, room);
    _textL(kFontBodyBold, tx, (int16_t)(cy + (roomy ? -2 : 6)), buf,
           failed && !roomy ? _c.accent : _c.text);
    if (roomy)
        _textL(kFontSmall, tx, (int16_t)(cy + 14), hubmove::state(d.state),
               failed ? _c.accent : _c.text2);
    const int16_t ex = (int16_t)(x + w - 18);
    if (d.state == S::Done) {
        _disc(ex, cy, 10, _c.right);
        _check(ex, cy, 12, _c.text);
    } else if (!open) {
        for (int8_t i = -1; i <= 1; i++) _disc((int16_t)(ex + i * 7), cy, 2, _c.text2);
    } else {
        _stroke(ex - 7, cy, ex + 7, cy, 2.6f, _c.accent);
        _stroke(ex, cy - 7, ex, cy + 7, 2.6f, _c.accent);
        if (Hit* t = _hit(x, y, w, h, Act::Cmd)) {
            t->cmd = _cmd(HubCmd::Kind::MoveTake, 1);
            memcpy(t->cmd.mac, d.mac, sizeof(t->cmd.mac));
        }
    }
}

}  // namespace display
