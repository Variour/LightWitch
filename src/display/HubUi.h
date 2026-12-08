#pragma once
#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdio.h>

#include "../config/Identity.h"
#include "../game/GameTypes.h"
#include "../game/Lage.h"
#include "../logging/Logger.h"
#include "../mesh/MeshRoute.h"
#include "../mesh/MeshTestRender.h"
#include "AaFont.h"
#include "HubBoard.h"
#include "HubView.h"
#include "fonts/OzFonts.h"
#include "fonts/OzIcons.h"
#include "fonts/OzLogo.h"

namespace display {
using namespace fonts;

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t hex565(uint32_t c) {
    return rgb565((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
}

// Hub display (FEATURE_DISPLAY) in the Oldzoom look, dark like the console
// (Timo, 2026-12-07): Retro-Blau surfaces, Barlow, small radii, hairlines,
// amber only for what can be pressed or is active. Portrait 320 x 480:
//   header  y 0-40    session, state of the round
//   strip   y 40-80   every device as a numbered tile, on every page
//   body    y 80-428  the page or a sheet over it
//   tabs    y 428-480 Live | Geräte | Funk | Hub
// Live follows the session by itself; a picked page falls back to Live after
// kManualMs without input. Every touch acts on the press and redraws at once.
// What the touch screen asks for leaves through popCmd() (HubCmd); main.cpp
// hands it to the hub's game controller or the fleet.
//
// The frame is drawn into a PSRAM canvas; only the rows that changed since
// the last frame go out over SPI.
class HubUi {
   public:
    enum class Page : uint8_t { Live, Devices, Radio, Hub };

    bool begin() {
        _board.begin();
        _frame = new GFXcanvas16(HubBoard::kWidth, HubBoard::kHeight);
        size_t bytes = (size_t)HubBoard::kWidth * HubBoard::kHeight * 2;
        _last = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
        if (!_frame || !_frame->getBuffer() || !_last) {
            Logger::e("[disp] no memory for the frame");
            return false;
        }
        memset(_last, 0xA5, bytes);  // first frame goes out in full
        _px = _frame->getBuffer();
        _text.begin(_px, W, H);
        _board.setBacklight(kBrightness[_brightness]);
        _ok = true;
        caps::setTouch(_board.touchOk());
        Logger::i("[disp] hub display ready, touch %s", _board.touchOk() ? "found" : "missing");
        return true;
    }

    // The mesh router (src/mesh/MeshRoute.h) for the Funk page.
    void setMesh(meshnet::Router* r) { _mesh = r; }

    // No USB power at the hub's USB-C port (AXP2101), see HubBoard.
    bool usbPowerLost() { return _board.usbPowerLost(); }

    // Next command from the touch screen; false when none waits.
    bool popCmd(HubCmd& c) {
        if (!_cmdCount) return false;
        c = _cmds[0];
        _cmdCount--;
        for (uint8_t i = 0; i < _cmdCount; i++) _cmds[i] = _cmds[i + 1];
        return true;
    }

    // Full screen while firmware comes from the SD card (src/update/SdUpdate.h):
    // percent 0-100, or -1 when the install failed (shown for kSdFailMs; the
    // normal pages follow with the next tick()).
    void showSdUpdate(int percent) {
        if (!_ok) return;
        _fill(0, 0, W, H, kBg);
        _textC(kOzTitle, W / 2, 200, percent < 0 ? "Update fehlgeschlagen" : "Update von SD-Karte",
               kText);
        if (percent < 0) {
            _textC(kOzBody, W / 2, 240, "Die Datei endet jetzt auf .failed,", kMuted);
            _textC(kOzBody, W / 2, 262, "der Hub startet wie bisher.", kMuted);
        } else {
            const int16_t bw = W - 4 * kPad, bx = 2 * kPad, by = 224;
            _frame->drawRect(bx, by, bw, 14, kLine2);
            _fill(bx + 2, by + 2, (int16_t)((bw - 4) * percent / 100), 10, kAmber);
            char buf[8];
            snprintf(buf, sizeof(buf), "%d %%", percent);
            _textC(kOzHead, W / 2, by + 48, buf, kText);
            _textC(kOzBody, W / 2, by + 74, "Nicht ausschalten", kMuted);
        }
        _flush();
        if (percent < 0) delay(kSdFailMs);
    }

    // Call every loop; draws at most every kFrameMs, at once after a touch.
    void tick(const HubView& v, uint32_t now) {
        if (!_ok) return;
        _now = now;
        _input(v, now);
        if (_page != Page::Live && _sheet != Sheet::Pair && now - _lastInput > kManualMs) {
            _page = Page::Live;
            _sheet = Sheet::None;
        }
        if (!_dirty && now - _lastDraw < kFrameMs) return;
        _dirty = false;
        _lastDraw = now;
        _draw(v);
        _flush();
    }

    // Host render harness: draw one frame without input (tools only).
    void renderForTest(const HubView& v, uint32_t now, Page page, uint8_t sheet, uint8_t devIndex) {
        _now = now;
        _page = page;
        _sheet = (Sheet)sheet;
        if (devIndex < v.devCount) {
            memcpy(_selMac, v.dev[devIndex].mac, 6);
            _selValid = true;
        }
        _draw(v);
    }
    uint16_t* frameForTest() { return _px; }
    void pickForTest(uint8_t preset, uint8_t time) {
        _pickPreset = preset;
        _pickTime = time;
    }

   private:
    // ── Look ─────────────────────────────────────────────────────────────────
    static constexpr int16_t W = HubBoard::kWidth, H = HubBoard::kHeight;
    static constexpr int16_t kHeadH = 40, kStripY = 40, kStripH = 40, kBodyY = 80;
    static constexpr int16_t kTabY = 428, kTabH = 52, kPad = 12;
    static constexpr uint32_t kFrameMs = 200;
    static constexpr uint32_t kManualMs = 60000;
    static constexpr uint32_t kPressShowMs = 180;
    static constexpr uint16_t kTestS = 300;  // mesh test from the hub: 5 min
    static constexpr uint8_t kBrightness[3] = {100, 60, 30};
    static constexpr uint32_t kSdFailMs = 5000;
    static constexpr uint8_t kIdentifyS = 20;

    // Oldzoom (oldzoom-stil): Retro-Blau #173478 / #0f2557, traces #2c4c98 /
    // #3d5fb6, print #e8edf8, Zinn #a9aeb8, Bernstein #ffb000 only for
    // actions and signals, Platinengrün #2f6e4f right, Kupfer #b8693d wrong.
    static constexpr uint16_t kBg = hex565(0x0f2557);
    static constexpr uint16_t kPanel = hex565(0x173478);
    static constexpr uint16_t kLine = hex565(0x2c4c98);
    static constexpr uint16_t kLine2 = hex565(0x3d5fb6);
    static constexpr uint16_t kText = hex565(0xffffff);
    static constexpr uint16_t kText2 = hex565(0xe8edf8);
    static constexpr uint16_t kMuted = hex565(0xa9aeb8);
    static constexpr uint16_t kGrey = hex565(0x686a79);
    static constexpr uint16_t kAmber = hex565(0xffb000);
    static constexpr uint16_t kInk = hex565(0x2b2c36);
    static constexpr uint16_t kRight = hex565(0x2f6e4f);
    static constexpr uint16_t kWrong = hex565(0xb8693d);
    static constexpr uint16_t kRightHi = hex565(0x4fb07c);  // "richtig" on the dark surface
    // Device colours (cap colours, buzzer-icons/namensliste.csv) by the last
    // digit of the device's number: 1 Blau ... 9 Violett, 0 Weiß.
    static constexpr uint16_t kCap[10] = {
        hex565(0x848da4), hex565(0x0068ff), hex565(0xff7000), hex565(0x00d450), hex565(0xff20b0),
        hex565(0xffcb00), hex565(0x00dcc8), hex565(0xff0420), hex565(0x98ff00), hex565(0x8520ff)};
    // Light caps (Gelb, Türkis, Lime): the number in dark ink.
    static constexpr uint16_t kCapLight = 1u << 5 | 1u << 6 | 1u << 8;
    // The keys' LED colours (Timo, 2026-11-28): up green, right blue, down
    // red, left yellow, as on the devices and the console.
    static constexpr uint16_t kKeyCol[4] = {hex565(0x35d07f), hex565(0x4aa8ff), hex565(0xff5a52),
                                            hex565(0xffb000)};

    enum class Sheet : uint8_t {
        None,
        RoundPick,
        Device,
        Lage,
        Details,
        Confirm,
        TeacherAdd,
        TeacherList,
        TeacherRandom,
        Pair,
        Settings,
        Quiz,
        Group,
    };

    enum class Act : uint8_t {
        Tab,
        Cmd,
        Sheet,
        Close,
        Dev,
        DevPage,
        PickType,
        PickTime,
        PickStart,
        Confirm,
        Bright,
        LagePick,
        TeacherPick,
        TeacherSet,
        RandomAgain,
        MeshPage,
        Card,
        PickAnon,
        QuizPage,
        GroupPage,
    };

    struct Hit {
        int16_t x, y, w, h;
        Act act;
        uint8_t a;
        HubCmd cmd;
    };

    HubBoard _board;
    meshnet::Router* _mesh = nullptr;
    GFXcanvas16* _frame = nullptr;
    uint16_t* _px = nullptr;
    uint16_t* _last = nullptr;
    AaText _text;
    bool _ok = false;
    uint32_t _now = 0;
    Page _page = Page::Live;
    Sheet _sheet = Sheet::None;
    Sheet _confirmBack = Sheet::None;
    uint8_t _brightness = 0;
    uint16_t _devPage = 0;
    uint16_t _meshPage = 0;
    uint8_t _quizPage = 0;
    uint8_t _groupPage = 0;
    uint32_t _lastDraw = 0;
    uint32_t _lastInput = 0;
    bool _dirty = true;
    bool _touchDown = false;
    bool _bootDown = false;
    uint32_t _bootAt = 0;
    uint8_t _selMac[6] = {};
    bool _selValid = false;
    uint8_t _pickPreset = (uint8_t)HubPreset::Choice4;
    uint8_t _pickTime = 2;  // index into kTimes
    bool _pickAnon = false;
    uint32_t _rnd = 0x9e3779b9u;
    char _confirmTitle[40] = {};
    char _confirmText[64] = {};
    char _confirmKey[24] = {};
    HubCmd _confirmCmd;

    Hit _hits[48];
    uint8_t _hitCount = 0;
    int16_t _pressX = -1, _pressY = -1;
    uint32_t _pressAt = 0;

    HubCmd _cmds[8];
    uint8_t _cmdCount = 0;

    static constexpr uint16_t kTimes[4] = {0, 15, 30, 60};

    // ── Input ────────────────────────────────────────────────────────────────
    void _input(const HubView& v, uint32_t now) {
        uint16_t x, y;
        bool down = _board.readTouch(x, y);
        if (down && !_touchDown) _tap(v, (int16_t)x, (int16_t)y, now);
        _touchDown = down;

        // BOOT: short press = next tab, long press = Live.
        bool boot = _board.bootKeyDown();
        if (boot && !_bootDown) _bootAt = now;
        if (!boot && _bootDown) {
            _lastInput = now;
            _sheet = Sheet::None;
            _page = now - _bootAt >= 800 ? Page::Live : (Page)(((uint8_t)_page + 1) % 4);
            _dirty = true;
        }
        _bootDown = boot;
        // The pressed look ends after kPressShowMs.
        if (_pressX >= 0 && now - _pressAt > kPressShowMs) {
            _pressX = _pressY = -1;
            _dirty = true;
        }
    }

    void _push(const HubCmd& c) {
        if (_cmdCount < sizeof(_cmds) / sizeof(_cmds[0])) _cmds[_cmdCount++] = c;
    }

    static HubCmd _cmd(HubCmd::Kind k, uint8_t a = 0, uint16_t b = 0,
                       const uint8_t* mac = nullptr) {
        HubCmd c;
        c.kind = k;
        c.a = a;
        c.b = b;
        if (mac) memcpy(c.mac, mac, 6);
        return c;
    }

    void _tap(const HubView& v, int16_t x, int16_t y, uint32_t now) {
        _lastInput = now;
        _dirty = true;
        for (int i = _hitCount - 1; i >= 0; i--) {
            const Hit& h = _hits[i];
            if (x < h.x || y < h.y || x >= h.x + h.w || y >= h.y + h.h) continue;
            _pressX = x;
            _pressY = y;
            _pressAt = now;
            _act(v, h);
            return;
        }
    }

    const HubDev* _sel(const HubView& v) const { return _selValid ? v.byMac(_selMac) : nullptr; }

    void _act(const HubView& v, const Hit& h) {
        switch (h.act) {
            case Act::Tab:
                _page = (Page)h.a;
                _sheet = Sheet::None;
                _devPage = 0;
                _meshPage = 0;
                return;
            case Act::Cmd:
                _push(h.cmd);
                if (_sheet == Sheet::Confirm) _sheet = _confirmBack;
                if (h.cmd.kind == HubCmd::Kind::PairStop || h.cmd.kind == HubCmd::Kind::SessionEnd)
                    _sheet = Sheet::None;
                if (h.cmd.kind == HubCmd::Kind::QuizStart) {
                    _sheet = Sheet::None;
                    _page = Page::Live;
                }
                if (h.cmd.kind == HubCmd::Kind::GroupPick) _sheet = Sheet::None;
                return;
            case Act::Sheet:
                _sheet = (Sheet)h.a;
                if (_sheet == Sheet::Quiz) _quizPage = 0;
                if (_sheet == Sheet::Group) _groupPage = 0;
                if (_sheet == Sheet::Pair) _push(_cmd(HubCmd::Kind::PairStart));
                if (_sheet == Sheet::TeacherRandom) _randomTeacher(v);
                if (_sheet == Sheet::TeacherList) {
                    _selValid = false;
                    _devPage = 0;
                }
                return;
            case Act::Close:
                if (_sheet == Sheet::Pair) _push(_cmd(HubCmd::Kind::PairStop));
                _sheet = (_sheet == Sheet::Lage || _sheet == Sheet::Details) ? Sheet::Device
                         : _sheet == Sheet::Confirm                          ? _confirmBack
                                                                             : Sheet::None;
                return;
            case Act::Dev:
            case Act::Card:
                memcpy(_selMac, v.dev[h.a].mac, 6);
                _selValid = true;
                _sheet = Sheet::Device;
                if (h.act == Act::Card) _page = Page::Devices;
                if (!v.dev[h.a].detailsKnown)
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Info, 0, v.dev[h.a].mac));
                return;
            case Act::DevPage:
                _devPage = h.a;
                return;
            case Act::MeshPage:
                _meshPage++;
                return;
            case Act::GroupPage:
                _groupPage = h.a;
                return;
            case Act::QuizPage:
                _quizPage = h.a;
                return;
            case Act::PickType:
                _pickPreset = h.a;
                return;
            case Act::PickTime:
                _pickTime = h.a;
                return;
            case Act::PickAnon:
                _pickAnon = !_pickAnon;
                return;
            case Act::PickStart:
                _push(_cmd(HubCmd::Kind::RoundStart,
                           (uint8_t)(_pickPreset | (_anonOk() && _pickAnon ? kHubAnonymous : 0)),
                           kTimes[_pickTime]));
                _sheet = Sheet::None;
                return;
            case Act::Confirm:
                _confirmBack = _sheet;
                _confirmCmd = h.cmd;
                _sheet = Sheet::Confirm;
                _confirmTexts(v, h.cmd);
                return;
            case Act::Bright:
                _brightness = h.a;
                _board.setBacklight(kBrightness[_brightness]);
                return;
            case Act::LagePick:
                if (const HubDev* d = _sel(v))
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Lage, h.a, d->mac));
                _sheet = Sheet::Device;
                return;
            case Act::TeacherPick:
                memcpy(_selMac, v.dev[h.a].mac, 6);
                _selValid = true;
                _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, kIdentifyS,
                           v.dev[h.a].mac));
                return;
            case Act::TeacherSet:
                if (const HubDev* d = _sel(v)) {
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Role, 1, d->mac));
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, 0, d->mac));
                }
                _sheet = Sheet::None;
                return;
            case Act::RandomAgain:
                _randomTeacher(v);
                return;
        }
    }

    // Picks a reachable player device at random and lets it blink.
    void _randomTeacher(const HubView& v) {
        uint8_t cand[HubView::kMaxDevs];
        uint8_t count = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
            bool same = _selValid && memcmp(d.mac, _selMac, 6) == 0;
            if (reach && !d.teacher && !same) cand[count++] = i;
        }
        _selValid = false;
        if (!count) return;
        _rnd ^= _rnd << 13;
        _rnd ^= _rnd >> 17;
        _rnd ^= _rnd << 5;
        _rnd += _now;
        const HubDev& d = v.dev[cand[_rnd % count]];
        memcpy(_selMac, d.mac, 6);
        _selValid = true;
        _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, kIdentifyS, d.mac));
    }

    void _confirmTexts(const HubView& v, const HubCmd& c) {
        char who[28] = "";
        if (const HubDev* d = v.byMac(c.mac)) _who(*d, who, sizeof(who));
        switch (c.kind) {
            case HubCmd::Kind::SessionEnd:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Sitzung beenden?");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Alle Geräte verlassen die Sitzung %u.", v.sessionId);
                snprintf(_confirmKey, sizeof(_confirmKey), "Beenden");
                return;
            case HubCmd::Kind::Remove:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s rausnehmen?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "Es verlässt die Sitzung und startet neu.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Rausnehmen");
                return;
            case HubCmd::Kind::QuizReset:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Alle schon gespielt");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Die gespielten Fragen dieser Auswahl kommen wieder.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Von vorn");
                return;
            case HubCmd::Kind::AllOff:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Alle ausschalten?");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Geräte auf Akku gehen aus. Einschalten am Gerät.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Ausschalten");
                return;
            default:
                break;
        }
        switch ((HubDevOp)c.a) {
            case HubDevOp::Reboot:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s neu starten?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "In einer Sitzung kommt es danach wieder rein.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Neu starten");
                return;
            case HubDevOp::Off:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s ausschalten?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "Nur auf Akku. Einschalten danach am Gerät.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Ausschalten");
                return;
            case HubDevOp::Anonymous:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s anonym?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "Zurück auf sichtbar geht nur am Gerät selbst.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Anonym schalten");
                return;
            case HubDevOp::Park:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s parken?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "Dunkel und ohne Sitzung, bis der Hub es zurückholt.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Parken");
                return;
            default:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Sicher?");
                _confirmText[0] = 0;
                snprintf(_confirmKey, sizeof(_confirmKey), "Ja");
                return;
        }
    }

    // ── Drawing primitives ──────────────────────────────────────────────────
    void _fill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        _frame->fillRect(x, y, w, h, c);
    }
    void _hline(int16_t x, int16_t y, int16_t w, uint16_t c) { _frame->drawFastHLine(x, y, w, c); }
    void _vline(int16_t x, int16_t y, int16_t h, uint16_t c) { _frame->drawFastVLine(x, y, h, c); }
    void _rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        _frame->drawRect(x, y, w, h, c);
    }

    void _blend(int16_t x, int16_t y, uint16_t c, uint8_t a /*0-16*/) {
        if (a == 0 || x < 0 || y < 0 || x >= W || y >= H) return;
        uint16_t& d = _px[(size_t)y * W + x];
        d = a >= 16 ? c : AaText::blend(d, c, (uint8_t)(a * 15 / 16));
    }

    static int32_t _clamp(int32_t v, int32_t lo, int32_t hi) {
        return v < lo ? lo : v > hi ? hi : v;
    }

    // Anti-aliased disc (r in px), fixed point 1/16 px, integers only.
    void _disc(int16_t cx, int16_t cy, int16_t r, uint16_t c) { _ring(cx, cy, r, 0, c); }

    // Anti-aliased annulus between rIn and rOut (rIn 0 = disc).
    void _ring(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn, uint16_t c) {
        const int32_t ro = rOut * 16, ri = rIn * 16;
        for (int16_t y = cy - rOut - 1; y <= cy + rOut + 1; y++) {
            if (y < 0 || y >= H) continue;
            int32_t dy = (y - cy) * 16;
            for (int16_t x = cx - rOut - 1; x <= cx + rOut + 1; x++) {
                int32_t dx = (x - cx) * 16;
                int32_t d2 = dx * dx + dy * dy;
                int32_t a = _clamp((ro * ro - d2) / (2 * ro) + 8, 0, 16);
                if (a && ri > 0) {
                    int32_t aIn = _clamp((d2 - ri * ri) / (2 * ri) + 8, 0, 16);
                    if (aIn < a) a = aIn;
                }
                _blend(x, y, c, (uint8_t)a);
            }
        }
    }

    // Anti-aliased ring segment between angles a0 and a1 (degrees clockwise
    // from 12 o'clock, a1 - a0 < 180).
    void _segment(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn, float a0, float a1,
                  uint16_t c) {
        const float d2r = 3.14159265f / 180.0f;
        // Edge normals scaled to 16 per px.
        int32_t c0 = (int32_t)lroundf(cosf(a0 * d2r) * 16),
                s0 = (int32_t)lroundf(sinf(a0 * d2r) * 16);
        int32_t c1 = (int32_t)lroundf(cosf(a1 * d2r) * 16),
                s1 = (int32_t)lroundf(sinf(a1 * d2r) * 16);
        // Bounding box from the corners and the arc's middle.
        float xs[5], ys[5];
        float am = (a0 + a1) / 2;
        float as[3] = {a0, a1, am};
        int k = 0;
        for (float aa : as) {
            xs[k] = cx + sinf(aa * d2r) * rOut;
            ys[k] = cy - cosf(aa * d2r) * rOut;
            k++;
        }
        xs[3] = cx + sinf(a0 * d2r) * rIn, ys[3] = cy - cosf(a0 * d2r) * rIn;
        xs[4] = cx + sinf(a1 * d2r) * rIn, ys[4] = cy - cosf(a1 * d2r) * rIn;
        float x0 = xs[0], x1 = xs[0], y0 = ys[0], y1 = ys[0];
        for (int i = 1; i < 5; i++) {
            x0 = fminf(x0, xs[i]), x1 = fmaxf(x1, xs[i]);
            y0 = fminf(y0, ys[i]), y1 = fmaxf(y1, ys[i]);
        }
        const int32_t ro = rOut * 16, ri = rIn * 16;
        for (int16_t y = (int16_t)y0 - 1; y <= (int16_t)y1 + 1; y++) {
            int32_t dy = (y - cy);
            for (int16_t x = (int16_t)x0 - 1; x <= (int16_t)x1 + 1; x++) {
                int32_t dx = (x - cx);
                // Clockwise of edge a0, counter-clockwise of edge a1.
                int32_t e0 = dx * c0 + dy * s0, e1 = -(dx * c1 + dy * s1);
                int32_t a = _clamp(e0 + 8, 0, 16);
                a = a < _clamp(e1 + 8, 0, 16) ? a : _clamp(e1 + 8, 0, 16);
                if (!a) continue;
                int32_t d2 = (dx * dx + dy * dy) * 256;
                int32_t aO = _clamp((ro * ro - d2) / (2 * ro) + 8, 0, 16);
                int32_t aI = _clamp((d2 - ri * ri) / (2 * ri) + 8, 0, 16);
                if (aO < a) a = aO;
                if (aI < a) a = aI;
                _blend(x, y, c, (uint8_t)a);
            }
        }
    }

    // Anti-aliased convex polygon (either winding).
    void _poly(const float* xy, uint8_t n, uint16_t c) {
        float area = 0;
        for (uint8_t i = 0; i < n; i++) {
            uint8_t j = (uint8_t)((i + 1) % n);
            area += xy[2 * i] * xy[2 * j + 1] - xy[2 * j] * xy[2 * i + 1];
        }
        float sgn = area >= 0 ? 1.0f : -1.0f;
        float x0 = xy[0], x1 = xy[0], y0 = xy[1], y1 = xy[1];
        int32_t nx[6], ny[6], off[6];
        for (uint8_t i = 0; i < n; i++) {
            float ax = xy[2 * i], ay = xy[2 * i + 1];
            float bx = xy[2 * ((i + 1) % n)], by = xy[2 * ((i + 1) % n) + 1];
            x0 = fminf(x0, ax), x1 = fmaxf(x1, ax), y0 = fminf(y0, ay), y1 = fmaxf(y1, ay);
            float ex = bx - ax, ey = by - ay, len = sqrtf(ex * ex + ey * ey);
            if (len <= 0) return;
            // Outward normal: the distance is positive outside.
            float ux = sgn * ey / len, uy = -sgn * ex / len;
            nx[i] = (int32_t)lroundf(ux * 256);
            ny[i] = (int32_t)lroundf(uy * 256);
            off[i] = (int32_t)lroundf((ux * ax + uy * ay) * 256);
        }
        for (int16_t y = (int16_t)y0 - 1; y <= (int16_t)y1 + 1; y++)
            for (int16_t x = (int16_t)x0 - 1; x <= (int16_t)x1 + 1; x++) {
                int32_t a = 16;
                for (uint8_t i = 0; i < n && a; i++) {
                    int32_t d = (nx[i] * x + ny[i] * y) - off[i];  // 1/256 px
                    int32_t ai = _clamp(8 - d / 16, 0, 16);
                    if (ai < a) a = ai;
                }
                if (a) _blend(x, y, c, (uint8_t)a);
            }
    }

    // A stroke from a to b, t px thick.
    void _stroke(float ax, float ay, float bx, float by, float t, uint16_t c) {
        float ex = bx - ax, ey = by - ay, len = sqrtf(ex * ex + ey * ey);
        if (len <= 0) return;
        float nx = -ey / len * t / 2, ny = ex / len * t / 2;
        float p[8] = {ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny};
        _poly(p, 4, c);
    }

    // The centre key's symbol (Timo, 2026-12-07): an X without its middle,
    // four strokes into the corners that part the four directions. s = width.
    void _mitte(float cx, float cy, float s, uint16_t c) {
        float g = s * 0.2f, e = s * 0.5f, t = s >= 24 ? 2.2f : 1.6f;
        for (int qx = -1; qx <= 1; qx += 2)
            for (int qy = -1; qy <= 1; qy += 2)
                _stroke(cx + qx * g, cy + qy * g, cx + qx * e, cy + qy * e, t, c);
    }

    // "Mitte (X)" in running text at baseline y; returns the width.
    int16_t _mitteText(const AaFont& f, int16_t x, int16_t y, uint16_t c) {
        int16_t w = _textL(f, x, y, "Mitte (", c);
        int16_t cap = AaText::capHeight(f);
        _mitte(x + w + cap / 2 + 1, y - cap / 2, cap, c);
        w += cap + 3;
        return w + _textL(f, x + w, y, ")", c);
    }

    // Equilateral triangle centred on cx/cy, side s, tip toward dir
    // (0 up, 1 right, 2 down, 3 left).
    void _tri(float cx, float cy, uint8_t dir, float s, uint16_t c) {
        float h = s * 0.866f;
        float p[6];
        // Points for "up", tip first, then clockwise.
        float ux[3] = {0, s / 2, -s / 2}, uy[3] = {-h * 2 / 3, h / 3, h / 3};
        for (int i = 0; i < 3; i++) {
            float x = ux[i], y = uy[i], rx, ry;
            switch (dir) {
                case 1:
                    rx = -y, ry = x;
                    break;
                case 2:
                    rx = -x, ry = -y;
                    break;
                case 3:
                    rx = y, ry = -x;
                    break;
                default:
                    rx = x, ry = y;
                    break;
            }
            p[2 * i] = cx + rx;
            p[2 * i + 1] = cy + ry;
        }
        _poly(p, 3, c);
    }

    // Check mark from two strokes, ~w px wide.
    void _check(int16_t cx, int16_t cy, int16_t w, uint16_t c) {
        float s = w / 16.0f, t = 1.6f * s;
        float a[8] = {cx - 7 * s,
                      cy - 0 * s,
                      cx - 2 * s,
                      cy + 5 * s,
                      cx - 2 * s + t * 0.5f,
                      cy + 5 * s - t * 1.3f,
                      cx - 7 * s + t * 0.9f,
                      cy - t * 0.9f};
        _poly(a, 4, c);
        float b[8] = {cx - 3.2f * s,
                      cy + 4 * s,
                      cx + 7 * s,
                      cy - 6 * s,
                      cx + 7 * s + t * 0.9f,
                      cy - 6 * s + t * 0.9f,
                      cx - 2 * s,
                      cy + 5 * s + t * 0.4f};
        _poly(b, 4, c);
    }

    // The oldzoom aperture (fonts/OzLogo.h): lamella id in the high nibble,
    // coverage in the low one. One lamella in amber.
    void _logo(const uint8_t* data, uint16_t size, int16_t x0, int16_t y0, uint16_t c) {
        for (uint16_t y = 0; y < size; y++)
            for (uint16_t x = 0; x < size; x++) {
                uint8_t v = data[(size_t)y * size + x];
                uint8_t a = v & 0x0F;
                if (!a) continue;
                uint8_t id = v >> 4;
                _blend(x0 + x, y0 + y, id == 1 ? kAmber : c, (uint8_t)(a * 16 / 15));
            }
    }

    // ── Text ─────────────────────────────────────────────────────────────────
    int16_t _textL(const AaFont& f, int16_t x, int16_t y, const char* s, uint16_t c,
                   int8_t tr = 0) {
        return _text.draw(f, x, y, s, c, tr);
    }
    void _textR(const AaFont& f, int16_t xr, int16_t y, const char* s, uint16_t c, int8_t tr = 0) {
        _text.draw(f, xr - AaText::width(f, s, tr), y, s, c, tr);
    }
    void _textC(const AaFont& f, int16_t xc, int16_t y, const char* s, uint16_t c, int8_t tr = 0) {
        _text.draw(f, xc - AaText::width(f, s, tr) / 2, y, s, c, tr);
    }
    static int16_t _w(const AaFont& f, const char* s, int8_t tr = 0) {
        return AaText::width(f, s, tr);
    }
    // Section label: caps, tracked, Zinn (as on the console).
    void _label(int16_t x, int16_t y, const char* s, uint16_t c = kMuted) {
        _textL(kOzLabel, x, y, s, c, 1);
    }

    // Greedy word wrap; returns the baseline after the last line.
    int16_t _wrap(const AaFont& f, int16_t x, int16_t y, int16_t maxW, int16_t lineH, const char* s,
                  uint16_t c) {
        char line[96];
        size_t len = 0;
        const char* p = s;
        while (*p) {
            const char* word = p;
            while (*p && *p != ' ') p++;
            size_t wl = (size_t)(p - word);
            char trial[96];
            size_t tl = len ? (size_t)snprintf(trial, sizeof(trial), "%.*s %.*s", (int)len, line,
                                               (int)wl, word)
                            : (size_t)snprintf(trial, sizeof(trial), "%.*s", (int)wl, word);
            if (len && _w(f, trial) > maxW) {
                line[len] = 0;
                _textL(f, x, y, line, c);
                y += lineH;
                len = (size_t)snprintf(line, sizeof(line), "%.*s", (int)wl, word);
            } else {
                len = tl < sizeof(line) ? tl : sizeof(line) - 1;
                memcpy(line, trial, len);
            }
            while (*p == ' ') p++;
        }
        if (len) {
            line[len] = 0;
            _textL(f, x, y, line, c);
            y += lineH;
        }
        return y;
    }

    static void _mmss(char* out, size_t len, uint32_t ms) {
        uint32_t s = ms / 1000;
        if (s >= 3600)
            snprintf(out, len, "%lu:%02lu:%02lu", (unsigned long)(s / 3600),
                     (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
        else
            snprintf(out, len, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    }

    // "Wal (7)", "Anonym 4821 (7)", "Gerät 7" or the MAC's end.
    static void _who(const HubDev& d, char* out, size_t len) {
        char num[8] = "";
        if (d.n) snprintf(num, sizeof(num), " (%u)", d.n);
        if (d.anonymous)
            snprintf(out, len, "Anonym %u%s", d.pseudo, num);
        else if (d.name[0])
            snprintf(out, len, "%s%s", d.name, num);
        else if (d.n)
            snprintf(out, len, "Gerät %u", d.n);
        else
            snprintf(out, len, "Gerät %02X%02X", d.mac[4], d.mac[5]);
    }
    // Without the number: "Wal", "Anonym 4821", "Gerät 7".
    static void _shortName(const HubDev& d, char* out, size_t len) {
        if (d.anonymous)
            snprintf(out, len, "Anonym %u", d.pseudo);
        else if (d.name[0])
            snprintf(out, len, "%s", d.name);
        else if (d.n)
            snprintf(out, len, "Gerät %u", d.n);
        else
            snprintf(out, len, "Gerät %02X%02X", d.mac[4], d.mac[5]);
    }

    static const char* _stateText(const HubDev& d) {
        switch (d.state) {
            case HubDev::State::Playing:
                return "dabei";
            case HubDev::State::Away:
                return "nicht erreichbar";
            case HubDev::State::Nearby:
                return "bereit";
            case HubDev::State::Charging:
                return "lädt";
            case HubDev::State::Standby:
                return "Ruhe";
            case HubDev::State::Parked:
                return "geparkt";
            case HubDev::State::Updating:
                return "Update läuft";
            default:
                return "weg";
        }
    }

    static const char* _lageText(uint8_t l) {
        switch (l) {
            case 1:
                return "hochkant";
            case 2:
                return "quer";
            case 3:
                return "quer links";
            case 4:
                return "liegend";
            default:
                return "";
        }
    }

    static bool _low(const HubDev& d) {
        return d.battery != game::kNoBattery && d.battery < HubView::kLowBattery && !d.usb;
    }

    // ── Widgets ──────────────────────────────────────────────────────────────
    enum class Btn : uint8_t { Primary, Secondary, Quiet, Right, Wrong, Off };

    Hit* _hit(int16_t x, int16_t y, int16_t w, int16_t h, Act act, uint8_t a = 0) {
        if (_hitCount >= sizeof(_hits) / sizeof(_hits[0])) return nullptr;
        Hit& t = _hits[_hitCount++];
        t = Hit{x, y, w, h, act, a, HubCmd{}};
        return &t;
    }

    bool _pressed(int16_t x, int16_t y, int16_t w, int16_t h) const {
        return _pressX >= x && _pressY >= y && _pressX < x + w && _pressY < y + h;
    }

    // A button; returns its hit (nullptr for Off).
    Hit* _button(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, Btn style, Act act,
                 uint8_t a = 0) {
        bool down = _pressed(x, y, w, h) && style != Btn::Off;
        uint16_t fill, edge, ink;
        switch (style) {
            case Btn::Primary:
                fill = down ? kText2 : kAmber, edge = fill, ink = kInk;
                break;
            case Btn::Right:
                fill = down ? kText2 : kRight, edge = fill, ink = down ? kInk : kText;
                break;
            case Btn::Wrong:
                fill = down ? kText2 : kWrong, edge = fill, ink = down ? kInk : kText;
                break;
            case Btn::Quiet:
                fill = down ? kPanel : kBg, edge = kLine2, ink = kText2;
                break;
            case Btn::Off:
                fill = kBg, edge = kLine, ink = kGrey;
                break;
            default:
                fill = down ? kLine2 : kPanel, edge = kLine2, ink = kText;
                break;
        }
        _frame->fillRoundRect(x, y, w, h, 2, fill);
        _frame->drawRoundRect(x, y, w, h, 2, edge);
        bool big = h >= 40 && _w(kOzHead, label) <= w - 10;
        const AaFont& f = big ? kOzHead : kOzLabel;
        int16_t base = y + (h + AaText::capHeight(f)) / 2;
        _textC(f, x + w / 2, base, label, ink, big ? 0 : 1);
        return style == Btn::Off ? nullptr : _hit(x, y, w, h, act, a);
    }

    Hit* _cmdButton(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, Btn style,
                    const HubCmd& c) {
        Hit* t = _button(x, y, w, h, label, style, Act::Cmd);
        if (t) t->cmd = c;
        return t;
    }

    Hit* _confirmButton(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, Btn style,
                        const HubCmd& c) {
        Hit* t = _button(x, y, w, h, label, style, Act::Confirm);
        if (t) t->cmd = c;
        return t;
    }

    // A device's colour from the number in its name, else its number; none
    // for an anonymous device (its colour would name it).
    static bool _capColour(const HubDev& d, uint16_t& c, bool& light) {
        uint16_t no = d.nameNo ? d.nameNo : d.n;
        if (d.anonymous || !no) return false;
        c = kCap[no % 10];
        light = kCapLight & (1u << (no % 10));
        return true;
    }

    // The device's mark (owner, 2026-12-07: the participating buzzers in
    // their colours and pictograms, as on the screen): a disc in its colour
    // with the pictogram of its name number (fonts/OzIcons.h), white as on
    // the cap; the number where there is no pictogram or the circle is too
    // small. Faded when it is out of reach; anonymous devices stay neutral.
    void _devMark(int16_t cx, int16_t cy, int16_t r, const HubDev& d, bool reach, const AaFont& f) {
        uint16_t c, ink;
        bool light;
        if (_capColour(d, c, light)) {
            uint16_t disc = reach ? c : AaText::blend(kBg, c, 5);
            _disc(cx, cy, r, disc);
            const uint8_t* icon = d.nameNo ? fonts::ozIcon(d.nameNo, (uint8_t)(2 * r)) : nullptr;
            if (icon) {
                uint16_t white = reach ? kText : AaText::blend(disc, kText, 8);
                for (int16_t y = 0; y < 2 * r; y++)
                    for (int16_t x = 0; x < 2 * r; x++)
                        if (uint8_t a = icon[y * 2 * r + x])
                            _blend(cx - r + x, cy - r + y, white, (uint8_t)(a * 16 / 15));
                return;
            }
            ink = !reach ? kText2 : light ? kBg : kText;
        } else {
            _disc(cx, cy, r, reach ? kPanel : kBg);
            _ring(cx, cy, r, r - 1, reach ? kLine2 : kGrey);
            ink = reach ? kText : kMuted;
        }
        char num[8];
        if (d.n)
            snprintf(num, sizeof(num), "%u", d.n);
        else
            snprintf(num, sizeof(num), "–");
        _textC(f, cx, cy + AaText::capHeight(f) / 2, num, ink);
    }

    // The device's mark in a list or card; a teacher gets a second circle.
    void _badge(int16_t cx, int16_t cy, int16_t r, const HubDev& d) {
        bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
        _devMark(cx, cy, r, d, reach, r >= 14 ? kOzHead : kOzLabel);
        if (d.teacher) _ring(cx, cy, r + 4, r + 3, reach ? kText2 : kGrey);
    }

    // Battery: outline, fill by percent, amber when low.
    void _battery(int16_t x, int16_t y, const HubDev& d) {
        _rect(x, y, 20, 10, kMuted);
        _fill(x + 20, y + 3, 2, 4, kMuted);
        if (d.battery == game::kNoBattery) return;
        int16_t w = (int16_t)(16 * d.battery / 100);
        _fill(x + 2, y + 2, w < 1 ? 1 : w, 6, _low(d) ? kAmber : kText2);
    }

    // Signal: four bars by RSSI.
    void _signal(int16_t x, int16_t y, int8_t rssi, bool heard) {
        uint8_t bars = !heard ? 0 : rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
        for (uint8_t i = 0; i < 4; i++) {
            int16_t h = 4 + 3 * i;
            uint16_t c = i < bars ? (bars == 1 ? kAmber : kText2) : kLine2;
            _fill(x + i * 5, y + 13 - h, 3, h, c);
        }
    }

    // Warning sign in amber, standing on baseline y; returns its width.
    int16_t _warn(int16_t x, int16_t y) {
        float p[6] = {x + 6.5f, (float)y - 11, x + 13.0f, (float)y, (float)x, (float)y};
        _poly(p, 3, kAmber);
        _fill(x + 6, y - 7, 2, 4, kInk);
        _fill(x + 6, y - 2, 2, 1, kInk);
        return 17;
    }

    // ── Frame ────────────────────────────────────────────────────────────────
    void _draw(const HubView& v) {
        _hitCount = 0;
        _fill(0, 0, W, H, kBg);
        _drawHeader(v);
        _drawStrip(v);
        switch (_sheet) {
            case Sheet::RoundPick:
                _drawRoundPick(v);
                break;
            case Sheet::Device:
                _drawCard(v);
                break;
            case Sheet::Lage:
                _drawLage(v);
                break;
            case Sheet::Details:
                _drawDetails(v);
                break;
            case Sheet::Confirm:
                _drawConfirm();
                break;
            case Sheet::TeacherAdd:
                _drawTeacherAdd(v);
                break;
            case Sheet::TeacherList:
                _drawTeacherList(v);
                break;
            case Sheet::TeacherRandom:
                _drawTeacherRandom(v);
                break;
            case Sheet::Pair:
                _drawPair(v);
                break;
            case Sheet::Settings:
                _drawSettings(v);
                break;
            case Sheet::Quiz:
                _drawQuizPick(v);
                break;
            case Sheet::Group:
                _drawGroupPick(v);
                break;
            default:
                switch (_page) {
                    case Page::Devices:
                        _drawDevices(v);
                        break;
                    case Page::Radio:
                        _drawRadio(v);
                        break;
                    case Page::Hub:
                        _drawHub(v);
                        break;
                    default:
                        _drawLive(v);
                        break;
                }
                break;
        }
        _drawTabs();
    }

    // Round state for the header chip.
    static const char* _chip(const HubView& v, bool& signal) {
        signal = false;
        if (!v.session) return nullptr;
        bool round = v.type != game::RoundType::Idle && v.type != game::RoundType::Move;
        if (round && v.phase == game::Phase::Open) {
            signal = true;
            return "OFFEN";
        }
        if (round && v.phase == game::Phase::Announced) return "GLEICH";
        if (round && v.opened && v.phase == game::Phase::Closed)
            return v.correct || v.winner ? "AUFGELÖST" : "ZU";
        if (v.login) {
            signal = true;
            return "ANMELDUNG";
        }
        return "PAUSE";
    }

    void _drawHeader(const HubView& v) {
        char buf[40];
        if (v.session)
            snprintf(buf, sizeof(buf), "SITZUNG %u", v.sessionId);
        else
            snprintf(buf, sizeof(buf), "KEINE SITZUNG");
        int16_t x = _textL(kOzLabel, kPad, 26, buf, kMuted, 1) + kPad + 8;
        if (v.console) {
            _disc(x + 3, 21, 3, kText2);
            _textL(kOzLabel, x + 10, 26, "KONSOLE", kText2, 1);
        }
        bool signal;
        const char* chip = _chip(v, signal);
        if (chip) {
            int16_t tw = _w(kOzLabel, chip, 1), cw = tw + (signal ? 30 : 18);
            int16_t cx = W - kPad - cw;
            _rect(cx, 8, cw, 24, kLine2);
            int16_t tx = cx + 9;
            if (signal) {
                _disc(cx + 13, 20, 4, kAmber);
                tx += 12;
            }
            _textL(kOzLabel, tx, 26, chip, kText, 1);
        }
        _hline(0, kHeadH - 1, W, kLine);
    }

    // Every device as a tile: lit when it answered, Platinengrün / Kupfer
    // after the resolution, dashed when not reachable, a double frame for a
    // teacher, an amber bar for a weak battery.
    void _drawStrip(const HubView& v) {
        uint8_t idx[HubView::kMaxDevs];
        uint8_t count = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (v.session ? d.inSession : d.state != HubDev::State::Gone) idx[count++] = i;
        }
        _hline(0, kStripY + kStripH - 1, W, kLine);
        if (!count) {
            _textL(kOzSmall, kPad, kStripY + 25,
                   v.session ? "Noch kein Gerät in der Sitzung" : "Kein Gerät in Reichweite",
                   kMuted);
            return;
        }
        int16_t t = 26, gap = 3;
        int16_t avail = W - 2 * kPad;
        if (count * (t + gap) - gap > avail) t = 22, gap = 2;
        if (count * (t + gap) - gap > avail) t = 18, gap = 2;
        uint8_t fits = (uint8_t)((avail + gap) / (t + gap));
        bool more = count > fits;
        uint8_t shown = more ? fits - 1 : count;
        int16_t y = kStripY + (kStripH - t) / 2 - 1;
        bool roundOpen = v.phase == game::Phase::Open;
        for (uint8_t k = 0; k < shown; k++) {
            const HubDev& d = v.dev[idx[k]];
            int16_t x = kPad + k * (t + gap);
            int16_t cx = x + t / 2, cy = y + t / 2, r = t / 2;
            bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
            // Inside the ring: the mark; the ring around it: answered or result.
            _devMark(cx, cy, r - 3, d, reach, t >= 22 && d.n < 100 ? kOzLabel : kOzSmall);
            if (d.outcome == 1)
                _ring(cx, cy, r, r - 2, kRightHi);
            else if (d.outcome == 2)
                _ring(cx, cy, r, r - 2, kWrong);
            else if (roundOpen && d.answered)
                _ring(cx, cy, r, r - 2, kText);
            else if (!reach)
                for (uint8_t i = 0; i < 12; i += 2)
                    _segment(cx, cy, r, r - 1, i * 30.0f, i * 30.0f + 15, kGrey);
            if (d.teacher) _ring(cx, cy, r + 2, r + 1, kText2);
            if (d.state == HubDev::State::Parked) {
                for (int16_t i = 3; i < t - 3; i++) _blend(x + i, y + t - 1 - i, kText2, 10);
            }
            if (_low(d)) _fill(x + 4, y + t + 1, t - 8, 2, kAmber);
            Hit* h = _hit(x - 1, kStripY, t + gap, kStripH, Act::Card, idx[k]);
            (void)h;
        }
        if (more) {
            char m[8];
            snprintf(m, sizeof(m), "+%u", count - shown);
            int16_t x = kPad + shown * (t + gap);
            _textC(kOzLabel, x + t / 2, y + (t + 11) / 2, m, kMuted);
            _hit(x, kStripY, t, kStripH, Act::Tab, (uint8_t)Page::Devices);
        }
    }

    void _drawTabs() {
        static const char* kNames[4] = {"Live", "Geräte", "Funk", "Hub"};
        _fill(0, kTabY, W, kTabH, kBg);
        _hline(0, kTabY, W, kLine);
        int16_t tw = W / 4;
        for (uint8_t i = 0; i < 4; i++) {
            bool active = (uint8_t)_page == i;
            if (active) _fill(i * tw + 14, kTabY, tw - 28, 3, kAmber);
            _textC(kOzHead, i * tw + tw / 2, kTabY + 34, kNames[i], active ? kText : kMuted);
            _hit(i * tw, kTabY, tw, kTabH, Act::Tab, i);
        }
    }

    // Body title with an optional close cross at the right.
    void _title(const char* s, bool close) {
        _textL(kOzTitle, kPad, kBodyY + 36, s, kText);
        if (close) {
            int16_t x = W - kPad - 36, y = kBodyY + 10;
            _rect(x, y, 36, 32, kLine2);
            for (int8_t o = -1; o <= 1; o++) {
                _frame->drawLine(x + 11 + o, y + 9, x + 25 + o, y + 23, kText2);
                _frame->drawLine(x + 25 + o, y + 9, x + 11 + o, y + 23, kText2);
            }
            _hit(x - 8, y - 6, 52, 44, Act::Close);
        }
    }

    // Back arrow at the top left; returns the x after it.
    int16_t _back() {
        int16_t x = kPad, y = kBodyY + 10;
        _rect(x, y, 32, 32, kLine2);
        _tri(x + 15, y + 16, 3, 12, kText2);
        _hit(x - 6, y - 6, 48, 46, Act::Close);
        return x + 44;
    }

    // ── Live ─────────────────────────────────────────────────────────────────
    void _drawLive(const HubView& v) {
        if (v.quizOn) return _drawQuiz(v);
        if (!v.session) return _drawReady(v);
        bool round = v.type != game::RoundType::Idle && v.type != game::RoundType::Move;
        if (round && (v.phase != game::Phase::Closed || v.opened)) return _drawRound(v);
        _drawPause(v);
    }

    const HubDev* _firstTeacher(const HubView& v, uint8_t& count) const {
        const HubDev* first = nullptr;
        count = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].teacher && v.dev[i].state != HubDev::State::Gone) {
                if (!first) first = &v.dev[i];
                count++;
            }
        return first;
    }

    // "Lehrer: Wal (7)" with the double circle, as a button to add one.
    // "Schule / 5A", "Ohne Gruppe" for the top level.
    static void _groupText(const char* path, char* out, size_t len) {
        if (!path[0]) {
            strlcpy(out, "Ohne Gruppe", len);
            return;
        }
        size_t at = 0;
        for (const char* p = path; *p && at + 4 < len; p++) {
            if (*p == '/') {
                memcpy(out + at, " / ", 3);
                at += 3;
            } else {
                out[at++] = *p;
            }
        }
        out[at] = 0;
    }

    // Cuts `s` (UTF-8, room for 3 more bytes) until it fits `w` pixels,
    // with "…" at the cut.
    void _fitText(const AaFont& f, char* s, int16_t w) {
        if (_w(f, s) <= w) return;
        size_t l = strlen(s);
        while (l > 0) {
            do l--;
            while (l > 0 && ((uint8_t)s[l] & 0xC0) == 0x80);
            memcpy(s + l, "…", 4);
            if (_w(f, s) <= w) return;
        }
    }

    // The group's path for `w` pixels: "Schule / 5A", else only "5A".
    void _groupFit(const AaFont& f, const char* path, char* out, size_t len, int16_t w) {
        _groupText(path, out, len);
        if (_w(f, out) <= w) return;
        const char* leaf = strrchr(path, '/');
        if (leaf) strlcpy(out, leaf + 1, len);
        _fitText(f, out, w);
    }

    // A folder: tab and body.
    void _folder(int16_t x, int16_t y, uint16_t c) {
        _fill(x, y, 9, 3, c);
        _rect(x, y + 3, 20, 13, c);
        _rect(x + 1, y + 4, 18, 11, c);
    }

    // The group level the next session plays at (owner, 2026-12-07); picked
    // before a session.
    void _groupLine(const HubView& v, int16_t y, bool change) {
        char buf[64];
        _rect(kPad, y, W - 2 * kPad, 40, kLine);
        _folder(kPad + 10, y + 12, v.group[0] ? kText2 : kGrey);
        _label(kPad + 42, y + 17, "GRUPPE");
        _groupFit(kOzBodyBold, v.group, buf, sizeof(buf) - 3, W - 2 * kPad - 42 - 80);
        _textL(kOzBodyBold, kPad + 42, y + 34, buf, v.group[0] ? kText : kMuted);
        if (!change) return;
        _textR(kOzLabel, W - kPad - 12, y + 26, "ÄNDERN", kAmber, 1);
        _hit(kPad, y, W - 2 * kPad, 40, Act::Sheet, (uint8_t)Sheet::Group);
    }

    // The group levels on the card, the top level first; tapping one picks it.
    void _drawGroupPick(const HubView& v) {
        char buf[64];
        _title("Gruppe", true);
        if (!v.groupCard) {
            _textL(kOzBody, kPad, kBodyY + 96, "Keine SD-Karte.", kText);
            _textL(kOzSmall, kPad, kBodyY + 120, "Gruppen sind Ordner in /gruppen auf der Karte,",
                   kMuted);
            _textL(kOzSmall, kPad, kBodyY + 138, "zum Beispiel /gruppen/Schule/5A.", kMuted);
            return;
        }
        _textL(kOzSmall, kPad, kBodyY + 60, "Gespielt zählt für die Ebene, darunter und darüber.",
               kMuted);
        const int16_t rowH = 36, step = 40, top = kBodyY + 70;
        const uint8_t perPage = 5;
        uint8_t count = (uint8_t)(v.groupCount + 1);
        uint8_t pages = (uint8_t)((count + perPage - 1) / perPage);
        if (_groupPage >= pages) _groupPage = 0;
        for (uint8_t k = 0; k < perPage; k++) {
            uint8_t at = (uint8_t)(_groupPage * perPage + k);
            if (at >= count) break;
            int16_t y = top + k * step;
            bool cur = at == 0 ? v.groupAt < 0 : v.groupAt == at - 1;
            uint8_t depth = at == 0 ? 0 : (uint8_t)(v.groupDepth[at - 1] + 1);
            int16_t x = kPad + depth * 16;
            bool down = _pressed(kPad, y, W - 2 * kPad, rowH);
            _fill(kPad, y, W - 2 * kPad, rowH, down ? kLine2 : cur ? kPanel : kBg);
            _rect(kPad, y, W - 2 * kPad, rowH, cur ? kAmber : kLine2);
            _folder(x + 10, y + 10, cur ? kAmber : kText2);
            strlcpy(buf, at == 0 ? "Ohne Gruppe" : v.groups[at - 1], sizeof(buf) - 3);
            _fitText(kOzBodyBold, buf, W - kPad - x - 48);
            _textL(kOzBodyBold, x + 40, y + 24, buf, kText);
            Hit* h = _hit(kPad, y, W - 2 * kPad, rowH, Act::Cmd);
            if (h) h->cmd = _cmd(HubCmd::Kind::GroupPick, at == 0 ? 0xFF : (uint8_t)(at - 1));
        }
        int16_t by = kTabY - 52;
        int16_t nw = pages > 1 ? W - 2 * kPad - 136 : W - 2 * kPad;
        _cmdButton(kPad, by, nw, 44, "Neue Gruppe", Btn::Secondary, _cmd(HubCmd::Kind::GroupNew));
        if (pages > 1) {
            _arrowButton(W - kPad - 128, by, 60, 44, 0, _groupPage > 0, (uint8_t)(_groupPage - 1),
                         Act::GroupPage);
            _arrowButton(W - kPad - 60, by, 60, 44, 2, _groupPage + 1 < pages,
                         (uint8_t)(_groupPage + 1), Act::GroupPage);
        }
        _textL(kOzSmall, kPad, by - 8, "Neue Gruppe kommt in die gewählte Ebene.", kMuted);
    }

    void _teacherLine(const HubView& v, int16_t y) {
        uint8_t count;
        const HubDev* t = _firstTeacher(v, count);
        char buf[48];
        _rect(kPad, y, W - 2 * kPad, 40, kLine);
        if (t) {
            char who[28];
            _who(*t, who, sizeof(who));
            if (count > 1)
                snprintf(buf, sizeof(buf), "%s +%u", who, count - 1);
            else
                snprintf(buf, sizeof(buf), "%s", who);
            _ring(kPad + 20, y + 20, 9, 8, kText2);
            _ring(kPad + 20, y + 20, 13, 12, kText2);
            _label(kPad + 42, y + 17, "LEHRER");
            _textL(kOzBodyBold, kPad + 42, y + 34, buf, kText);
        } else {
            _ring(kPad + 20, y + 20, 9, 8, kGrey);
            _ring(kPad + 20, y + 20, 13, 12, kGrey);
            _textL(kOzBody, kPad + 42, y + 26, "Kein Lehrer-Gerät", kMuted);
        }
        _textR(kOzLabel, W - kPad - 12, y + 26, t ? "ÄNDERN" : "WÄHLEN", kAmber, 1);
        _hit(kPad, y, W - 2 * kPad, 40, Act::Sheet, (uint8_t)Sheet::TeacherAdd);
    }

    void _drawReady(const HubView& v) {
        char buf[48];
        _logo(kOzLogoBig, kOzLogoBigSize, (W - kOzLogoBigSize) / 2, kBodyY + 6, kText2);
        _textC(kOzTitle, W / 2, kBodyY + 160, "Bereit", kText);
        uint16_t near = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].state != HubDev::State::Gone) near++;
        snprintf(buf, sizeof(buf), near == 1 ? "1 Gerät in Reichweite" : "%u Geräte in Reichweite",
                 near);
        _textC(kOzBody, W / 2, kBodyY + 182, buf, kMuted);
        _groupLine(v, kBodyY + 192, true);
        _teacherLine(v, kBodyY + 238);
        if (v.console) {
            _textC(kOzBody, W / 2, kBodyY + 316, "Die Konsole startet die Sitzung.", kMuted);
        } else {
            int16_t qw = 116, sw = W - 2 * kPad - qw - 8;
            _cmdButton(kPad, kBodyY + 286, sw, 56, "Sitzung starten", Btn::Primary,
                       _cmd(HubCmd::Kind::SessionStart));
            _button(kPad + sw + 8, kBodyY + 286, qw, 56, "Quizmodus", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Quiz);
        }
    }

    void _drawPause(const HubView& v) {
        char buf[48];
        int16_t y = kBodyY + 26;
        if (v.login) {
            _disc(kPad + 4, y - 5, 4, kAmber);
            _label(kPad + 14, y, "ANMELDUNG OFFEN");
        } else {
            snprintf(buf, sizeof(buf),
                     v.round ? "PAUSE NACH RUNDE %u" : "BEREIT FÜR DIE ERSTE RUNDE", v.roundNo);
            _label(kPad, y, buf);
        }
        if (v.group[0]) {
            // The group level of the session, at the right.
            char g[48];
            _groupFit(kOzSmall, v.group, g, sizeof(g) - 3, 130);
            _textR(kOzSmall, W - kPad, y, g, kMuted);
        }
        // Big count of who is in.
        snprintf(buf, sizeof(buf), "%u", v.present);
        int16_t nx = kPad + _textL(kOzHuge, kPad - 2, y + 86, buf, kText) + 6;
        _textL(kOzHead, nx, y + 50, v.login ? "angemeldet" : "dabei", kText);
        uint16_t away = v.members > v.present ? v.members - v.present : 0;
        if (away || v.lowBattery) {
            int16_t x = nx;
            if (away) {
                snprintf(buf, sizeof(buf), "%u nicht erreichbar", away);
                x += _textL(kOzSmall, x, y + 74, buf, kMuted) + 10;
            }
            if (v.lowBattery) {
                x += _warn(x, y + 74);
                snprintf(buf, sizeof(buf), "%u Akku", v.lowBattery);
                _textL(kOzSmall, x, y + 74, buf, kAmber);
            }
        } else if (v.login) {
            _textL(kOzSmall, nx, y + 74, "Pfeiltaste drücken, dann dabei", kMuted);
        }
        _teacherLine(v, kBodyY + 132);

        // Actions: login, end, rounds.
        int16_t ry = kBodyY + 188, half = (W - 2 * kPad - 8) / 2;
        if (v.console) {
            int16_t third = (W - 2 * kPad - 16) / 3;
            _cmdButton(kPad, ry, third, 44, v.login ? "Anmeldung zu" : "Anmeldung", Btn::Secondary,
                       _cmd(HubCmd::Kind::Login, v.login ? 0 : 1));
            _button(kPad + third + 8, ry, third, 44, "Eigene Runde", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::RoundPick);
            _confirmButton(kPad + 2 * (third + 8), ry, third, 44, "Beenden", Btn::Secondary,
                           _cmd(HubCmd::Kind::SessionEnd));
            _cmdButton(kPad, ry + 56, 96, 64, "Zurück", Btn::Secondary, _cmd(HubCmd::Kind::Back));
            _cmdButton(kPad + 104, ry + 56, W - 2 * kPad - 104, 64, "Weiter", Btn::Primary,
                       _cmd(HubCmd::Kind::Next));
            _textC(kOzSmall, W / 2, ry + 146, "Weiter und Zurück führt die Konsole aus.", kMuted);
        } else {
            _cmdButton(kPad, ry, half, 44, v.login ? "Anmeldung zu" : "Anmeldung auf",
                       Btn::Secondary, _cmd(HubCmd::Kind::Login, v.login ? 0 : 1));
            _confirmButton(kPad + half + 8, ry, half, 44, "Sitzung beenden", Btn::Secondary,
                           _cmd(HubCmd::Kind::SessionEnd));
            int16_t qw = 116, rw = W - 2 * kPad - qw - 8;
            _button(kPad, ry + 56, rw, 64, v.round ? "Nächste Runde" : "Runde starten",
                    Btn::Primary, Act::Sheet, (uint8_t)Sheet::RoundPick);
            _button(kPad + rw + 8, ry + 56, qw, 64, "Quizmodus", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Quiz);
        }
    }

    static const char* _typeName(game::RoundType t, uint16_t keyMask) {
        switch (t) {
            case game::RoundType::Race:
                return "SCHNELLRUNDE";
            case game::RoundType::Choice: {
                uint16_t ud = (1u << (uint8_t)game::Key::Up) | (1u << (uint8_t)game::Key::Down);
                return (keyMask & 0x3E) == ud ? "JA / NEIN" : "AUSWAHL";
            }
            case game::RoundType::Scale:
                return "SKALA";
            case game::RoundType::Letgo:
                return "LOSLASSEN";
            default:
                return "RUNDE";
        }
    }

    // Ring: eight segments, 45° each with a 14° gap (design system v7).
    static constexpr int16_t kRingX = 62, kRingY = kBodyY + 92, kRingOut = 48, kRingIn = 39;

    void _ringSegments(uint8_t lit, uint16_t on, uint16_t off) {
        for (uint8_t i = 0; i < 8; i++)
            _segment(kRingX, kRingY, kRingOut, kRingIn, i * 45.0f + 7, i * 45.0f + 38,
                     i < lit ? on : off);
    }

    void _lock(int16_t cx, int16_t cy, uint16_t c) {
        _ring(cx, cy - 7, 7, 5, c);
        _fill(cx - 8, cy - 7, 17, 9, kBg);
        _fill(cx - 7, cy - 7, 2, 6, c);
        _fill(cx + 6, cy - 7, 2, 6, c);
        _frame->fillRoundRect(cx - 10, cy - 1, 21, 15, 2, c);
    }

    void _drawRingState(const HubView& v, bool closed, bool resolved, uint16_t right) {
        char buf[16];
        if (!closed) {
            uint8_t lit = 8;
            if (v.countdownMs) {
                lit = (uint8_t)((8UL * v.remainingMs + v.countdownMs - 1) / v.countdownMs);
                if (lit > 8) lit = 8;
            }
            _ringSegments(lit, kText, kLine);
            if (v.countdownMs) {
                _mmss(buf, sizeof(buf), v.remainingMs + 999);
                _textC(kOzHead, kRingX, kRingY + 4, buf, kText);
                _textC(kOzSmall, kRingX, kRingY + 21, "noch", kMuted);
            } else {
                _textC(kOzHead, kRingX, kRingY + 8, "–", kText);
            }
            return;
        }
        if (!resolved) {
            _ringSegments(8, kLine2, kLine2);
            _lock(kRingX, kRingY - 2, kMuted);
            _textC(kOzSmall, kRingX, kRingY + 26, "zu", kMuted);
            return;
        }
        uint8_t n = 0;
        if (v.present) {
            n = (uint8_t)((8UL * right + v.present / 2) / v.present);
            if (right > 0 && n == 0) n = 1;
            if (right < v.present && n == 8) n = 7;
        }
        _ringSegments(n, kRight, kLine2);
        snprintf(buf, sizeof(buf), "%u", right);
        _textC(kOzHead, kRingX, kRingY + 4, buf, kText);
        _textC(kOzSmall, kRingX, kRingY + 21, "richtig", kText2);
    }

    void _drawRound(const HubView& v) {
        char buf[48];
        const bool closed = v.phase == game::Phase::Closed;
        const bool choice = v.type == game::RoundType::Choice;
        const bool resolved = closed && choice && v.correct >= 1 && v.correct <= 5;
        snprintf(buf, sizeof(buf), "%s · RUNDE %u", _typeName(v.type, v.keyMask), v.roundNo);
        _label(kPad, kBodyY + 26, buf);
        if (v.phase == game::Phase::Announced) {
            _textC(kOzTitle, W / 2, kBodyY + 170, "Gleich geht es los", kText);
            return;
        }
        if (v.type == game::RoundType::Race && closed) return _drawRaceVerdict(v);

        uint16_t right = resolved ? v.counts[v.correct] : 0;
        _drawRingState(v, closed, resolved, right);
        // Right of the ring: x of y.
        int16_t tx = 128;
        snprintf(buf, sizeof(buf), "%u", v.answered);
        int16_t w = _textL(kOzNum, tx, kRingY + 2, buf, kText);
        snprintf(buf, sizeof(buf), " von %u", v.present);
        _textL(kOzHead, tx + w, kRingY + 2, buf, kText2);
        _textL(kOzBody, tx, kRingY + 26, v.type == game::RoundType::Race ? "gedrückt" : "abgegeben",
               kMuted);
        if (resolved) {
            uint16_t wrong = v.valueCount > right ? (uint16_t)(v.valueCount - right) : 0;
            uint16_t none = v.present > v.answered ? (uint16_t)(v.present - v.answered) : 0;
            // Below the ring, left of the cross.
            _fill(kPad, kRingY + 60, 10, 10, kWrong);
            snprintf(buf, sizeof(buf), "%u daneben", wrong);
            _textL(kOzSmall, kPad + 16, kRingY + 70, buf, kText2);
            if (none) {
                _rect(kPad, kRingY + 78, 10, 10, kGrey);
                snprintf(buf, sizeof(buf), "%u ohne", none);
                _textL(kOzSmall, kPad + 16, kRingY + 88, buf, kText2);
            }
        }

        const int16_t by = kTabY - 56;
        switch (v.type) {
            case game::RoundType::Choice:
                _drawCross(v, closed, resolved);
                if (!closed)
                    _cmdButton(kPad, by, W - 2 * kPad, 48, "Runde schließen", Btn::Primary,
                               _cmd(HubCmd::Kind::RoundClose));
                else if (!resolved) {
                    _textL(kOzBodyBold, kPad, by + 30, "Richtige antippen", kAmber);
                    _nextButton(v, W - kPad - 140, by, 140, Btn::Secondary);
                } else {
                    _nextButton(v, kPad, by, W - 2 * kPad, Btn::Primary);
                }
                break;
            case game::RoundType::Scale:
                if (closed) _drawScale(v, kPad, kRingY + 66, W - 2 * kPad, by - 12 - (kRingY + 66));
                if (!closed)
                    _cmdButton(kPad, by, W - 2 * kPad, 48, "Runde schließen", Btn::Primary,
                               _cmd(HubCmd::Kind::RoundClose));
                else
                    _nextButton(v, kPad, by, W - 2 * kPad, Btn::Primary);
                break;
            case game::RoundType::Race:
                _textC(kOzTitle, W / 2, kBodyY + 214,
                       v.answered ? "Gedrückt!" : "Wer drückt zuerst?", kText);
                _cmdButton(kPad, by, W - 2 * kPad, 48, "Runde schließen", Btn::Primary,
                           _cmd(HubCmd::Kind::RoundClose));
                break;
            default:
                if (!closed)
                    _cmdButton(kPad, by, W - 2 * kPad, 48, "Runde schließen", Btn::Primary,
                               _cmd(HubCmd::Kind::RoundClose));
                else
                    _nextButton(v, kPad, by, W - 2 * kPad, Btn::Primary);
                break;
        }
    }

    // "Nächste Runde": the console's next step, or the round picker.
    void _nextButton(const HubView& v, int16_t x, int16_t y, int16_t w, Btn style) {
        if (v.console)
            _cmdButton(x, y, w, 48, "Weiter", style, _cmd(HubCmd::Kind::Next));
        else
            _button(x, y, w, 48, "Nächste Runde", style, Act::Sheet, (uint8_t)Sheet::RoundPick);
    }

    // One key of the cross. dir 0 up, 1 right, 2 down, 3 left.
    enum class KeyLook : uint8_t { Open, Counted, Pick, Right, Other };
    void _key(int16_t cx, int16_t cy, uint8_t dir, KeyLook look, int32_t number) {
        const int16_t k = kKey;
        int16_t x0 = cx - k / 2, y0 = cy - k / 2;
        uint16_t fill = look == KeyLook::Right ? kRight : look == KeyLook::Other ? kBg : kPanel;
        _fill(x0, y0, k, k, fill);
        if (look == KeyLook::Pick) {
            _rect(x0, y0, k, k, kAmber);
            _rect(x0 + 1, y0 + 1, k - 2, k - 2, kAmber);
        } else if (look == KeyLook::Other) {
            _rect(x0, y0, k, k, kLine2);
        }
        // Triangle at the outer edge in the key's LED colour.
        static const int8_t ox[4] = {0, 1, 0, -1}, oy[4] = {-1, 0, 1, 0};
        float tcx = cx + ox[dir] * (k / 2 - 11), tcy = cy + oy[dir] * (k / 2 - 11);
        uint16_t tc = look == KeyLook::Right   ? kText
                      : look == KeyLook::Other ? kGrey
                                               : kKeyCol[dir];
        _tri(tcx, tcy, (uint8_t)dir, 14, tc);
        if (number < 0) return;
        char buf[8];
        snprintf(buf, sizeof(buf), "%ld", (long)number);
        int16_t ncx = cx - ox[dir] * 6, ncy = cy - oy[dir] * 6;
        uint16_t ink = look == KeyLook::Other ? kMuted : kText;
        if (look == KeyLook::Right) {
            int16_t tw = _w(kOzHead, buf);
            int16_t gx = ncx - (tw + 18) / 2;
            _check(gx + 7, ncy, 14, kText);
            _textL(kOzHead, gx + 18, ncy + 8, buf, ink);
        } else {
            _textC(kOzHead, ncx, ncy + 8, buf, ink);
        }
    }

    static constexpr int16_t kCrossX = 160, kCrossY = kBodyY + 206, kKey = 46, kGrid = 50;

    void _drawCross(const HubView& v, bool closed, bool resolved) {
        static const int8_t kDx[4] = {0, 1, 0, -1}, kDy[4] = {-1, 0, 1, 0};
        static const game::Key kKeys[4] = {game::Key::Up, game::Key::Right, game::Key::Down,
                                           game::Key::Left};
        bool anyDir = false;
        for (uint8_t d = 0; d < 4; d++)
            if (v.keyMask & (1u << (uint8_t)kKeys[d])) anyDir = true;
        for (uint8_t d = 0; d < 4; d++) {
            if (anyDir && !(v.keyMask & (1u << (uint8_t)kKeys[d]))) continue;
            uint8_t value = (uint8_t)(d + 1);  // 1 up, 2 right, 3 down, 4 left
            KeyLook look = !closed              ? KeyLook::Open
                           : !resolved          ? KeyLook::Pick
                           : v.correct == value ? KeyLook::Right
                                                : KeyLook::Other;
            int16_t cx = kCrossX + kDx[d] * kGrid, cy = kCrossY + kDy[d] * kGrid;
            _key(cx, cy, d, look, closed ? (int32_t)v.counts[value] : -1);
            if (closed) {
                Hit* h = _hit(cx - kKey / 2, cy - kKey / 2, kKey, kKey, Act::Cmd);
                if (h) h->cmd = _cmd(HubCmd::Kind::Correct, value);
            }
        }
        // Middle field: the centre key, Mitte (X).
        int16_t x0 = kCrossX - kKey / 2, y0 = kCrossY - kKey / 2;
        _rect(x0, y0, kKey, kKey, kLine);
        _mitte(kCrossX, kCrossY, 22, kMuted);
        if (closed && (v.keyMask & (1u << (uint8_t)game::Key::Enter))) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%u", v.counts[5]);
            _textC(kOzLabel, kCrossX, kCrossY + 22, buf, kText2);
        }
    }

    // Race, closed: "Ist Wal (7) richtig?" with Ja / Nein, then the result.
    void _drawRaceVerdict(const HubView& v) {
        char buf[48], who[28];
        const int16_t by = kTabY - 56;
        if (!v.winner) {
            _textC(kOzTitle, W / 2, kBodyY + 150,
                   v.orderCount ? "Keiner richtig" : "Niemand hat gedrückt", kText);
            _nextButton(v, kPad, by, W - 2 * kPad, Btn::Primary);
            return;
        }
        const HubDev* d = v.byNumber(v.winner);
        if (d)
            _who(*d, who, sizeof(who));
        else
            snprintf(who, sizeof(who), "Nr. %u", v.winner);
        // Position circle with the winner's number.
        snprintf(buf, sizeof(buf), "%u", v.winner);
        int16_t cy = kBodyY + 104;
        uint16_t edge = v.winnerWrong ? kWrong : kText2;
        _ring(W / 2, cy, 44, 42, edge);
        _textC(kOzNum, W / 2, cy + 16, buf, kText);
        _label(kPad, kBodyY + 26 + 22, "SCHNELLSTE");
        if (v.verdictKnown && !v.winnerWrong) {
            _ring(W / 2, cy, 44, 0, kRight);
            _textC(kOzNum, W / 2, cy + 16, buf, kText);
            snprintf(buf, sizeof(buf), "%s richtig", who);
            _textC(kOzHead, W / 2, cy + 82, buf, kText);
            _nextButton(v, kPad, by, W - 2 * kPad, Btn::Primary);
            return;
        }
        snprintf(buf, sizeof(buf), "Ist %s richtig?", who);
        _textC(kOzHead, W / 2, cy + 82, buf, kText);
        // The ones after the winner, by arrival.
        char after[48] = "";
        size_t len = 0;
        bool past = false;
        uint8_t listed = 0;
        for (uint8_t i = 0; i < v.orderCount && listed < 3; i++) {
            if (v.order[i] == v.winner) {
                past = true;
                continue;
            }
            if (!past) continue;
            len += snprintf(after + len, sizeof(after) - len, "%s%u",
                            listed ? ", " : "Danach: ", v.order[i]);
            listed++;
            if (len >= sizeof(after)) break;
        }
        if (listed) _textC(kOzBody, W / 2, cy + 108, after, kMuted);
        int16_t half = (W - 2 * kPad - 8) / 2;
        _cmdButton(kPad, by - 20, half, 68, "Nein", Btn::Wrong,
                   _cmd(HubCmd::Kind::Verdict, 0, v.winner));
        _cmdButton(kPad + half + 8, by - 20, half, 68, "Ja", Btn::Right,
                   _cmd(HubCmd::Kind::Verdict, 1, v.winner));
    }

    // ── Quiz mode ────────────────────────────────────────────────────────────
    static constexpr const char* kLevelNames[3] = {"Kinder", "Normal", "Hardcore"};

    // Kinder / Normal / Hardcore as three segments; the active one amber.
    void _levelSwitch(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                      const AaFont& f) {
        int16_t seg = w / 3;
        for (uint8_t i = 0; i < 3; i++) {
            int16_t sx = x + i * seg, sw = i == 2 ? w - 2 * seg : seg;
            bool on = v.quizLevel == i;
            bool down = _pressed(sx, y, sw, h);
            _fill(sx, y, sw, h, on ? kAmber : down ? kLine2 : kPanel);
            _rect(sx, y, sw, h, on ? kAmber : kLine2);
            _textC(f, sx + sw / 2, y + (h + AaText::capHeight(f)) / 2, kLevelNames[i],
                   on ? kInk : kText2);
            if (!on) {
                Hit* t = _hit(sx, y, sw, h, Act::Cmd);
                if (t) t->cmd = _cmd(HubCmd::Kind::QuizLevel, i);
            }
        }
    }

    // Word wrap into at most maxLines lines of width w: the start and length
    // of each line in s. Returns the lines, 0 when the text does not fit.
    uint8_t _wrap(const AaFont& f, const char* s, int16_t w, uint8_t maxLines, uint16_t* at,
                  uint16_t* len) {
        char tmp[208];
        uint8_t n = 0;
        size_t i = 0, total = strlen(s);
        while (i < total) {
            while (i < total && s[i] == ' ') i++;
            if (i >= total) break;
            if (n >= maxLines) return 0;
            size_t best = 0;
            for (size_t j = i; j <= total; j++) {
                if (j < total && s[j] != ' ') continue;
                size_t l = j - i;
                if (l >= sizeof(tmp)) break;
                memcpy(tmp, s + i, l);
                tmp[l] = 0;
                if (_w(f, tmp) > w) break;
                best = l;
            }
            if (!best) return 0;  // one word wider than the line
            at[n] = (uint16_t)i;
            len[n] = (uint16_t)best;
            n++;
            i += best;
        }
        return n;
    }

    // Text in the first font of fonts[] that fits w x h (line height per
    // font); the last one cut to its lines. Returns the height used.
    int16_t _textBox(const char* s, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c,
                     bool centre, const AaFont* const* fonts, const int16_t* lineH, uint8_t count) {
        uint16_t at[8], len[8];
        for (uint8_t k = 0; k < count; k++) {
            uint8_t most = (uint8_t)(h / lineH[k]);
            if (most > 8) most = 8;
            if (!most) continue;
            uint8_t n = _wrap(*fonts[k], s, w, most, at, len);
            bool last = k + 1 == count;
            if (!n && !last) continue;
            if (!n) {
                // Cut: as many words as fit.
                n = _wrap(*fonts[k], s, w, 8, at, len);
                if (n > most) n = most;
                if (!n) return 0;
            }
            const AaFont& f = *fonts[k];
            char line[208];
            for (uint8_t i = 0; i < n; i++) {
                size_t l = len[i] < sizeof(line) - 1 ? len[i] : sizeof(line) - 1;
                memcpy(line, s + at[i], l);
                line[l] = 0;
                int16_t base = y + i * lineH[k] + AaText::capHeight(f);
                if (centre)
                    _textC(f, x + w / 2, base, line, c);
                else
                    _textL(f, x, base, line, c);
            }
            return (int16_t)(n * lineH[k]);
        }
        return 0;
    }

    // One answer of the cross: its key's triangle (a check on the right one),
    // its text and, once the question is closed, how many chose it.
    void _answerBox(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t slot, const char* text,
                    bool closed, bool right, bool resolved, uint16_t count) {
        uint8_t dir = (uint8_t)(slot - 1);
        _fill(x, y, w, h, right ? kRight : resolved ? kBg : kPanel);
        _rect(x, y, w, h, right ? kRight : resolved ? kLine2 : kKeyCol[dir]);
        if (right)
            _check(x + 12, y + 14, 12, kText);
        else
            _tri(x + 12, y + 14, dir, 11, resolved ? kGrey : kKeyCol[dir]);
        if (closed) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%u", count);
            _textC(kOzLabel, x + 12, y + h - 6, buf, right ? kText : kText2);
        }
        static const AaFont* const kFonts[2] = {&kOzLabel, &kOzSmall};
        static const int16_t kLineH[2] = {17, 13};
        const int16_t tx = x + 24, tw = w - 24 - 6, th = h - 6;
        // Vertically centred: measure first.
        uint16_t at[8], len[8];
        int16_t used = (int16_t)(_wrap(kOzLabel, text, tw, (uint8_t)(th / 17), at, len) * 17);
        if (!used) used = (int16_t)(_wrap(kOzSmall, text, tw, (uint8_t)(th / 13), at, len) * 13);
        if (!used) used = th;
        _textBox(text, tx, y + (h - used) / 2, tw, th, resolved && !right ? kMuted : kText, false,
                 kFonts, kLineH, 2);
    }

    void _drawQuiz(const HubView& v) {
        char buf[48];
        const QuizQuestion* q = v.quizQ;
        const int16_t by = kTabY - 56;
        const bool asking = v.quizAsking && q;
        // Row 1: the question's number, the level switch.
        if (asking)
            snprintf(buf, sizeof(buf), "FRAGE %u", v.quizNo);
        else
            snprintf(buf, sizeof(buf), "QUIZ");
        _label(kPad, kBodyY + 24, buf);
        _levelSwitch(v, W - kPad - 192, kBodyY + 6, 192, 26, kOzSmall);
        const char* catName = "Alle Kategorien";
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) catName = v.quizCats[i].name;

        if (!asking) {
            _textL(kOzTitle, kPad, kBodyY + 82, catName, kText);
            if (v.quizEmpty) {
                _textL(kOzBody, kPad, kBodyY + 112, "Alle Fragen dieser Auswahl sind gespielt.",
                       kText2);
                if (v.quizLevel == 0)
                    _textL(kOzSmall, kPad, kBodyY + 134, "Im Kindermodus zählen nur Kinderfragen.",
                           kMuted);
                _confirmButton(kPad + 96, by, W - 2 * kPad - 96, 48, "Von vorn", Btn::Primary,
                               _cmd(HubCmd::Kind::QuizReset, v.quizCat));
            } else {
                snprintf(buf, sizeof(buf), "%u", v.present);
                int16_t nx = kPad + _textL(kOzHuge, kPad - 2, kBodyY + 196, buf, kText) + 6;
                _textL(kOzHead, nx, kBodyY + 160, v.login ? "angemeldet" : "dabei", kText);
                if (v.login)
                    _textL(kOzSmall, nx, kBodyY + 184, "Pfeiltaste drücken, dann dabei", kMuted);
                _cmdButton(kPad + 96, by, W - 2 * kPad - 96, 48,
                           v.quizNo ? "Nächste Frage" : "Erste Frage", Btn::Primary,
                           _cmd(HubCmd::Kind::QuizNext));
            }
            _cmdButton(kPad, by, 88, 48, "Stopp", Btn::Secondary, _cmd(HubCmd::Kind::QuizStop));
            return;
        }

        const bool closed = v.phase == game::Phase::Closed;
        const bool resolved = closed && v.correct >= 1 && v.correct <= 4;
        _textL(kOzSmall, kPad, kBodyY + 48, q->category, kMuted);
        // The question; once resolved, the catalog's solution under it.
        int16_t qy = kBodyY + 56, qh = 80;
        if (resolved && q->solution[0]) {
            static const AaFont* const kSol[2] = {&kOzBody, &kOzSmall};
            static const int16_t kSolH[2] = {20, 16};
            int16_t sh = _textBox(q->solution, kPad, qy + qh - 36, W - 2 * kPad, 40, kRightHi,
                                  false, kSol, kSolH, 2);
            qh -= sh ? sh + 4 : 0;
        }
        static const AaFont* const kQ[3] = {&kOzHead, &kOzBodyBold, &kOzSmall};
        static const int16_t kQH[3] = {25, 20, 16};
        _textBox(q->question, kPad, qy, W - 2 * kPad, qh, kText, false, kQ, kQH, 3);

        // The cross: each answer at its key (the console's answerSlots).
        const int16_t top = kBodyY + 142, rowH = 46, gap = 3;
        uint8_t slotOf[5] = {};
        for (uint8_t k = 1; k <= q->count; k++) slotOf[quizSlot(q->count, k)] = k;
        for (uint8_t slot = 1; slot <= 4; slot++) {
            uint8_t k = slotOf[slot];
            if (!k) continue;
            int16_t x, y, w;
            bool wide = q->count == 2;
            switch (slot) {
                case 1:
                    x = wide ? kPad : 48, w = wide ? W - 2 * kPad : W - 96, y = top;
                    break;
                case 3:
                    x = wide ? kPad : 48, w = wide ? W - 2 * kPad : W - 96;
                    y = top + 2 * (rowH + gap);
                    break;
                case 2:
                    x = W / 2 + 17, w = W / 2 - 17 - kPad, y = top + rowH + gap;
                    break;
                default:
                    x = kPad, w = W / 2 - 17 - kPad, y = top + rowH + gap;
                    break;
            }
            _answerBox(x, y, w, rowH, slot, q->answers[k - 1], closed,
                       resolved && v.correct == slot, resolved, v.counts[slot]);
        }
        // Middle: answers so far.
        snprintf(buf, sizeof(buf), "%u/%u", v.answered, v.present);
        _textC(kOzLabel, W / 2, top + rowH + gap + rowH / 2 + 6, buf, kText2);

        if (!closed) {
            _cmdButton(kPad, by, 88, 48, "Stopp", Btn::Secondary, _cmd(HubCmd::Kind::QuizStop));
            _cmdButton(kPad + 96, by, W - 2 * kPad - 96, 48, "Auflösen", Btn::Primary,
                       _cmd(HubCmd::Kind::RoundClose));
        } else {
            // Another kind of round in between: the picker; starting one
            // there ends the quiz mode.
            _button(kPad, by, 132, 48, "Andere Runde", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::RoundPick);
            _cmdButton(kPad + 140, by, W - 2 * kPad - 140, 48, "Nächste Frage", Btn::Primary,
                       _cmd(HubCmd::Kind::QuizNext));
        }
    }

    // Quizmodus: level, then a category; it starts at once.
    void _drawQuizPick(const HubView& v) {
        char buf[64];
        _title("Quizmodus", true);
        _levelSwitch(v, kPad, kBodyY + 52, W - 2 * kPad, 34, kOzLabel);
        const int16_t listY = kBodyY + 116;
        switch (v.quizState) {
            case 0:
                _textL(kOzBody, kPad, kBodyY + 116, "Keine SD-Karte im Hub.", kText2);
                _textL(kOzSmall, kPad, kBodyY + 138, "Karte mit dem Ordner fragen einstecken,",
                       kMuted);
                _textL(kOzSmall, kPad, kBodyY + 156, "dann den Hub neu starten.", kMuted);
                return;
            case 1:
                snprintf(buf, sizeof(buf), "Fragen werden gelesen (%u von %u)", v.quizFilesDone,
                         v.quizFiles);
                _textL(kOzBody, kPad, kBodyY + 116, buf, kText2);
                return;
            case 3:
                _textL(kOzBody, kPad, kBodyY + 116, "Keine Fragen auf der Karte.", kText2);
                _textL(kOzSmall, kPad, kBodyY + 138, "Den Ordner fragen der Konsole auf die",
                       kMuted);
                _textL(kOzSmall, kPad, kBodyY + 156, "Karte kopieren, dann den Hub neu starten.",
                       kMuted);
                return;
            default:
                break;
        }
        bool kinderEmpty = false;
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizLevel == 0 && v.quizCats[i].total == 0) kinderEmpty = true;
        _textL(kOzSmall, kPad, kBodyY + 106,
               kinderEmpty ? "Grau: in der Kategorie gibt es keine Kinderfragen."
                           : "Antippen startet das Quiz. Zahl = neue Fragen",
               kMuted);
        // Two columns of cells; "Alle Kategorien" first.
        const int16_t cellH = 32, colW = (W - 2 * kPad - 8) / 2;
        const uint8_t perPage = 10;
        uint8_t count = (uint8_t)(v.quizCatCount + 1);
        uint8_t pages = (uint8_t)((count + perPage - 1) / perPage);
        if (_quizPage >= pages) _quizPage = 0;
        for (uint8_t k = 0; k < perPage; k++) {
            uint8_t at = (uint8_t)(_quizPage * perPage + k);
            if (at >= count) break;
            const HubView::QuizCat& c = at == 0 ? v.quizAll : v.quizCats[at - 1];
            int16_t x = kPad + (k % 2) * (colW + 8), y = listY + (k / 2) * (cellH + 4);
            bool none = c.total == 0, done = !none && c.open == 0;
            bool down = !none && _pressed(x, y, colW, cellH);
            _fill(x, y, colW, cellH, down ? kLine2 : none ? kBg : kPanel);
            _rect(x, y, colW, cellH, none ? kLine : kLine2);
            snprintf(buf, sizeof(buf), "%u", c.open);
            int16_t nw = _w(kOzLabel, buf);
            _textL(kOzLabel, x + colW - 8 - nw, y + 21, buf, none || done ? kGrey : kText2);
            // The name, cut to the cell.
            char name[40];
            strlcpy(name, c.name, sizeof(name));
            while (name[0] && _w(kOzLabel, name) > colW - 24 - nw) {
                size_t l = strlen(name);
                do l--;
                while (l > 0 && ((uint8_t)name[l] & 0xC0) == 0x80);
                name[l] = 0;
            }
            _textL(kOzLabel, x + 8, y + 21, name, none ? kGrey : done ? kMuted : kText);
            if (none) continue;
            Hit* t = _hit(x, y, colW, cellH, done ? Act::Confirm : Act::Cmd);
            if (t) t->cmd = _cmd(done ? HubCmd::Kind::QuizReset : HubCmd::Kind::QuizStart, c.id);
        }
        int16_t py = kTabY - 44;
        if (pages > 1) {
            snprintf(buf, sizeof(buf), "Seite %u von %u", _quizPage + 1, pages);
            _textL(kOzSmall, kPad, py + 25, buf, kMuted);
            _arrowButton(W - kPad - 132, py, 62, 36, 0, _quizPage > 0, (uint8_t)(_quizPage - 1),
                         Act::QuizPage);
            _arrowButton(W - kPad - 62, py, 62, 36, 2, _quizPage + 1 < pages,
                         (uint8_t)(_quizPage + 1), Act::QuizPage);
        }
    }

    void _drawScale(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        char buf[24];
        uint8_t lo = v.min ? v.min : 1, hi = v.max > lo ? v.max : lo;
        if (hi > HubView::kMaxValue) hi = HubView::kMaxValue;
        uint8_t steps = (uint8_t)(hi - lo + 1);
        if (v.valueCount) {
            uint32_t tenth = (v.valueSum * 10 + v.valueCount / 2) / v.valueCount;
            snprintf(buf, sizeof(buf), "Ø %lu,%lu", (unsigned long)(tenth / 10),
                     (unsigned long)(tenth % 10));
        } else {
            snprintf(buf, sizeof(buf), "Ø –");
        }
        _textR(kOzHead, x + w, y + 20, buf, kText);
        int16_t gy = y + 30, gh = h - 30 - 18;
        uint16_t most = 1;
        for (uint8_t s = lo; s <= hi; s++)
            if (v.counts[s] > most) most = v.counts[s];
        int16_t bw = w / steps;
        _hline(x, gy + gh, w, kLine2);
        for (uint8_t s = lo; s <= hi; s++) {
            uint16_t col = kText2;
            if (v.rainbow && s >= 1 && s <= game::kRainbowSteps) {
                game::Rgb c = game::kRainbow[s - 1];
                col = rgb565(c.r, c.g, c.b);
            }
            int16_t bh = (int16_t)((int32_t)(gh - 16) * v.counts[s] / most);
            int16_t bx = x + (s - lo) * bw;
            _fill(bx + 2, gy + gh - bh, bw - 4, bh, col);
            if (steps <= 12 && v.counts[s]) {
                snprintf(buf, sizeof(buf), "%u", v.counts[s]);
                _textC(kOzLabel, bx + bw / 2, gy + gh - bh - 4, buf, kText);
            }
            if (steps <= 12 || s == lo || s == hi) {
                snprintf(buf, sizeof(buf), "%u", s);
                _textC(kOzSmall, bx + bw / 2, gy + gh + 15, buf, kMuted);
            }
        }
    }

    // ── Round picker ─────────────────────────────────────────────────────────
    void _drawRoundPick(const HubView& v) {
        static const char* kNames[kHubPresetCount] = {"Ja / Nein", "3 Antworten", "4 Antworten",
                                                      "Schnellrunde", "Skala 1–10"};
        static const char* kTimeNames[4] = {"ohne", "15 s", "30 s", "60 s"};
        char buf[24];
        snprintf(buf, sizeof(buf), "Runde %u", v.roundNo + 1);
        _title(buf, true);
        _label(kPad, kBodyY + 56, "ART");
        const int16_t half = (W - 2 * kPad - 8) / 2, cellH = 38, rowStep = 44, top = kBodyY + 62;
        for (uint8_t i = 0; i < kHubPresetCount; i++) {
            int16_t x = kPad + (i % 2) * (half + 8), y = top + (i / 2) * rowStep;
            bool sel = _pickPreset == i;
            _button(x, y, half, cellH, kNames[i], Btn::Secondary, Act::PickType, i);
            if (sel) {
                _rect(x, y, half, cellH, kAmber);
                _rect(x + 1, y + 1, half - 2, cellH - 2, kAmber);
            }
        }
        {
            // Sixth cell: anonymous round (choice and scale only).
            int16_t x = kPad + half + 8, y = top + 2 * rowStep;
            bool ok = _anonOk();
            _button(x, y, half, cellH, "Anonym", ok ? Btn::Secondary : Btn::Off, Act::PickAnon);
            int16_t bx = x + 14, by = y + (cellH - 16) / 2;
            _rect(bx, by, 16, 16, ok ? kText2 : kGrey);
            if (ok && _pickAnon) {
                _fill(bx + 2, by + 2, 12, 12, kAmber);
                _rect(x, y, half, cellH, kAmber);
                _rect(x + 1, y + 1, half - 2, cellH - 2, kAmber);
            }
        }
        if (!v.console) {
            // A question from the catalog: the quiz mode's own picker.
            int16_t y = top + 3 * rowStep;
            _button(kPad, y, W - 2 * kPad, cellH, "Frage aus dem Katalog", Btn::Secondary,
                    Act::Sheet, (uint8_t)Sheet::Quiz);
            _tri(W - kPad - 18, y + cellH / 2, 1, 10, kText2);
        }
        _label(kPad, kBodyY + 248, "ZEIT");
        int16_t q = (W - 2 * kPad - 3 * 6) / 4;
        for (uint8_t i = 0; i < 4; i++) {
            int16_t x = kPad + i * (q + 6), y = kBodyY + 254;
            _button(x, y, q, 34, kTimeNames[i], Btn::Secondary, Act::PickTime, i);
            if (_pickTime == i) {
                _rect(x, y, q, 34, kAmber);
                _rect(x + 1, y + 1, q - 2, 32, kAmber);
            }
        }
        _button(kPad, kTabY - 52, W - 2 * kPad, 44, "Starten", Btn::Primary, Act::PickStart);
    }

    bool _anonOk() const { return _pickPreset != (uint8_t)HubPreset::Race; }

    // ── Devices ──────────────────────────────────────────────────────────────
    static constexpr int16_t kRowH = 46;

    // One list row; returns nothing. Tapping does `act` with the index.
    void _devRow(const HubView& v, uint8_t i, int16_t y, Act act, bool selected) {
        const HubDev& d = v.dev[i];
        char buf[40];
        if (selected) {
            _fill(0, y, W, kRowH - 1, kPanel);
            _fill(0, y, 3, kRowH - 1, kAmber);
        }
        _badge(kPad + 17, y + kRowH / 2, 15, d);
        _shortName(d, buf, sizeof(buf));
        bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
        _textL(kOzBodyBold, kPad + 44, y + 20, buf, reach ? kText : kMuted);
        // State line.
        size_t len = snprintf(buf, sizeof(buf), "%s", _stateText(d));
        if (d.teacher && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, " · Lehrer");
        if (d.dark && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, " · Licht aus");
        if (d.lage && reach && len < sizeof(buf))
            snprintf(buf + len, sizeof(buf) - len, " · %s", _lageText(d.lage));
        _textL(kOzSmall, kPad + 44, y + 37, buf, kMuted);
        // Battery and signal at the right.
        int16_t rx = W - kPad - 12;
        _signal(rx - 22, y + 10, d.rssi, reach);
        _battery(rx - 22, y + 29, d);
        if (d.battery != game::kNoBattery) {
            snprintf(buf, sizeof(buf), d.usb ? "USB" : "%u %%", d.battery);
            _textR(kOzSmall, rx - 30, y + 39, buf, _low(d) ? kAmber : kMuted);
        }
        _tri(W - kPad - 3, y + kRowH / 2, 1, 8, kMuted);
        _hline(kPad, y + kRowH - 1, W - 2 * kPad, kLine);
        _hit(0, y, W, kRowH, act, i);
    }

    // Paged list of all devices from y; returns the y after it.
    int16_t _devList(const HubView& v, int16_t y, int16_t bottom, Act act) {
        uint8_t idx[HubView::kMaxDevs];
        uint8_t count = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].state != HubDev::State::Gone) idx[count++] = i;
        int16_t per = (bottom - y - 44) / kRowH;
        if (count <= (bottom - y) / kRowH) per = (bottom - y) / kRowH;
        if (per < 1) per = 1;
        uint16_t pages = count ? (uint16_t)((count + per - 1) / per) : 1;
        if (_devPage >= pages) _devPage = 0;
        if (!count) {
            _textC(kOzBody, W / 2, y + 60, "Kein Gerät in Reichweite", kMuted);
            return y;
        }
        for (int16_t k = 0; k < per; k++) {
            uint16_t at = (uint16_t)(_devPage * per + k);
            if (at >= count) break;
            bool sel =
                act == Act::TeacherPick && _selValid && memcmp(v.dev[idx[at]].mac, _selMac, 6) == 0;
            _devRow(v, idx[at], y + k * kRowH, act, sel);
        }
        if (pages > 1) {
            char buf[16];
            int16_t py = bottom - 40;
            snprintf(buf, sizeof(buf), "Seite %u von %u", _devPage + 1, pages);
            _textL(kOzSmall, kPad, py + 25, buf, kMuted);
            _arrowButton(W - kPad - 132, py, 62, 36, 0, _devPage > 0, (uint8_t)(_devPage - 1));
            _arrowButton(W - kPad - 62, py, 62, 36, 2, _devPage + 1 < pages,
                         (uint8_t)(_devPage + 1));
        }
        return y + per * kRowH;
    }

    void _arrowButton(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t dir, bool on,
                      uint8_t page, Act act = Act::DevPage) {
        bool down = on && _pressed(x, y, w, h);
        _fill(x, y, w, h, down ? kLine2 : on ? kPanel : kBg);
        _rect(x, y, w, h, on ? kLine2 : kLine);
        _tri(x + w / 2, y + h / 2, dir, 12, on ? kText : kGrey);
        if (on) _hit(x, y, w, h, act, page);
    }

    void _drawDevices(const HubView& v) {
        char buf[48];
        _textL(kOzTitle, kPad, kBodyY + 36, "Geräte", kText);
        _button(W - kPad - 118, kBodyY + 12, 118, 32, "+ LEHRER", Btn::Secondary, Act::Sheet,
                (uint8_t)Sheet::TeacherAdd);
        uint16_t in = 0, near = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            if (v.dev[i].inSession)
                in++;
            else if (v.dev[i].state != HubDev::State::Gone)
                near++;
        }
        if (v.session)
            snprintf(buf, sizeof(buf), "%u in der Sitzung · %u weitere", in, near);
        else
            snprintf(buf, sizeof(buf), "%u in Reichweite", near);
        _textL(kOzSmall, kPad, kBodyY + 58, buf, kMuted);
        _devList(v, kBodyY + 66, kTabY - 4, Act::Dev);
    }

    // ── Device card ──────────────────────────────────────────────────────────
    void _drawCard(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) {
            _sheet = Sheet::None;
            return _drawDevices(v);
        }
        char buf[64], who[28];
        int16_t x = _back();
        _shortName(*d, who, sizeof(who));
        _badge(x + 16, kBodyY + 26, 15, *d);
        _textL(kOzTitle, x + 40, kBodyY + 37, who, kText);
        // Facts.
        size_t len = snprintf(buf, sizeof(buf), "%s", _stateText(*d));
        if (d->teacher) len += snprintf(buf + len, sizeof(buf) - len, " · Lehrer");
        if (d->anonymous && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, " · anonym");
        _textL(kOzSmall, kPad, kBodyY + 64, buf, kText2);
        len = 0;
        if (d->battery != game::kNoBattery)
            len += snprintf(buf, sizeof(buf), "Akku %u %%%s", d->battery, d->usb ? " (USB)" : "");
        else
            len += snprintf(buf, sizeof(buf), "Akku –");
        len += snprintf(buf + len, sizeof(buf) - len, " · %d dBm", d->rssi);
        if (d->lage && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, " · %s", _lageText(d->lage));
        if (d->fw && len < sizeof(buf))
            snprintf(buf + len, sizeof(buf) - len, " · fw %08lx", (unsigned long)d->fw);
        _textL(kOzSmall, kPad, kBodyY + 82, buf, kMuted);

        // Actions, two columns.
        const int16_t gx = kPad, gw = (W - 2 * kPad - 8) / 2, bh = 42, step = 50;
        int16_t y = kBodyY + 96;
        bool parked = d->state == HubDev::State::Parked;
        bool reach = !parked && d->state != HubDev::State::Gone && d->state != HubDev::State::Away;
        auto devCmd = [&](HubDevOp op, uint16_t b) {
            return _cmd(HubCmd::Kind::Device, (uint8_t)op, b, d->mac);
        };
        auto put = [&](uint8_t col, const char* label, Btn style, const HubCmd& c, bool confirm) {
            int16_t bx = gx + col * (gw + 8);
            if (style == Btn::Off)
                _button(bx, y, gw, bh, label, Btn::Off, Act::Cmd);
            else if (confirm)
                _confirmButton(bx, y, gw, bh, label, style, c);
            else
                _cmdButton(bx, y, gw, bh, label, style, c);
        };
        Btn on = reach ? Btn::Secondary : Btn::Off;
        put(0, "Zeigen", on, devCmd(HubDevOp::Identify, kIdentifyS), false);
        put(1, d->dark ? "Licht an" : "Licht aus", on, devCmd(HubDevOp::Light, d->dark ? 1 : 0),
            false);
        y += step;
        put(0, d->teacher ? "Als Spieler" : "Als Lehrer", on,
            devCmd(HubDevOp::Role, d->teacher ? 0 : 1), false);
        put(1, d->anonymous ? "Ist anonym" : "Anonym", d->anonymous ? Btn::Off : on,
            devCmd(HubDevOp::Anonymous, 1), true);
        y += step;
        snprintf(buf, sizeof(buf), "Lage: %s", d->lageSet ? _lageText(d->lageSet) : "Runde");
        if (reach)
            _button(gx, y, gw, bh, buf, Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Lage);
        else
            _button(gx, y, gw, bh, buf, Btn::Off, Act::Cmd);
        if (!v.session)
            put(1, "In Sitzung", Btn::Off, HubCmd{}, false);
        else if (d->inSession)
            put(1, "Rausnehmen", Btn::Secondary, _cmd(HubCmd::Kind::Remove, 0, 0, d->mac), true);
        else
            put(1, "Reinholen", on, _cmd(HubCmd::Kind::Add, 0, 0, d->mac), false);
        y += step;
        if (parked)
            put(0, "Zurückholen", Btn::Primary, devCmd(HubDevOp::Park, 0), false);
        else
            put(0, "Parken", on, devCmd(HubDevOp::Park, 1), true);
        put(1, "Neu starten", reach || parked ? Btn::Secondary : Btn::Off,
            devCmd(HubDevOp::Reboot, 0), true);
        y += step;
        put(0, "Ausschalten", reach || parked ? Btn::Secondary : Btn::Off, devCmd(HubDevOp::Off, 0),
            true);
        int16_t bx = gx + gw + 8;
        _button(bx, y, gw, bh, "Details", Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Details);
    }

    void _drawLage(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        static const char* kNames[5] = {"Wie die Runde", "Hochkant", "Quer", "Quer links",
                                        "Liegend"};
        char who[28];
        int16_t x = _back();
        _who(*d, who, sizeof(who));
        _textL(kOzHead, x, kBodyY + 34, "Lage festlegen", kText);
        _textL(kOzSmall, kPad, kBodyY + 64, who, kMuted);
        for (uint8_t i = 0; i < 5; i++) {
            int16_t y = kBodyY + 74 + i * 46;
            bool sel = d->lageSet == i;
            _button(kPad, y, W - 2 * kPad, 40, kNames[i], Btn::Secondary, Act::LagePick, i);
            if (sel) {
                _rect(kPad, y, W - 2 * kPad, 40, kAmber);
                _rect(kPad + 1, y + 1, W - 2 * kPad - 2, 38, kAmber);
            }
        }
        _textL(kOzSmall, kPad, kTabY - 14, "Gilt bis zum Ende der Sitzung.", kMuted);
    }

    void _drawDetails(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        char buf[40], who[28];
        int16_t x = _back();
        _who(*d, who, sizeof(who));
        _textL(kOzHead, x, kBodyY + 34, "Details", kText);
        _textL(kOzSmall, kPad, kBodyY + 64, who, kMuted);
        int16_t y = kBodyY + 78;
        auto row = [&](const char* k, const char* val) {
            _textL(kOzSmall, kPad, y + 17, k, kMuted);
            _textL(kOzBody, kPad + 118, y + 17, val, kText);
            _hline(kPad, y + 25, W - 2 * kPad, kLine);
            y += 26;
        };
        snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", d->mac[0], d->mac[1], d->mac[2],
                 d->mac[3], d->mac[4], d->mac[5]);
        row("MAC", buf);
        snprintf(buf, sizeof(buf), "%08lx", (unsigned long)d->fw);
        row("Firmware", d->fw ? buf : "–");
        if (d->detailsKnown) {
            uint32_t s = d->uptimeS;
            snprintf(buf, sizeof(buf), "%lu h %02lu min", (unsigned long)(s / 3600),
                     (unsigned long)(s / 60 % 60));
            row("Laufzeit", buf);
            row("Letzter Neustart", _resetText(d->resetReason));
            snprintf(buf, sizeof(buf), "%u KB", d->heapKb);
            row("Speicher frei", buf);
            snprintf(buf, sizeof(buf), "%u", d->channel);
            row("Kanal", buf);
            if (d->hops == 0xFF)
                snprintf(buf, sizeof(buf), "ohne Mesh");
            else
                snprintf(buf, sizeof(buf), "Stufe %u · %+d dBm", d->hops, d->txDbm);
            row("Mesh", buf);
            snprintf(buf, sizeof(buf), d->errors ? "0x%04x" : "keine", d->errors);
            row("Fehler", buf);
        } else {
            row("Laufzeit", "wird abgefragt …");
        }
        snprintf(buf, sizeof(buf), "%d dBm", d->rssi);
        row("Signal am Hub", buf);
        _cmdButton(W - kPad - 110, kBodyY + 12, 110, 32, "ABFRAGEN", Btn::Secondary,
                   _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Info, 0, d->mac));
    }

    static const char* _resetText(uint8_t r) {
        switch (r) {
            case 1:
                return "Einschalten";
            case 3:
                return "Software";
            case 4:
                return "Absturz";
            case 5:
            case 6:
            case 7:
                return "Watchdog";
            case 8:
                return "Tiefschlaf";
            case 9:
                return "Spannung";
            default:
                return "–";
        }
    }

    void _drawConfirm() {
        int16_t y = _wrap(kOzTitle, kPad, kBodyY + 60, W - 2 * kPad, 34, _confirmTitle, kText);
        _wrap(kOzBody, kPad, y + 4, W - 2 * kPad, 22, _confirmText, kText2);
        int16_t half = (W - 2 * kPad - 8) / 2;
        _button(kPad, kTabY - 72, half, 56, "Abbrechen", Btn::Secondary, Act::Close);
        Hit* h =
            _button(kPad + half + 8, kTabY - 72, half, 56, _confirmKey, Btn::Primary, Act::Cmd);
        if (h) h->cmd = _confirmCmd;
    }

    // ── Teacher ──────────────────────────────────────────────────────────────
    void _drawTeacherAdd(const HubView& v) {
        _title("Lehrer hinzufügen", true);
        uint8_t count;
        const HubDev* t = _firstTeacher(v, count);
        char buf[48], who[28];
        if (t) {
            _who(*t, who, sizeof(who));
            snprintf(buf, sizeof(buf), count > 1 ? "Jetzt: %s und %u weitere" : "Jetzt: %s", who,
                     count - 1);
        } else {
            snprintf(buf, sizeof(buf), "Noch kein Lehrer-Gerät");
        }
        _textL(kOzSmall, kPad, kBodyY + 60, buf, kMuted);
        static const char* kTitles[3] = {"Aus der Liste", "Zufälliges Gerät", "Buzzer anlehrern"};
        static const char* kTexts[3] = {"Antippen, es blinkt, dann bestätigen",
                                        "Der Hub wählt eins, es leuchtet",
                                        "Mitte und eine kurze Folge drücken"};
        static const Sheet kSheets[3] = {Sheet::TeacherList, Sheet::TeacherRandom, Sheet::Pair};
        for (uint8_t i = 0; i < 3; i++) {
            int16_t y = kBodyY + 76 + i * 86;
            bool down = _pressed(kPad, y, W - 2 * kPad, 76);
            _fill(kPad, y, W - 2 * kPad, 76, down ? kLine2 : kPanel);
            _rect(kPad, y, W - 2 * kPad, 76, kLine2);
            char pos[4];
            snprintf(pos, sizeof(pos), "%u", i + 1);
            _ring(kPad + 24, y + 38, 13, 12, kText2);
            _textC(kOzLabel, kPad + 24, y + 44, pos, kText);
            _textL(kOzHead, kPad + 48, y + 34, kTitles[i], kText);
            _textL(kOzSmall, kPad + 48, y + 56, kTexts[i], kMuted);
            _tri(W - kPad - 16, y + 38, 1, 10, kAmber);
            _hit(kPad, y, W - 2 * kPad, 76, Act::Sheet, (uint8_t)kSheets[i]);
        }
    }

    void _drawTeacherList(const HubView& v) {
        _title("Aus der Liste", true);
        _textL(kOzSmall, kPad, kBodyY + 60, "Antippen lässt das Gerät blinken.", kMuted);
        _devList(v, kBodyY + 68, kTabY - 64, Act::TeacherPick);
        const HubDev* d = _sel(v);
        if (d) {
            char buf[40], who[28];
            _who(*d, who, sizeof(who));
            snprintf(buf, sizeof(buf), "%s als Lehrer", who);
            _button(kPad, kTabY - 56, W - 2 * kPad, 48, buf, Btn::Primary, Act::TeacherSet);
        } else {
            _button(kPad, kTabY - 56, W - 2 * kPad, 48, "Als Lehrer", Btn::Off, Act::TeacherSet);
        }
    }

    void _drawTeacherRandom(const HubView& v) {
        _title("Zufälliges Gerät", true);
        const HubDev* d = _sel(v);
        if (!d) {
            _textC(kOzBody, W / 2, kBodyY + 160, "Kein Spieler-Gerät erreichbar", kMuted);
            return;
        }
        char buf[40];
        int16_t cy = kBodyY + 140;
        _ring(W / 2, cy, 48, 46, kAmber);
        _ring(W / 2, cy, 54, 53, kAmber);
        snprintf(buf, sizeof(buf), "%u", d->n);
        _textC(kOzNum, W / 2, cy + 16, d->n ? buf : "–", kText);
        _shortName(*d, buf, sizeof(buf));
        _textC(kOzTitle, W / 2, cy + 94, buf, kText);
        _textC(kOzBody, W / 2, cy + 120, "blinkt jetzt", kMuted);
        int16_t half = (W - 2 * kPad - 8) / 2;
        _button(kPad, kTabY - 56, half, 48, "Anderes", Btn::Secondary, Act::RandomAgain);
        _button(kPad + half + 8, kTabY - 56, half, 48, "Als Lehrer", Btn::Primary, Act::TeacherSet);
    }

    // A key symbol for the pairing sequence: Mitte (X) or an arrow.
    void _seqKey(int16_t x, int16_t y, int16_t s, uint8_t key,
                 uint8_t look /*0 todo 1 next 2 done*/) {
        uint16_t fill = look == 2 ? kText2 : kPanel;
        _fill(x, y, s, s, fill);
        if (look == 1) {
            _rect(x - 1, y - 1, s + 2, s + 2, kAmber);
            _rect(x - 2, y - 2, s + 4, s + 4, kAmber);
        } else {
            _rect(x, y, s, s, look == 2 ? kText2 : kLine2);
        }
        uint16_t ink = look == 2 ? kInk : kText;
        int16_t cx = x + s / 2, cy = y + s / 2;
        switch ((game::Key)key) {
            case game::Key::Up:
                _tri(cx, cy, 0, s * 0.42f, ink);
                break;
            case game::Key::Right:
                _tri(cx, cy, 1, s * 0.42f, ink);
                break;
            case game::Key::Down:
                _tri(cx, cy, 2, s * 0.42f, ink);
                break;
            case game::Key::Left:
                _tri(cx, cy, 3, s * 0.42f, ink);
                break;
            default:
                _mitte(cx, cy, s * 0.55f, ink);
                break;
        }
    }

    void _drawPair(const HubView& v) {
        char buf[48], who[28];
        _title("Buzzer anlehrern", true);
        int16_t tx = kPad + _textL(kOzBody, kPad, kBodyY + 66, "Am Buzzer ", kText2);
        tx += _mitteText(kOzBody, tx, kBodyY + 66, kText2);
        _textL(kOzBody, tx, kBodyY + 66, " drücken,", kText2);
        _textL(kOzBody, kPad, kBodyY + 86, "dann diese Folge der Reihe nach:", kText2);
        if (!v.pairing || !v.pairLen) {
            _textC(kOzBody, W / 2, kBodyY + 160, "Folge wird erstellt …", kMuted);
            return;
        }
        const int16_t s = 40, gap = 8;
        int16_t total = v.pairLen * s + (v.pairLen - 1) * gap;
        int16_t x0 = (W - total) / 2, y = kBodyY + 104;
        for (uint8_t i = 0; i < v.pairLen; i++) {
            uint8_t look = v.pairDone || i < v.pairBest ? 2 : i == v.pairBest ? 1 : 0;
            _seqKey(x0 + i * (s + gap), y, s, v.pairSeq[i], look);
        }
        const HubDev* d =
            v.pairBestDev >= 0 && v.pairBestDev < v.devCount ? &v.dev[v.pairBestDev] : nullptr;
        int16_t sy = y + s + 46;
        if (v.pairDone && d) {
            _who(*d, who, sizeof(who));
            _disc(kPad + 14, sy - 6, 14, kRight);
            _check(kPad + 14, sy - 6, 16, kText);
            snprintf(buf, sizeof(buf), "%s ist Lehrer", who);
            _textL(kOzHead, kPad + 38, sy + 2, buf, kText);
            _cmdButton(kPad, kTabY - 56, W - 2 * kPad, 48, "Fertig", Btn::Primary,
                       _cmd(HubCmd::Kind::PairStop));
            return;
        }
        if (d && v.pairBest > 0) {
            _who(*d, who, sizeof(who));
            snprintf(buf, sizeof(buf), "%s: %u von %u", who, v.pairBest, v.pairLen);
            _textL(kOzHead, kPad, sy, buf, kText);
        } else {
            int16_t wx = kPad + _textL(kOzHead, kPad, sy, "Warte auf ", kMuted);
            wx += _mitteText(kOzHead, wx, sy, kMuted);
            _textL(kOzHead, wx, sy, " …", kMuted);
        }
        _textL(kOzSmall, kPad, sy + 26, "Die Säule am Buzzer zeigt jeden Schritt.", kMuted);
        _textL(kOzSmall, kPad, sy + 44, "Eine falsche Taste fängt von vorn an.", kMuted);
        int16_t half = (W - 2 * kPad - 8) / 2;
        _cmdButton(kPad, kTabY - 56, half, 48, "Abbrechen", Btn::Secondary,
                   _cmd(HubCmd::Kind::PairStop));
        _cmdButton(kPad + half + 8, kTabY - 56, half, 48, "Neue Folge", Btn::Secondary,
                   _cmd(HubCmd::Kind::PairStart));
    }

    // ── Radio ────────────────────────────────────────────────────────────────
    static uint16_t _hop565(uint8_t hops) {
        if (hops == 0) return kText;
        game::Rgb c = meshnet::hopColor(hops);
        return rgb565(c.r, c.g, c.b);
    }

    uint16_t _numberOf(const uint8_t* mac) const {
        for (uint8_t i = 0; i < meshnet::kMaxNodes; i++) {
            const meshnet::Router::Node& n = _mesh->nodes()[i];
            if (n.used && memcmp(n.mac, mac, 6) == 0) return n.number;
        }
        return 0;
    }

    void _drawRadio(const HubView& v) {
        char buf[48];
        _textL(kOzTitle, kPad, kBodyY + 36, "Funk", kText);
        if (!_mesh) return;
        if (v.session)
            snprintf(buf, sizeof(buf), "Kanal %u%s · Hub %+d dBm", v.channel,
                     v.offChannel ? " (Wechsel)" : "", _mesh->txDbm());
        else
            snprintf(buf, sizeof(buf), "Hub %+d dBm", _mesh->txDbm());
        _textR(kOzSmall, W - kPad, kBodyY + 34, buf, kMuted);

        // Mesh analysis: tree, slow motion, stop.
        _label(kPad, kBodyY + 64, "MESH-ANALYSE");
        meshnet::TestMode mode = _mesh->testActive() ? _mesh->testMode() : meshnet::TestMode::Off;
        if (_mesh->testActive()) {
            char left[12];
            _mmss(left, sizeof(left), _mesh->testLeftMs(_now));
            snprintf(buf, sizeof(buf), "noch %s", left);
            _textR(kOzSmall, W - kPad, kBodyY + 64, buf, kAmber);
        }
        int16_t third = (W - 2 * kPad - 16) / 3, by = kBodyY + 72;
        static const char* kNames[3] = {"Baum", "Zeitlupe", "Stopp"};
        static const meshnet::TestMode kModes[3] = {
            meshnet::TestMode::Tree, meshnet::TestMode::Slow, meshnet::TestMode::Off};
        for (uint8_t i = 0; i < 3; i++) {
            bool active = i < 2 ? mode == kModes[i] : false;
            bool off = i == 2 && mode == meshnet::TestMode::Off;
            Hit* h = _button(kPad + i * (third + 8), by, third, 40, kNames[i],
                             active ? Btn::Primary
                             : off  ? Btn::Off
                                    : Btn::Secondary,
                             Act::Cmd);
            if (h) h->cmd = _cmd(HubCmd::Kind::Mesh, (uint8_t)kModes[i]);
        }

        int16_t y = by + 52;
        if (!_mesh->isRoot()) {
            _textL(kOzSmall, kPad, y + 14, "Kein Baum: ohne Sitzung baut ihn die Analyse.", kMuted);
            y += 22;
        }
        struct Row {
            uint16_t n;
            uint8_t hops;
            uint16_t parent;  // 0xFFFF = the hub
            int8_t rssi;
            int8_t tx;
            bool lost;
        };
        static Row rows[meshnet::kMaxNodes + HubView::kMaxDevs];
        uint16_t count = 0, inMesh = 0, lost = 0;
        uint8_t deepest = 0;
        if (_mesh->isRoot()) {
            for (uint8_t i = 0; i < meshnet::kMaxNodes; i++) {
                const meshnet::Router::Node& n = _mesh->nodes()[i];
                if (!n.used) continue;
                bool gone = _mesh->nodeLost(n, _now) || n.hops == meshnet::kNoHops;
                uint16_t parent =
                    memcmp(n.parent, _mesh->mac(), 6) == 0 ? 0xFFFF : _numberOf(n.parent);
                rows[count++] = {n.number, n.hops, parent, n.parentRssi, n.txDbm, gone};
                if (gone) {
                    lost++;
                } else {
                    inMesh++;
                    if (n.hops > deepest) deepest = n.hops;
                }
            }
        }
        for (uint8_t i = 0; i < v.devCount && count < sizeof(rows) / sizeof(rows[0]); i++) {
            const HubDev& d = v.dev[i];
            if (!d.inSession) continue;
            bool known = false;
            for (uint16_t k = 0; k < count && !known; k++) known = rows[k].n == d.n;
            if (known) continue;
            rows[count++] = {d.n, meshnet::kNoHops, 0, d.rssi, 0, true};
            lost++;
        }
        for (uint16_t i = 1; i < count; i++)
            for (uint16_t k = i; k > 0; k--) {
                const Row& a = rows[k - 1];
                const Row& b = rows[k];
                int ka = a.lost ? -1 : a.hops, kb = b.lost ? -1 : b.hops;
                if (ka < kb || (ka == kb && a.n <= b.n)) break;
                Row t = rows[k - 1];
                rows[k - 1] = rows[k];
                rows[k] = t;
            }
        snprintf(buf, sizeof(buf), "%u im Mesh", inMesh);
        int16_t x = kPad + _textL(kOzBodyBold, kPad, y + 16, buf, kText) + 14;
        if (lost) {
            snprintf(buf, sizeof(buf), "%u ohne Mesh", lost);
            x += _textL(kOzBodyBold, x, y + 16, buf, kAmber) + 14;
        }
        snprintf(buf, sizeof(buf), "tiefste Stufe %u", deepest);
        _textR(kOzSmall, W - kPad, y + 16, buf, kMuted);
        y += 26;
        const int16_t rowH = 30;
        int16_t per = (kTabY - 4 - y) / rowH;
        if (per < 1) return;
        uint16_t pages = count == 0 ? 1 : (uint16_t)((count + per - 1) / per);
        uint16_t page = _meshPage % pages;
        for (uint16_t i = page * per; i < count && i < (uint16_t)((page + 1) * per); i++) {
            const Row& r = rows[i];
            int16_t ry = y + (int16_t)(i - page * per) * rowH;
            _disc(kPad + 8, ry + 14, 6, r.lost ? kAmber : _hop565(r.hops));
            const HubDev* d = v.byNumber(r.n);
            char who[28];
            if (d)
                _who(*d, who, sizeof(who));
            else if (r.n)
                snprintf(who, sizeof(who), "Nr. %u", r.n);
            else
                snprintf(who, sizeof(who), "ohne Nr.");
            _textL(kOzBodyBold, kPad + 22, ry + 20, who, kText);
            if (r.lost)
                snprintf(buf, sizeof(buf), "ohne Mesh");
            else if (r.parent == 0xFFFF)
                snprintf(buf, sizeof(buf), "Stufe %u, direkt", r.hops);
            else if (r.parent)
                snprintf(buf, sizeof(buf), "Stufe %u über %u", r.hops, r.parent);
            else
                snprintf(buf, sizeof(buf), "Stufe %u", r.hops);
            _textL(kOzSmall, kPad + 150, ry + 19, buf, r.lost ? kAmber : kText2);
            if (!r.lost) {
                snprintf(buf, sizeof(buf), "%d", r.rssi);
                _textR(kOzSmall, W - kPad, ry + 19, buf,
                       r.rssi < HubView::kWeakRssi ? kAmber : kMuted);
            }
            _hline(kPad, ry + rowH - 1, W - 2 * kPad, kLine);
        }
        if (pages > 1) {
            snprintf(buf, sizeof(buf), "Seite %u von %u · tippen", page + 1, pages);
            _textR(kOzSmall, W - kPad, kTabY - 6, buf, kMuted);
            _hit(0, y, W, kTabY - y, Act::MeshPage);
        }
    }

    // ── Hub ──────────────────────────────────────────────────────────────────
    void _drawHub(const HubView& v) {
        _textL(kOzTitle, kPad, kBodyY + 36, "Hub", kText);
        _logo(kOzLogoSmall, kOzLogoSmallSize, W - kPad - kOzLogoSmallSize, kBodyY + 12, kText2);
        int16_t y = kBodyY + 64;
        _label(kPad, y, "ALLE GERÄTE");
        int16_t third = (W - 2 * kPad - 16) / 3, half = (W - 2 * kPad - 8) / 2;
        _cmdButton(kPad, y + 8, third, 40, "Licht aus", Btn::Secondary,
                   _cmd(HubCmd::Kind::AllLight, 0));
        _cmdButton(kPad + third + 8, y + 8, third, 40, "Licht an", Btn::Secondary,
                   _cmd(HubCmd::Kind::AllLight, 1));
        if (v.session)
            _button(kPad + 2 * (third + 8), y + 8, third, 40, "Ausschalten", Btn::Off, Act::Cmd);
        else
            _confirmButton(kPad + 2 * (third + 8), y + 8, third, 40, "Ausschalten", Btn::Secondary,
                           _cmd(HubCmd::Kind::AllOff));
        y += 64;
        // Anonymity: how anonymous players count, and asking them to play
        // with their name (each confirms on the device).
        _label(kPad, y, "ANONYM HEISST");
        _cmdButton(kPad, y + 8, half, 40, "Verborgen", v.secret ? Btn::Secondary : Btn::Primary,
                   _cmd(HubCmd::Kind::Mode, 0));
        _cmdButton(kPad + half + 8, y + 8, half, 40, "Geheim",
                   v.secret ? Btn::Primary : Btn::Secondary, _cmd(HubCmd::Kind::Mode, 1));
        _wrap(kOzSmall, kPad, y + 66, W - 2 * kPad, 17,
              v.secret ? "Geheim: nur Summen, nichts wird gespeichert."
                       : "Verborgen: Die Konsole kennt die Antworten, zeigt sie aber nicht.",
              kMuted);
        y += 96;
        if (v.session && !v.ask)
            _cmdButton(kPad, y, W - 2 * kPad, 40, "Anonyme fragen, ob sichtbar", Btn::Secondary,
                       _cmd(HubCmd::Kind::Ask));
        else if (v.session)
            _button(kPad, y, W - 2 * kPad, 40, "Frage läuft an den Geräten", Btn::Off, Act::Cmd);
        else
            _button(kPad, y, W - 2 * kPad, 40, "Anonyme fragen, ob sichtbar", Btn::Off, Act::Cmd);
        _textL(kOzSmall, kPad, y + 58, "Sichtbar erst nach Bestätigung am Gerät.", kMuted);
        _button(kPad, kTabY - 52, W - 2 * kPad, 44, "Einstellungen", Btn::Quiet, Act::Sheet,
                (uint8_t)Sheet::Settings);
        _tri(W - kPad - 18, kTabY - 30, 1, 10, kText2);
    }

    void _drawSettings(const HubView& v) {
        char buf[32];
        _title("Einstellungen", true);
        int16_t y = kBodyY + 64;
        _label(kPad, y, "DISPLAY-HELLIGKEIT");
        int16_t third = (W - 2 * kPad - 16) / 3;
        static const char* kB[3] = {"Hell", "Mittel", "Dunkel"};
        for (uint8_t i = 0; i < 3; i++)
            _button(kPad + i * (third + 8), y + 8, third, 40, kB[i],
                    i == _brightness ? Btn::Primary : Btn::Secondary, Act::Bright, i);
        y += 72;
        _label(kPad, y, "INFO");
        y += 6;
        auto row = [&](const char* k, const char* val) {
            _textL(kOzSmall, kPad, y + 18, k, kMuted);
            _textL(kOzBody, kPad + 104, y + 18, val, kText);
            _hline(kPad, y + 26, W - 2 * kPad, kLine);
            y += 27;
        };
        snprintf(buf, sizeof(buf), "%08lx", (unsigned long)v.fw);
        row("Firmware", buf);
        row("Konsole", v.console ? "verbunden" : "nicht verbunden");
        row("Strom", v.usbPower ? "USB" : "kein USB");
        if (v.session) {
            snprintf(buf, sizeof(buf), "%u", v.channel);
            row("Kanal", buf);
            snprintf(buf, sizeof(buf), "%lu / %lu", (unsigned long)v.rxFrames,
                     (unsigned long)v.txFrames);
            row("Rahmen rx/tx", buf);
        }
    }

    // ── Output ───────────────────────────────────────────────────────────────
    void _flush() {
        const uint16_t* cur = _px;
        int32_t first = -1, last = -1;
        for (uint16_t y = 0; y < HubBoard::kHeight; y++) {
            const size_t off = (size_t)y * W;
            if (memcmp(cur + off, _last + off, W * 2) != 0) {
                if (first < 0) first = y;
                last = y;
            }
        }
        if (first < 0) return;
        _board.pushRows(cur, (uint16_t)first, (uint16_t)last);
        memcpy(_last + (size_t)first * W, cur + (size_t)first * W,
               (size_t)(last - first + 1) * W * 2);
    }
};

}  // namespace display
