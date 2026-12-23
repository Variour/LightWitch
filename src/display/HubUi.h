#pragma once
#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdio.h>

#include <new>

#include "../config/HostName.h"
#include "../config/Identity.h"
#include "../fleet/FleetConfig.h"
#include "../game/GameTypes.h"
#include "../game/Lage.h"
#include "../game/LedEffects.h"
#include "../logging/Logger.h"
#include "../mesh/MeshRoute.h"
#include "../mesh/MeshTestRender.h"
#include "../sound/Loudness.h"
#include "../vibration/Patterns.h"
#include "AaFont.h"
#include "HubBattery.h"
#include "HubBoard.h"
#include "HubDate.h"
#include "HubDiag.h"
#include "HubEnd.h"
#include "HubFlow.h"
#include "HubGroups.h"
#include "HubKeys.h"
#include "HubKnown.h"
#include "HubLogBook.h"
#include "HubLogRows.h"
#include "HubLook.h"
#include "HubName.h"
#include "HubPause.h"
#include "HubPlan.h"
#include "HubResetText.h"
#include "HubRoundWords.h"
#include "HubSessionText.h"
#include "HubSettings.h"
#include "HubShares.h"
#include "HubSleep.h"
#include "HubStart.h"
#include "HubStartCard.h"
#include "HubSync.h"
#include "HubTake.h"
#include "HubTrace.h"
#include "HubView.h"
#include "HubWlanDevs.h"
#include "HubZones.h"
#include "QuizLevel.h"
#include "TraceText.h"
#include "fonts/HubFonts.h"

// The display code at -O2 (the rest of the firmware at -Os): drawing and
// blending run per pixel.
#pragma GCC push_options
#pragma GCC optimize("O2")

namespace display {
using namespace fonts;

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t hex565(uint32_t c) {
    return rgb565((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
}

// Hub display (FEATURE_DISPLAY): dark surfaces, Barlow, 2 px lines, filled
// buttons, the accent colour only for what can be pressed or is active.
// Colours, symbols and the devices' figures come from the SD card (HubLook);
// without them the hub draws its neutral look. Portrait 320 x 480:
//   header  y 0-40    session (a tap opens the session sheet), state of the round
//   strip   y 40-80   every device as a tile by number, on every page
//   body    y 80-445  the page or a sheet over it
//   tabs    y 445-480 Sitzung | Ablauf | Geräte (owner, 2026-12-15: 2/3 of 52 px)
// Live follows the session by itself; a picked page falls back to Live after
// kManualMs without input. Every touch acts on the press and redraws at once.
// What the touch screen asks for leaves through popCmd() (HubCmd); main.cpp
// hands it to the hub's game controller or the fleet.
//
// Two tasks of its own keep the screen apart from the main loop: the input
// task reads touch and BOOT key every kInputMs, the UI task acts on them and
// draws. The loop hands over its view with publish() and takes the commands
// with popCmd(); the UI draws from its own copy of the view.
//
// The frame is drawn into a PSRAM frame in the panel's byte order; only the
// bands of rows whose hash changed since the last frame go out over SPI
// (DMA). Besides, a few rows go out again as they are every kRefreshMs
// (_refreshRows), so the panel gets every row once a second.

// Swaps the bytes of an RGB565 colour: native order to the panel's.
constexpr uint16_t panel565(uint16_t c) { return (uint16_t)((c << 8) | (c >> 8)); }

// The frame's canvas, on a frame from HubBoard::newFrame(). It stores every
// colour in the panel's byte order (panel565), so DMA sends the frame as it
// is. Filled areas go row by row: the frame sits in PSRAM, and a row is one
// run of addresses, so a fill streams through the cache (Adafruit_GFX fills
// column by column, one cache line per pixel).
class RowCanvas : public GFXcanvas16 {
   public:
    RowCanvas(uint16_t w, uint16_t h) : GFXcanvas16(w, h, false) {
        setView(0, 0, 0, 0, (int16_t)w, (int16_t)h);
    }

    void setBuffer(uint16_t* b) {
        buffer = b;
        setView(0, 0, 0, 0, (int16_t)width(), (int16_t)height());
    }

    // Drawing moves by (ox, oy) and stays inside [x0, x1) x [y0, y1) of the
    // frame (the hub's zones, HubUi::_view).
    void setView(int16_t ox, int16_t oy, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
        _ox = ox;
        _oy = oy;
        _x0 = x0 < 0 ? 0 : x0;
        _y0 = y0 < 0 ? 0 : y0;
        _x1 = x1 > (int16_t)width() ? (int16_t)width() : x1;
        _y1 = y1 > (int16_t)height() ? (int16_t)height() : y1;
    }

    // The rows a drawing reaches before the view moves it, rows[y] = 1, in
    // a fill not in the colour ground (HubUi::_sheetFit); nullptr for none.
    void mark(uint8_t* r, int16_t n, uint16_t ground) {
        _rows = r;
        _rowsN = n;
        _ground = ground;
    }
    void marked(int16_t y, int16_t h) {
        if (!_rows) return;
        if (h < 0) y = (int16_t)(y + h + 1), h = (int16_t)-h;
        for (int16_t r = y < 0 ? 0 : y; r < y + h && r < _rowsN; r++) _rows[r] = 1;
    }

    void drawPixel(int16_t x, int16_t y, uint16_t color) override {
        marked(y, 1);
        x = (int16_t)(x + _ox);
        y = (int16_t)(y + _oy);
        if (x < _x0 || y < _y0 || x >= _x1 || y >= _y1) return;
        GFXcanvas16::drawPixel(x, y, panel565(color));
    }
    void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
        marked(y, h);
        int16_t w = 1;
        if (_clip(x, y, w, h)) GFXcanvas16::drawFastVLine(x, y, h, panel565(color));
    }
    void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
        marked(y, 1);
        int16_t h = 1;
        if (_clip(x, y, w, h)) GFXcanvas16::drawFastHLine(x, y, w, panel565(color));
    }
    void fillScreen(uint16_t color) override { GFXcanvas16::fillScreen(panel565(color)); }

    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
        if (color != _ground) marked(y, h);
        uint16_t* buf = getBuffer();
        // Through drawFastVLine, which swaps.
        if (!buf || getRotation() != 0) return GFXcanvas16::fillRect(x, y, w, h, color);
        const uint16_t c = panel565(color);
        const int16_t cw = (int16_t)width();
        if (!_clip(x, y, w, h)) return;
        for (int16_t r = 0; r < h; r++) {
            uint16_t* p = buf + (size_t)(y + r) * cw + x;
            for (int16_t i = 0; i < w; i++) p[i] = c;
        }
    }

   private:
    int16_t _ox = 0, _oy = 0, _x0 = 0, _y0 = 0, _x1 = 0, _y1 = 0;
    uint8_t* _rows = nullptr;
    int16_t _rowsN = 0;
    uint16_t _ground = 0;

    // Moves the box by the view and cuts it to the view; false when nothing
    // is left.
    bool _clip(int16_t& x, int16_t& y, int16_t& w, int16_t& h) const {
        if (w < 0) x = (int16_t)(x + w + 1), w = (int16_t)-w;
        if (h < 0) y = (int16_t)(y + h + 1), h = (int16_t)-h;
        int32_t x0 = x + _ox, y0 = y + _oy, x1 = x0 + w, y1 = y0 + h;
        if (x0 < _x0) x0 = _x0;
        if (y0 < _y0) y0 = _y0;
        if (x1 > _x1) x1 = _x1;
        if (y1 > _y1) y1 = _y1;
        if (x1 <= x0 || y1 <= y0) return false;
        x = (int16_t)x0;
        y = (int16_t)y0;
        w = (int16_t)(x1 - x0);
        h = (int16_t)(y1 - y0);
        return true;
    }
};

class HubUi {
   public:
    // Under the header the three zones Geräte, Jetzt and Ablauf (owner,
    // 2026-12-19, HubZones.h), one of them groß; the hub's own settings open
    // from the gear in the header (Sheet::Settings).

    bool begin() {
        if (!_board.begin()) Logger::e("[disp] display board did not start");
        _canvas[0] = new RowCanvas(HubBoard::kWidth, HubBoard::kHeight);
        _canvas[1] = new RowCanvas(HubBoard::kHeight, HubBoard::kWidth);
        _px = HubBoard::newFrame();
        _rowHash = (uint64_t*)heap_caps_calloc(HubBoard::kHeight, sizeof(uint64_t),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!_canvas[0] || !_canvas[1] || !_px || !_rowHash) {
            Logger::e("[disp] no memory for the frame");
            return false;
        }
        memset(_px, 0, (size_t)HubBoard::kWidth * HubBoard::kHeight * 2);
        _canvas[0]->setBuffer(_px);
        _canvas[1]->setBuffer(_px);
        bool land = false;
        {
            // The brightness and the Ausrichtung picked under Einstellungen
            // stay after a restart.
            Preferences p;
            if (p.begin(kNvs, true)) {
                uint8_t b = p.getUChar("bright", 0);
                _brightness = b < 3 ? b : 0;
                _batTime = p.getUChar("battime", 0) != 0;
                land = p.getUChar("land", 0) != 0;
                p.end();
            }
        }
        _setScreen(land);
        _board.setBacklight(kBrightness[_brightness]);
        _shared = _newView();
        _mine = _newView();
        _viewLock = xSemaphoreCreateMutex();
        _frameLock = xSemaphoreCreateMutex();
        if (!_shared || !_mine || !_viewLock || !_frameLock) {
            Logger::e("[disp] no memory for the view");
            return false;
        }
        _ok = true;
        caps::setTouch(_board.touchOk());
        Logger::i("[disp] hub display ready, touch %s", _board.touchOk() ? "found" : "missing");
        return true;
    }

    // The mesh router (src/mesh/MeshRoute.h) for the device list and mesh test.
    void setMesh(meshnet::Router* r) { _mesh = r; }
    // The events the devices sent (Details > Ereignisse holen); null: none.
    void setTrace(const HubTrace* t) { _trace = t; }
    // Colours, symbols and figures from the SD card; the UI task loads them.
    void setLook(HubLook* l) { _look = l; }

    // For the trial of a new firmware (main.cpp): a frame went out to the
    // display, and the touch controller answers.
    bool drew() const { return _drew; }
    bool touches() const { return _board.touchOk(); }

    // Starts the input and UI tasks; after setMesh() and setLook().
    bool start() {
        if (!_ok || _started) return _started;
        if (xTaskCreate(_inputTask, "hub_input", kInputStack, this, kInputPriority, nullptr) !=
                pdPASS ||
            xTaskCreate(_uiTask, "hub_ui", kUiStack, this, kUiPriority, nullptr) != pdPASS) {
            Logger::e("[disp] no memory for the display tasks");
            return false;
        }
        _started = true;
        return true;
    }

    // The loop's view for the next frames; taken at most every kPublishMs.
    // A view whose content changed (an answer, the round, a device) is drawn
    // at once.
    void publish(const HubView& v, uint32_t now) {
        if (!_started || now - _publishedAt < kPublishMs) return;
        _publishedAt = now;
        _sleepFeed(v);
        xSemaphoreTake(_viewLock, portMAX_DELAY);
        _shared->v = v;
        _own(*_shared);
        uint32_t h = _contentHash(*_shared);
        if (h != _contentLast) {
            _contentLast = h;
            _contentAt = now;
            _contentSeq = _contentSeq + 1;
        }
        _viewSeq = _viewSeq + 1;
        xSemaphoreGive(_viewLock);
    }

    // Gerät aufnehmen or Buzzer eines anderen Hubs is open: buzzers that look
    // for a new hub stay with this one (core::Manager::moveListen).
    bool takesBuzzers() const { return _sheet == Sheet::Join || _sheet == Sheet::Move; }

    // While held, the UI task does not draw or load the card's look: hold it
    // to read HubLook from another task.
    void lockLook() {
        if (_started) xSemaphoreTake(_frameLock, portMAX_DELAY);
    }
    void unlockLook() {
        if (_started) xSemaphoreGive(_frameLock);
    }

    // From the loop: each tap and touch outside the panel, and once every
    // kStatsMs the frame count, the longest draw and push, the frames sent
    // in full after a failed transfer (resent) and the rows sent again
    // (_refreshRows) with their time on the bus.
    void logStats(uint32_t now) {
        if (_tapSeq != _tapLogged) {
            _tapLogged = _tapSeq;
            Logger::i("[disp] tap at %u,%u", _tapX, _tapY);
        }
        if (_outsideSeq != _outsideLogged) {
            _outsideLogged = _outsideSeq;
            Logger::w("[disp] touch outside the panel at %u,%u", _outsideX, _outsideY);
        }
        if (now - _statsAt < kStatsMs) return;
        _statsAt = now;
        if (!_started) return;
        // Per frame: drawing, pushing; per change of the view and per tap:
        // the time until the frame showing it was out; per tap: the time
        // until its frame around the hit was out (_ackTap).
        uint16_t frames = _statFrames, lags = _statLags, refreshes = _statRefreshes;
        Logger::i(
            "[disp] %u frames in %u s, draw avg %u max %u ms, push avg %u max %u ms, "
            "change to screen avg %u max %u ms (%u), tap to screen max %u ms, "
            "tap frame max %u ms, resent %u, refresh %u x avg %u max %u us",
            frames, (unsigned)(kStatsMs / 1000), frames ? (unsigned)(_statDrawSum / frames) : 0,
            _statDrawMax, frames ? (unsigned)(_statPushSum / frames) : 0, _statPushMax,
            lags ? (unsigned)(_statLagSum / lags) : 0, _statLagMax, lags, _statTapMax, _statAckMax,
            _statResent, refreshes, refreshes ? (unsigned)(_statRefreshSum / refreshes) : 0,
            (unsigned)_statRefreshMax);
        _statFrames = 0;
        _statDrawMax = 0;
        _statPushMax = 0;
        _statDrawSum = 0;
        _statPushSum = 0;
        _statLags = 0;
        _statLagSum = 0;
        _statLagMax = 0;
        _statTapMax = 0;
        _statAckMax = 0;
        _statResent = 0;
        _statRefreshes = 0;
        _statRefreshSum = 0;
        _statRefreshMax = 0;
    }

    // `test display` (src/fleet/FleetLink.h): three fixed loads, each frame
    // drawn and sent kBenchFrames times, with the time of each step in µs.
    // full: the pages Sitzung, Ablauf and Geräte in turn (most of the screen
    // changes); small: a note in the header on and off; same: nothing
    // changes. From the loop task; the UI task waits meanwhile and draws its
    // own page again afterwards.
    struct BenchStat {
        uint16_t n = 0;
        uint32_t drawSum = 0, drawMax = 0;      // into the frame
        uint32_t sendSum = 0, sendMax = 0;      // compare and hand to SPI
        uint32_t screenSum = 0, screenMax = 0;  // draw start to the last pixel out
        uint32_t rowsSum = 0;                   // rows sent
    };
    struct Bench {
        BenchStat full, small, same;
        uint32_t spiHz = 0;
    };
    bool bench(Bench& b) {
        if (!_started || _sdShowing) return false;
        xSemaphoreTake(_viewLock, portMAX_DELAY);
        xSemaphoreTake(_frameLock, portMAX_DELAY);
        const HubView& v = _shared->v;
        const Zone big = _big;
        const Sheet sheet = _sheet;
        const uint8_t depth = _depth;
        _sheet = Sheet::None;
        _depth = 0;
        _note[0] = 0;
        _morphAt = 0;
        _big = Zone::Now;
        _benchFrame(v, nullptr);
        static constexpr Zone kBig[3] = {Zone::Devices, Zone::Flow, Zone::Now};
        for (uint8_t i = 0; i < kBenchFrames; i++) {
            _big = kBig[i % 3];
            _benchFrame(v, &b.full);
        }
        _big = Zone::Now;
        _benchFrame(v, nullptr);
        for (uint8_t i = 0; i < kBenchFrames; i++) {
            if (i % 2 == 0)
                _say("MESSUNG");
            else
                _note[0] = 0;
            _benchFrame(v, &b.small);
        }
        _note[0] = 0;
        _benchFrame(v, nullptr);
        for (uint8_t i = 0; i < kBenchFrames; i++) _benchFrame(v, &b.same);
        b.spiHz = _board.spiHz();
        _big = big;
        _sheet = sheet;
        _depth = depth;
        _dirty = true;
        xSemaphoreGive(_frameLock);
        xSemaphoreGive(_viewLock);
        _benchLog("full", b.full);
        _benchLog("small", b.small);
        _benchLog("same", b.same);
        return true;
    }

    // `test screen` (src/fleet/FleetLink.h): row(y, px) for each row of the
    // frame on the screen, or with info of Einstellungen drawn for it, in
    // the panel's byte order (panel565). Drawing waits until it returns.
    template <typename Row>
    bool screen(bool info, Row row) {
        if (!_started || _sdShowing) return false;
        xSemaphoreTake(_viewLock, portMAX_DELAY);
        xSemaphoreTake(_frameLock, portMAX_DELAY);
        // Outside the UI task's frame the frame drawn is the one on the screen.
        const uint16_t* f = _px;
        if (info) {
            const Sheet sheet = _sheet;
            const uint8_t depth = _depth;
            _sheet = Sheet::Info;
            _depth = 0;
            _now = millis();
            _draw(_shared->v);
            _sheet = sheet;
            _depth = depth;
            _dirty = true;
        }
        bool ok = true;
        for (uint16_t y = 0; ok && y < H; y++) ok = row(y, f + (size_t)y * W);
        xSemaphoreGive(_frameLock);
        xSemaphoreGive(_viewLock);
        return ok;
    }

    // The columns of the pick round's grid for figures 1-count (for
    // HubGame::setFigures): the layout that shows them biggest on the Live
    // page, then the one with the fewest empty places, then the wider one.
    static uint8_t pickCols(uint16_t count) {
        uint8_t best = 1;
        int16_t bestCell = -1, bestEmpty = 0;
        for (uint8_t cols = 1; cols <= game::kPickMaxCols && count; cols++) {
            uint16_t rows = (uint16_t)((count + cols - 1) / cols);
            int16_t cell = _pickCell(cols, rows);
            if (cell > kPickEnough) cell = kPickEnough;
            int16_t empty = (int16_t)(cols * rows - count);
            if (cell > bestCell || (cell == bestCell && empty <= bestEmpty)) {
                best = cols;
                bestCell = cell;
                bestEmpty = empty;
            }
        }
        return best;
    }

    // No USB power at the hub's USB-C port (AXP2101), as the input task
    // read it last (_sampleUsb); false without an AXP2101.
    bool usbPowerLost() const { return _usbLost; }

    // The hub's own cell as the input task read it last (main loop).
    HubBattery::State ownBattery() { return _ownBattery(); }

    // The board's clock chip (HubBoard), and how the display stands, for
    // Diagnose speichern (main loop).
    bool clockTime(uint32_t& epoch) const { return _board.clockTime(epoch); }
    bool setClock(uint32_t epoch) { return _board.setClock(epoch); }
    uint8_t brightness() const { return kBrightness[_brightness]; }
    bool landscape() const { return _land; }

    // After HubCmd PowerOff: switches the board off. Returns only when the
    // board stayed on; the countdown's screen then goes and the hub runs on.
    void powerOff() {
        if (_board.powerOff()) delay(kPowerOffWaitMs);
        _sleepAgain = true;
        _pwrDownAt = 0;
        _pwrOffSent = false;
        _pwrSeq = _pwrSeq + 1;
    }

    // Next command from the touch screen; false when none waits.
    // The name typed for HubCmd GroupNew or GroupRename, once; false when
    // there is none.
    bool takeText(char* out, size_t len) {
        portENTER_CRITICAL(&_mux);
        bool any = _textOut[0] != 0;
        strlcpy(out, _textOut, len);
        _textOut[0] = 0;
        portEXIT_CRITICAL(&_mux);
        return any;
    }

    // The network and password typed for HubCmd Wlan (WlanAct::Try), once;
    // false when there is none. The password stays nowhere here.
    bool takeWlan(char (&ssid)[33], char (&pass)[64]) {
        portENTER_CRITICAL(&_mux);
        const bool any = _wlanOut;
        memcpy(ssid, _wlanOutSsid, sizeof(ssid));
        memcpy(pass, _wlanOutPass, sizeof(pass));
        memset(_wlanOutPass, 0, sizeof(_wlanOutPass));
        _wlanOut = false;
        portEXIT_CRITICAL(&_mux);
        return any;
    }

    bool popCmd(HubCmd& c) {
        portENTER_CRITICAL(&_mux);
        bool any = _cmdCount > 0;
        if (any) {
            c = _cmds[0];
            _cmdCount--;
            for (uint8_t i = 0; i < _cmdCount; i++) _cmds[i] = _cmds[i + 1];
        }
        portEXIT_CRITICAL(&_mux);
        return any;
    }

    // Full screen while firmware comes from the SD card (src/update/SdUpdate.h):
    // percent 0-100, or -1 when the install failed (shown for kSdFailMs; the
    // normal pages follow after that).
    void showSdUpdate(int percent) {
        if (!_ok) return;
        _sdShowing = true;
        lockLook();
        _fill(0, 0, W, H, _c.bg);
        _textC(kFontTitle, W / 2, 200,
               percent < 0 ? "Update fehlgeschlagen" : "Update von SD-Karte", _c.text);
        if (percent < 0) {
            _textC(kFontBody, W / 2, 240, "Die Datei endet jetzt auf .failed,", _c.muted);
            _textC(kFontBody, W / 2, 262, "der Hub startet wie bisher.", _c.muted);
        } else {
            const int16_t bw = W - 4 * kPad, bx = 2 * kPad, by = 224;
            _frame->drawRect(bx, by, bw, 14, _c.line2);
            _fill(bx + 2, by + 2, (int16_t)((bw - 4) * percent / 100), 10, _c.accent);
            char buf[8];
            snprintf(buf, sizeof(buf), "%d %%", percent);
            _textC(kFontHead, W / 2, by + 48, buf, _c.text);
            _textC(kFontBody, W / 2, by + 74, "Nicht ausschalten", _c.muted);
        }
        _flush();
        unlockLook();
        if (percent < 0) {
            delay(kSdFailMs);
            _sdShowing = false;
            _dirty = true;
        }
    }

    // Host render harness: draw one frame without input (tools only).
    void renderForTest(const HubView& v, uint32_t now, Zone big, uint8_t sheet, uint8_t devIndex) {
        _now = now;
        _big = big;
        _morphAt = 0;
        _sheet = (Sheet)sheet;
        if (devIndex < v.devCount) {
            memcpy(_selMac, v.dev[devIndex].mac, 6);
            _selValid = true;
        } else if ((devIndex & 0x80) && (devIndex & 0x7F) < v.hubCount) {
            // Bit 7: a hub in v.hubs.
            memcpy(_selMac, v.hubs[devIndex & 0x7F].mac, 6);
            _selValid = true;
        }
        _draw(v);
    }
    // The frame renderForTest() drew, in the panel's byte order (panel565).
    uint16_t* frameForTest() { return _px; }
    // The screen in the Ausrichtung picked: 320 x 480 or 480 x 320.
    static int16_t width() { return W; }
    static int16_t height() { return H; }
    // Turns the screen (Einstellungen > Anzeige > Ausrichtung).
    void turnForTest(bool land) { _setScreen(land); }

   private:
    // ── Look ─────────────────────────────────────────────────────────────────
    // The screen as the Ausrichtung turns it (_setScreen): 320 x 480 in
    // Hochformat, 480 x 320 in Querformat; kTabY, kPickW and kPickH follow.
    // While Jetzt groß draws a column in Querformat W is the column's width
    // (_colLeft, _colRight); _sw stays the screen's.
    static inline int16_t W = HubBoard::kWidth, H = HubBoard::kHeight, _sw = HubBoard::kWidth;
    // The header 30 px (owner, 2026-12-19: narrower), under it the
    // Geräteleiste of a sheet.
    static constexpr int16_t kHeadH = 30, kStripY = 30, kStripH = 40, kBodyY = 70;
    static constexpr int16_t kTabH = 35, kPad = 12;
    static inline int16_t kTabY = H - kTabH;
    // The grid of every page and sheet (owner, 2026-12-08: even spacing):
    // the line under the title, the first row, rows of kRowH every kRowStep,
    // key and value lines every kInfoStep.
    static constexpr int16_t kSubY = kBodyY + 60, kTopY = kBodyY + 72;
    static constexpr int16_t kRowH = 40, kRowStep = 46, kInfoStep = 26;
    // The pick round's grid on the Live page; a cell of kPickEnough px
    // shows the biggest pictogram with room for the frames.
    static constexpr int16_t kPickTop = kBodyY + 40, kPickEnough = 44;
    static inline int16_t kPickW = W - 2 * kPad, kPickH = kTabY - 80 - kPickTop;
    static int16_t _pickCell(uint8_t cols, uint16_t rows) {
        int16_t a = kPickW / cols, b = (int16_t)(kPickH / (rows ? rows : 1));
        return a < b ? a : b;
    }
    // A frame at most every kFrameMs while something on the screen moves by
    // itself (a note, a blinking device, the mesh test), at once for input
    // and a changed view, else every kIdleFrameMs.
    static constexpr uint32_t kFrameMs = 200;
    static constexpr uint32_t kIdleFrameMs = 1000;
    // Every kRefreshMs the next kRefreshRows rows go out again (_refreshRows):
    // the whole frame once a second, kRefreshRows * kWidth * 2 bytes (6 ms at
    // 40 MHz on the C5 hub, 3 ms at 80 MHz on the S3 hub) at a time.
    static constexpr uint16_t kRefreshRows = 48;
    static constexpr uint32_t kRefreshMs = 100;
    // Input task: touch and BOOT key every kInputMs; a touch ends after
    // kReleasePolls polls without one.
    static constexpr uint32_t kInputMs = 20;
    static constexpr uint8_t kReleasePolls = 2;
    static constexpr uint32_t kBootLongMs = 800;
    // The AXP2101 (input task): the PWR key every kPowerKeyMs, the battery
    // every kBatteryMs. PWR held kPowerOffMs counts down 3, 2, 1 and
    // switches the hub off (owner, 2026-12-14, #597), before the PMU's own
    // power-off after Axp2101::kKeyOffS.
    static constexpr uint32_t kPowerKeyMs = 50;
    static constexpr uint32_t kBatteryMs = 5000;
    // USB power at the port (input task, the only reader of the AXP2101):
    // every kUsbMs; a state counts after kUsbPolls equal readings in a row.
    static constexpr uint32_t kUsbMs = 500;
    static constexpr uint8_t kUsbPolls = 3;
    static constexpr uint32_t kPowerOffMs = 3000;
    static constexpr uint32_t kPowerOffWaitMs = 1000;  // powerOff(): the power goes before
    static_assert(kPowerOffMs < HubBoard::kKeyOffMs, "the countdown ends first");
    static constexpr uint32_t kUiIdleMs = 10;
    static constexpr uint32_t kPublishMs = 20;
    static constexpr uint32_t kStatsMs = 60000;
    static constexpr uint32_t kInputStack = 3072, kUiStack = 8192;
    static constexpr UBaseType_t kInputPriority = 2, kUiPriority = 1;
    static constexpr uint32_t kPressShowMs = 180;
    static constexpr uint16_t kBandGap = 8;  // rows (_flush)
    static constexpr uint8_t kBenchFrames = 12;
    static constexpr uint16_t kTestS = 300;  // mesh test from the hub: 5 min
    static constexpr uint8_t kBrightness[3] = {100, 60, 30};
    static constexpr uint8_t kDimLight = 8;  // dimmed (HubSleep), in %
    // Datum und Uhrzeit: + and - held go on after kClockHoldMs.
    static constexpr uint32_t kClockHoldMs = 500, kClockRepeatMs = 120;
    static constexpr uint32_t kDiagWaitMs = 400;  // _drawDiag
    static constexpr uint32_t kSdFailMs = 5000;
    static constexpr uint8_t kIdentifyS = 20;
    static constexpr uint32_t kNoteMs = 1500;      // "GESENDET" in the header
    static constexpr uint32_t kTapQuietMs = 400;   // _actAt
    static constexpr uint32_t kEditWaitMs = 1500;  // _editUntil
    static constexpr const char* kNvs = "hubui";
    static constexpr int16_t kLine = 2;    // lines and frames
    static constexpr int16_t kRadius = 6;  // buttons
    // Sizes of the design's symbols on the card (/stil/symbole.bin): marks in lists, buttons.
    static constexpr uint8_t kSymbolSmall = 12, kSymbolBig = 28;

    // The screen's colours: the neutral look of the firmware, replaced
    // colour by colour from /stil/stil.json on the SD card (HubLook).
    struct Colours {
        uint16_t bg, panel, line, line2, text, text2, muted, grey, accent, ink, right, wrong,
            rightHi;
    };
    static constexpr Colours kNeutral = {
        hex565(0x16191e), hex565(0x22262d), hex565(0x353b45), hex565(0x4b5360), hex565(0xffffff),
        hex565(0xe6e8eb), hex565(0xa3a9b3), hex565(0x666d78), hex565(0xf5a524), hex565(0x1d2026),
        hex565(0x2e7d4f), hex565(0xb4532a), hex565(0x5cc28a)};
    static inline Colours _c = kNeutral;
    // The bottom of a page's content: the tabs, or the Presenter-Zeile above
    // them (kKeysH high).
    int16_t _tabY = kTabY;
    // Jetzt groß in the zones has less room than a page had: the pages lay
    // out closer (owner, 2026-12-19).
    static constexpr int16_t kTightH = 340;
    bool _tight() const { return _tabY - kBodyY < kTightH; }
    static constexpr int16_t kKeysH = 30;
    // The keys' colours on the screen (owner, 2026-11-28): up green, right
    // blue, down red, left yellow, Mitte magenta, as on the devices and the
    // console; the card's design replaces them (stil.json "tasten" "anzeige").
    static constexpr uint16_t kKeyColBuiltIn[HubLook::kKeyCount] = {
        hex565(game::room::screenRgb((uint8_t)game::Color::Green)),
        hex565(game::room::screenRgb((uint8_t)game::Color::Blue)),
        hex565(game::room::screenRgb((uint8_t)game::Color::Red)),
        hex565(game::room::screenRgb((uint8_t)game::Color::Yellow)),
        hex565(game::room::screenRgb((uint8_t)game::Color::Magenta))};
    static inline uint16_t _keyCol[HubLook::kKeyCount] = {kKeyColBuiltIn[0], kKeyColBuiltIn[1],
                                                          kKeyColBuiltIn[2], kKeyColBuiltIn[3],
                                                          kKeyColBuiltIn[4]};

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
        DevMore,
        DevUpdates,
        DevEquip,
        Session,
        Teachers,
        Legend,
        DevAll,
        DevPicked,  // Alle Geräte > n bedienen (owner, 2026-12-19)
        DevAllOps,  // Alle Geräte > Alle bedienen
        Join,
        Net,
        Power,
        Info,
        GroupEdit,
        Sessions,
        Keyboard,
        Console,      // the console's settings (HubView::settings)
        Missing,      // tutor hub: who is missing (owner, 2026-12-10)
        Call,         // tutor hub: a call to the main hub (owner, 2026-12-10)
        SetInfo,      // one console setting with what it does (owner, 2026-12-11)
        Role,         // a device's role and Kind (#573)
        Operate,      // Bedienen: who moves the session on between rounds (#573)
        Mesh,         // Alle Geräte > Funknetz prüfen (owner, 2026-12-15)
        PlanPick,     // Regie > + Eigene Frage: the Kategorien, to the flow's end
        LogHelp,      // Protokoll > Auswertung: how the log comes about and how to open it (#622)
        TeacherKeys,  // Presenter-Buzzer: what its keys do, after the setup and from Presenter
                      // (#620)
        Guide,        // the Pausenblatt without a pause: keys and how to hold a buzzer
        Wlan,         // Einstellungen > WLAN: the WiFi for updates (#585)
        WlanList,     // its networks in reach
        WlanNets,     // the networks this hub stores
        Reset,        // Einstellungen > Zurücksetzen: the three levels of deleting
        Factory,      // Werkseinstellung: the warning, Netz verlassen, hold to delete
        Rounds,       // Gespielte Runden: of the session, or a saved one from Protokoll (#589)
        Round,        // one of them: Korrigieren and Streichen
        Events,       // Details > Ereignisse holen: a device's event memory (#602)
        Share,        // Buzzer teilen: more people than buzzers (owner, 2026-12-21)
        // Results at the hub (owner, 2026-12-21, HubEndSheet.h)
        End,       // Sitzung beendet
        Standing,  // its Endstand, everyone
        Result,    // a round from Gespielte Runden as its result
        Take,      // Mitnehmen: a session's result to the laptop
        Firmware,  // Einstellungen > Firmware: the look for updates and the queue
        Off,       // Alle bedienen > Ausschalten: the devices, the hub (HubKitSheets.h)
        Clock,     // Einstellungen > Mehr > Datum und Uhrzeit, asked at a session's start
        Diag,      // Einstellungen > Mehr > Diagnose speichern
        Meet,      // Aktion wählen > Kennenlernfrage: Anlass, Kategorie, preview
        Move,      // Buzzer eines anderen Hubs (HubMoveSheet.h, #586)
        Start,     // Schnellstart: its paths, a path step by step (HubStartSheet.h)
        Aside,     // Bereit > Ohne Sitzung: Feedback and the games (HubAsideSheet.h)
        CardOpen,  // Ablauf of the console: a card opened (HubCardsSheet.h)
        CardAdd,   // Ablauf of the console: In den Ablauf
    };

    enum class Act : uint8_t {
        Zone,    // a: the Zone to make groß
        TlPage,  // the Zeitstrahl a page back (a 0) or on (1)
        Cmd,
        Sheet,
        Close,
        Dev,
        DevPage,
        Confirm,
        Bright,
        Turn,        // a: 1 Querformat, 0 Hochformat (Einstellungen > Anzeige > Ausrichtung)
        BatShow,     // a: 0 the header's battery in percent, 1 the runtime left
        AllSort,     // Alle Geräte: a: AllSort
        AllPick,     // Alle Geräte: a: index in v.dev, picked or not
        AllPickAll,  // Alle Geräte: a: 1 every device, 0 none
        AllPage,     // Alle Geräte: a: the page
        PickedDo,    // n bedienen: a: what (_pickedDo)
        MovePage,    // Buzzer eines anderen Hubs: a: the page
        LagePick,
        TeacherPick,
        TeacherSet,
        RandomAgain,
        Card,
        Drop,    // a: 1 Anonym, 2 Zeit, 3 Auflösung, 0 closes, 0xFF keeps
        CatVar,  // a: tile * 2, +1 forward
        QRow,    // Kachel Frage: a 2-4 Antworten, 8 + 0-2 richtige Antworten, 16 + Stimmen
        QuizPage,
        GroupPage,
        WeakCount,
        GroupEdit,  // a: index in HubView::groups, 0xFF = the top level
        SessPage,
        EventPage,  // Ereignisse: a: the page
        KbOpen,     // a: Kb
        Key,        // a: Kb key code (_kbKey)
        KbWhere,    // a: 0 the top level, 1 inside _kbOffer
        KbDone,
        SetPage,   // a: page of the console's settings
        CallOk,    // main hub: the tutor hub's call was seen
        SetInfo,   // a: index in HubView::settings; opens its explanation
        SetsPage,  // a: page of Einstellungen (0 Hub, 1 Anzeige, 2 Mehr)
        Log,       // Protokoll: the sessions of the picked group (Sitzung, #622)
        HubDev,    // a: index in HubView::hubs; opens its card
        PlanSel,   // a: index in HubView::plan, its row shows Früher, Später, Entfernen
        PastSel,   // a: index of the past rounds, its row shows Nochmal
        // The card sheet (Sheet::PlanPick): a: kPlanEnd, kPlanFront, else the
        // index of the card to change (Ändern)
        PlanOpen,
        PlanSetPick,  // the card sheet's list: a: field (0 Anonym, 1 Zeit, 2 Auflösung) << 4 |
                      // value
        Pause,        // the header's pill: starts the pause, back to its sheet, or Sheet::Guide
        WlanOpen,     // the sheet WLAN, also from the question before an update (#585)
        WlanScan,     // looks for networks and shows them
        WlanPage,     // a: page of the networks in reach
        WlanPick,     // a: index in HubWlanView::seen
        WlanOther,    // a network that hides its name: types it
        WlanPass,     // the password of the last network once more
        WlanUse,      // a: index of a stored network, connects to it
        Hold,         // Werkseinstellung: held for kResetHoldMs
        // Corrections (#589)
        RoundsPage,  // Gespielte Runden: a: the page
        SessOpen,    // Protokoll: a: index in sessName; opens its rounds
        PastOpen,    // a: index of the past or saved round; opens its result
        PastFix,     // a: the same; opens Korrigieren
        FixMark,     // Round: a: the answer value, right or not
        FixWho,      // Round: a: the arrival asked about
        RaceAsk,     // Jetzt: a: the arrival asked about again
        // Results at the hub (HubEndSheet.h)
        EndRounds,  // Sitzung beendet: a: index in sessName, 0xFF = the hub's own list
        EndPage,    // Endstand: a: the page
        TakeOpen,   // Mitnehmen: a: index in sessName
        TakeAgain,  // releasing once more
        TakeTold,   // the laptop may see the old logs too
        TakeBack,   // the SD card is back in the hub (C5)
        Keep,       // Behalten: closes what the session opened
        UpdPage,    // Firmware: a: page of the devices
        ClockStep,  // Datum und Uhrzeit: a: hubdate::Field << 1 | up
        ClockSet,   // Übernehmen
        MeetCats,   // Kennenlernfrage: a: 1 the list of the Kategorien, 0 back
        MeetPage,   // its page a
        Start,      // Schnellstart: a: StartDo << 4 | StartPath
        AsidePage,  // Ohne Sitzung: a: AsidePage
        AsidePick,  // Feedback: a: how many buzzers
        AsideSet,   // the games: a: 2-6 groups, 0x11-0x13 minutes
        AsideDone,  // Fertig: a: 1 ends the game, 0 its result was read
        // The Ablauf the console leads (HubCardsSheet.h)
        CardSel,   // a: the card's key, its rows show what it allows
        CardOpen,  // opens the card picked
        CardAsk,   // asks for its text once more
        CardAdd,   // In den Ablauf: a: 1 behind the card picked, 2 as the next one,
                   // 0 the console finds the place
        CardPick,  // a: 1 + CardList opens that list on the sheet, 0 goes back
        CardPage,  // its page a
    };
    // What the keyboard sheet names.
    enum class Kb : uint8_t { New, Rename, HubName, WlanName, WlanPass };

    struct Hit {
        int16_t x, y, w, h;
        Act act;
        uint8_t a;
        HubCmd cmd;
    };

    // The rounds the view points to, copied when they change; beside the
    // snapshot, whose bytes _contentHash reads (the counts of changes are
    // in the view).
    struct RoundsCopy {
        uint16_t pastGen = 0, savedGen = 0, endGen = 0, detailGen = 0;
        PastRound past[HubRounds::kMax] = {};
        PastRound saved[HubLogBook::kMax] = {};
        SessionEnd end = {};
        RoundDetail detail = {};
        HubCards cards = {};
        uint16_t cardsGen = 0;
    };
    // The view with the questions and settings it points to, as one copy.
    struct Snapshot {
        HubView v;
        QuizQuestion q[3];  // quizQ, roundQ, nextQ
        MeetQuestion m[2];  // meetQ, meetNext
        HubSettings s;
        HubWlanView w;
        HubUpdView u;
        HubMoveView mv;
        RoundsCopy* rounds = nullptr;
    };
    // Up: the touch ended, x and y how far it moved since its Tap.
    enum class InKind : uint8_t { Tap, Up, BootShort, BootLong };
    struct Input {
        InKind kind;
        int16_t x, y;
        uint32_t at;  // millis() of the touch-down or release
    };

    HubBoard _board;
    meshnet::Router* _mesh = nullptr;
    HubLook* _look = nullptr;
    const HubTrace* _trace = nullptr;
    uint16_t _lookGen = 0xFFFF;
    RowCanvas* _frame = nullptr;
    RowCanvas* _canvas[2] = {};  // on _px: Hochformat, Querformat
    bool _land = false;          // Querformat (_setScreen)
    uint16_t* _px = nullptr;     // the frame, from HubBoard::newFrame()
    // The hash of each row on the screen (_flush), kHeight of them in PSRAM;
    // the first frame goes out in full.
    uint64_t* _rowHash = nullptr;
    bool _pushAll = true;
    // The first row of the next refresh (_refreshRows) and when the last went.
    uint16_t _refreshY = 0;
    uint32_t _refreshAt = 0;
    AaText _text;
    bool _ok = false;
    uint32_t _now = 0;
    // The zone that is groß; while _morphAt (millis, 0 = none) is kZoneMs
    // old the zones glide from _bigFrom's layout to it.
    Zone _big = Zone::Now, _bigFrom = Zone::Now;
    uint32_t _morphAt = 0;
    Sheet _sheet = Sheet::None;
    Sheet _confirmBack = Sheet::None;
    // The sheets under the open one; Close goes back to the last.
    Sheet _stack[8] = {};
    uint8_t _depth = 0;
    // A short note in the header in place of the round's state.
    char _note[24] = {};
    uint32_t _noteAt = 0;
    // The last tap that acted: taps right after it go nowhere, since the
    // screen under the finger changed (double taps, bouncing).
    uint32_t _actAt = 0;
    // The device asked to blink (HubDevOp::Identify) and until when.
    uint8_t _identMac[6] = {};
    uint32_t _identUntil = 0;
    // Main hub: the tutor hub's call tapped away (HubView::callNo).
    uint8_t _callSeen = 0;
    uint8_t _brightness = 0;
    bool _batTime = false;  // the header shows the runtime left, not the percent
    uint16_t _devPage = 0;
    uint8_t _quizPage = 0;
    uint8_t _setPage = 0;
    uint8_t _setsPage = 0;                    // Einstellungen: 0 Hub, 1 Anzeige, 2 Mehr
    char _setInfoKey[HubSetting::kKey] = "";  // Sheet::SetInfo: the setting shown
    uint8_t _groupPage = 0;
    uint8_t _sessPage = 0;
    // Gespielte Runden and one of them (#589): of the running session, or of
    // the saved one opened in Protokoll, its index _fixSess in the listing,
    // read until _fixUntil at the latest. _fixRound: the round's id, of a
    // saved session its index. _fixMask: the answers marked right, _fixWas:
    // the round's own as seen last. _fixWho: the player asked about.
    // _fixKept: the hub's own list after the session's end, without a
    // correction.
    bool _fixSaved = false, _fixKept = false;
    uint8_t _fixSess = 0;
    uint32_t _fixUntil = 0;
    uint8_t _roundsPage = 0;
    uint16_t _fixRound = 0;
    uint8_t _fixMask = 0, _fixWas = 0;
    uint16_t _fixWho = 0;
    // Jetzt, Schnellrunde _askRound: the player asked about again, 0 = none.
    uint16_t _askWho = 0, _askRound = 0;
    uint8_t _eventPage = 0;
    // The group edit sheet waits for the sessions of _editAt (0xFF = top
    // level) until _editUntil, then shows the level listed (HubView
    // sessLevel).
    uint8_t _editAt = 0xFF;
    uint32_t _editUntil = 0;
    // The group list follows the picked group until then (a new group).
    uint32_t _groupFollowUntil = 0;
    // Keyboard sheet: what it names, the text, shift for one letter, digits.
    // A new level goes in _kbParent (-1 = the top), the sheet offers the top
    // and _kbOffer (-1 = only the top); a rename names _kbLevel.
    Kb _kbFor = Kb::New;
    int16_t _kbParent = -1, _kbOffer = -1, _kbLevel = -1;
    char _kb[64] = {};  // the longest: a WiFi password (_kbMax)
    static_assert(sizeof(_kb) > HubGroups::kNameMax, "a group name fits");
    bool _kbShift = false;
    KeyLayer _kbLayer = KeyLayer::Letters;
    // The WiFi sheets (#585): the network the password is typed for, hidden:
    // it may be an open one. The last character typed shows until _kbShowTo.
    char _wlanSsid[33] = {};
    bool _wlanHidden = false;
    uint32_t _kbShowTo = 0;
    uint8_t _wlanPage = 0;
    uint8_t _updPage = 0;
    // For the loop (takeWlan), under _mux.
    bool _wlanOut = false;
    char _wlanOutSsid[33] = {};
    char _wlanOutPass[64] = {};
    // The name for the loop (takeText), under _mux.
    char _textOut[HubGroups::kNameMax + 1] = {};
    uint8_t _groupFailSeen = 0;
    bool _groupFailKnown = false;
    // Akku sheet: how many of the weakest devices blink, and until when.
    uint8_t _weakN = 5;
    uint32_t _weakUntil = 0;
    uint32_t _lastDraw = 0;
    uint32_t _lastInput = 0;
    uint16_t _sentRows = 0;  // by the last _flush()
    bool _dirty = true;
    // Tasks: the loop's view (_shared, under _viewLock) and the UI task's
    // copy; _frameLock while the UI task draws or loads the look.
    bool _started = false;
    Snapshot* _shared = nullptr;
    Snapshot* _mine = nullptr;
    SemaphoreHandle_t _viewLock = nullptr;
    SemaphoreHandle_t _frameLock = nullptr;
    volatile uint32_t _viewSeq = 0;
    volatile bool _sdShowing = false;  // showSdUpdate() owns the screen
    uint32_t _mineSeq = 0;
    uint32_t _publishedAt = 0;
    // Input ring and command queue, under _mux.
    portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    Input _in[8];
    uint8_t _inHead = 0, _inCount = 0;
    // Input task.
    volatile bool _touchDown = false;
    uint8_t _upPolls = 0;
    // The touch from its start on the panel to where it is now (a swipe).
    bool _downIn = false;
    uint16_t _downX = 0, _downY = 0, _lastX = 0, _lastY = 0;
    bool _bootDown = false, _bootWoke = false;
    uint32_t _bootAt = 0;
    uint32_t _keyAt = 0, _batteryAt = 0, _usbAt = 0;
    bool _usbSeen = false;  // the last reading said no USB power
    uint8_t _usbRun = 0;    // readings in a row that said _usbSeen
    volatile bool _usbLost = false;
    HubBattery _ownBat;
    // The hub's battery for the screen (_ownBattery), under _mux.
    HubBattery::State _ownBatShown;
    // PWR (input task): when it went down (0 = up), the command sent; the
    // UI task draws a new frame when _pwrSeq moves.
    volatile uint32_t _pwrDownAt = 0;
    volatile bool _pwrOffSent = false;
    volatile uint32_t _pwrSeq = 0;
    uint32_t _pwrSeen = 0;
    // Written by the tasks, logged by the loop (logStats).
    volatile uint32_t _tapSeq = 0, _outsideSeq = 0;
    volatile uint16_t _tapX = 0, _tapY = 0, _outsideX = 0, _outsideY = 0;
    volatile bool _drew = false;
    volatile uint16_t _statFrames = 0, _statDrawMax = 0, _statPushMax = 0, _statResent = 0;
    volatile uint32_t _statDrawSum = 0, _statPushSum = 0;
    volatile uint16_t _statLags = 0, _statLagMax = 0, _statTapMax = 0, _statAckMax = 0;
    volatile uint32_t _statLagSum = 0;
    volatile uint16_t _statRefreshes = 0;
    volatile uint32_t _statRefreshSum = 0, _statRefreshMax = 0;  // µs
    uint32_t _tapLogged = 0, _outsideLogged = 0, _statsAt = 0;
    // The view's content (publish): its hash, a count of its changes and the
    // moment of the last one (loop); the change the UI task drew last, and
    // the oldest tap not drawn yet (UI task).
    uint32_t _contentLast = 0;
    volatile uint32_t _contentSeq = 0, _contentAt = 0;
    uint32_t _mineContentSeq = 0, _mineContentAt = 0, _drawnContentSeq = 0;
    uint32_t _tapWaitAt = 0;
    bool _tapWaiting = false;
    uint8_t _selMac[6] = {};
    bool _selValid = false;
    // The Presenter-Buzzer just set up, named on its key guide (#620).
    uint8_t _keysMac[6] = {};
    bool _keysNew = false;
    uint32_t _rnd = 0x9e3779b9u;
    // Zurücksetzen: the count asked for last, the job sent, whether the last
    // one left something, the finger on Halten since. _driveTold: "An
    // Laptop" said that the logs are on the drive too.
    static constexpr uint32_t kResetHoldMs = 3000;
    uint32_t _resetAskAt = 0, _resetHoldAt = 0;
    HubReset _resetSent = HubReset::None;
    bool _resetBad = false, _driveTold = false;
    char _confirmTitle[48] = {};
    char _confirmText[384] = {};
    char _confirmKey[24] = {};
    bool _confirmWlan = false;  // the WiFi first: a key to its sheet (#585)
    HubCmd _confirmCmd;

    Hit _hits[64];
    Hit _hitAside = {};  // a tap area the view hides
    uint8_t _hitCount = 0;
    int16_t _pressX = -1, _pressY = -1;
    uint32_t _pressAt = 0;
    // The hit the last tap acted on, framed on the screen before the next
    // frame (_ackTap); its tap's time.
    int16_t _ackX = 0, _ackY = 0, _ackW = 0, _ackH = 0;
    bool _ackPending = false;
    uint32_t _ackTapAt = 0;

    // A pick of Alle Geräte sends one command per device.
    HubCmd _cmds[HubView::kMaxDevs + 8];
    uint8_t _cmdCount = 0;

    static constexpr uint16_t kTimes[4] = {0, 15, 30, 60};

    // ── Tasks and input ──────────────────────────────────────────────────────
    static Snapshot* _newView() {
        void* p = heap_caps_malloc(sizeof(Snapshot), MALLOC_CAP_SPIRAM);
        void* r = heap_caps_malloc(sizeof(RoundsCopy), MALLOC_CAP_SPIRAM);
        if (!p || !r) return nullptr;
        Snapshot* s = new (p) Snapshot();
        s->rounds = new (r) RoundsCopy();
        return s;
    }

    // Points the view's questions, settings and rounds at copies in the
    // snapshot.
    static void _own(Snapshot& snap) {
        HubView& v = snap.v;
        RoundsCopy& r = *snap.rounds;
        if (v.pastCount > HubRounds::kMax) v.pastCount = HubRounds::kMax;
        if (v.savedCount > HubLogBook::kMax) v.savedCount = HubLogBook::kMax;
        if (v.pastKept > HubRounds::kMax) v.pastKept = HubRounds::kMax;
        if (v.past && v.pastGen != r.pastGen)
            memcpy(r.past, v.past,
                   sizeof(PastRound) * (v.pastKept > v.pastCount ? v.pastKept : v.pastCount));
        if (v.saved && v.savedGen != r.savedGen)
            memcpy(r.saved, v.saved, sizeof(PastRound) * v.savedCount);
        if (v.end && v.endGen != r.endGen) r.end = *v.end;
        if (v.detail && v.detailGen != r.detailGen) r.detail = *v.detail;
        r.pastGen = v.pastGen;
        r.savedGen = v.savedGen;
        r.endGen = v.endGen;
        r.detailGen = v.detailGen;
        v.past = r.past;
        v.saved = r.saved;
        if (v.end) v.end = &r.end;
        if (v.detail) v.detail = &r.detail;
        if (v.cards) {
            if (v.cardsGen != r.cardsGen || !r.cards.on) r.cards = *v.cards;
            r.cardsGen = v.cardsGen;
            v.cards = &r.cards;
        }
        QuizQuestion* q = snap.q;
        if (v.settings) {
            snap.s = *v.settings;
            v.settings = &snap.s;
        }
        if (v.wlan) {
            snap.w = *v.wlan;
            v.wlan = &snap.w;
        }
        if (v.upd) {
            snap.u = *v.upd;
            v.upd = &snap.u;
        }
        if (v.move) {
            snap.mv = *v.move;
            v.move = &snap.mv;
        }
        const QuizQuestion* quiz = v.quizQ;
        const QuizQuestion* round = v.roundQ;
        const QuizQuestion* next = v.nextQ;
        if (quiz) {
            q[0] = *quiz;
            v.quizQ = &q[0];
        }
        if (round && round == quiz) {
            v.roundQ = &q[0];
        } else if (round) {
            q[1] = *round;
            v.roundQ = &q[1];
        }
        if (next && next == quiz) {
            v.nextQ = &q[0];
        } else if (next) {
            q[2] = *next;
            v.nextQ = &q[2];
        }
        const MeetQuestion** const meet[2] = {&v.meetQ, &v.meetNext};
        for (uint8_t i = 0; i < 2; i++) {
            if (!*meet[i]) continue;
            snap.m[i] = **meet[i];
            *meet[i] = &snap.m[i];
        }
    }

    static void _inputTask(void* p) {
        HubUi* ui = (HubUi*)p;
        for (;;) {
            ui->_sample(millis());
            vTaskDelay(pdMS_TO_TICKS(kInputMs));
        }
    }

    static void _uiTask(void* p) {
        HubUi* ui = (HubUi*)p;
        for (;;) {
            ui->_step(millis());
            vTaskDelay(pdMS_TO_TICKS(kUiIdleMs));
        }
    }

    // Input task: a tap on the touch-down, BOOT short or long on release.
    void _sample(uint32_t now) {
        uint16_t x, y;
        if (_board.readTouch(x, y)) {
            _upPolls = 0;
            if (!_touchDown) {
                _touchDown = true;
                // On a dimmed display the first touch only wakes it.
                const bool woke = _sleepTouch(now);
                _downIn = !woke && x < W && y < H;
                _downX = x;
                _downY = y;
                if (_downIn) {
                    _queueInput({InKind::Tap, (int16_t)x, (int16_t)y, now});
                } else if (!woke) {
                    _outsideX = x;
                    _outsideY = y;
                    _outsideSeq = _outsideSeq + 1;
                }
            }
            _lastX = x;
            _lastY = y;
        } else if (_touchDown && ++_upPolls >= kReleasePolls) {
            _touchDown = false;
            if (_downIn)
                _queueInput(
                    {InKind::Up, (int16_t)(_lastX - _downX), (int16_t)(_lastY - _downY), now});
        }
        bool boot = _board.bootKeyDown();
        if (boot && !_bootDown) {
            _bootAt = now;
            _bootWoke = _sleepTouch(now);
        }
        if (!boot && _bootDown && !_bootWoke)
            _queueInput(
                {now - _bootAt >= kBootLongMs ? InKind::BootLong : InKind::BootShort, 0, 0, now});
        _bootDown = boot;
        _samplePower(now);
        _sampleSleep(now);
    }

    // Input task: the PWR key, USB power and the hub's battery on the
    // AXP2101, on the touch controller's bus.
    void _samplePower(uint32_t now) {
        if (now - _keyAt >= kPowerKeyMs) {
            _keyAt = now;
            bool down = false, up = false;
            if (_board.powerKey(down, up) && (down || up)) {
                // Down and up in one poll: a short press, or let go and
                // pressed again; either way PWR counts as up.
                _sleepTouch(now);
                _pwrDownAt = up ? 0 : (now ? now : 1);
                _pwrSeq = _pwrSeq + 1;
            }
            if (_pwrDownAt && !_pwrOffSent && now - _pwrDownAt >= kPowerOffMs) {
                _pwrOffSent = true;
                _pwrSeq = _pwrSeq + 1;
                _push(_cmd(HubCmd::Kind::PowerOff));
                Logger::i("[hub] PWR held %lu ms: switching off", (unsigned long)kPowerOffMs);
            }
        }
        _sampleUsb(now);
        if (!_batteryAt || now - _batteryAt >= kBatteryMs) {
            _batteryAt = now ? now : 1;
            HubBattery::Reading r;
            if (_board.battery(r)) {
                _ownBat.feed(r, now);
                portENTER_CRITICAL(&_mux);
                _ownBatShown = _ownBat.state();
                portEXIT_CRITICAL(&_mux);
            }
        }
    }

    // Input task: USB power at the port for the USB drive (main loop). A
    // failed reading changes nothing.
    void _sampleUsb(uint32_t now) {
        if (now - _usbAt < kUsbMs) return;
        _usbAt = now;
        bool present = false;
        if (!_board.usbPower(present)) return;
        const bool lost = !present;
        _usbRun = lost == _usbSeen && _usbRun < kUsbPolls ? (uint8_t)(_usbRun + 1)
                  : lost == _usbSeen                      ? _usbRun
                                                          : 1;
        _usbSeen = lost;
        if (_usbRun >= kUsbPolls) _usbLost = lost;
    }

    // The hub's battery as the input task read it last.
    HubBattery::State _ownBattery() {
        portENTER_CRITICAL(&_mux);
        HubBattery::State b = _ownBatShown;
        portEXIT_CRITICAL(&_mux);
        return b;
    }

    void _queueInput(const Input& e) {
        portENTER_CRITICAL(&_mux);
        if (_inCount < sizeof(_in) / sizeof(_in[0])) {
            _in[(_inHead + _inCount) % (sizeof(_in) / sizeof(_in[0]))] = e;
            _inCount++;
        }
        portEXIT_CRITICAL(&_mux);
    }

    bool _popInput(Input& e) {
        portENTER_CRITICAL(&_mux);
        bool any = _inCount > 0;
        if (any) {
            e = _in[_inHead];
            _inHead = (uint8_t)((_inHead + 1) % (sizeof(_in) / sizeof(_in[0])));
            _inCount--;
        }
        portEXIT_CRITICAL(&_mux);
        return any;
    }

    // The loop's latest view into the UI task's copy.
    void _takeView() {
        if (_viewSeq == _mineSeq) return;
        xSemaphoreTake(_viewLock, portMAX_DELAY);
        _mine->v = _shared->v;
        _own(*_mine);
        _mineSeq = _viewSeq;
        _mineContentSeq = _contentSeq;
        _mineContentAt = _contentAt;
        xSemaphoreGive(_viewLock);
    }

    // The content of a view as the screen shows it, as a hash (publish): the
    // time left in the steps the screen draws it, without the session's age,
    // the frame counters, the signal strengths and the devices' ages and
    // uptimes (the next idle frame shows those). Padding bytes count too: at
    // worst they cost a frame.
    static uint32_t _contentHash(Snapshot& s) {
        HubView& v = s.v;
        const uint32_t sessionMs = v.sessionMs, remainingMs = v.remainingMs;
        const uint32_t rx = v.rxFrames, tx = v.txFrames;
        int8_t rssi[HubView::kMaxDevs];
        uint32_t age[HubView::kMaxDevs], up[HubView::kMaxDevs];
        v.sessionMs = 0;
        v.remainingMs = (remainingMs + 249) / 250;
        v.rxFrames = v.txFrames = 0;
        for (uint8_t i = 0; i < HubView::kMaxDevs; i++) {
            rssi[i] = v.dev[i].rssi;
            age[i] = v.dev[i].detailsAgeS;
            up[i] = v.dev[i].uptimeS;
            v.dev[i].rssi = 0;
            v.dev[i].detailsAgeS = v.dev[i].uptimeS = 0;
        }
        uint32_t h = 2166136261u;
        const uint8_t* b = (const uint8_t*)&s;
        size_t len = sizeof(s), i = 0;
        for (; i + 4 <= len; i += 4) {
            uint32_t w;
            memcpy(&w, b + i, 4);
            h = (h ^ w) * 16777619u;
        }
        for (; i < len; i++) h = (h ^ b[i]) * 16777619u;
        // The names behind the view's pointers (the loop's lists).
        auto str = [&h](const char* p) {
            for (; p && *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
            h = (h ^ 0xFFu) * 16777619u;
        };
        str(v.group);
        for (uint8_t k = 0; k < v.groupCount && k < HubView::kGroups; k++) str(v.groups[k]);
        for (uint8_t k = 0; k < v.sessCount && k < HubView::kSessions; k++) str(v.sessName[k]);
        for (uint8_t k = 0; k < v.quizCatCount && k < HubView::kQuizCats; k++)
            str(v.quizCats[k].name);
        v.sessionMs = sessionMs;
        v.remainingMs = remainingMs;
        v.rxFrames = rx;
        v.txFrames = tx;
        for (uint8_t k = 0; k < HubView::kMaxDevs; k++) {
            v.dev[k].rssi = rssi[k];
            v.dev[k].detailsAgeS = age[k];
            v.dev[k].uptimeS = up[k];
        }
        return h;
    }

    // Something on the screen moves by itself: frames every kFrameMs.
    bool _moving(uint32_t now) const {
        const int32_t tail = (int32_t)kFrameMs;
        auto running = [now, tail](uint32_t until) {
            return until && (int32_t)(until - now) > -tail;
        };
        return (_note[0] && now - _noteAt < kNoteMs + kFrameMs) || running(_identUntil) ||
               running(_weakUntil) || running(_editUntil) || running(_groupFollowUntil) ||
               running(_kbShowTo) || running(_fixUntil) || (_mesh && _mesh->testActive()) ||
               _pwrDownAt || running(_flashUntil) || _resetHoldAt ||
               (_sheet == Sheet::Diag && now - _diagAt < 2 * kDiagWaitMs);
    }

    // UI task: input, then a frame: at once after input or a changed view,
    // else at most every kFrameMs while something moves (_moving), every
    // kIdleFrameMs otherwise; then the rows due again (_refreshRows).
    void _step(uint32_t now) {
        _takeView();
        const HubView& v = _mine->v;
        _now = now;
        if (_pwrSeq != _pwrSeen) {
            _pwrSeen = _pwrSeq;
            _dirty = true;
        }
        Input e;
        while (_popInput(e)) {
            if (!_tapWaiting) {
                _tapWaiting = true;
                _tapWaitAt = e.at;
            }
            if (e.kind == InKind::Tap && _swipeAt(e.x, e.y) != Swipe::None) {
                // Where a swipe pages, the tap waits for the release.
                _heldKind = _swipeAt(e.x, e.y);
                _heldX = e.x;
                _heldY = e.y;
                _heldAt = e.at;
                continue;
            }
            if (e.kind == InKind::Up) {
                if (_resetHoldAt) _dirty = true;
                _resetHoldAt = 0;
                const Swipe held = _heldKind;
                _heldKind = Swipe::None;
                if (held == Swipe::None) continue;
                if (const int8_t step = swipeStep(e.x, e.y)) {
                    _lastInput = now;
                    _swipe(held, step);
                    _dirty = true;
                    continue;
                }
                e = {InKind::Tap, _heldX, _heldY, _heldAt};
            }
            if (e.kind == InKind::Tap) {
                _ackTapAt = e.at;
                // Where someone taps a password goes to no log.
                const bool secret = _sheet == Sheet::Keyboard && _kbFor == Kb::WlanPass;
                _tap(v, e.x, e.y, now);
                if (secret) continue;
                _tapX = (uint16_t)e.x;
                _tapY = (uint16_t)e.y;
                _tapSeq = _tapSeq + 1;
                continue;
            }
            _lastInput = now;
            _sheet = Sheet::None;
            _depth = 0;
            // BOOT: the next zone groß, held Jetzt.
            _makeBig(e.kind == InKind::BootLong ? Zone::Now : (Zone)(((uint8_t)_big + 1) % kZones));
            _dirty = true;
        }
        // A password left on the keyboard, whatever closed it.
        if (_kbFor == Kb::WlanPass && _kb[0] && _sheet != Sheet::Keyboard)
            memset(_kb, 0, sizeof(_kb));
        _resetHold();
        _clockHold();
        // The pressed look ends after kPressShowMs.
        if (_pressX >= 0 && now - _pressAt > kPressShowMs) {
            _pressX = _pressY = -1;
            _dirty = true;
        }
        if (_sdShowing) {
            _ackPending = false;
            return;
        }
        xSemaphoreTake(_frameLock, portMAX_DELAY);
        if (_ackPending) _ackTap();
        if (_look) _look->tick(v.type != game::RoundType::Idle && v.phase != game::Phase::Closed);
        bool changed =
            _mineContentSeq != _drawnContentSeq || (_look && _look->generation() != _lookGen);
        // The end of a glide gets its exact frame.
        if (_morphAt && now - _morphAt >= kZoneMs) _morphAt = 0, _dirty = true;
        if (_flyAt && now - _flyAt >= kZoneMs) _flyAt = 0, _dirty = true;
        if (_slideAt && now - _slideAt >= kZoneMs) _slideAt = 0, _dirty = true;
        for (Flight& f : _flights)
            if (f.at && now - f.at >= kFlightMs) f.at = 0, _dirty = true;
        if (_undoFrom && now - _undoFrom >= kUndoMs) _undoFrom = 0, _dirty = true;
        if (!_dirty && !changed && !_morphing() &&
            now - _lastDraw < (_moving(now) ? kFrameMs : kIdleFrameMs)) {
            _refreshRows(now);
            xSemaphoreGive(_frameLock);
            return;
        }
        const bool content = _mineContentSeq != _drawnContentSeq;
        const uint32_t contentAt = _mineContentAt;
        _drawnContentSeq = _mineContentSeq;
        _dirty = false;
        _lastDraw = now;
        uint32_t t0 = millis();
        _draw(v);
        uint32_t t1 = millis();
        _flush();
        uint32_t t2 = millis();
        _refreshRows(t2);
        xSemaphoreGive(_frameLock);
        _drew = true;
        _statFrames = (uint16_t)(_statFrames + 1);
        _statDrawSum = _statDrawSum + (t1 - t0);
        _statPushSum = _statPushSum + (t2 - t1);
        if (t1 - t0 > _statDrawMax) _statDrawMax = (uint16_t)(t1 - t0);
        if (t2 - t1 > _statPushMax) _statPushMax = (uint16_t)(t2 - t1);
        if (content) {
            uint32_t lag = t2 - contentAt;
            _statLags = (uint16_t)(_statLags + 1);
            _statLagSum = _statLagSum + lag;
            if (lag > _statLagMax) _statLagMax = (uint16_t)(lag > 0xFFFF ? 0xFFFF : lag);
        }
        if (_tapWaiting) {
            _tapWaiting = false;
            uint32_t lag = t2 - _tapWaitAt;
            if (lag > _statTapMax) _statTapMax = (uint16_t)(lag > 0xFFFF ? 0xFFFF : lag);
        }
    }

    void _push(const HubCmd& c) {
        portENTER_CRITICAL(&_mux);
        if (_cmdCount < sizeof(_cmds) / sizeof(_cmds[0])) _cmds[_cmdCount++] = c;
        portEXIT_CRITICAL(&_mux);
        if (c.kind == HubCmd::Kind::Device && c.a == (uint8_t)HubDevOp::Identify) {
            memcpy(_identMac, c.mac, 6);
            _identUntil = c.b ? _now + c.b * 1000u : 0;
        }
    }

    // The header shows s for kNoteMs.
    void _say(const char* s) {
        strlcpy(_note, s, sizeof(_note));
        _noteAt = _now;
    }

    // What the header says after a button sent c: the devices and the
    // console answer later or only in the room.
    void _noteFor(const HubView& v, const HubCmd& c) {
        if (c.kind == HubCmd::Kind::Call) return _say("ZURUF GESENDET");
        if (v.role == game::kHubRoleTutor && HubSync::forwards(c.kind)) {
            // A tutor hub's actions run on the main hub.
            // The Ablauf shows a change of its own in grey (#593).
            if ((c.kind != HubCmd::Kind::Device || c.a != (uint8_t)HubDevOp::Identify) &&
                !FlowIn::acts(c.kind) && c.kind != HubCmd::Kind::CardDo)
                _say("AN HAUPT-HUB");
            return;
        }
        switch (c.kind) {
            case HubCmd::Kind::Device:
                if (c.a != (uint8_t)HubDevOp::Identify) _say("GESENDET");
                return;
            case HubCmd::Kind::AllLight:
            case HubCmd::Kind::AllOff:
            case HubCmd::Kind::Remove:
            case HubCmd::Kind::Add:
            case HubCmd::Kind::Ask:
            case HubCmd::Kind::Equip:
            case HubCmd::Kind::ChargeAll:
            case HubCmd::Kind::ShowWeakest:
            case HubCmd::Kind::NetGiveAll:
                _say("GESENDET");
                return;
            case HubCmd::Kind::UpdateAll:
                return _say("UPDATE LÄUFT");
            case HubCmd::Kind::UpdStop:
                if (v.upd && v.upd->active()) _say("ANGEHALTEN");
                return;
            case HubCmd::Kind::SessionRelease:
                _say(c.b & kHubTakeBack ? "ZURÜCKGENOMMEN" : "FREIGEGEBEN");
                return;
            case HubCmd::Kind::SessionDelete:
            case HubCmd::Kind::GroupDelete:
                _say("GELÖSCHT");
                return;
            case HubCmd::Kind::Next:
            case HubCmd::Kind::Back:
                if (v.console) _say("AN KONSOLE");
                return;
            case HubCmd::Kind::PastCorrect:
            case HubCmd::Kind::PastVerdict:
            case HubCmd::Kind::LogCorrect:
                _say("KORRIGIERT");
                return;
            case HubCmd::Kind::PastStrike:
            case HubCmd::Kind::LogStrike:
                _say(c.a ? "GESTRICHEN" : "ZÄHLT WIEDER");
                return;
            default:
                return;
        }
    }

    // Seconds the device still blinks, 0 when it does not.
    uint32_t _blinkLeft(const HubDev& d) const {
        if (!_identUntil || memcmp(d.mac, _identMac, 6) != 0 || (int32_t)(_identUntil - _now) <= 0)
            return 0;
        return (_identUntil - _now + 999) / 1000;
    }

    // Opens sheet s over the open one.
    void _open(Sheet s) {
        if (_sheet != Sheet::None && _sheet != s && _depth < sizeof(_stack) / sizeof(_stack[0]))
            _stack[_depth++] = _sheet;
        _sheet = s;
        _drop = 0;
    }

    // Back to the sheet under the open one, or to the page.
    void _closeSheet() { _sheet = _depth ? _stack[--_depth] : Sheet::None; }

    // Einstellungen or a sheet opened from it: the gear's menu covers the
    // strip and the tabs (owner, 2026-12-15).
    bool _inSettings() const {
        auto sets = [](Sheet s) { return s == Sheet::Settings || s == Sheet::Info; };
        if (sets(_sheet) || (_sheet == Sheet::Confirm && sets(_confirmBack))) return true;
        for (uint8_t i = 0; i < _depth; i++)
            if (sets(_stack[i])) return true;
        return false;
    }

    // Closes Einstellungen and every sheet opened from it (the gear again).
    void _leaveSettings() {
        while (_inSettings()) {
            if (_sheet == Sheet::Pair) _push(_cmd(HubCmd::Kind::PairStop));
            if (_sheet == Sheet::Join) _push(_cmd(HubCmd::Kind::JoinStop));
            if (_sheet == Sheet::Confirm)
                _sheet = _confirmBack;
            else
                _closeSheet();
        }
    }

    // The key guide for a Presenter-Buzzer just set up (#620).
    void _openKeys(const uint8_t* mac) {
        memcpy(_keysMac, mac, 6);
        _keysNew = true;
        _open(Sheet::TeacherKeys);
    }

    // Closes every sheet of the teacher flow (add, list, random, pairing).
    void _leaveTeacherFlow() {
        while (_depth && (_stack[_depth - 1] == Sheet::TeacherAdd ||
                          _stack[_depth - 1] == Sheet::TeacherList ||
                          _stack[_depth - 1] == Sheet::TeacherRandom))
            _depth--;
        _closeSheet();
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
        if (_actAt && now - _actAt < kTapQuietMs) return;
        for (int i = _hitCount - 1; i >= 0; i--) {
            const Hit& h = _hits[i];
            if (x < h.x || y < h.y || x >= h.x + h.w || y >= h.y + h.h) continue;
            _pressX = x;
            _pressY = y;
            _pressAt = now;
            _actAt = now;
            _ackX = h.x;
            _ackY = h.y;
            _ackW = h.w;
            _ackH = h.h;
            _ackPending = true;
            _act(v, h);
            return;
        }
    }

    // The device or hub whose card or sheet is open.
    const HubDev* _sel(const HubView& v) const {
        if (!_selValid) return nullptr;
        return v.anyByMac(_selMac);
    }

    void _act(const HubView& v, const Hit& h) {
        switch (h.act) {
            case Act::Zone:
                _makeBig((Zone)h.a);
                _sheet = Sheet::None;
                _depth = 0;
                _drop = 0;
                return;
            case Act::Cmd:
                _push(h.cmd);
                _noteFor(v, h.cmd);
                _startFly(h.cmd);
                if (_sheet == Sheet::Confirm) _sheet = _confirmBack;
                // Freed from the quiz list: the quiz starts with them, or a
                // running quiz goes on with them (2).
                if (h.cmd.kind == HubCmd::Kind::QuizReset && h.cmd.b == 1) {
                    _push(_cmd(HubCmd::Kind::QuizStart, h.cmd.a));
                    _sheet = Sheet::None;
                    _depth = 0;
                    _makeBig(Zone::Now);
                }
                if (h.cmd.kind == HubCmd::Kind::QuizReset && h.cmd.b == 2)
                    _push(_cmd(HubCmd::Kind::QuizCat, h.cmd.a));
                if (h.cmd.kind == HubCmd::Kind::QuizCat ||
                    (h.cmd.kind == HubCmd::Kind::QuizReset && h.cmd.b == 2)) {
                    _sheet = Sheet::None;
                    _depth = 0;
                    _makeBig(Zone::Flow);
                }
                if (h.cmd.kind == HubCmd::Kind::PairStop) {
                    // Done: what the new Presenter-Buzzer's keys do (#620).
                    const bool done =
                        v.pairDone && v.pairBestDev >= 0 && v.pairBestDev < v.devCount;
                    _leaveTeacherFlow();
                    if (done) _openKeys(v.dev[v.pairBestDev].mac);
                }
                if (h.cmd.kind == HubCmd::Kind::CardDo) _cardTapped(v, h.cmd);
                if (h.cmd.kind == HubCmd::Kind::JoinStop) _closeSheet();
                if (h.cmd.kind == HubCmd::Kind::Call) _closeSheet();
                if (h.cmd.kind == HubCmd::Kind::SessionEnd ||
                    h.cmd.kind == HubCmd::Kind::QuizStop) {
                    _sheet = Sheet::None;
                    _depth = 0;
                }
                // A choice closes its list, a step keeps it open.
                if ((h.cmd.kind == HubCmd::Kind::RoundSet && h.cmd.a != 4) ||
                    ((h.cmd.kind == HubCmd::Kind::AllSet || h.cmd.kind == HubCmd::Kind::DevSet) &&
                     h.cmd.a == 2))
                    _drop = 0;
                // Entfernen keeps the card for Rückgängig; any other change
                // of the flow lets it go.
                if (h.cmd.kind == HubCmd::Kind::PlanMove && h.cmd.b == 2 && h.cmd.a < v.planCount) {
                    _undoStep = v.plan[h.cmd.a];
                    _undoSet = v.planSet[h.cmd.a];
                    _undoAt = h.cmd.a;
                    _undoId = h.cmd.mac[0];
                    _undoFrom = _now ? _now : 1;
                    _tlShift = -1;
                } else if (h.cmd.kind == HubCmd::Kind::PlanMove ||
                           h.cmd.kind == HubCmd::Kind::PlanAdd ||
                           h.cmd.kind == HubCmd::Kind::PlanEdit ||
                           h.cmd.kind == HubCmd::Kind::PlanGo) {
                    _undoFrom = 0;
                }
                // Früher, Später and Als Nächstes keep the step picked where it
                // went, so it moves on with the next tap (owner, 2026-12-19):
                // _followPlan goes along by its id.
                if (h.cmd.kind == HubCmd::Kind::PlanMove && h.cmd.b != 2) {
                    if (h.cmd.b == 3) _tlShift = -1;
                } else if (h.cmd.kind == HubCmd::Kind::PlanEdit) {
                    if (_sheet == Sheet::PlanPick) _closeSheet();
                    _planAt = kPlanEnd;
                    _planAtId = 0;
                } else if (h.cmd.kind == HubCmd::Kind::PlanAdd ||
                           h.cmd.kind == HubCmd::Kind::PlanMove ||
                           h.cmd.kind == HubCmd::Kind::PlanGo) {
                    _planSel = _pastSel = 0xFF;
                    if (_sheet == Sheet::PlanPick) _closeSheet();
                    if (_sheet == Sheet::RoundPick) {
                        // Tutor-Hub: a Zufallsfrage from "Aktion wählen".
                        _closeSheet();
                        _makeBig(Zone::Flow);
                    }
                    // A new step goes to the end of the Zeitstrahl, or next
                    // to the Marke: show it.
                    if (h.cmd.kind == HubCmd::Kind::PlanAdd)
                        _tlShift = (h.cmd.b & 1) ? -1 : INT16_MAX;
                    // Rückgängig: the card back at its place, picked.
                    if (h.cmd.kind == HubCmd::Kind::PlanAdd && PlanAddArg::at(h.cmd.b) != 0xFF) {
                        _planSel = PlanAddArg::at(h.cmd.b);
                        _planSelId = 0;
                        _planNew = (uint8_t)(v.planCount + 1);
                        _tlShift = -1;
                    }
                    _planAt = kPlanEnd;
                    _planAtId = 0;
                }
                // Whatever starts a round here makes Jetzt groß (owner,
                // 2026-12-19): Stellen and Nochmal on Ablauf too. The
                // console's Zurück and Weiter leave the zones.
                if (h.cmd.kind == HubCmd::Kind::QuizStart ||
                    h.cmd.kind == HubCmd::Kind::PickStart ||
                    h.cmd.kind == HubCmd::Kind::RoundStart || h.cmd.kind == HubCmd::Kind::PlanGo ||
                    h.cmd.kind == HubCmd::Kind::QuizNext || h.cmd.kind == HubCmd::Kind::Practice ||
                    h.cmd.kind == HubCmd::Kind::MeetAsk) {
                    _sheet = Sheet::None;
                    _depth = 0;
                    _makeBig(Zone::Now);
                    _drop = 0;
                }
                if (h.cmd.kind == HubCmd::Kind::MeetPick) _meetList = false;
                if (h.cmd.kind == HubCmd::Kind::AsideEnd && !h.cmd.a) _asidePage = AsidePage::Menu;
                if (h.cmd.kind == HubCmd::Kind::GroupPick) {
                    _closeSheet();
                    // Picked from Protokoll: its list follows the group (#622).
                    if (_sheet == Sheet::Sessions) {
                        _push(_cmd(HubCmd::Kind::Sessions, h.cmd.a));
                        _sessPage = 0;
                    }
                }
                // A deleted group: back to the list.
                if (h.cmd.kind == HubCmd::Kind::GroupDelete && _sheet == Sheet::GroupEdit)
                    _closeSheet();
                if (h.cmd.kind == HubCmd::Kind::PastVerdict) _fixWho = 0;
                if (h.cmd.kind == HubCmd::Kind::Verdict || h.cmd.kind == HubCmd::Kind::VerdictBack)
                    _askWho = 0;
                if (h.cmd.kind == HubCmd::Kind::NetSetup) _open(Sheet::Net);
                // Where the update stands (the question closed above).
                if (h.cmd.kind == HubCmd::Kind::UpdateAll) {
                    _updPage = 0;
                    if (_sheet != Sheet::Firmware) _open(Sheet::Firmware);
                }
                if (h.cmd.kind == HubCmd::Kind::Reset) _resetGoes((HubReset)h.cmd.a);
                if (h.cmd.kind == HubCmd::Kind::CardToLaptop) _driveTold = true;
                // Deleted from "Sitzung beendet" or Mitnehmen: nothing of it
                // stays open.
                if (h.cmd.kind == HubCmd::Kind::SessionDelete) _leaveOne();
                if (h.cmd.kind == HubCmd::Kind::PowerOff) _pwrOffSent = true;
                if (h.cmd.kind == HubCmd::Kind::SessionStart && _sheet == Sheet::End) {
                    _sheet = Sheet::None;
                    _depth = 0;
                    _makeBig(Zone::Now);
                }
                // No date: asked once, over the session that starts.
                if (h.cmd.kind == HubCmd::Kind::SessionStart && !v.clock && !_clkAsked &&
                    v.groupCard) {
                    _clkAsked = true;
                    _open(Sheet::Clock);
                    _clockOpens(v, true);
                }
                if (h.cmd.kind == HubCmd::Kind::ShowWeakest)
                    _weakUntil = _now + (uint32_t)h.cmd.b * 1000;
                return;
            case Act::Sheet:
                if ((Sheet)h.a == Sheet::Settings && _inSettings()) {
                    _leaveSettings();
                    return;
                }
                if (_zonesOn && ((Sheet)h.a == Sheet::Settings || (Sheet)h.a == Sheet::Session))
                    _slideAt = _now ? _now : 1;
                // The pairing under it stops; going back starts it again.
                if ((Sheet)h.a == Sheet::Move && _sheet == Sheet::Join)
                    _push(_cmd(HubCmd::Kind::JoinStop));
                _open((Sheet)h.a);
                if (_sheet == Sheet::Quiz) _quizPage = 0;
                if (_sheet == Sheet::Meet) {
                    _meetList = false;
                    _push(_cmd(HubCmd::Kind::MeetPick, v.meetWhen, v.meetCat));
                }
                if (_sheet == Sheet::Aside) _asideOpens(v);
                if (_sheet == Sheet::Console) _setPage = 0;
                if (_sheet == Sheet::Settings) _setsPage = 0;
                if (_sheet == Sheet::Clock) _clockOpens(v, false);
                if (_sheet == Sheet::Diag) _diagGoes(v);
                if (_sheet == Sheet::Group) _groupPage = _groupPageOf(v);
                if (_sheet == Sheet::Reset) {
                    _resetBad = false;
                    _resetCount();
                }
                if (_sheet == Sheet::Pair) _push(_cmd(HubCmd::Kind::PairStart));
                if (_sheet == Sheet::Join) _push(_cmd(HubCmd::Kind::JoinStart));
                if (_sheet == Sheet::Move) _movePage = 0;
                if (_sheet == Sheet::TeacherRandom) _randomTeacher(v);
                if (_sheet == Sheet::TeacherKeys) _keysNew = false;
                if (_sheet == Sheet::Rounds) {
                    _fixSaved = _fixKept = false;
                    _roundsPage = 0;
                }
                if (_sheet == Sheet::Standing) _endPage = 0;
                if (_sheet == Sheet::End && v.end) _setEnd(*v.end, v.endLevel);
                if (_sheet == Sheet::Events) {
                    _eventPage = 0;
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Trace, 0, _selMac));
                }
                if (_sheet == Sheet::TeacherList) {
                    _selValid = false;
                    _devPage = 0;
                }
                return;
            case Act::Pause:
                if (v.paused)
                    _closeAll();
                else if (v.session)
                    _push(_cmd(HubCmd::Kind::Pause, 1));
                else if (_sheet == Sheet::Guide)
                    _closeSheet();
                else
                    _open(Sheet::Guide);
                return;
            case Act::Close:
                _drop = 0;
                if ((_sheet == Sheet::CardOpen || _sheet == Sheet::CardAdd) && _cardFrom) {
                    _cardFrom = 0;
                    return;
                }
                if (_sheet == Sheet::Meet && _meetList) {
                    _meetList = false;
                    return;
                }
                if (_sheet == Sheet::Aside && _asidePage != AsidePage::Menu) {
                    _asideLeave();
                    _asidePage = AsidePage::Menu;
                    return;
                }
                if (_sheet == Sheet::Pair) _push(_cmd(HubCmd::Kind::PairStop));
                if (_sheet == Sheet::Join) _push(_cmd(HubCmd::Kind::JoinStop));
                if (_sheet == Sheet::Wlan) _push(_wlanCmd(WlanAct::Discard));
                if (_sheet == Sheet::Take) return _closeTake();
                if (_sheet == Sheet::Confirm) {
                    _sheet = _confirmBack;
                    return;
                }
                {
                    const bool move = _sheet == Sheet::Move;
                    _closeSheet();
                    if (move && _sheet == Sheet::Join) _push(_cmd(HubCmd::Kind::JoinStart));
                }
                return;
            case Act::Dev:
            case Act::Card:
                memcpy(_selMac, v.dev[h.a].mac, 6);
                _selValid = true;
                if (h.act == Act::Card) {
                    // From the strip: the card over Geräte groß.
                    _makeBig(Zone::Devices);
                    _sheet = Sheet::None;
                    _depth = 0;
                }
                _open(Sheet::Device);
                if (!v.dev[h.a].detailsKnown)
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Info, 0, v.dev[h.a].mac));
                return;
            case Act::HubDev:
                memcpy(_selMac, v.hubs[h.a].mac, 6);
                _selValid = true;
                _open(Sheet::Device);
                if (!v.hubs[h.a].detailsKnown)
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Info, 0, v.hubs[h.a].mac));
                return;
            case Act::DevPage:
                _devPage = h.a;
                return;
            case Act::TlPage:
                _swipe(Swipe::Flow, h.a ? 1 : -1);
                return;
            case Act::GroupPage:
                _groupPage = h.a;
                _groupFollowUntil = 0;
                return;
            case Act::QuizPage:
                _quizPage = h.a;
                return;
            case Act::MeetCats:
                _meetList = h.a != 0;
                _meetPage = 0;
                return;
            case Act::MeetPage:
                _meetPage = h.a;
                return;
            case Act::CardSel:
            case Act::CardOpen:
            case Act::CardAsk:
            case Act::CardAdd:
            case Act::CardPick:
            case Act::CardPage:
                return _cardAct(v, h.act, h.a);
            case Act::Start:
                return _startAct(v, (StartDo)(h.a >> 4), h.a & 0xF);
            case Act::AsidePage:
                _asideTo(v, (AsidePage)h.a);
                return;
            case Act::AsidePick:
                _push(_cmd(HubCmd::Kind::AsidePick, h.a));
                return;
            case Act::AsideSet:
                (h.a & 0x10 ? _asideMin : _asideGroups) = h.a & 0x0F;
                return;
            case Act::AsideDone:
                _push(_cmd(h.a ? HubCmd::Kind::AsideStop : HubCmd::Kind::AsideSeen));
                _asidePage = AsidePage::Menu;
                _closeAll();
                return;
            case Act::SetPage:
                _setPage = h.a;
                return;
            case Act::SetsPage:
                _setsPage = h.a;
                return;
            case Act::UpdPage:
                _updPage = h.a;
                return;
            case Act::Log:
                // "Protokoll" on Sitzung (owner, 2026-12-16, #622): the
                // picked group's sessions, each with what it played.
                _push(_cmd(HubCmd::Kind::Sessions, v.groupAt >= 0 ? (uint8_t)v.groupAt : 0xFF));
                _sessPage = 0;
                _open(Sheet::Sessions);
                return;
            case Act::CallOk:
                _callSeen = v.callNo;
                return;
            case Act::SetInfo:
                if (!v.settings || h.a >= v.settings->count) return;
                strlcpy(_setInfoKey, v.settings->item[h.a].key, sizeof(_setInfoKey));
                _open(Sheet::SetInfo);
                return;
            case Act::WeakCount:
                _weakN = h.a;
                return;
            case Act::Drop:
                if (h.a != 0xFF) _drop = h.a && h.a != _drop ? h.a : 0;
                return;
            case Act::CatVar: {
                const uint8_t i = (uint8_t)(h.a / 2) & 3, n = _cats()[i].n;
                _catVar[i] = (uint8_t)((_catVar[i] % n + ((h.a & 1) ? 1 : n - 1)) % n);
                return;
            }
            case Act::QRow:
                if (h.a >= 2 && h.a <= 4) {
                    _qAnswers = h.a;
                } else if (h.a == 8 || h.a == 9) {
                    _qRight = (uint8_t)(h.a - 8);
                } else if ((h.a == 16 + 1 || h.a == 16 + kHubVotesEach) && !_qRight) {
                    _qVotes = (uint8_t)(h.a - 16);
                }
                return;
            case Act::PlanSel:
                _planSel = _planSel == h.a ? 0xFF : h.a;
                _planSelId = _planSel < v.planCount ? v.planId[_planSel] : 0;
                _planNew = 0;
                _pastSel = 0xFF;
                return;
            case Act::PastSel:
                _pastSel = _pastSel == h.a ? 0xFF : h.a;
                _planSel = 0xFF;
                _cardSel = 0;
                return;
            case Act::RoundsPage:
                _roundsPage = h.a;
                return;
            case Act::SessOpen:
                _openSaved(v, h.a);
                return;
            case Act::PastOpen:
            case Act::PastFix: {
                // From Ablauf: a round of the running session.
                if (_sheet != Sheet::Rounds && _sheet != Sheet::Result)
                    _fixSaved = _fixKept = false;
                uint8_t n;
                const PastRound* r = _fixList(v, n);
                if (h.a >= n) return;
                _fixRound = _fixSaved ? h.a : r[h.a].round;
                _fixMask = _fixWas = r[h.a].rights;
                _fixWho = 0;
                if (h.act == Act::PastOpen)
                    _push(_cmd(HubCmd::Kind::LogRound, _fixSaved, _fixRound));
                _open(h.act == Act::PastOpen ? Sheet::Result : Sheet::Round);
                return;
            }
            case Act::EndRounds:
                if (h.a != 0xFF) return _openSaved(v, h.a);
                _fixSaved = false;
                _fixKept = true;
                _roundsPage = 0;
                _open(Sheet::Rounds);
                return;
            case Act::EndPage:
                _endPage = h.a;
                return;
            case Act::TakeOpen:
                _openTake(v, h.a);
                return;
            case Act::TakeAgain:
                _takeAt = 0;
                return;
            case Act::TakeTold:
                _driveTold = true;
                return;
            case Act::TakeBack:
                _push(_cmd(HubCmd::Kind::SdRemount));
                _takeAway = true;
                _one.askedAt = 0;
                _one.asks = 0;
                return;
            case Act::Keep:
                _say("BEHALTEN");
                _leaveOne();
                return;
            case Act::FixMark:
                _fixMask ^= (uint8_t)(1u << (h.a - 1));
                return;
            case Act::FixWho:
                if (const PastRound* r = _fixPast(v))
                    if (h.a < r->orderCount) _fixWho = _fixWho == r->order[h.a] ? 0 : r->order[h.a];
                return;
            case Act::RaceAsk:
                _askRound = v.round;
                if (h.a < v.orderCount) _askWho = v.order[h.a];
                return;
            case Act::PlanOpen:
                _planAt = h.a;
                _planAtId = h.a < v.planCount ? v.planId[h.a] : 0;
                _pSet = 0;
                if (h.a < v.planCount) {
                    // Ändern: the sheet starts with the card as it is.
                    _pSet = v.planSet[h.a];
                    const uint8_t step = v.plan[h.a];
                    if (step != kHubPlanRandom) {
                        const uint8_t p = step & kHubPresetMask;
                        _qAnswers = p == (uint8_t)HubPreset::Choice4   ? 4
                                    : p == (uint8_t)HubPreset::Choice3 ? 3
                                                                       : 2;
                        _qRight = (step & kHubQuiz) ? 1 : 0;
                        _qVotes = (step & kHubVotes) ? kHubVotesEach : 1;
                    }
                }
                _open(Sheet::PlanPick);
                return;
            case Act::PlanSetPick: {
                uint8_t a = PlanSet::anon(_pSet), t = PlanSet::time(_pSet),
                        r = PlanSet::reveal(_pSet);
                const uint8_t field = (uint8_t)(h.a >> 4), val = (uint8_t)(h.a & 0x0F);
                if (field == 0) a = val;
                if (field == 1) t = val;
                if (field == 2) r = val;
                _pSet = PlanSet::make(a, t, r);
                _drop = 0;
                return;
            }
            case Act::Confirm:
                _confirmBack = _sheet;
                _confirmCmd = h.cmd;
                _sheet = Sheet::Confirm;
                _confirmTexts(v, h.cmd);
                return;
            case Act::ClockStep:
                _clockStep(h.a);
                _clkHeld = h.a;
                _clkHoldAt = _now + kClockHoldMs;
                _actAt = 0;  // nothing under the finger changes: tap on at once
                return;
            case Act::ClockSet:
                _clockSend();
                return;
            case Act::Hold:
                _resetHoldAt = _now ? _now : 1;
                return;
            case Act::Bright: {
                _brightness = h.a;
                _board.setBacklight(kBrightness[_brightness]);
                Preferences p;
                if (p.begin(kNvs, false)) {
                    p.putUChar("bright", _brightness);
                    p.end();
                }
                return;
            }
            case Act::Turn: {
                _setScreen(h.a != 0);
                Preferences p;
                if (p.begin(kNvs, false)) {
                    p.putUChar("land", _land ? 1 : 0);
                    p.end();
                }
                return;
            }
            case Act::AllSort:
                _allSort = (AllSort)h.a;
                _allPage = 0;
                return;
            case Act::AllPick:
                if (h.a < v.devCount) _togglePick(v.dev[h.a].mac);
                return;
            case Act::AllPickAll:
                _pickedN = 0;
                if (h.a)
                    for (uint8_t i = 0; i < v.devCount; i++)
                        if (v.dev[i].state != HubDev::State::Gone) _togglePick(v.dev[i].mac);
                return;
            case Act::AllPage:
                _allPage = h.a;
                return;
            case Act::MovePage:
                _movePage = h.a;
                return;
            case Act::PickedDo:
                _pickedDo(v, h.a);
                return;
            case Act::BatShow: {
                _batTime = h.a != 0;
                Preferences p;
                if (p.begin(kNvs, false)) {
                    p.putUChar("battime", _batTime ? 1 : 0);
                    p.end();
                }
                return;
            }
            case Act::GroupEdit:
                // A level's name, sessions and subgroups; the pick stays.
                _push(_cmd(HubCmd::Kind::Sessions, h.a));
                _editAt = h.a;
                _editUntil = _now + kEditWaitMs;
                _sessPage = 0;
                _open(Sheet::GroupEdit);
                return;
            case Act::SessPage:
                _sessPage = h.a;
                return;
            case Act::EventPage:
                _eventPage = h.a;
                return;
            case Act::KbOpen: {
                // From the edit sheet about that level, from the list about
                // the picked one.
                int16_t at = _sheet == Sheet::GroupEdit ? _editLevel(v) : v.groupAt;
                if (at >= v.groupCount) at = -1;
                _kbFor = (Kb)h.a;
                _kbLayer = KeyLayer::Letters;
                _kb[0] = 0;
                if (_kbFor == Kb::HubName) {
                    strlcpy(_kb, v.selfName, sizeof(_kb));
                } else if (_kbFor == Kb::Rename) {
                    if (at < 0) return;
                    _kbLevel = at;
                    strlcpy(_kb, v.groups[at], sizeof(_kb));
                } else {
                    _kbOffer = at >= 0 && v.groupDepth[at] + 1 < HubGroups::kDepth ? at : -1;
                    _kbParent = _sheet == Sheet::GroupEdit ? _kbOffer : -1;
                }
                _kbShift = !_kb[0];
                _open(Sheet::Keyboard);
                return;
            }
            case Act::Key:
                _kbKey(h.a);
                return;
            case Act::KbWhere:
                _kbParent = h.a ? _kbOffer : -1;
                return;
            case Act::WlanOpen:
            case Act::WlanScan:
            case Act::WlanPage:
            case Act::WlanPick:
            case Act::WlanOther:
            case Act::WlanPass:
            case Act::WlanUse:
                return _wlanAct(v, h.act, h.a);
            case Act::KbDone: {
                if (_kbFor == Kb::WlanName || _kbFor == Kb::WlanPass) return _wlanTyped();
                char name[sizeof(_kb)];
                _trimmed(_kb, name, sizeof(name));
                if (_kbFor == Kb::HubName) {
                    if (strcmp(name, v.selfName) != 0 && _kbCheck(v, name) == 0) {
                        portENTER_CRITICAL(&_mux);
                        strlcpy(_textOut, name, sizeof(_textOut));
                        portEXIT_CRITICAL(&_mux);
                        _push(_cmd(HubCmd::Kind::HubName));
                        _say("UMBENANNT");
                    }
                    _closeSheet();
                    return;
                }
                const bool rename = _kbFor == Kb::Rename;
                bool same = rename && _kbLevel >= 0 && _kbLevel < v.groupCount &&
                            strcmp(name, v.groups[_kbLevel]) == 0;
                if (!same && _kbCheck(v, name) == 0) {
                    portENTER_CRITICAL(&_mux);
                    strlcpy(_textOut, name, sizeof(_textOut));
                    portEXIT_CRITICAL(&_mux);
                    if (rename) {
                        _push(_cmd(HubCmd::Kind::GroupRename, (uint8_t)_kbLevel));
                        _editUntil = 0;  // the sheet follows the renamed level
                        _say("UMBENANNT");
                    } else {
                        _push(_cmd(HubCmd::Kind::GroupNew,
                                   _kbParent < 0 ? 0xFF : (uint8_t)_kbParent));
                        _groupFollowUntil = _now + kEditWaitMs;
                        _say("ANGELEGT");
                    }
                }
                _closeSheet();
                // A new group shows in the list, picked.
                if (!rename && _sheet == Sheet::GroupEdit) _closeSheet();
                return;
            }
            case Act::LagePick:
                if (const HubDev* d = _sel(v)) {
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Lage, h.a, d->mac));
                    _say("GESENDET");
                }
                _closeSheet();
                return;
            case Act::TeacherPick:
                memcpy(_selMac, v.dev[h.a].mac, 6);
                _selValid = true;
                _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, kIdentifyS,
                           v.dev[h.a].mac));
                return;
            case Act::TeacherSet: {
                const HubDev* d = _sel(v);
                if (d) {
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Role, 1, d->mac));
                    _push(_cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, 0, d->mac));
                    _say("GESENDET");
                }
                _sheet = Sheet::TeacherList;  // leaves the list and what is under it
                _leaveTeacherFlow();
                if (d) _openKeys(d->mac);  // what its keys do (#620)
                return;
            }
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
        _confirmWlan = false;
        char who[28] = "";
        if (const HubDev* d = v.anyByMac(c.mac)) _who(*d, who, sizeof(who));
        switch (c.kind) {
            case HubCmd::Kind::SessionEnd:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Sitzung beenden?");
                snprintf(_confirmText, sizeof(_confirmText),
                         v.consoleWaits
                             ? "Alle Geräte verlassen die Sitzung %c. Danach übernimmt der Laptop."
                             : "Alle Geräte verlassen die Sitzung %c.",
                         game::room::letter(v.roomColor));
                snprintf(_confirmKey, sizeof(_confirmKey), "Beenden");
                return;
            case HubCmd::Kind::Add: {
                // From another room (owner, 2026-12-10).
                const HubDev* d = v.byMac(c.mac);
                char where[40];
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s herholen?", who);
                if (d && d->state == HubDev::State::Elsewhere && d->room < v.roomCount)
                    snprintf(where, sizeof(where), "bei %s", v.rooms[d->room].name);
                else
                    strlcpy(where, "woanders", sizeof(where));
                snprintf(_confirmText, sizeof(_confirmText),
                         "Es spielt gerade %s. Es verlässt die Sitzung dort und kommt in diese.",
                         where);
                snprintf(_confirmKey, sizeof(_confirmKey), "Herholen");
                return;
            }
            case HubCmd::Kind::Remove:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s rausnehmen?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "Es verlässt die Sitzung und startet neu.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Rausnehmen");
                return;
            case HubCmd::Kind::QuizReset: {
                // Owner, 2026-12-08: say what "Fragen freigeben" does. It frees the
                // played questions at this group, also after a restart.
                const HubView::QuizCat* cat = c.a == HubView::kQuizAll ? &v.quizAll : nullptr;
                for (uint8_t i = 0; !cat && i < v.quizCatCount; i++)
                    if (v.quizCats[i].id == c.a) cat = &v.quizCats[i];
                uint16_t played = cat && cat->total > cat->open ? cat->total - cat->open : 0;
                char what[80], at[48];
                if (c.a == HubView::kQuizAll)
                    strlcpy(at, "aller Kategorien", sizeof(at));
                else
                    snprintf(at, sizeof(at), "der Kategorie %s", cat ? cat->name : "");
                if (played == 1)
                    snprintf(what, sizeof(what), "die gespielte Frage %s", at);
                else
                    snprintf(what, sizeof(what), "die %u gespielten Fragen %s", played, at);
                const char* leaf = strrchr(v.group, '/');
                const char* then = c.b == 1 ? " Danach startet das Quiz." : "";
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Fragen wieder freigeben?");
                if (v.group[0])
                    snprintf(_confirmText, sizeof(_confirmText),
                             "In der Gruppe %s kommen %s wieder, dauerhaft. Andere Gruppen "
                             "bleiben, wie sie sind, die Sitzungen auch.%s",
                             leaf ? leaf + 1 : v.group, what, then);
                else
                    snprintf(_confirmText, sizeof(_confirmText),
                             "Für Sitzungen ohne Gruppe kommen %s wieder, dauerhaft. Die Gruppen "
                             "bleiben, wie sie sind, die Sitzungen auch.%s",
                             what, then);
                snprintf(_confirmKey, sizeof(_confirmKey), "Freigeben");
                return;
            }
            case HubCmd::Kind::SessionDelete: {
                char when[40], what[96];
                const uint8_t i = (uint8_t)c.b;
                const bool on = i < v.sessCount;
                HubSessionText::label(on ? v.sessName[i] : "", when, sizeof(when), what,
                                      sizeof(what));
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Sitzung löschen?");
                HubSessionText::remove(when, on ? v.sessPlayed[i] : 0, on && v.sessReleased[i],
                                       _confirmText, sizeof(_confirmText));
                snprintf(_confirmKey, sizeof(_confirmKey), "Löschen");
                return;
            }
            case HubCmd::Kind::SessionRelease: {
                // Owner, 2026-12-12: what a computer gets of the logs.
                char when[40], what[96];
                const uint8_t i = (uint8_t)c.b;
                HubSessionText::label(i < v.sessCount ? v.sessName[i] : "", when, sizeof(when),
                                      what, sizeof(what));
                const uint8_t is = i < v.sessCount ? v.sessReleased[i] : 0;
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s",
                         c.b & kHubTakeBack ? "Freigabe zurücknehmen?"
                         : is               ? "Ergebnis neu freigeben?"
                                            : "Ergebnis freigeben?");
                snprintf(_confirmText, sizeof(_confirmText), "%s. %s", when,
                         c.b & kHubTakeBack
                             ? "Die Tabelle verschwindet aus dem Ordner ergebnisse. Das Protokoll "
                               "bleibt auf dem Hub."
                         : is ? "Im Protokoll stehen neue Zeilen. Die Tabelle im Ordner ergebnisse "
                                "wird ersetzt."
                              : "Die Tabelle mit den Runden kommt in den Ordner ergebnisse für den "
                                "Laptop. Anonyme Runden stehen nur als Summen darin.");
                snprintf(_confirmKey, sizeof(_confirmKey), "%s",
                         c.b & kHubTakeBack ? "Zurücknehmen" : "Freigeben");
                return;
            }
            case HubCmd::Kind::Reset:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s?", _resetName((HubReset)c.a));
                HubResetText::ask((HubReset)c.a, v.stock, _confirmText, sizeof(_confirmText));
                snprintf(_confirmKey, sizeof(_confirmKey), "Löschen");
                return;
            case HubCmd::Kind::NetGiveAll:
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Alle Netz verlassen?");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Die Geräte in Reichweite verlassen dieses Funknetz und starten neu. Der "
                         "nächste Hub nimmt sie auf: Einstellungen, Funknetz.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Netz verlassen");
                return;
            case HubCmd::Kind::CardToLaptop:
                // A card with one part (CardLayout.h), said once.
                snprintf(_confirmTitle, sizeof(_confirmTitle), "SD-Karte an den Laptop?");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Auf dieser SD-Karte sieht der Laptop auch alte Protokolle. Er kann nur "
                         "lesen. Nach dem Auswerfen hat der Hub sie wieder.");
                snprintf(_confirmKey, sizeof(_confirmKey), "An Laptop");
                return;
            case HubCmd::Kind::GroupDelete: {
                int16_t at = c.a < v.groupCount ? c.a : -1;
                int16_t up = at >= 0 ? _parentOf(v, at) : -1;
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s löschen?",
                         at >= 0 ? v.groups[at] : "");
                char then[64] = "";
                if (at >= 0 && at == v.groupAt)
                    snprintf(then, sizeof(then), " Danach ist %s gewählt.",
                             up >= 0 ? v.groups[up] : "Ohne Gruppe");
                if (v.sessTotal == 1)
                    snprintf(_confirmText, sizeof(_confirmText),
                             "Ihre Sitzung und das Protokoll werden mitgelöscht.%s", then);
                else if (v.sessTotal)
                    snprintf(_confirmText, sizeof(_confirmText),
                             "Ihre %u Sitzungen und die Protokolle werden mitgelöscht.%s",
                             v.sessTotal, then);
                else
                    snprintf(_confirmText, sizeof(_confirmText), "Sie hat keine Sitzungen.%s",
                             then);
                snprintf(_confirmKey, sizeof(_confirmKey), "Löschen");
                return;
            }
            case HubCmd::Kind::UpdateAll: {
                char nv[24];
                fwver::format(v.newest, nv, sizeof(nv));
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Alle aktualisieren?");
                // #623: one device by its name; this hub counts too.
                const UpdState u = _updState(v);
                if (u.outdated == 1)
                    snprintf(_confirmText, sizeof(_confirmText),
                             "%s holt %s über das WLAN und startet neu.", u.first, nv);
                else
                    snprintf(_confirmText, sizeof(_confirmText),
                             "%u Geräte holen %s über das WLAN und starten neu, höchstens drei "
                             "gleichzeitig.%s",
                             u.outdated, nv, u.self ? " Dieser Hub kommt zuletzt." : "");
                snprintf(_confirmKey, sizeof(_confirmKey), "Aktualisieren");
                _wlanBeforeUpdate(v);
                return;
            }
            case HubCmd::Kind::Wlan: {  // Vergessen
                const bool known = v.wlan && c.b < v.wlan->stored;
                snprintf(_confirmTitle, sizeof(_confirmTitle), "WLAN vergessen?");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Der Hub löscht %s und das Passwort. Die Geräte behalten es, bis du ihnen "
                         "wieder etwas gibst.",
                         known ? v.wlan->names[c.b] : "das WLAN");
                snprintf(_confirmKey, sizeof(_confirmKey), "Vergessen");
                return;
            }
            case HubCmd::Kind::AsideEnd:
                strlcpy(_confirmTitle, "Feedback verwerfen?", sizeof(_confirmTitle));
                strlcpy(_confirmText,
                        "Die Zahlen werden gelöscht, und die Buzzer sind wieder frei.",
                        sizeof(_confirmText));
                strlcpy(_confirmKey, "Verwerfen", sizeof(_confirmKey));
                return;
            case HubCmd::Kind::NetRekey:
                // #586: a new key for the kit, for example after lending it out.
                snprintf(_confirmTitle, sizeof(_confirmTitle), "Neues Netz für alle?");
                snprintf(_confirmText, sizeof(_confirmText),
                         "Alle eingeschalteten Geräte in Reichweite bekommen einen neuen "
                         "Schlüssel und wechseln in 11 Sekunden mit dem Hub. Geräte, die aus "
                         "oder außer Reichweite sind, bleiben im alten Netz. Buzzer nimmst du "
                         "danach mit „Buzzer eines anderen Hubs“ wieder auf.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Neues Netz");
                return;
            case HubCmd::Kind::Role:
                // Several hubs (docs/hub.md): one main hub, the others tutor hubs.
                if (c.a == game::kHubRoleTutor) {
                    snprintf(_confirmTitle, sizeof(_confirmTitle), "Zum Tutor-Hub machen?");
                    snprintf(_confirmText, sizeof(_confirmText),
                             "Er zeigt die Sitzung des Haupt-Hubs und schickt seine Aktionen "
                             "dorthin.");
                    snprintf(_confirmKey, sizeof(_confirmKey), "Tutor-Hub");
                } else {
                    snprintf(_confirmTitle, sizeof(_confirmTitle), "Zum Haupt-Hub machen?");
                    if (v.mainHeard)
                        snprintf(_confirmText, sizeof(_confirmText),
                                 "Im Raum ist schon Haupt-Hub %s. Mach den danach zum "
                                 "Tutor-Hub.",
                                 v.mainName);
                    else
                        snprintf(_confirmText, sizeof(_confirmText),
                                 "Er startet Sitzungen und prüft das Funknetz. Nur einer je Raum.");
                    snprintf(_confirmKey, sizeof(_confirmKey), "Haupt-Hub");
                }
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
            case HubDevOp::Forget:
                // Owner, 2026-12-10: for another kit to take it in.
                snprintf(_confirmTitle, sizeof(_confirmTitle), "%s aus dem Netz?", who);
                snprintf(_confirmText, sizeof(_confirmText),
                         "Es verlässt dieses Netz und startet neu. Ein anderer Hub nimmt es "
                         "dann unter Geräte, Alle Geräte auf.");
                snprintf(_confirmKey, sizeof(_confirmKey), "Netz verlassen");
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
    // Lines and frames kLine px wide, inside the box.
    void _hline(int16_t x, int16_t y, int16_t w, uint16_t c) { _fill(x, y, w, kLine, c); }
    void _vline(int16_t x, int16_t y, int16_t h, uint16_t c) { _fill(x, y, kLine, h, c); }
    void _rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        for (int16_t i = 0; i < kLine; i++) _frame->drawRect(x + i, y + i, w - 2 * i, h - 2 * i, c);
    }

    // The view: what is drawn, tapped and pressed moves by (_vx, _vy) and
    // stays inside the box [_v0x, _v1x) x [_v0y, _v1y) of the screen. A
    // zone draws in it (_zoneView); everything else in the whole screen.
    int16_t _vx = 0, _vy = 0, _v0x = 0, _v0y = 0, _v1x = W, _v1y = H;
    void _view(int16_t ox, int16_t oy, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
        _vx = ox, _vy = oy, _v0x = x0, _v0y = y0, _v1x = x1, _v1y = y1;
        _frame->setView(ox, oy, x0, y0, x1, y1);
        _text.setView(ox, oy, x0, y0, x1, y1);
    }
    void _fullView() { _view(0, 0, 0, 0, W, H); }
    // The height a layout counts with: the screen's, or a sheet's
    // (_drawSheetPage).
    static void _layoutH(int16_t h) {
        H = h;
        kTabY = (int16_t)(H - kTabH);
        kPickW = (int16_t)(W - 2 * kPad);
        kPickH = (int16_t)(kTabY - 80 - kPickTop);
    }

    // ── Jetzt groß in Querformat (owner, 2026-12-19: "Einstellungsfelder
    // 2 × 2 links, Ring mit Antwortfeldern rechts daneben") ─────────────────
    // Two columns: left the Einstellungszeile in 2 × 2, what to do now, the
    // buttons and the Presenter-Zeile; right the round's head and its
    // picture (ring and fields, bars, list). A page draws each column as if
    // the screen were that column wide, from kBodyY down to _tabY; in
    // Hochformat both calls leave the one column as it is.
    // A sheet in Querformat splits the same way under its title (top and
    // bottom: where the line between the columns starts and ends, 0 = _tabY).
    static constexpr int16_t kColL = 232;
    bool _cols = false;
    int16_t _colVy = 0, _colY0 = 0, _colY1 = 0, _colTab = 0, _colTop = kBodyY;
    void _colsBegin(int16_t top = kBodyY, int16_t bottom = 0) {
        _cols = true;
        _colVy = _vy, _colY0 = _v0y, _colY1 = _v1y, _colTab = bottom ? bottom : _tabY;
        _colTop = top;
        _colLeft();
    }
    void _colWidth(int16_t w) {
        W = w;
        kPickW = (int16_t)(W - 2 * kPad);
    }
    void _colLeft() {
        if (!_cols) return;
        _colWidth(kColL);
        _view(0, _colVy, 0, _colY0, kColL, _colY1);
    }
    void _colRight() {
        if (!_cols) return;
        _colWidth((int16_t)(_sw - kColL));
        _view(kColL, _colVy, kColL, _colY0, _sw, _colY1);
        _vline(0, (int16_t)(_colTop + 6), (int16_t)(_colTab - _colTop - 12), _c.line);
    }
    void _colsEnd() {
        if (!_cols) return;
        _cols = false;
        _colWidth(_sw);
        _view(0, _colVy, 0, _colY0, _sw, _colY1);
    }

    // ── Sheets on one page (owner, 2026-12-20: "Querformat erfordert
    // Scrollen ..., das müsste auch alles auf eine Seite angepasst werden") ─
    // A sheet shows whole. In Hochformat it fills the screen as laid out. In
    // Querformat it takes the first layout that fits (_sheetFit): the
    // screen's width; else its Hochformat rows in two columns half as wide,
    // as in a newspaper: down the left column and on at the top of the right
    // one, the break in a gap between two rows (_sheetBreak). Above the
    // columns the band (Geräteleiste, title, cross) keeps the screen's width.
    // A column layout less than kHeight high pulls up the rows that hang from
    // the bottom. A dry run (_sheetRows) draws nothing and marks the rows the
    // sheet takes; where rows slide onto each other it marks fewer.
    static constexpr int16_t kFitRows = HubBoard::kHeight + 8, kFitStep = 40;
    uint8_t _rows[kFitRows] = {};
    struct SheetFit {
        int16_t w, h;   // the layout's width and height
        int16_t band;   // the columns start here, under the title
        int16_t a, b;   // the left column ends at a, the right one starts with b (0: none)
        int16_t first;  // the first row in the columns
    };
    // The rows the sheet takes at width w and layout height h (_rows).
    void _sheetRows(const HubView& v, bool sets, int16_t w, int16_t h) {
        memset(_rows, 0, sizeof(_rows));
        _colWidth(w);
        _layoutH(h);
        _view(0, 0, 0, 0, 0, 0);
        _frame->mark(_rows, kFitRows, _c.bg);
        _drawSheet(v, sets);
        _frame->mark(nullptr, 0, 0);
    }
    // Of those from row top down: how many; first and end (one past the
    // last) through the references.
    int16_t _rowsFrom(int16_t top, int16_t& first, int16_t& end) const {
        int16_t n = 0;
        first = end = 0;
        for (int16_t y = top; y < kFitRows; y++) {
            if (!_rows[y]) continue;
            if (!first) first = y;
            end = (int16_t)(y + 1);
            n++;
        }
        return n;
    }
    // The band ends at the first free row under the title.
    int16_t _bandEnd() const {
        int16_t y = kBodyY + 40;
        while (y < kFitRows && _rows[y]) y++;
        return y;
    }
    // The gap for the break: rows [first, end) on screen rows first to
    // bottom. The left column ends at a, the right one starts with b at
    // first. Of the gaps that fit, the lowest at least kBreakGap high, else
    // the lowest.
    bool _sheetBreak(int16_t first, int16_t end, int16_t bottom, int16_t& a, int16_t& b) const {
        static constexpr int16_t kBreakGap = 8;
        int16_t fit[2] = {}, fitEnd[2] = {}, low = 0, lowEnd = 0;  // fit[1]: kBreakGap high
        for (int16_t y = first; y < end;) {
            if (_rows[y]) {
                y++;
                continue;
            }
            int16_t g = y;
            while (g < end && !_rows[g]) g++;
            if (y <= bottom) {
                low = y, lowEnd = g;
                if (end - g <= bottom - first) {
                    fit[0] = y, fitEnd[0] = g;
                    if (g - y >= kBreakGap) fit[1] = y, fitEnd[1] = g;
                }
            }
            y = g;
        }
        const uint8_t i = fit[1] ? 1 : 0;
        a = fit[i] ? fit[i] : low;
        b = fit[i] ? fitEnd[i] : lowEnd;
        return fit[i] != 0;
    }
    // Sheets that lay themselves out for the screen they get.
    bool _ownFit() const {
        switch (_sheet) {
            case Sheet::RoundPick:
            case Sheet::PlanPick:
            case Sheet::Device:
            case Sheet::Settings:
            case Sheet::Info:
            case Sheet::DevAll:
            case Sheet::DevAllOps:
            case Sheet::Power:
            case Sheet::Keyboard:
            case Sheet::Console:
            case Sheet::Quiz:
            case Sheet::TeacherKeys:
            case Sheet::Lage:
            case Sheet::Join:
            case Sheet::Pair:
            case Sheet::Missing:
            case Sheet::Sessions:
            case Sheet::LogHelp:
            case Sheet::Legend:
            case Sheet::Teachers:
            case Sheet::Wlan:
            case Sheet::WlanList:
            case Sheet::WlanNets:
            case Sheet::Reset:
            case Sheet::Factory:
            case Sheet::Rounds:
            case Sheet::Round:
            case Sheet::Events:
            case Sheet::End:
            case Sheet::Standing:
            case Sheet::Result:
            case Sheet::Take:
            case Sheet::Firmware:
            case Sheet::Off:
            case Sheet::Clock:
            case Sheet::Diag:
            case Sheet::Meet:
            case Sheet::Move:
            case Sheet::Start:
            case Sheet::Aside:
            case Sheet::CardOpen:
            case Sheet::CardAdd:
                return true;
            case Sheet::Confirm:
                return _confirmWlan;
            default:
                return false;
        }
    }
    SheetFit _sheetFit(const HubView& v, bool sets) {
        const int16_t screenH = (int16_t)(_board.height() + _sheetShift),
                      bottom = (int16_t)(screenH - 4);
        if (_ownFit() || _pausePage(v) || v.laptopGoneS || v.keyInLen || v.keyInDone ||
            v.resetting())
            return {_sw, screenH, 0, 0, 0, 0};
        const int16_t band = kBodyY + 40;
        int16_t first, end;
        // The screen's width, at Hochformat height and at the screen's.
        _sheetRows(v, sets, _sw, HubBoard::kHeight);
        const int16_t all = _rowsFrom(band, first, end);
        if (end <= bottom) return {_sw, HubBoard::kHeight, 0, 0, 0, first};
        _sheetRows(v, sets, _sw, screenH);
        if (_rowsFrom(band, first, end) == all && end <= bottom)
            return {_sw, screenH, 0, 0, 0, first};
        // Two columns, the layout lower step by step while no rows overlap.
        const int16_t cw = (int16_t)(_sw / 2);
        SheetFit best = {cw, HubBoard::kHeight, 0, 0, 0, 0};
        int16_t ref = -1;
        for (int16_t h = HubBoard::kHeight; h > screenH; h = (int16_t)(h - kFitStep)) {
            _sheetRows(v, sets, cw, h);
            const int16_t top = _bandEnd();
            const int16_t n = _rowsFrom(top, first, end);
            if (ref < 0)
                ref = n;
            else if (n != ref)
                break;
            int16_t a, b;
            const bool fits = _sheetBreak(first, end, bottom, a, b);
            if (fits || h == HubBoard::kHeight) best = {cw, h, top, a, b, first};
            if (fits) break;
        }
        return best;
    }
    // The sheet, whole; slide (0 = none) is how far it still is above its
    // place while it drops in. Without the Geräteleiste it starts under the
    // header (_sheetShift): in Querformat and under the Einstellungen band,
    // save under a banner.
    int16_t _sheetShift = 0;
    void _drawSheetPage(const HubView& v, bool sets, int16_t slide) {
        const int16_t screenW = _sw, screenH = (int16_t)_board.height();
        const bool banner = v.helpCount || (v.call && v.callNo != _callSeen);
        _sheetShift = !banner && (_land || sets || _pausePage(v)) ? kStripH : 0;
        const int16_t oy = (int16_t)(slide - _sheetShift);
        // While it drops in, its ground moves with it over the zones.
        if (slide) {
            _view(0, oy, 0, kHeadH, screenW, screenH);
            _fill(0, (int16_t)(kHeadH + _sheetShift), screenW, (int16_t)(screenH - kHeadH), _c.bg);
        }
        const SheetFit f = _land ? _sheetFit(v, sets)
                                 : SheetFit{screenW, (int16_t)(screenH + _sheetShift), 0, 0, 0, 0};
        _colWidth(screenW);
        _layoutH(f.h);
        if (!f.a) {
            _view(0, oy, 0, kHeadH, screenW, screenH);
            _drawSheet(v, sets);
        } else {
            const int16_t cw = f.w, top = (int16_t)(f.band + oy);
            _view(0, oy, 0, kHeadH, screenW, top);
            _drawSheet(v, sets);
            _colWidth(cw);
            _view(0, oy, 0, top, cw, (int16_t)(f.a + oy));
            _drawSheet(v, sets);
            const int16_t ry = (int16_t)(f.first + oy);
            _view(cw, (int16_t)(ry - f.b), cw, ry, screenW, screenH);
            _drawSheet(v, sets);
            _colWidth(screenW);
            _fullView();
            _vline(cw, (int16_t)(top + 4), (int16_t)(screenH - top - 10), _c.line);
        }
        _layoutH(screenH);
        _fullView();
        if (sets && _sheetShift) _fill(0, kHeadH - kLine, screenW, 4 + kLine, _c.accent);
        _sheetShift = 0;
    }

    // Ausrichtung (Einstellungen > Anzeige): the panel, the screen's size and
    // the canvas on the frame turn together; the whole frame goes out again.
    void _setScreen(bool land) {
        _land = land;
        _board.setLandscape(land);
        _sw = W = (int16_t)_board.width();
        _layoutH((int16_t)_board.height());
        _frame = _canvas[land ? 1 : 0];
        _text.begin(_px, W, H);
        _fullView();
        _refreshY = 0;
        _pushAll = true;
        _dirty = true;
    }

    void _blend(int16_t x, int16_t y, uint16_t c, uint8_t a /*0-16*/) {
        _frame->marked(y, 1);
        x = (int16_t)(x + _vx);
        y = (int16_t)(y + _vy);
        if (a == 0 || x < _v0x || y < _v0y || x >= _v1x || y >= _v1y) return;
        uint16_t& d = _px[(size_t)y * _sw + x];
        d = panel565(a >= 16 ? c : AaText::blend(panel565(d), c, (uint8_t)(a * 15 / 16)));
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

    // A closed ring in parts (owner, 2026-12-15: one ring, never in
    // segments): part i runs clockwise from 12 o'clock up to ends[i]
    // degrees (ends[n - 1] = 360) in cols[i]. One pass per pixel, so no
    // seams; the borders between parts are anti-aliased.
    void _ringParts(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn, const float* ends,
                    const uint16_t* cols, uint8_t n) {
        const int32_t ro = rOut * 16, ri = rIn * 16;
        const float r2d = 57.2957795f;
        for (int16_t y = cy - rOut - 1; y <= cy + rOut + 1; y++) {
            if (y < 0 || y >= H) continue;
            const int32_t dy = (y - cy) * 16;
            for (int16_t x = cx - rOut - 1; x <= cx + rOut + 1; x++) {
                const int32_t dx = (x - cx) * 16, d2 = dx * dx + dy * dy;
                int32_t a = _clamp((ro * ro - d2) / (2 * ro) + 8, 0, 16);
                if (a && ri > 0) {
                    const int32_t aIn = _clamp((d2 - ri * ri) / (2 * ri) + 8, 0, 16);
                    if (aIn < a) a = aIn;
                }
                if (!a) continue;
                float t = atan2f((float)(x - cx), (float)(cy - y)) * r2d;
                if (t < 0) t += 360;
                uint8_t i = 0;
                while (i + 1 < n && t >= ends[i]) i++;
                // Px to the part's start and end, along the circle.
                const float r = sqrtf((float)d2) / 16 / r2d;
                const float start = i ? ends[i - 1] : 0, ds = (t - start) * r,
                            de = (ends[i] - t) * r;
                uint16_t c = cols[i];
                if (ds < 0.5f && n > 1)
                    c = AaText::blend(c, cols[i ? i - 1 : n - 1], (uint8_t)((0.5f - ds) * 15));
                else if (de < 0.5f && n > 1)
                    c = AaText::blend(c, cols[i + 1 < n ? i + 1 : 0], (uint8_t)((0.5f - de) * 15));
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

    // The centre key's symbol (owner, 2026-12-07): an X without its middle,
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

    // The design's symbol from the SD card at size d in colour c, centred;
    // false when the card has none at that size (the caller draws its own).
    bool _symbol(HubLook::Symbol sym, int16_t cx, int16_t cy, uint8_t d, uint16_t c) {
        const uint8_t* px = _look ? _look->symbol(sym, d) : nullptr;
        if (!px) return false;
        const int16_t x0 = cx - d / 2, y0 = cy - d / 2;
        for (int16_t y = 0; y < d; y++)
            for (int16_t x = 0; x < d; x++)
                if (uint8_t a = px[y * d + x]) _blend(x0 + x, y0 + y, c, (uint8_t)(a * 16 / 15));
        return true;
    }
    // The answer that counts as right: the design's Richtig, else the check.
    void _rightMark(int16_t cx, int16_t cy, int16_t w, uint16_t c) {
        if (!_symbol(HubLook::Symbol::Richtig, cx, cy, kSymbolSmall, c)) _check(cx, cy, w, c);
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

    // The gear in the header's island (owner, 2026-12-16: a compact gear
    // so it reads as Einstellungen; then smaller and quieter): 8 teeth, 20
    // px across, a wide hole that keeps the body thin. Its coverage is
    // worked out once (4 x 4 samples per pixel) and blended each frame.
    static constexpr int16_t kGearR = 10, kGearS = 2 * kGearR + 3;
    uint8_t _gearMask[kGearS * kGearS];
    bool _gearReady = false;

    // Draws it around cx/cy.
    void _gear(uint16_t c, int16_t cx, int16_t cy) {
        if (!_gearReady) {
            const float tau = 6.2831853f, rOut = kGearR, rIn = kGearR * 0.8f, rHole = kGearR * 0.5f;
            for (int16_t y = 0; y < kGearS; y++)
                for (int16_t x = 0; x < kGearS; x++) {
                    uint8_t n = 0;
                    for (uint8_t sy = 0; sy < 4; sy++)
                        for (uint8_t sx = 0; sx < 4; sx++) {
                            const float dx = x + (sx + 0.5f) / 4 - 0.5f - (kGearR + 1);
                            const float dy = y + (sy + 0.5f) / 4 - 0.5f - (kGearR + 1);
                            const float r = sqrtf(dx * dx + dy * dy);
                            if (r > rOut || r < rHole) continue;
                            // A tooth: full height on the middle 45 % of its
                            // eighth of the turn, flanks over 12.5 % each.
                            float t = atan2f(dy, dx) / tau * 8 + 0.25f;
                            t -= floorf(t);
                            float e = (1 - fabsf(t - 0.5f) * 2 - 0.3f) / 0.25f;
                            e = e < 0 ? 0 : e > 1 ? 1 : e;
                            if (r <= rIn + (rOut - rIn) * e) n++;
                        }
                    _gearMask[y * kGearS + x] = n;
                }
            _gearReady = true;
        }
        const int16_t x0 = (int16_t)(cx - kGearR - 1), y0 = (int16_t)(cy - kGearR - 1);
        for (int16_t y = 0; y < kGearS; y++)
            for (int16_t x = 0; x < kGearS; x++)
                if (uint8_t n = _gearMask[y * kGearS + x]) _blend(x0 + x, y0 + y, c, n);
    }

    // The card's logo (HubLook) in the box bx/by/bw/bh, centred or at its
    // right edge: scaled down to fit (owner, 2026-12-08), never up. Colour
    // index 0 in c, 1-15 the file's colours; a scaled pixel averages the
    // coverage of the pixels it covers and takes the colour that covers
    // most.
    static int16_t _logoW(const HubLook::Logo& l, int16_t bw, int16_t bh) {
        if (l.w <= bw && l.h <= bh) return (int16_t)l.w;
        if ((int32_t)l.w * bh > (int32_t)l.h * bw) return bw;
        return (int16_t)((int32_t)l.w * bh / l.h);
    }
    void _logo(const HubLook::Logo& l, int16_t bx, int16_t by, int16_t bw, int16_t bh, bool right,
               uint16_t c) {
        const int16_t dw = _logoW(l, bw, bh);
        const int16_t dh =
            l.w <= bw && l.h <= bh ? (int16_t)l.h : (int16_t)((int32_t)l.h * dw / l.w);
        if (dw < 1 || dh < 1) return;
        const int16_t x0 = right ? bx + bw - dw : bx + (bw - dw) / 2, y0 = by + (bh - dh) / 2;
        for (int16_t y = 0; y < dh; y++) {
            uint16_t sy0 = (uint16_t)((int32_t)y * l.h / dh);
            uint16_t sy1 = (uint16_t)((int32_t)(y + 1) * l.h / dh);
            if (sy1 <= sy0) sy1 = sy0 + 1;
            for (int16_t x = 0; x < dw; x++) {
                uint16_t sx0 = (uint16_t)((int32_t)x * l.w / dw);
                uint16_t sx1 = (uint16_t)((int32_t)(x + 1) * l.w / dw);
                if (sx1 <= sx0) sx1 = sx0 + 1;
                uint16_t cover[16] = {};
                uint32_t sum = 0, n = 0;
                for (uint16_t sy = sy0; sy < sy1; sy++)
                    for (uint16_t sx = sx0; sx < sx1; sx++, n++) {
                        uint8_t v = l.px[(size_t)sy * l.w + sx];
                        sum += v & 0x0F;
                        cover[v >> 4] += v & 0x0F;
                    }
                uint8_t a = (uint8_t)((sum * 16 + n * 15 / 2) / (n * 15));
                if (!a) continue;
                uint8_t id = 0;
                for (uint8_t k = 1; k < 16; k++)
                    if (cover[k] > cover[id]) id = k;
                _blend(x0 + x, y0 + y, id ? _look->logoColour(id) : c, a > 16 ? 16 : a);
            }
        }
    }

    // ── Text ─────────────────────────────────────────────────────────────────
    int16_t _textL(const AaFont& f, int16_t x, int16_t y, const char* s, uint16_t c,
                   int8_t tr = 0) {
        _frame->marked((int16_t)(y - f.ascent), (int16_t)(f.ascent + f.descent));
        return _text.draw(f, x, y, s, c, tr);
    }
    void _textR(const AaFont& f, int16_t xr, int16_t y, const char* s, uint16_t c, int8_t tr = 0) {
        _frame->marked((int16_t)(y - f.ascent), (int16_t)(f.ascent + f.descent));
        _text.draw(f, xr - AaText::width(f, s, tr), y, s, c, tr);
    }
    void _textC(const AaFont& f, int16_t xc, int16_t y, const char* s, uint16_t c, int8_t tr = 0) {
        _frame->marked((int16_t)(y - f.ascent), (int16_t)(f.ascent + f.descent));
        _text.draw(f, xc - AaText::width(f, s, tr) / 2, y, s, c, tr);
    }
    static int16_t _w(const AaFont& f, const char* s, int8_t tr = 0) {
        return AaText::width(f, s, tr);
    }
    // Section label: caps, tracked, muted (as on the console). A sheet's
    // column breaks after the row under it (_sheetBreak), not between.
    int16_t _label(int16_t x, int16_t y, const char* s, uint16_t c = _c.muted) {
        _frame->marked(y, kLabelGap);
        return _textL(kFontLabel, x, y, s, c, 1);
    }
    static constexpr int16_t kLabelGap = 10;
    // A label with its note at the right. Where both do not fit (a column in
    // Querformat) the note stands at under, below the row; returns how much
    // lower the next row then starts.
    int16_t _labelNote(int16_t y, const char* s, const char* note, int16_t under) {
        const int16_t lw = _label(kPad, y, s);
        if (lw + 12 + _w(kFontSmall, note) <= W - 2 * kPad) {
            _textR(kFontSmall, W - kPad, y, note, _c.muted);
            return 0;
        }
        _textL(kFontSmall, kPad, under, note, _c.muted);
        return 18;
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
    // The name to show (owner, 2026-12-08: "Löwe", not the network name's
    // "Loewe"): the card's name for the device's figure (its avatar, else
    // the number in its name), else the name from its network name.
    const char* _nameOf(const HubDev& d) const {
        uint16_t nr = d.avatar ? d.avatar : d.nameNo;
        if (_look && nr)
            if (const HubLook::Figure* f = _look->figure(nr))
                if (f->name[0]) return f->name;
        return d.name;
    }

    void _who(const HubDev& d, char* out, size_t len) const {
        char num[8] = "";
        if (d.n) snprintf(num, sizeof(num), " (%u)", d.n);
        const char* name = _nameOf(d);
        if (d.anonymous)
            snprintf(out, len, "Anonym %u%s", d.pseudo, num);
        else if (name[0])
            snprintf(out, len, "%s%s", name, num);
        else if (d.n)
            snprintf(out, len, "Gerät %u", d.n);
        else
            snprintf(out, len, "Gerät %02X%02X", d.mac[4], d.mac[5]);
    }
    // The device's firmware version ("1.0.0", "1.0.0-pr.522.311"); false
    // before the device reported.
    static bool _version(const HubDev& d, char* out, size_t len) {
        if (!d.reported) return false;
        fwver::format(d.ident.fw, out, len);
        return true;
    }

    // Without the number: "Wal", "Anonym 4821", "Gerät 7"; the second person
    // at a shared buzzer "Wal 2".
    void _shortName(const HubDev& d, char* out, size_t len) const {
        if (d.person > 1) {
            HubDev at = d;
            at.person = 0;
            at.n = game::share::deviceOf(d.n);
            _shortName(at, out, len);
            const size_t l = strlen(out);
            if (l < len) snprintf(out + l, len - l, " %u", d.person);
            return;
        }
        const char* name = _nameOf(d);
        if (d.anonymous)
            snprintf(out, len, "Anonym %u", d.pseudo);
        else if (name[0])
            snprintf(out, len, "%s", name);
        else if (d.n)
            snprintf(out, len, "Gerät %u", d.n);
        else
            snprintf(out, len, "Gerät %02X%02X", d.mac[4], d.mac[5]);
    }

    static const char* _stateText(const HubDev& d) {
        if (d.feedback() && d.state != HubDev::State::Gone) return "Feedback";
        switch (d.state) {
            case HubDev::State::Playing:
                return "dabei";
            case HubDev::State::Away:
                return "nicht erreichbar";
            case HubDev::State::Nearby:
                return "bereit";
            case HubDev::State::Charging:
                return "am Kabel";
            case HubDev::State::Standby:
                return "Ruhe";
            case HubDev::State::Parked:
                return "geparkt";
            case HubDev::State::Updating:
                return "Update läuft";
            case HubDev::State::Elsewhere:
                return "spielt woanders";
            default:
                return "weg";
        }
    }

    // The state in words; a device in another room names that room's hub
    // and colour ("spielt bei Hubi (Gelb)").
    static const char* _stateText(const HubView& v, const HubDev& d, char* buf, size_t len) {
        if (d.state != HubDev::State::Elsewhere || d.room >= v.roomCount) return _stateText(d);
        const HubView::Room& r = v.rooms[d.room];
        if (game::room::valid(r.color))
            snprintf(buf, len, "spielt bei %s (%s)", r.name, game::room::name(r.color));
        else
            snprintf(buf, len, "spielt bei %s", r.name);
        return buf;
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

    static bool _low(const HubDev& d) { return HubView::batteryLow(d); }

    // ── Widgets ──────────────────────────────────────────────────────────────
    enum class Btn : uint8_t { Primary, Secondary, Quiet, Right, Wrong, Off };

    // A tap area in the view, kept on the screen as far as the view shows
    // it; one the view hides lands in _hitAside (callers fill it all the same).
    Hit* _hit(int16_t x, int16_t y, int16_t w, int16_t h, Act act, uint8_t a = 0) {
        int32_t x0 = x + _vx, y0 = y + _vy, x1 = x0 + w, y1 = y0 + h;
        if (x0 < _v0x) x0 = _v0x;
        if (y0 < _v0y) y0 = _v0y;
        if (x1 > _v1x) x1 = _v1x;
        if (y1 > _v1y) y1 = _v1y;
        const bool shown = x1 > x0 && y1 > y0;
        if (shown && _hitCount >= sizeof(_hits) / sizeof(_hits[0])) return nullptr;
        Hit& t = shown ? _hits[_hitCount++] : _hitAside;
        t = Hit{(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0), act, a, HubCmd{}};
        return &t;
    }

    bool _pressed(int16_t x, int16_t y, int16_t w, int16_t h) const {
        const int16_t px = (int16_t)(_pressX - _vx), py = (int16_t)(_pressY - _vy);
        return _pressX >= 0 && px >= x && py >= y && px < x + w && py < y + h;
    }

    // A button; returns its hit (nullptr for Off).
    Hit* _button(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, Btn style, Act act,
                 uint8_t a = 0) {
        bool down = _pressed(x, y, w, h) && style != Btn::Off;
        uint16_t fill, edge, ink;
        switch (style) {
            case Btn::Primary:
                fill = down ? _c.text2 : _c.accent, edge = fill, ink = _c.ink;
                break;
            case Btn::Right:
                fill = down ? _c.text2 : _c.right, edge = fill, ink = down ? _c.ink : _c.text;
                break;
            case Btn::Wrong:
                fill = down ? _c.text2 : _c.wrong, edge = fill, ink = down ? _c.ink : _c.text;
                break;
            case Btn::Quiet:
                fill = down ? _c.panel : _c.bg, edge = _c.line2, ink = _c.text2;
                break;
            case Btn::Off:
                fill = _c.bg, edge = _c.line, ink = _c.grey;
                break;
            default:
                // Secondary: an option, outlined; only the step that leads on
                // is filled (owner, 2026-12-17).
                fill = down ? _c.panel : _c.bg, edge = _c.text2, ink = _c.text;
                break;
        }
        _frame->fillRoundRect(x, y, w, h, kRadius, edge);
        if (fill != edge)
            _frame->fillRoundRect(x + kLine, y + kLine, w - 2 * kLine, h - 2 * kLine,
                                  kRadius - kLine, fill);
        // The label keeps clear of the big key's mark (_tagRoom).
        const int16_t tw = w - _tagR;
        _tagWas = _tagR > 0;
        _tagR = 0;
        // The biggest type the label fits in: head, label (tracked, then
        // not), small.
        bool big = h >= 40 && _w(kFontHead, label) <= tw - 10;
        int8_t tr = big ? 0 : _w(kFontLabel, label, 1) <= tw - 8 ? 1 : 0;
        const AaFont& f = big                                     ? kFontHead
                          : tr || _w(kFontLabel, label) <= tw - 8 ? kFontLabel
                                                                  : kFontSmall;
        int16_t base = y + (h + AaText::capHeight(f)) / 2;
        // Two lines where one is too wide (Querformat's columns), split at
        // the space nearest the middle.
        const char* sp = nullptr;
        if (!big && h >= 40 && _w(kFontLabel, label) > tw - 8) {
            const int16_t len = (int16_t)strlen(label);
            for (const char* p = label; *p; p++)
                if (*p == ' ' &&
                    (!sp || abs((int)(p - label) * 2 - len) < abs((int)(sp - label) * 2 - len)))
                    sp = p;
        }
        if (sp) {
            char first[32];
            snprintf(first, sizeof(first), "%.*s", (int)(sp - label), label);
            const int16_t ch = AaText::capHeight(kFontLabel), b1 = y + (h - 2 * ch - 6) / 2 + ch;
            _textC(kFontLabel, x + tw / 2, b1, first, ink);
            _textC(kFontLabel, x + tw / 2, b1 + ch + 6, sp + 1, ink);
        } else {
            _textC(f, x + tw / 2, base, label, ink, tr);
        }
        if (style == Btn::Off) return nullptr;
        Hit* t = _hit(x, y, w, h, act, a);
        return style == Btn::Primary ? _keepStep(t, label, nullptr) : t;
    }

    // Jetzt schmal shows the one amber step of Jetzt groß (owner,
    // 2026-12-19): _nowStep() draws Jetzt hidden with _stepCatch on, and
    // the first amber button keeps its words and its tap here. The caller
    // fills the tap's command through the pointer it gets back.
    bool _stepCatch = false, _stepFound = false, _stepTag = false, _tagWas = false;
    Hit _stepHit = {};
    char _stepLabel[24] = "", _stepSub[32] = "";
    Hit* _keepStep(Hit* t, const char* label, const char* sub) {
        if (!_stepCatch || _stepFound || !t) return t;
        _stepFound = true;
        _stepTag = _tagWas;
        _stepHit = *t;
        strlcpy(_stepLabel, label, sizeof(_stepLabel));
        strlcpy(_stepSub, sub ? sub : "", sizeof(_stepSub));
        return &_stepHit;
    }

    Hit* _cmdButton(int16_t x, int16_t y, int16_t w, int16_t h, const char* label, Btn style,
                    const HubCmd& c) {
        if (style == Btn::Primary && _playHas(c)) style = Btn::Secondary;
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

    // The figure a device shows: its avatar, else the number in its name,
    // else its number; 0 for an anonymous device (its colour would name it).
    static uint16_t _figureNo(const HubDev& d) {
        if (d.anonymous) return 0;
        return d.avatar                                 ? d.avatar
               : d.nameNo                               ? d.nameNo
               : game::share::isPerson(d.n) && d.person ? game::share::deviceOf(d.n)
                                                        : d.n;
    }

    // Buzzer teilen: person 1-4 in its colour, a dot of r px.
    void _personDot(int16_t cx, int16_t cy, int16_t r, uint8_t person) {
        _disc(cx, cy, r + 1, _c.bg);
        _disc(cx, cy, r, hex565(game::share::personScreen(person)));
    }
    // A player's figure at an answer: its buzzer's, at a shared one with the
    // person's dot at the lower right.
    void _playerDisc(int16_t cx, int16_t cy, int16_t r, const HubDev& d, bool faded,
                     const AaFont& f, uint16_t ring) {
        _figureDisc(cx, cy, r, _figureNo(d), d.person > 1 ? game::share::deviceOf(d.n) : d.n, faded,
                    f);
        if (ring) _ring(cx, cy, r + 1, r - 1, ring);
        if (d.people > 1)
            _personDot((int16_t)(cx + r * 7 / 10), (int16_t)(cy + r * 7 / 10), r >= 10 ? 4 : 3,
                       d.person > 1 ? d.person : 1);
    }

    // Figure nr as a disc: its colour from the card with its pictogram in
    // its ink, `label` where there is no pictogram at that size; a neutral
    // disc with `label` without a figure (nr 0 or none on the card). Faded
    // when `faded`.
    void _figureDisc(int16_t cx, int16_t cy, int16_t r, uint16_t nr, uint16_t label, bool faded,
                     const AaFont& f) {
        uint16_t ink;
        const HubLook::Figure* fig = nr && _look ? _look->figure(nr) : nullptr;
        if (fig) {
            uint16_t disc = faded ? AaText::blend(_c.bg, fig->colour, 5) : fig->colour;
            ink = faded ? AaText::blend(disc, fig->ink, 8) : fig->ink;
            _disc(cx, cy, r, disc);
            if (const uint8_t* icon = _look->icon(nr, (uint8_t)(2 * r))) {
                for (int16_t y = 0; y < 2 * r; y++)
                    for (int16_t x = 0; x < 2 * r; x++)
                        if (uint8_t a = icon[y * 2 * r + x])
                            _blend(cx - r + x, cy - r + y, ink, (uint8_t)(a * 16 / 15));
                return;
            }
        } else {
            _disc(cx, cy, r, faded ? _c.bg : _c.panel);
            _ring(cx, cy, r, r - 2, faded ? _c.grey : _c.line2);
            ink = faded ? _c.muted : _c.text;
        }
        char num[8];
        if (label)
            snprintf(num, sizeof(num), "%u", label);
        else
            snprintf(num, sizeof(num), "–");
        _textC(f, cx, cy + AaText::capHeight(f) / 2, num, ink);
    }

    // The device's mark: its figure with its number, faded when it is out
    // of reach.
    void _devMark(int16_t cx, int16_t cy, int16_t r, const HubDev& d, bool reach, const AaFont& f) {
        _figureDisc(cx, cy, r, _figureNo(d), d.n, !reach, f);
    }

    // The device's mark in a list or card; a teacher gets a second circle.
    void _badge(int16_t cx, int16_t cy, int16_t r, const HubDev& d) {
        bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
        _devMark(cx, cy, r, d, reach, r >= 14 ? kFontHead : kFontLabel);
        if (d.teacher) _ring(cx, cy, r + 5, r + 3, reach ? _c.text2 : _c.grey);
        if (d.operates) _operatorHook(cx, cy, r);
        if (d.kid) {
            // "K" on a disc at the lower right (#573).
            int16_t kx = cx + r * 7 / 10, ky = cy + r * 7 / 10;
            _disc(kx, ky, 7, _c.bg);
            _textC(kFontLabel, kx, ky + 5, "K", _c.accent);
        }
    }

    // The Bediener-Haken (#573): a check mark on a disc at the upper right
    // of a device's circle.
    void _operatorHook(int16_t cx, int16_t cy, int16_t r) {
        int16_t hx = cx + r * 7 / 10, hy = cy - r * 7 / 10;
        _disc(hx, hy, 7, _c.bg);
        _check(hx, hy, 11, _c.accent);
    }

    // Battery: outline, fill by percent, amber when low.
    void _battery(int16_t x, int16_t y, const HubDev& d) { _cell(x, y, d.battery, _low(d), false); }

    // A battery of 22 x 10 px at x/y: filled by percent (game::kNoBattery:
    // empty), amber when low; a bolt instead of the fill while it charges.
    void _cell(int16_t x, int16_t y, uint8_t percent, bool low, bool charging) {
        _rect(x, y, 20, 10, _c.muted);
        _fill(x + 20, y + 3, 2, 4, _c.muted);
        if (charging) {
            const float bx = x + 10.0f, by = y + 5.0f;
            float a[6] = {bx + 1.5f, by - 4, bx - 3, by + 1, bx + 0.5f, by + 1};
            float b[6] = {bx - 1.5f, by + 4, bx + 3, by - 1, bx - 0.5f, by - 1};
            _poly(a, 3, _c.accent);
            _poly(b, 3, _c.accent);
            return;
        }
        if (percent == game::kNoBattery) return;
        int16_t w = (int16_t)(16 * percent / 100);
        _fill(x + 2, y + 2, w < 1 ? 1 : w, 6, low ? _c.accent : _c.text2);
    }

    // The hub's own battery runs low: on battery below
    // HubView::kLowBattery, or less than HubView::kWarnMin left, as for the
    // devices.
    static bool _ownLow(const HubBattery::State& b) {
        return b.known && b.r.present && !b.r.usb &&
               (b.r.percent < HubView::kLowBattery ||
                (b.runtimeMin && b.runtimeMin < HubView::kWarnMin));
    }

    // The hub's own power for the Strom line of Einstellungen: "Akku 78 %,
    // noch 3:20 h", "Akku 78 %" before the runtime is known, "Kabel, lädt,
    // 78 %", "Kabel, 100 %", "Kabel" without a cell.
    static void _ownPower(const HubBattery::State& b, char* out, size_t len) {
        if (!b.known) {
            strlcpy(out, "–", len);
        } else if (!b.r.present) {
            strlcpy(out, "Kabel", len);
        } else if (b.r.usb) {
            snprintf(out, len, b.r.charging ? "Kabel, lädt, %u %%" : "Kabel, %u %%", b.r.percent);
        } else if (b.runtimeMin) {
            char t[16];
            _runtime(b.runtimeMin, t, sizeof(t));
            snprintf(out, len, "Akku %u %%, noch %s", b.r.percent, t);
        } else {
            snprintf(out, len, "Akku %u %%", b.r.percent);
        }
    }

    // PWR held (owner, 2026-12-14, #597): over every page and sheet 3, 2, 1
    // on a ring, then the hub switches itself off; letting go ends it.
    void _drawPowerOff() {
        _fill(0, 0, W, H, _c.bg);
        int32_t held = _pwrDownAt ? (int32_t)(_now - _pwrDownAt) : (int32_t)kPowerOffMs;
        if (held < 0) held = 0;
        if (_pwrOffSent || held >= (int32_t)kPowerOffMs) {
            _textC(kFontTitle, W / 2, H / 2, "Der Hub geht aus.", _c.text);
            return;
        }
        _drawOffRing("Ausschalten", (uint32_t)(kPowerOffMs - held), kPowerOffMs,
                     "Loslassen bricht ab.", _c.muted);
    }

    // Signal: four bars by RSSI.
    static uint8_t _bars(int8_t rssi, bool heard) {
        return !heard ? 0 : rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
    }
    void _signal(int16_t x, int16_t y, int8_t rssi, bool heard) {
        uint8_t bars = _bars(rssi, heard);
        for (uint8_t i = 0; i < 4; i++) {
            int16_t h = 4 + 3 * i;
            uint16_t c = i < bars ? (bars == 1 ? _c.accent : _c.text2) : _c.line2;
            _fill(x + i * 5, y + 13 - h, 3, h, c);
        }
    }

    // Warning sign in amber, standing on baseline y; returns its width.
    int16_t _warn(int16_t x, int16_t y) {
        float p[6] = {x + 6.5f, (float)y - 11, x + 13.0f, (float)y, (float)x, (float)y};
        _poly(p, 3, _c.accent);
        _fill(x + 6, y - 7, 2, 4, _c.ink);
        _fill(x + 6, y - 2, 2, 1, _c.ink);
        return 17;
    }

    // ── Frame ────────────────────────────────────────────────────────────────
    // The card's colours over the neutral ones, once per new look.
    // The header, Geräte, Jetzt and Ablauf (HubLook::Head ...): without a
    // card Tinte, Hintergrund, Linie and Fläche.
    uint16_t _zoneCol[4] = {kNeutral.ink, kNeutral.bg, kNeutral.line, kNeutral.panel};
    void _applyLook() {
        if (!_look || _look->generation() == _lookGen) return;
        _lookGen = _look->generation();
        _c = kNeutral;
        uint16_t* slot[HubLook::RightHi + 1] = {
            &_c.bg,   &_c.panel,  &_c.line, &_c.line2, &_c.text,  &_c.text2,  &_c.muted,
            &_c.grey, &_c.accent, &_c.ink,  &_c.right, &_c.wrong, &_c.rightHi};
        for (uint8_t i = 0; i <= HubLook::RightHi; i++) _look->colour(i, *slot[i]);
        // The header and the zones: the card's, else from the colours above.
        const uint16_t from[4] = {_c.ink, _c.bg, _c.line, _c.panel};
        for (uint8_t i = 0; i < 4; i++) {
            _zoneCol[i] = from[i];
            _look->colour((uint8_t)(HubLook::Head + i), _zoneCol[i]);
        }
        for (uint8_t i = 0; i < HubLook::kKeyCount; i++) {
            _keyCol[i] = kKeyColBuiltIn[i];
            _look->keyColour(i, _keyCol[i]);
        }
    }

    void _draw(const HubView& v) {
        _applyLook();
        // A group change at the hub that did not go through (name taken,
        // card gone): say so where the eye is.
        if (v.groupFail != _groupFailSeen) {
            if (_groupFailKnown) _say("NICHT GEKLAPPT");
            _groupFailSeen = v.groupFail;
        }
        _groupFailKnown = true;
        _resetEnds(v);
        _hitCount = 0;
        _swipeCount = 0;
        if (_pwrDownAt || _pwrOffSent) return _drawPowerOff();
        if (_sleepShown == HubSleep::State::Last) {
            _fill(0, 0, W, H, _c.bg);
            return _drawOffRing("Der Hub geht gleich aus", _sleepLeft * 1000u, HubSleep::kLastMs,
                                "Antippen: an lassen", _c.text);
        }
        _fullView();
        _keepLast(v);
        _followRound(v);
        _followPlan(v);
        _followCards(v);
        _followPause(v);
        _followEnd(v);
        _followStart(v);
        const bool sets = _inSettings();
        // The zones; a sheet lies over them and keeps today's frame: the
        // Geräteleiste under the header and the sheet down to the bottom.
        const bool sheet = sets || _sheet != Sheet::None || v.laptopGoneS || v.keyInLen ||
                           v.keyInDone || v.paused || v.resetting();
        _zonesOn = !sheet;
        // On a Tutor-Hub with the main hub's list, and with the console's
        // (#593).
        _cardsOn = v.session && v.console && v.cards;
        _playOn = _zonesOn && (_cardsOn || (v.session && v.leads && !v.console &&
                                            (v.role != game::kHubRoleTutor || v.planShared)));
        _keepFlash(v);
        for (uint8_t i = 0; i < HubView::kMaxDevs; i++) _devAtX[i] = -1;
        for (uint8_t i = 0; i < 6; i++) _ansX[i] = -1;
        // Einstellungen and the session sheet drop in from the header over
        // the zones (owner, 2026-12-19).
        const bool slide = sheet && _slideAt && _now - _slideAt < kZoneMs;
        _fill(0, 0, W, H, sheet && !slide ? _c.bg : _gapCol());
        if (slide) {
            _zonesOn = true;
            _drawZones(v);
            _zonesOn = false;
            _hitCount = 0;
            _swipeCount = 0;
        }
        _drawHeader(v);
        if (!sheet) {
            _drawZones(v);
            _drawBanner(v, sets);
            return;
        }
        int16_t off = 0;
        if (slide) {
            const int32_t t = ZoneLayout::ease(_now - _slideAt, kZoneMs);
            off = (int16_t)(-(int32_t)(H - kHeadH) * (256 - t) / 256);
        }
        _drawSheetPage(v, sets, off);
    }

    // A sheet over the zones in today's frame: the Geräteleiste under the
    // header, the sheet down to the bottom.
    void _drawSheet(const HubView& v, bool sets) {
        if (!_drawBanner(v, sets) && !_sheetShift) _drawStrip(v, kStripY, kStripH, false);
        _tabY = H;
        if (v.resetting()) return _drawResetting(v);
        if (v.laptopGoneS) return _drawLaptopGone(v);
        if (v.keyInLen || v.keyInDone) return _drawKeyIn(v);
        if (_pausePage(v)) return _drawPausePage(v);
        switch (_sheet) {
            case Sheet::RoundPick:
                _drawRoundPick(v);
                break;
            case Sheet::PlanPick:
                _actionOverlay(v, true);
                break;
            case Sheet::Device:
                _drawCard(v);
                break;
            case Sheet::Lage:
                _drawLage(v);
                break;
            case Sheet::Role:
                _drawRole(v);
                break;
            case Sheet::Operate:
                _drawOperate(v);
                break;
            case Sheet::Details:
                _drawDetails(v);
                break;
            case Sheet::Events:
                _drawEvents(v);
                break;
            case Sheet::Confirm:
                _drawConfirm();
                break;
            case Sheet::TeacherAdd:
                _drawTeacherAdd(v);
                break;
            case Sheet::TeacherKeys:
                _drawTeacherKeys(v);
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
            case Sheet::CardOpen:
                _drawCardOpen(v);
                break;
            case Sheet::CardAdd:
                _drawCardAdd(v);
                break;
            case Sheet::Meet:
                _drawMeet(v);
                break;
            case Sheet::Start:
                _drawStart(v);
                break;
            case Sheet::Aside:
                _drawAside(v);
                break;
            case Sheet::Group:
                _drawGroupPick(v);
                break;
            case Sheet::DevMore:
                _drawDevMore(v);
                break;
            case Sheet::DevUpdates:
                _drawDevUpdates(v);
                break;
            case Sheet::DevEquip:
                _drawDevEquip(v);
                break;
            case Sheet::Session:
                _drawSession(v);
                break;
            case Sheet::Teachers:
                _drawTeachers(v);
                break;
            case Sheet::Legend:
                _drawLegend();
                break;
            case Sheet::DevPicked:
                _drawDevPicked(v);
                break;
            case Sheet::DevAllOps:
                _drawDevAllOps(v);
                break;
            case Sheet::DevAll:
                _drawDevAll(v);
                break;
            case Sheet::Mesh:
                _drawMesh(v);
                break;
            case Sheet::Join:
                _drawJoin(v);
                break;
            case Sheet::Net:
                _drawNet(v);
                break;
            case Sheet::Move:
                _drawMove(v);
                break;
            case Sheet::Power:
                _drawPower(v);
                break;
            case Sheet::Info:  // part of Einstellungen since 2026-12-12 (#590)
                _setsPage = 0;
                _drawSettings(v);
                break;
            case Sheet::GroupEdit:
                _drawGroupEdit(v);
                break;
            case Sheet::Sessions:
                _drawSessions(v);
                break;
            case Sheet::Rounds:
                _drawPastList(v);
                break;
            case Sheet::Round:
                _drawPastRound(v);
                break;
            case Sheet::End:
                _drawEnd(v);
                break;
            case Sheet::Standing:
                _drawStanding(v);
                break;
            case Sheet::Result:
                _drawResult(v);
                break;
            case Sheet::Take:
                _drawTake(v);
                break;
            case Sheet::LogHelp:
                _drawLogHelp(v);
                break;
            case Sheet::Keyboard:
                _drawKeyboard(v);
                break;
            case Sheet::Console:
                _drawConsole(v);
                break;
            case Sheet::Missing:
                _drawMissing(v);
                break;
            case Sheet::Call:
                _drawCallPick(v);
                break;
            case Sheet::SetInfo:
                _drawSetInfo(v);
                break;
            case Sheet::Share:
                _drawShare(v);
                break;
            case Sheet::Wlan:
                _drawWlan(v);
                break;
            case Sheet::WlanList:
                _drawWlanList(v);
                break;
            case Sheet::WlanNets:
                _drawWlanNets(v);
                break;
            case Sheet::Firmware:
                _drawFirmware(v);
                break;
            case Sheet::Reset:
                _drawReset(v);
                break;
            case Sheet::Factory:
                _drawFactory(v);
                break;
            case Sheet::Off:
                _drawSwitchOff(v);
                break;
            case Sheet::Clock:
                _drawClock(v);
                break;
            case Sheet::Diag:
                _drawDiag(v);
                break;
            default:
                break;
        }
    }

    // Hilferufe, a tutor hub's call and the Einstellungen band over the top
    // rows under the header; false when there is none.
    bool _drawBanner(const HubView& v, bool sets) {
        if (v.helpCount)
            _drawHelpBanner(v);
        else if (v.call && v.callNo != _callSeen)
            _drawCallBanner(v);
        else if (sets)
            _drawSettingsTop();
        else
            return false;
        return true;
    }

    // Einstellungen hang from the gear: an amber band under the header in
    // place of the strip, the tabs give way (owner, 2026-12-15).
    void _drawSettingsTop() {
        if (!_sheetShift) _fill(0, kHeadH - kLine, W, 4 + kLine, _c.accent);
    }

    // ── Zonen (owner, 2026-12-19, docs/hub.md "Zonen") ───────────────────────
    // Under the header Geräte, Jetzt and Ablauf, all three always in sight:
    // the one tapped is groß, the other two schmal in their place
    // (HubZones.h). A change glides for kZoneMs; only a round's start makes
    // Jetzt groß by itself, nothing jumps back on a timer.
    static constexpr uint32_t kZoneMs = 300;
    bool _zonesOn = false;    // this frame shows the zones, no sheet over them
    bool _playOn = false;     // and Play in Ablauf takes the step (_drawPlay)
    uint16_t _roundSeen = 0;  // the last round whose start made Jetzt groß

    void _makeBig(Zone z) {
        if (z == _big) return;
        _bigFrom = _big;
        _big = z;
        _morphAt = _now ? _now : 1;
        _planSel = 0xFF;
        _cardSel = 0;
        _tlShift = -1;
        if (z == Zone::Devices) _devPage = 0;
        _drop = 0;
        _dirty = true;
    }
    bool _morphing() const {
        return (_morphAt && _now - _morphAt < kZoneMs) || (_flyAt && _now - _flyAt < kZoneMs) ||
               (_slideAt && _now - _slideAt < kZoneMs) || _flying();
    }
    uint32_t _slideAt = 0;  // a sheet from the header drops in

    // A round that started without a tap here (Presenter-Buzzer, laptop,
    // tutor hub) makes Jetzt groß too, under an open sheet.
    void _followRound(const HubView& v) {
        if (v.round == _roundSeen) return;
        const bool runs = v.type != game::RoundType::Idle && v.type != game::RoundType::Move &&
                          v.phase != game::Phase::Closed;
        if (!runs) return;
        _roundSeen = v.round;
        _makeBig(Zone::Now);
    }

    // The card picked and the one its sheet changes stay the ones meant
    // while the list changes, here or on a Tutor-Hub (#593): by their ids.
    void _followPlan(const HubView& v) {
        auto find = [&](uint8_t id) {
            for (uint8_t i = 0; i < v.planCount; i++)
                if (v.planId[i] == id) return i;
            return (uint8_t)0xFF;
        };
        if (_planSel == 0xFF)
            _planSelId = _planNew = 0;
        else if (_planSelId)
            _planSel = find(_planSelId);
        else if (_planSel < v.planCount && v.planCount >= _planNew)
            _planSelId = v.planId[_planSel];  // Rückgängig: back in the list
        if (!_planAtId) return;
        _planAt = find(_planAtId);
        if (_planAt != 0xFF) return;
        // Started or taken out meanwhile.
        _planAtId = 0;
        _planAt = kPlanEnd;
        if (_sheet == Sheet::PlanPick) _closeSheet();
    }
    // Früher, Später, Entfernen, Als Nächstes for the card picked.
    HubCmd _moveCmd(const HubView& v, uint8_t how) const {
        HubCmd c = _cmd(HubCmd::Kind::PlanMove, _planSel, how);
        c.mac[0] = v.planId[_planSel];
        return c;
    }

    // The 2 px between the zones: darker than the darkest zone.
    uint16_t _gapCol() const { return AaText::blend(_zoneCol[1], 0x0000, 8); }

    // A zone's colours: its own as the background; the panels and lines
    // step up where the background took their colour.
    void _zoneColours(Zone z, const Colours& k) {
        _c = k;
        _c.bg = _zoneCol[1 + (uint8_t)z];
        const uint16_t lift = AaText::blend(k.line2, k.text, 5);
        if (_c.bg == k.panel) {
            _c.panel = k.line;
            _c.line = k.line2;
            _c.line2 = lift;
        } else if (_c.bg == k.line) {
            _c.line = k.line2;
            _c.line2 = lift;
        }
    }

    // Ablauf's dot grid (owner, 2026-12-19: Ablauf as a plan on paper).
    void _raster(const ZoneBox& b) {
        const uint16_t dot = panel565(AaText::blend(_c.bg, _c.line2, 7));
        for (int16_t y = (int16_t)(b.y + 6); y < b.y + b.h; y += 12)
            for (int16_t x = 6; x < _sw; x += 12) _px[(size_t)y * _sw + x] = dot;
    }

    // Every zone in its box; each draws as if its box began at kBodyY, down
    // to _tabY (its final height). While they glide the groß one shows from
    // its top as far as its box reaches.
    void _drawZones(const HubView& v) {
        ZoneBox box[kZones], fin[kZones];
        ZoneLayout::boxes(_big, H, fin);
        if (_morphAt && _now - _morphAt < kZoneMs)
            ZoneLayout::morph(_bigFrom, _big, ZoneLayout::ease(_now - _morphAt, kZoneMs), H, box);
        else
            memcpy(box, fin, sizeof(box));
        const Colours keep = _c;
        if (_playOn) _catchStep(v);
        for (uint8_t i = 0; i < kZones; i++) {
            const Zone z = (Zone)i;
            const ZoneBox& b = box[i];
            if (b.h <= 0) continue;
            _zoneColours(z, keep);
            _fullView();
            _fill(0, b.y, W, b.h, _c.bg);
            if (z == Zone::Flow) _raster(b);
            _view(0, (int16_t)(b.y - kBodyY), 0, b.y, W, (int16_t)(b.y + b.h));
            const bool big = z == _big;
            _tabY = (int16_t)(kBodyY + (big ? fin[i].h : ZoneLayout::narrow(i, H)));
            if (big)
                _bigZone(v, z);
            else
                _narrowZone(v, z);
        }
        _fullView();
        _c = keep;
        _tabY = H;
        _drawFly(fin[(uint8_t)Zone::Now]);
        _drawFlights(v);
        if (_dropLate) {
            _dropLate = false;
            _zoneColours(Zone::Now, keep);
            _dropList(v, (int16_t)(kStripY + 2));
            _c = keep;
        }
    }

    void _bigZone(const HubView& v, Zone z) {
        if (z == Zone::Devices) return _devicesZone(v);
        if (z == Zone::Flow) return _flowZone(v, true);
        // The Presenter-Zeile only in Jetzt groß (owner, 2026-12-19).
        const bool keys = _presenter(v);
        if (keys) _tabY = (int16_t)(_tabY - kKeysH);
        if (_land) _colsBegin();
        _drawLive(v);
        _colsEnd();
        if (keys) _drawKeys(v);
    }

    // A schmal zone: a tap anywhere on it makes it groß; what it shows on
    // top keeps its own taps.
    void _narrowZone(const HubView& v, Zone z) {
        _hit(0, kBodyY, W, _tabY - kBodyY, Act::Zone, (uint8_t)z);
        if (z == Zone::Devices) return _drawStrip(v, kBodyY, (int16_t)(_tabY - kBodyY), true);
        if (z == Zone::Flow) return _flowZone(v, false);
        _nowNarrow(v);
    }

    // A sheet whose subject is gone closes; the zones show again.
    void _drawPage(const HubView& v) {
        _sheet = Sheet::None;
        _depth = 0;
        _drop = 0;
        // In Querformat a sheet has a layout of its own (_drawSheetPage).
        _sheetShift = 0;
        _colWidth(_sw);
        _layoutH((int16_t)_board.height());
        _fullView();
        _draw(v);
    }

    // Under the Kategorien and the device card: the groß zone's content
    // over the whole body.
    void _bodyPage(const HubView& v) {
        if (_big == Zone::Devices) return _devicesZone(v);
        if (_big == Zone::Flow) return _flowZone(v, true);
        _drawLive(v);
    }

    // ── Jetzt schmal ─────────────────────────────────────────────────────────
    // A small ring with how far the round is, what runs and where it
    // stands; at the right the one amber step of Jetzt groß (owner,
    // 2026-12-19), the same button with the same effect.
    // ── Play (owner, 2026-12-19: "Weiter wie ein Play-Button unten in der
    // Timeline") ──────────────────────────────────────────────────────────────
    // In the hub's own session the step that leads on (Stellen, Schließen,
    // Auflösen, Weiter) is amber only on Play at the bottom left of Ablauf,
    // at the same place schmal and groß; Jetzt keeps it as an option in its
    // frame. In the console's Ablauf Play is its Weiter (#593).
    static constexpr int16_t kPlayW = 72, kPlayH = 52;
    static bool _flowCmd(const HubCmd& c) {
        return c.kind == HubCmd::Kind::Next || c.kind == HubCmd::Kind::RoundClose ||
               c.kind == HubCmd::Kind::PlanGo || c.kind == HubCmd::Kind::QuizNext ||
               c.kind == HubCmd::Kind::Ready || c.kind == HubCmd::Kind::MeetAsk;
    }
    bool _playHas(const HubCmd& c) const { return _playOn && !_stepCatch && _flowCmd(c); }
    bool _playReady() const {
        return _stepFound && _stepHit.act == Act::Cmd && _flowCmd(_stepHit.cmd);
    }
    // The card Play acts on has the accent's frame: the round on the Marke
    // until it is done, then the flow's first step.
    bool _playGoes() const {
        return _playReady() && (_stepHit.cmd.kind == HubCmd::Kind::PlanGo ||
                                _stepHit.cmd.kind == HubCmd::Kind::QuizNext);
    }
    bool _nextLit() const { return !_playOn || _playGoes(); }
    // Play's word: what its tap does now.
    const char* _playWord() const {
        if (strncmp(_stepLabel, "Auflösen", strlen("Auflösen")) == 0) return "Auflösen";
        switch (_stepHit.cmd.kind) {
            case HubCmd::Kind::RoundClose:
                return strcmp(_stepLabel, "Beenden") == 0 ? "Beenden" : "Schließen";
            case HubCmd::Kind::Ready:
                return "Weiter";
            default:
                return strcmp(_stepLabel, "Weiter") == 0 ? "Weiter" : "Stellen";
        }
    }
    // In Querformat Play is lower, as Ablauf schmal is, and at the right
    // edge; groß as wide as the column at the right (_flowSide).
    int16_t _playH() const { return _land ? 44 : kPlayH; }
    void _drawPlay(int16_t pw = kPlayW) {
        const int16_t ph = _playH();
        const int16_t x = _land ? (int16_t)(W - kPad - pw) : kPad,
                      y = (int16_t)(_tabY - ph - (_land ? 6 : 8));
        const bool on = _playReady();
        const bool down = on && _pressed(x, y, pw, ph);
        _frame->fillRoundRect(x, y, pw, ph, kRadius, !on ? _c.line : down ? _c.text2 : _c.accent);
        const uint16_t ink = on ? _c.ink : _c.muted;
        _tri((float)(x + pw / 2 + 2), (float)(y + (_land ? 16 : 19)), 1, _land ? 16 : 20, ink);
        if (on) {
            char w[16];
            strlcpy(w, _playWord(), sizeof(w));
            _fitText(kFontSmall, w, pw - 6);
            _textC(kFontSmall, x + pw / 2, (int16_t)(y + ph - (_land ? 7 : 9)), w, ink);
            if (_stepTag) _bigKey((int16_t)(x + pw - 11), (int16_t)(y + 11), 12);
            if (Hit* t = _hit(x, y, pw, ph, _stepHit.act, _stepHit.a)) t->cmd = _stepHit.cmd;
        }
    }

    // The one amber step of Jetzt groß: Jetzt drawn hidden, the first
    // amber button keeps its words and its tap (_keepStep).
    void _catchStep(const HubView& v) {
        const int16_t tabY = _tabY;
        const int16_t vx = _vx, vy = _vy, x0 = _v0x, y0 = _v0y, x1 = _v1x, y1 = _v1y;
        ZoneBox fin[kZones];
        ZoneLayout::boxes(Zone::Now, H, fin);
        _view(vx, vy, 0, 0, 0, 0);
        _tabY = (int16_t)(kBodyY + fin[(uint8_t)Zone::Now].h);
        const uint8_t hits = _hitCount, swipes = _swipeCount;
        _stepCatch = true;
        _stepFound = _stepTag = false;
        _drawLive(v);
        _stepCatch = false;
        _hitCount = hits;
        _swipeCount = swipes;
        _view(vx, vy, x0, y0, x1, y1);
        _tabY = tabY;
    }

    void _nowNarrow(const HubView& v) {
        // With Play in Ablauf the step is there (owner, 2026-12-19).
        if (!_playOn) _catchStep(v);
        // "Zeit starten" is no step of Play: its button stands here.
        const bool button =
            _stepFound && (!_playOn || (_stepHit.act == Act::Cmd &&
                                        _stepHit.cmd.kind == HubCmd::Kind::RoundClock));
        char title[40], sub[40];
        float frac = 0;
        uint16_t ink = _c.text;
        _nowWords(v, title, sub, sizeof(title), frac, ink);
        const int16_t h = (int16_t)(_tabY - kBodyY), cy = (int16_t)(kBodyY + h / 2);
        const int16_t r = 20, cx = kPad + r;
        for (uint8_t a = 0; a < 6; a++) _ansAt(a, cx, cy);
        _arc(cx, cy, r, r - 5, frac, ink, _c.line);
        const int16_t bw = button ? 124 : 0, bx = (int16_t)(W - kPad - bw);
        const int16_t tx = (int16_t)(cx + r + 10), tw = (int16_t)((bw ? bx - 8 : W - kPad) - tx);
        char up[40];
        _upper(title, up, sizeof(up));
        _fitText(kFontLabel, up, tw, 1);
        _label(tx, (int16_t)(cy - 5), up, _c.text2);
        _fitText(kFontBodyBold, sub, tw);
        _textL(kFontBodyBold, tx, (int16_t)(cy + 16), sub, _c.text);
        if (!button) return;
        const int16_t bh = 44, by = (int16_t)(cy - bh / 2);
        const bool down = _pressed(bx, by, bw, bh);
        _frame->fillRoundRect(bx, by, bw, bh, kRadius, down ? _c.text2 : _c.accent);
        char l[24], s[32];
        strlcpy(l, _stepLabel, sizeof(l));
        strlcpy(s, _stepSub, sizeof(s));
        if (s[0] && v.planCount) {
            char l2[32];
            _stepText(v, 0, s, l2, sizeof(s));
        }
        if (s[0]) {
            _fitText(kFontLabel, l, bw - 16);
            _fitText(kFontSmall, s, bw - 16);
            _textL(kFontLabel, bx + 10, by + 19, l, _c.ink);
            _textL(kFontSmall, bx + 10, by + 36, s, _c.ink);
        } else {
            const AaFont& f = _w(kFontHead, l) <= bw - 16 ? kFontHead : kFontLabel;
            _fitText(f, l, bw - 16);
            _textC(f, bx + bw / 2, by + (bh + AaText::capHeight(f)) / 2, l, _c.ink);
        }
        if (Hit* t = _hit(bx, by, bw, bh, _stepHit.act, _stepHit.a)) t->cmd = _stepHit.cmd;
    }

    // What runs and where it stands, in words for Jetzt schmal; frac and
    // ink for its ring.
    void _nowWords(const HubView& v, char* title, char* sub, size_t len, float& frac,
                   uint16_t& ink) {
        sub[0] = 0;
        frac = 0;
        ink = _c.text;
        if (!v.session && !v.quizOn) {
            strlcpy(title,
                    v.role == game::kHubRoleTutor ? "Wartet auf den Haupt-Hub" : "Ohne Sitzung",
                    len);
            uint16_t near = 0;
            for (uint8_t i = 0; i < v.devCount; i++)
                if (_reach(v.dev[i])) near++;
            if (!near && !_noKey(v))
                strlcpy(sub, hubknown::title(v.searching), len);
            else
                snprintf(sub, len, near == 1 ? "1 Gerät" : "%u Geräte", near);
            return;
        }
        const bool round = v.type != game::RoundType::Idle && v.type != game::RoundType::Move &&
                           (v.phase != game::Phase::Closed || v.opened);
        if (round) {
            uint8_t lc = 0, lv = 0;
            if (v.practice)
                strlcpy(title, "Proberunde", len);
            else if (v.meetAsking)
                strlcpy(title, "Kennenlernfrage", len);
            else if (v.quizAsking)
                strlcpy(title, "Zufallsfrage", len);
            else if (_catOf(v.roundPreset, v.roundQuiz, lc, lv))
                strlcpy(title, _cats()[lc].name, len);
            else
                snprintf(title, len, "Runde %u", v.roundNo);
            const uint16_t of = v.inRound();
            if (v.phase == game::Phase::Announced) {
                strlcpy(sub, "Gleich geht es los", len);
            } else if (v.phase == game::Phase::Open) {
                if (v.closesIn)
                    snprintf(sub, len, "Alle fertig, schließt in %u s", v.closesIn);
                else
                    snprintf(sub, len, "%u von %u gedrückt", v.answered, of);
                frac = of ? (float)v.answered / of : 0;
            } else if (v.rights) {
                snprintf(sub, len, "%u von %u richtig", v.rightCount(), of);
                frac = of ? (float)v.rightCount() / of : 0;
                ink = _c.rightHi;
            } else {
                snprintf(sub, len, v.answered == 1 ? "1 Antwort" : "%u Antworten", v.answered);
                frac = of ? (float)v.answered / of : 0;
            }
            return;
        }
        if (v.quizOn && !v.quizOnce && (!v.planCount || v.plan[0] == kHubPlanRandom) &&
            !v.console) {
            strlcpy(title, "Zufallsquiz", len);
            snprintf(sub, len, v.quizNo ? "%u Fragen gestellt" : "Noch keine Frage", v.quizNo);
            return;
        }
        if (v.login) {
            strlcpy(title, "Anmeldung", len);
            ink = _c.accent;
        } else if (v.console) {
            strlcpy(title, "Laptop führt", len);
        } else {
            strlcpy(title, "Bereit", len);
        }
        const uint16_t all = v.login                 ? v.present + _notIn(v)
                             : v.members > v.present ? v.members
                                                     : v.present;
        snprintf(sub, len, "%u von %u dabei", v.present, all);
        frac = all ? (float)v.present / all : 0;
    }

    // ── Wischen (owner, 2026-12-19) ──────────────────────────────────────────
    // Geräte groß and the Zeitstrahl page sideways. A touch that starts on
    // one waits for its release: sideways far enough it pages
    // (swipeStep), else it is the tap at its start.
    enum class Swipe : uint8_t { None, Devices, Flow, AllList, Moves, Strip };
    struct SwipeArea {
        int16_t x, y, w, h;
        Swipe kind;
    };
    SwipeArea _swipes[4] = {};
    uint8_t _swipeCount = 0;
    Swipe _heldKind = Swipe::None;
    int16_t _heldX = 0, _heldY = 0;
    uint32_t _heldAt = 0;
    uint16_t _devPages = 1;                    // Geräte groß as drawn last
    uint16_t _stripPage = 0, _stripPages = 1;  // Geräte schmal
    int16_t _tlShown = 0;                      // the Zeitstrahl's shift as drawn last

    void _swipeArea(int16_t x, int16_t y, int16_t w, int16_t h, Swipe kind) {
        int32_t x0 = x + _vx, y0 = y + _vy, x1 = x0 + w, y1 = y0 + h;
        if (x0 < _v0x) x0 = _v0x;
        if (y0 < _v0y) y0 = _v0y;
        if (x1 > _v1x) x1 = _v1x;
        if (y1 > _v1y) y1 = _v1y;
        if (x1 <= x0 || y1 <= y0 || _swipeCount >= sizeof(_swipes) / sizeof(_swipes[0])) return;
        _swipes[_swipeCount++] = {(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0),
                                  kind};
    }
    Swipe _swipeAt(int16_t x, int16_t y) const {
        for (uint8_t i = 0; i < _swipeCount; i++) {
            const SwipeArea& s = _swipes[i];
            if (x >= s.x && y >= s.y && x < s.x + s.w && y < s.y + s.h) return s.kind;
        }
        return Swipe::None;
    }
    void _swipe(Swipe kind, int8_t step) {
        if (kind == Swipe::Devices) {
            const int32_t p = (int32_t)_devPage + step;
            if (p >= 0 && p < _devPages) _devPage = (uint16_t)p;
        } else if (kind == Swipe::Flow) {
            _tlShift = _tl.page(_tlShown, step);
            _planSel = 0xFF;
            _cardSel = 0;
        } else if (kind == Swipe::AllList) {
            const int32_t p = (int32_t)_allPage + step;
            if (p >= 0 && p < _allPages) _allPage = (uint16_t)p;
        } else if (kind == Swipe::Moves) {
            _movePage = (uint8_t)(_movePage + step < 0 ? 0 : _movePage + step);
        } else if (kind == Swipe::Strip) {
            const int32_t p = (int32_t)_stripPage + step;
            if (p >= 0 && p < _stripPages) _stripPage = (uint16_t)p;
        }
    }

    // Page dots, the current one larger; a triangle at each side goes a
    // page back or on (Act with a = the page, or 0 back and 1 on for the
    // Zeitstrahl).
    void _dots(int16_t cy, uint16_t page, uint16_t pages, Act act, bool shift = false) {
        if (pages < 2) return;
        const int16_t step = 14, w = (int16_t)((pages - 1) * step), x0 = (int16_t)(W / 2 - w / 2);
        for (uint16_t i = 0; i < pages; i++)
            _disc((int16_t)(x0 + i * step), cy, i == page ? 4 : 3, i == page ? _c.text : _c.line2);
        const int16_t aw = 44, ah = 26;
        if (page > 0) {
            const int16_t ax = (int16_t)(x0 - 12 - aw);
            _tri(ax + aw - 10, cy, 3, 10, _c.text2);
            _hit(ax, (int16_t)(cy - ah / 2), aw, ah, act, shift ? 0 : (uint8_t)(page - 1));
        }
        if (page + 1 < pages) {
            const int16_t ax = (int16_t)(x0 + w + 12);
            _tri(ax + 10, cy, 1, 10, _c.text2);
            _hit(ax, (int16_t)(cy - ah / 2), aw, ah, act, shift ? 1 : (uint8_t)(page + 1));
        }
    }

    // The session's past rounds (HubView::past) without the one in Jetzt.
    static uint8_t _pastN(const HubView& v) {
        const bool now = _nowRound(v) && v.pastCount && v.past[v.pastCount - 1].round == v.round;
        return (uint8_t)(v.pastCount - (now ? 1 : 0));
    }

    // ── Ablauf ───────────────────────────────────────────────────────────────
    // The Zeitstrahl (owner, 2026-12-19): the session's past rounds small at
    // the left with their result, the amber Jetzt-Marke, then the steps of
    // the flow, or the quiz's next question. Groß the cards grow: the first
    // carries Überspringen and Stellen, a tap on a card gives Früher, Später
    // and Entfernen in place of "+ Zufallsfrage" and "+ Eigene Frage". A
    // long one pages by a swipe. The laptop or a main hub may lead instead.
    int16_t _tlShift = -1;  // the Zeitstrahl's shift in px, -1 = at the Marke
    Timeline _tl;           // as drawn last, for a swipe
    // The flow's first card as drawn last, on the screen (x < 0: none).
    int16_t _firstX = -1, _firstY = 0, _firstW = 0, _firstH = 0;
    char _firstName[32] = "";

    void _flowZone(const HubView& v, bool big) {
        char buf[112];
        const int16_t top = kBodyY;
        // Querformat's schmal Ablauf is 66 px: the label and the cards closer.
        const bool low = _land && !big;
        const int16_t ly = (int16_t)(top + (big ? 22 : low ? 12 : 14));
        _label(kPad, ly, "ABLAUF");
        if (big) _firstX = -1;
        if (_cardsOn) return _cardsZone(v, big);
        const bool tutor = v.role == game::kHubRoleTutor;
        if (tutor && !v.planShared) {
            if (v.mainHeard && v.session && v.console)
                snprintf(buf, sizeof(buf), "Den Ablauf führt der Laptop am Haupt-Hub %s.",
                         v.mainName);
            else if (v.mainHeard)
                snprintf(buf, sizeof(buf), "Den Ablauf führt der Haupt-Hub %s.", v.mainName);
            else
                strlcpy(buf, "Den Ablauf führt der Haupt-Hub. Gerade ist keiner in Reichweite.",
                        sizeof(buf));
            if (big) {
                _wrap(kFontBody, kPad, top + 52, W - 2 * kPad, 22, buf, _c.text2);
                _roundsButton(v, kPad, _tabY - 56, W - 2 * kPad, 48);
            } else {
                _wrap(kFontSmall, kPad, top + 36, W - 2 * kPad, 17, buf, _c.text2);
            }
            return;
        }
        if (v.console) {
            if (big) return _regieConsole(v);
            snprintf(buf, sizeof(buf), "Den Ablauf führt der Laptop, Modus %s.",
                     hubModeName(v.mode));
            _wrap(kFontSmall, kPad, top + 36, W - 2 * kPad, 17, buf, _c.text2);
            return;
        }
        if (!v.session) {
            _wrap(big ? kFontBody : kFontSmall, kPad, top + (big ? 52 : 36), W - 2 * kPad,
                  big ? 22 : 17,
                  big ? "Nach „Sitzung starten“ planst du hier, was als Nächstes kommt: "
                        "Zufallsfragen und eigene Fragen gemischt."
                      : "Nach „Sitzung starten“ planst du hier, was als Nächstes kommt.",
                  _c.text2);
            return;
        }
        const bool quiz = v.quizOn && !v.quizOnce;
        const uint8_t steps = v.planCount ? v.planCount : quiz ? 1 : 0;
        if (v.planCount)
            snprintf(buf, sizeof(buf), quiz ? "noch %u, dann Zufallsquiz" : "noch %u", v.planCount);
        else
            strlcpy(buf, quiz ? "Zufallsquiz" : "", sizeof(buf));
        const bool lost = _planNote(v, big, buf, sizeof(buf));
        // Schmal the Zeitstrahl starts right of Play, in Querformat it ends
        // left of Play. Querformat groß: the Zeitstrahl at the left, the
        // moves, adding and Play in a column at the right.
        const bool side = big && _land, playR = _playOn && !big && _land;
        const int16_t lx = _playOn && !big && !_land ? (int16_t)(kPad + kPlayW + 6) : 0;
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
        // The round in Jetzt is the card on the Marke; closed, it is not
        // yet one of the past ones.
        const bool now = _nowRound(v);
        const uint8_t pastN = _pastN(v);
        Timeline& tl = _tl;
        tl.s = big ? Timeline::Sizes{36, 40, 200, 128, 8} : Timeline::Sizes{32, 36, 116, 100, 6};
        tl.past = pastN;
        tl.next = steps;
        tl.viewW = vw;
        tl.nowW = !now ? 0 : big ? 150 : _nowCardW(v);
        // Groß a + at the Marke puts a card in as the next one (owner,
        // 2026-12-19: "an der Jetzt-Position einfügen").
        const bool plus = big && v.leads && v.planCount < HubView::kPlanMax;
        tl.plusW = plus ? 32 : 0;
        // Rückgängig where the card left (owner, 2026-12-19).
        const bool undo = big && v.leads && _undoOn(v) && v.planCount < HubView::kPlanMax;
        tl.gapAt = undo ? (_undoAt < steps ? _undoAt : steps) : 0xFF;
        tl.gapW = undo ? 96 : 0;
        int16_t sh = big && _tlShift >= 0 ? tl.clamp(_tlShift) : tl.anchor();
        if (steps && (!big || _tlShift < 0)) sh = tl.keep(0, sh);
        if (now && (!big || _tlShift < 0)) sh = tl.keepNow(sh);
        if (big && _planSel < steps) sh = tl.keep(_planSel, sh);
        if (undo && _tlShift < 0) sh = tl.keepGap(sh);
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
        const bool running = v.type != game::RoundType::Idle && v.type != game::RoundType::Move &&
                             v.phase != game::Phase::Closed;

        // Past rounds, oldest at the left.
        if (_pastSel >= pastN) _pastSel = 0xFF;
        for (uint8_t i = 0; i < pastN; i++) {
            const int16_t x = (int16_t)(tl.pastX(i) - sh), w = tl.s.pastW;
            if (x + w < 0 || x >= vw) continue;
            _pastCard(v.past[i], x, cy0, w, big ? 64 : ch, big);
            if (big && _pastSel == i) _frameRect(x, cy0, w, 64, _c.text);
            if (big) _hit(x, cy0, w, 64, Act::PastSel, i);
            _disc((int16_t)(x + w / 2), axis, 2, _c.line2);
        }
        // The Jetzt-Marke: a bar in amber, a disc on the line; a round that
        // runs fills it.
        const int16_t mx = (int16_t)(tl.marker() - sh);
        if (mx > -8 && mx < vw + 8) {
            _fill((int16_t)(mx - 1), (int16_t)(cy0 - 4), 3, (int16_t)(axis - cy0 + 4), _c.accent);
            _disc(mx, axis, running ? 7 : 5, _c.accent);
            if (running) _disc(mx, axis, 3, _c.bg);
        }
        if (now) _nowCard(v, (int16_t)(tl.nowX() - sh), cy0, tl.nowW, ch, big);
        if (plus) {
            const int16_t px = (int16_t)(tl.plusX() - sh), py = (int16_t)(cy0 + 22);
            const bool down = _pressed((int16_t)(px - 15), (int16_t)(py - 15), 30, 30);
            _disc(px, py, 13, down ? _c.text2 : _c.line2);
            _fill((int16_t)(px - 6), (int16_t)(py - 1), 12, 3, _c.text);
            _fill((int16_t)(px - 1), (int16_t)(py - 6), 3, 12, _c.text);
            _hit((int16_t)(px - 16), (int16_t)(py - 16), 32, 32, Act::PlanOpen, kPlanFront);
        }
        if (!steps && !undo) {
            const int16_t tx = (int16_t)(tl.after() - sh + 2);
            if (big && vw - kPad - tx < 150)
                _wrap(kFontSmall, tx, cy0 + 30, vw - kPad - tx, 17, "Noch nichts geplant.",
                      _c.text2);
            else if (big)
                _wrap(kFontBody, tx, cy0 + 30, vw - kPad - tx, 22,
                      side ? "Noch nichts geplant. Häng rechts Fragen an; Play stellt sie der "
                             "Reihe nach."
                           : "Noch nichts geplant. Häng unten Fragen an; Play stellt sie der "
                             "Reihe nach.",
                      _c.text2);
            else if (tx + _w(kFontSmall, "Noch nichts geplant") <= vw - 4)
                _textL(kFontSmall, tx, (int16_t)(cy0 + ch / 2 + 5), "Noch nichts geplant",
                       _c.muted);
        }
        for (uint8_t j = 0; j < steps; j++) {
            const int16_t x = (int16_t)(tl.nextX(j) - sh), w = tl.nextWidth(j);
            if (x + w < 0 || x >= vw) continue;
            _stepCard(v, j, x, cy0, w, big && j ? 72 : ch, big, running);
            _disc((int16_t)(x + w / 2), axis, 3, j == 0 && _nextLit() ? _c.accent : _c.text2);
        }
        if (undo) {
            const int16_t ux = (int16_t)(tl.gapX() - sh);
            if (ux + tl.gapW > 0 && ux < vw) _undoCard(ux, cy0, tl.gapW, 72);
        }
        if (lx || side || playR) _view(vx, vy, x0, y0, x1, y1);
        if (!big) {
            if (_playOn) _drawPlay();
            return;
        }
        if (side) return _flowSide(v, axis, tl.dot(sh), tl.dots(), pastN, vw);
        _dots((int16_t)(axis + 16), tl.dot(sh), tl.dots(), Act::TlPage, true);

        // Below: the moves of the card picked, Nochmal for a past one, else
        // adding to the flow; the second row right of Play.
        const int16_t by = (int16_t)(axis + 32), bh = 42, gap = 8;
        const int16_t cx = _playOn ? (int16_t)(kPad + kPlayW + 6) : kPad;
        const int16_t ry = (int16_t)(by + bh + 6), rw = (int16_t)(W - kPad - cx);
        const int16_t half2 = (int16_t)((rw - gap) / 2);
        if (_planSel < v.planCount) {
            static const char* const kMoves[3] = {"Früher", "Später", "Entfernen"};
            const int16_t bw = (int16_t)((W - 2 * kPad - 2 * gap) / 3);
            for (uint8_t k = 0; k < 3; k++) {
                const bool on = v.planId[_planSel] &&
                                (k == 2 || (k == 0 ? _planSel > 0 : _planSel + 1 < v.planCount));
                _cmdButton((int16_t)(kPad + k * (bw + gap)), by, bw, bh, kMoves[k],
                           on ? Btn::Secondary : Btn::Off, _moveCmd(v, k));
            }
            // Als Nächstes and Ändern (owner, 2026-12-19).
            _cmdButton(cx, ry, half2, 44, "Als Nächstes", _planSel ? Btn::Secondary : Btn::Off,
                       _moveCmd(v, 3));
            _button((int16_t)(cx + half2 + gap), ry, (int16_t)(rw - half2 - gap), 44, "Ändern",
                    Btn::Secondary, Act::PlanOpen, _planSel);
            if (_playOn) _drawPlay();
            return;
        } else if (_pastSel < pastN) {
            const PastRound& p = v.past[_pastSel];
            const int16_t kw = 132;
            _pastWords(v, p, kPad, by, (int16_t)(W - 2 * kPad - kw - gap), bh);
            _button((int16_t)(W - kPad - kw), by, kw, bh, "Korrigieren", Btn::Secondary,
                    Act::PastFix, _pastSel);
            _pastAgain(v, p, cx, ry, rw, 44);
            if (_playOn) _drawPlay();
            return;
        } else {
            const bool catalog = v.quizState == 2;
            const bool can = v.leads && v.planCount < HubView::kPlanMax;
            const int16_t half = (int16_t)((W - 2 * kPad - gap) / 2);
            _cmdButton(kPad, by, half, bh, "+ Zufallsfrage",
                       can && catalog ? Btn::Secondary : Btn::Off,
                       _cmd(HubCmd::Kind::PlanAdd, kHubPlanRandom));
            _button((int16_t)(kPad + half + gap), by, (int16_t)(W - 2 * kPad - half - gap), bh,
                    "+ Eigene Frage", can ? Btn::Secondary : Btn::Off, Act::PlanOpen, kPlanEnd);
        }
        // Play at the bottom left, the Kategorien beside it.
        _catBox(v, cx, ry, rw, 44);
        if (_playOn) _drawPlay();
    }

    // Ablauf groß in Querformat: the dots under the Zeitstrahl (vw wide);
    // in the column at the right the moves of the card picked, Nochmal for
    // a past one, else adding and the Kategorien; Play at its foot.
    static constexpr int16_t kFlowSideW = 168;
    void _flowSide(const HubView& v, int16_t axis, uint16_t dot, uint16_t dots, uint8_t pastN,
                   int16_t vw) {
        {
            const int16_t keepW = W;
            const int16_t vx = _vx, vy = _vy, x0 = _v0x, y0 = _v0y, x1 = _v1x, y1 = _v1y;
            _view(vx, vy, x0, y0, (int16_t)(vx + vw), y1);
            W = vw;
            _dots((int16_t)(axis + 16), dot, dots, Act::TlPage, true);
            W = keepW;
            _view(vx, vy, x0, y0, x1, y1);
        }
        const int16_t cx = (int16_t)(W - kPad - kFlowSideW), cw = kFlowSideW, gap = 8;
        const int16_t half = (int16_t)((cw - gap) / 2), bh = 40;
        const int16_t r1 = kBodyY + 4, r2 = (int16_t)(r1 + bh + 4), r3 = (int16_t)(r2 + bh + 4);
        if (_planSel < v.planCount) {
            static const char* const kMoves[3] = {"Früher", "Später", "Entfernen"};
            for (uint8_t k = 0; k < 3; k++) {
                const bool on = v.planId[_planSel] &&
                                (k == 2 || (k == 0 ? _planSel > 0 : _planSel + 1 < v.planCount));
                _cmdButton((int16_t)(cx + (k % 2) * (half + gap)), k < 2 ? r1 : r2, half, bh,
                           kMoves[k], on ? Btn::Secondary : Btn::Off, _moveCmd(v, k));
            }
            _button((int16_t)(cx + half + gap), r2, half, bh, "Ändern", Btn::Secondary,
                    Act::PlanOpen, _planSel);
            _cmdButton(cx, r3, cw, bh, "Als Nächstes", _planSel ? Btn::Secondary : Btn::Off,
                       _moveCmd(v, 3));
        } else if (_pastSel < pastN) {
            const PastRound& p = v.past[_pastSel];
            _pastWords(v, p, cx, r1, cw, bh);
            _button(cx, r2, cw, bh, "Korrigieren", Btn::Secondary, Act::PastFix, _pastSel);
            _pastAgain(v, p, cx, r3, cw, bh);
        } else {
            const bool catalog = v.quizState == 2;
            const bool can = v.leads && v.planCount < HubView::kPlanMax;
            _cmdButton(cx, r1, cw, bh, "+ Zufallsfrage", can && catalog ? Btn::Secondary : Btn::Off,
                       _cmd(HubCmd::Kind::PlanAdd, kHubPlanRandom));
            _button(cx, r2, cw, bh, "+ Eigene Frage", can ? Btn::Secondary : Btn::Off,
                    Act::PlanOpen, kPlanEnd);
            _catBox(v, cx, r3, cw, bh);
        }
        if (_playOn) _drawPlay(kFlowSideW);
    }

    // At the right of "ABLAUF" in place of the count (#593): the main hub does
    // not answer (true), a change waits for it, or who changed the card
    // picked last on another hub.
    bool _planNote(const HubView& v, bool big, char* out, size_t len) const {
        const char* main = v.mainName[0] ? v.mainName : "Haupt-Hub";
        if (v.planLost) return snprintf(out, len, "%s antwortet nicht", main), true;
        if (v.planGrey) return snprintf(out, len, "wartet auf %s", main), false;
        if (!big || _planSel >= v.planCount) return false;
        const uint16_t by = v.planBy[_planSel];
        const char* who = !by && v.role == game::kHubRoleTutor ? main : nullptr;
        for (uint8_t i = 0; by && !who && i < v.hubCount; i++)
            if (flowHub(v.hubs[i].mac) == by) who = v.hubs[i].name;
        if (who) snprintf(out, len, "zuletzt %s", who);
        return false;
    }
    // The main hub has not answered for this card yet.
    static bool _waits(const HubView& v, uint8_t i) { return i < 16 && ((v.planGrey >> i) & 1); }

    // A card's own settings in words: "anonym, 30 s, nur Hub".
    static void _setWords(uint8_t set, char* out, size_t len) {
        static const char* kA[4] = {"", "sichtbar", "anonym", "Hardware-anonym"};
        static const char* kT[5] = {"", "ohne Zeit", "15 s", "30 s", "60 s"};
        static const char* kR[3] = {"", "an alle", "nur Hub"};
        const char* part[3] = {kA[PlanSet::anon(set)], kT[PlanSet::time(set) % 5],
                               kR[PlanSet::reveal(set) % 3]};
        size_t at = 0;
        out[0] = 0;
        for (uint8_t i = 0; i < 3 && at < len; i++) {
            if (!part[i][0]) continue;
            const int n = snprintf(out + at, len - at, at ? ", %s" : "%s", part[i]);
            if (n > 0) at += (size_t)n;
        }
    }

    // A round in Jetzt (owner, 2026-12-19): from Gestellt to Zu, then
    // Weiter or another step makes it a past one.
    static bool _nowRound(const HubView& v) {
        return v.session && v.round && v.type != game::RoundType::Idle &&
               v.type != game::RoundType::Move && (v.phase != game::Phase::Closed || v.opened);
    }

    // The round in Jetzt on the Marke (owner, 2026-12-19: "die laufende Frage
    // als Karte aus dem Zeitstrahl, mit Schritten"): in Jetzt's blue in the
    // accent's frame, its mark and name, its steps Gestellt, Zu and, for a
    // Quizfrage, Aufgelöst. A tap makes Jetzt groß.
    void _nowTitle(const HubView& v, bool big, char* title, char* sub, size_t len, float& frac,
                   uint16_t& ink) {
        _nowWords(v, title, sub, len, frac, ink);
        // The small card has room for one short word.
        if (!big && v.practice) strlcpy(title, "Probe", len);
        if (!big && v.meetAsking)
            strlcpy(title, v.type == game::RoundType::Scale ? "Skala" : "Frage", len);
    }
    // The small card as wide as its word needs, from 96 px on.
    int16_t _nowCardW(const HubView& v) {
        char title[40], sub[40];
        float frac = 0;
        uint16_t ink = 0;
        _nowTitle(v, false, title, sub, sizeof(title), frac, ink);
        const int16_t w = (int16_t)(18 + 15 + _w(kFontSmall, title) + 6);
        return w < 96 ? 96 : w > 124 ? 124 : w;
    }
    void _nowCard(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h, bool big) {
        _frame->fillRoundRect(x, y, w, h, kRadius, _zoneCol[1 + (uint8_t)Zone::Now]);
        _frameRect(x, y, w, h, _playGoes() ? _c.text2 : _c.accent);
        const int16_t gx = (int16_t)(x + 18), gy = (int16_t)(y + (big ? 20 : 16));
        // A Kennenlernfrage's Skala may have ends no preset has.
        const uint8_t preset = v.meetAsking && v.type == game::RoundType::Scale
                                   ? (uint8_t)HubPreset::Scale
                                   : v.roundPreset;
        if (v.quizAsking || preset < kHubPresetCount)
            _kindGlyph(v.quizAsking ? kHubPlanRandom
                                    : (uint8_t)(preset | (v.roundQuiz ? kHubQuiz : 0) |
                                                (v.type == game::RoundType::Votes ? kHubVotes : 0)),
                       gx, gy, _c.text, _zoneCol[1 + (uint8_t)Zone::Now]);
        char title[40], sub[40];
        float frac = 0;
        uint16_t ink = _c.text;
        _nowTitle(v, big, title, sub, sizeof(title), frac, ink);
        const int16_t tx = (int16_t)(gx + (big ? 18 : 15));
        const int16_t tw = (int16_t)(x + w - 6 - tx);
        const AaFont& tf = big ? _typeFor(title, tw, kFontBodyBold, kFontSmall) : kFontSmall;
        _fitText(tf, title, tw);
        _textL(tf, tx, (int16_t)(gy + (big ? 6 : 5)), title, _c.text);
        // The steps: reached ones filled in the accent.
        const bool choiceQuiz =
            v.type == game::RoundType::Choice && (v.roundQuiz || v.quizAsking || v.multi);
        const uint8_t n = v.practice ? 1 : choiceQuiz ? 3 : 2;
        const bool reached[3] = {v.phase != game::Phase::Announced, v.phase == game::Phase::Closed,
                                 v.rights != 0};
        static const char* const kStep[3] = {"Gestellt", "Zu", "Aufgelöst"};
        if (big) {
            _fitText(kFontSmall, sub, (int16_t)(w - 20));
            _textL(kFontSmall, (int16_t)(x + 10), (int16_t)(y + 48), sub, ink);
            for (uint8_t k = 0; k < n; k++) {
                const int16_t ry = (int16_t)(y + 76 + k * 22), cx = (int16_t)(x + 18);
                if (k) _fill((int16_t)(cx - 1), (int16_t)(ry - 16), 2, 12, _c.text2);
                if (reached[k])
                    _disc(cx, ry, 6, _c.accent);
                else
                    _ring(cx, ry, 6, 4, _c.text2);
                _textL(kFontSmall, (int16_t)(cx + 14), (int16_t)(ry + 5), kStep[k],
                       reached[k] ? _c.text : _c.text2);
            }
            _textR(kFontSmall, (int16_t)(x + w - 8), (int16_t)(y + h - 10), "JETZT", _c.accent);
        } else {
            const int16_t ry = (int16_t)(y + h - 12), x0 = (int16_t)(x + 12);
            _hline(x0, ry, (int16_t)((n - 1) * 16), _c.text2);
            for (uint8_t k = 0; k < n; k++) {
                const int16_t cx = (int16_t)(x0 + k * 16);
                if (reached[k])
                    _disc(cx, ry, 4, _c.accent);
                else {
                    _disc(cx, ry, 4, _c.text2);
                    _disc(cx, ry, 2, _zoneCol[1 + (uint8_t)Zone::Now]);
                }
            }
        }
        _hit(x, y, w, h, Act::Zone, (uint8_t)Zone::Now);
    }

    // A past round: its mark, below how it went (right of all, or the
    // answers).
    // Rückgängig: where the card left, an outline with a turning arrow; a
    // tap puts the card back with its settings.
    void _undoCard(int16_t x, int16_t y, int16_t w, int16_t h) {
        const bool down = _pressed(x, y, w, h);
        _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line : _c.bg);
        _frame->drawRoundRect(x, y, w, h, kRadius, _c.text2);
        const int16_t cx = (int16_t)(x + w / 2), cy = (int16_t)(y + 26);
        // Turning back: the ring open at the upper right, the tip there.
        const float ends[2] = {90.0f, 360.0f};
        const uint16_t cols[2] = {down ? _c.line : _c.bg, _c.text};
        _ringParts(cx, cy, 11, 8, ends, cols, 2);
        _tri((float)(cx + 9), (float)(cy - 8), 3, 9, _c.text);
        _textC(kFontLabel, cx, (int16_t)(y + h - 14), "Rückgängig", _c.text);
        if (Hit* hh = _hit(x, y, w, h, Act::Cmd))
            hh->cmd =
                _cmd(HubCmd::Kind::PlanAdd, _undoStep, PlanAddArg::make(_undoSet, false, _undoAt));
    }

    void _pastCard(const PastRound& p, int16_t x, int16_t y, int16_t w, int16_t h, bool big) {
        _frame->fillRoundRect(x, y, w, h, 4, _c.panel);
        const int16_t cx = (int16_t)(x + w / 2), cy = (int16_t)(y + (big ? 22 : 16));
        const uint16_t ink = p.struck ? _c.grey : _c.text2;
        const uint8_t step = pastStep(p);
        if (step != PastRound::kNoStep)
            _kindGlyph(step, cx, cy, ink, _c.panel);
        else
            _disc(cx, cy, 4, ink);
        char buf[12];
        if (p.rights)
            snprintf(buf, sizeof(buf), "%u/%u", p.rightCount(), p.of);
        else
            snprintf(buf, sizeof(buf), "%u", p.answered);
        _fitText(kFontSmall, buf, w - 4);
        const int16_t ty = (int16_t)(y + h - (big ? 10 : 7));
        _textC(kFontSmall, cx, ty, buf, p.struck ? ink : p.rights ? _c.rightHi : _c.text2);
        // Gestrichen: crossed out from corner to corner.
        if (p.struck) _stroke(x + 5.0f, y + h - 5.0f, x + w - 5.0f, y + 5.0f, 2.2f, _c.wrong);
    }

    // Below the Zeitstrahl: how the past round picked went.
    void _pastWords(const HubView& v, const PastRound& p, int16_t x, int16_t y, int16_t w,
                    int16_t h) {
        char res[64];
        _panel(x, y, w, h, _pressed(x, y, w, h));
        _tri(x + w - 11, y + h / 2, 1, 7, _c.muted);
        _hit(x, y, w, h, Act::PastOpen, _pastSel);
        w = (int16_t)(w - 32);
        if (p.struck)
            strlcpy(res, "Gestrichen", sizeof(res));
        else
            _pastOutcome(v, p, p.rights, res, sizeof(res) - 3);
        const AaFont& f = _w(kFontBody, res) <= w ? kFontBody : kFontSmall;
        _fitText(f, res, w);
        _textL(f, x + 12, y + (h + AaText::capHeight(f)) / 2, res, p.struck ? _c.text2 : _c.text);
    }

    void _pastAgain(const HubView& v, const PastRound& p, int16_t x, int16_t y, int16_t w,
                    int16_t h) {
        const bool again = p.step != PastRound::kNoStep && v.leads &&
                           v.planCount < HubView::kPlanMax &&
                           (p.step != kHubPlanRandom || v.quizState == 2);
        _cmdButton(x, y, w, h,
                   p.step == kHubPlanRandom ? "Zufallsfrage als Nächstes" : "Nochmal als Nächstes",
                   again ? Btn::Secondary : Btn::Off, _cmd(HubCmd::Kind::PlanAdd, p.step, 1));
    }

    // A step of the flow; the first in the accent's frame. Groß: a
    // Zufallsfrage shows its question (only on this hub), the first step
    // Stellen and for a Zufallsfrage Überspringen. A tap on a step of the
    // flow picks it for Früher, Später and Entfernen.
    void _stepCard(const HubView& v, uint8_t j, int16_t x, int16_t y, int16_t w, int16_t h,
                   bool big, bool running) {
        char l1[32], l2[32];
        const bool random = !v.planCount || v.plan[j] == kHubPlanRandom;
        const bool sel = big && v.planCount && _planSel == j;
        if (v.planCount) {
            _stepText(v, j, l1, l2, sizeof(l1));
        } else {
            strlcpy(l1, "Zufallsfrage", sizeof(l1));
            strlcpy(l2, v.nextQ ? v.nextQ->category : "", sizeof(l2));
        }
        // With Play the first card keeps only Überspringen for a Zufallsfrage.
        const int16_t foot = big && !j && (!_playOn || random) ? 44 : 0;
        const bool down = big && v.planCount && _pressed(x, y, w, (int16_t)(h - foot));
        _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line : _c.panel);
        if (sel)
            _frameRect(x, y, w, h, _c.text);
        else if (j == 0 && _nextLit())
            _frameRect(x, y, w, h, _c.accent);
        if (j == 0) {
            _firstX = (int16_t)(x + _vx);
            _firstY = (int16_t)(y + _vy);
            _firstW = w;
            _firstH = h;
            strlcpy(_firstName, l1, sizeof(_firstName));
        }
        const bool waits = _waits(v, j);
        const uint16_t ink = waits ? _c.grey : j == 0 ? _c.text : _c.text2;
        const int16_t gx = (int16_t)(x + (big ? 18 : 14)), gy = (int16_t)(y + (big ? 20 : 15));
        _kindGlyph(random ? kHubPlanRandom : v.plan[j], gx, gy, ink, down ? _c.line : _c.panel);
        const int16_t tx = (int16_t)(gx + (big ? 18 : 14)),
                      tw = (int16_t)(x + w - (big ? 6 : 4) - tx);
        const AaFont& tf = big ? _typeFor(l1, tw, kFontBodyBold, kFontSmall) : kFontLabel;
        _fitText(tf, l1, tw);
        _textL(tf, tx, (int16_t)(gy + (big ? 6 : 5)), l1, waits ? _c.grey : _c.text);
        _fitText(kFontSmall, l2, w - (big ? 20 : 12));
        _textL(kFontSmall, (int16_t)(x + (big ? 10 : 6)), (int16_t)(y + (big ? 48 : 38)), l2,
               waits ? _c.grey : _c.text2);
        // The card's own settings (owner, 2026-12-19): named in the accent,
        // schmal a dot.
        const uint8_t set = v.planCount ? v.planSet[j] : 0;
        int16_t qShift = 0;
        if (set && big) {
            char sw[40];
            _setWords(set, sw, sizeof(sw));
            _fitText(kFontSmall, sw, w - 20);
            _textL(kFontSmall, (int16_t)(x + 10), (int16_t)(y + 65), sw,
                   waits ? _c.grey : _c.accent);
            qShift = 16;
        } else if (set) {
            _disc((int16_t)(x + w - 7), (int16_t)(y + 7), 3, _c.accent);
        }
        if (v.planCount && big) _hit(x, y, w, (int16_t)(h - foot), Act::PlanSel, j);
        if (!big || j != 0) return;
        // The question of a Zufallsfrage, then Überspringen and Stellen.
        const int16_t qy = (int16_t)(y + 56 + qShift), by = (int16_t)(y + h - 38), bh = 32;
        // A Tutor-Hub gets the text when it is asked for (#593).
        const bool ask =
            v.role == game::kHubRoleTutor && v.nextQ && !v.operating && !waits && v.offerText == 0;
        if (random) {
            // All in the room above the buttons (Querformat's cards are lower).
            static const AaFont* const kQ[1] = {&kFontSmall};
            static const int16_t kQH[1] = {16};
            const int16_t qh = (int16_t)(by - 4 - qy);
            if (v.nextQ && v.operating)
                _textBox("Die Frage zeigt der Hub, sobald sie läuft.", (int16_t)(x + 10), qy,
                         (int16_t)(w - 20), qh, _c.text2, false, kQ, kQH, 1);
            else if (v.role == game::kHubRoleTutor && v.nextQ && v.offerText != 2)
                _textBox(waits              ? "Der Haupt-Hub zieht die nächste."
                         : v.offerText == 1 ? "Der Haupt-Hub schickt die Frage."
                                            : "Die Frage steht am Haupt-Hub.",
                         (int16_t)(x + 10), qy, (int16_t)(w - 20), qh, _c.muted, false, kQ, kQH, 1);
            else if (v.nextQ)
                _textBox(v.nextQ->question, (int16_t)(x + 10), qy, (int16_t)(w - 20), qh,
                         waits ? _c.grey : _c.text2, false, kQ, kQH, 1);
            else
                _textBox(v.quizEmpty ? _noQuestion(v)
                                     : "Der Hub zieht die Frage, wenn die Runde zu ist.",
                         (int16_t)(x + 10), qy, (int16_t)(w - 20), qh, _c.muted, false, kQ, kQH, 1);
        }
        const bool go = !running && (!random || v.nextQ);
        const HubCmd cmd = _cmd(v.planCount ? HubCmd::Kind::PlanGo : HubCmd::Kind::QuizNext);
        const PresenterDo pd = v.planCount ? PresenterDo::PlanGo : PresenterDo::Offer;
        int16_t sx = (int16_t)(x + 6), sw = (int16_t)(w - 12);
        if (_playOn) {
            if (ask) {
                _cmdButton(sx, by, 80, bh, "Ansehen", Btn::Secondary, _cmd(HubCmd::Kind::FlowAsk));
                sx = (int16_t)(sx + 86);
                sw = (int16_t)(sw - 86);
            }
            if (random)
                _cmdButton(sx, by, sw, bh, "Überspringen",
                           v.nextQ && !waits ? Btn::Secondary : Btn::Off,
                           _cmd(HubCmd::Kind::QuizSkip));
            return;
        }
        if (random) {
            const int16_t kw = 98;
            _cmdButton((int16_t)(x + 6), by, kw, bh, "Überspringen",
                       v.nextQ ? Btn::Secondary : Btn::Off, _cmd(HubCmd::Kind::QuizSkip));
            sx = (int16_t)(x + 6 + kw + 6);
            sw = (int16_t)(x + w - 6 - sx);
        }
        if (go) _tagRoom(v, pd);
        _cmdButton(sx, by, sw, bh, "Stellen", go ? Btn::Primary : Btn::Off, cmd);
        if (go) _buzzTag(v, pd, sx, by, sw, bh);
    }

    // Stellen and Weiter: the step's card flies from the Zeitstrahl into
    // Jetzt while Jetzt grows (owner, 2026-12-19).
    uint32_t _flyAt = 0;
    int16_t _flyX = 0, _flyY = 0, _flyW = 0, _flyH = 0;
    char _flyName[32] = "";
    void _startFly(const HubCmd& c) {
        if (c.kind != HubCmd::Kind::PlanGo && c.kind != HubCmd::Kind::QuizNext) return;
        if (_firstX < 0 || !_zonesOn) return;
        _flyX = _firstX, _flyY = _firstY, _flyW = _firstW, _flyH = _firstH;
        strlcpy(_flyName, _firstName, sizeof(_flyName));
        _flyAt = _now ? _now : 1;
    }
    void _drawFly(const ZoneBox& now) {
        if (!_flyAt || _now - _flyAt >= kZoneMs) return;
        const int32_t t = ZoneLayout::ease(_now - _flyAt, kZoneMs);
        auto mix = [t](int16_t a, int16_t b) {
            return (int16_t)(a + ((int32_t)(b - a) * t) / 256);
        };
        const int16_t x = mix(_flyX, kPad), y = mix(_flyY, (int16_t)(now.y + 8));
        const int16_t w = mix(_flyW, W - 2 * kPad), h = mix(_flyH, 44);
        _frame->fillRoundRect(x, y, w, h, kRadius, _c.panel);
        _frameRect(x, y, w, h, _c.accent);
        char name[32];
        strlcpy(name, _flyName, sizeof(name));
        _fitText(kFontBodyBold, name, w - 20);
        _textL(kFontBodyBold, (int16_t)(x + 10), (int16_t)(y + 24), name, _c.text);
    }

    // ── Geräte groß ──────────────────────────────────────────────────────────
    // Every device as a tile (owner, 2026-12-19: in place of the sheet
    // Teilnehmende): in a session the Presenter first, then the players by
    // their right answers, then the others in reach, the hubs last; out of
    // a session the hubs first. A swipe or the dots page.
    void _devicesZone(const HubView& v) {
        uint8_t idx[HubView::kHubs + HubView::kMaxDevs + 1];
        uint8_t count = 0;
        auto hubs = [&]() {
            for (uint8_t pass = 0; pass < 2; pass++)
                for (uint8_t i = 0; i < v.hubCount; i++) {
                    const HubDev& d = v.hubs[i];
                    const bool tutor = d.hubHeard && d.hubRole == game::kHubRoleTutor;
                    if (d.state != HubDev::State::Gone && tutor == (pass == 1))
                        idx[count++] = (uint8_t)(0x80 | i);
                }
        };
        if (!v.session) hubs();
        // Devices: teachers first, then by place in a session (members
        // before the rest), else in the view's order.
        auto key = [&](const HubDev& d) -> uint32_t {
            if (d.teacher) return 0;
            if (!v.session) return 1;
            if (!d.inSession) return 0x3000000u;
            return (_ownNumber(v, d) ? 0x2000000u : 0x1000000u) |
                   ((uint32_t)(255 - v.bestAt(d)) << 16) | (d.n ? d.n : 0xFFFF);
        };
        const uint8_t first = count;
        for (uint8_t i = 0; i < v.devCount; i++) {
            if (v.dev[i].state == HubDev::State::Gone ||
                (_atAnswer(v, v.dev[i]) && !_ownNumber(v, v.dev[i])))
                continue;
            const uint32_t k = key(v.dev[i]);
            uint8_t at = count++;
            while (at > first && key(v.dev[idx[at - 1]]) > k) {
                idx[at] = idx[at - 1];
                at--;
            }
            idx[at] = i;
        }
        if (v.session) hubs();
        const int16_t top = (int16_t)(_devHead(v) + 2);
        bool devices = false;
        for (uint8_t i = 0; i < count; i++) devices |= !(idx[i] & 0x80);
        if (v.joinAvailable) idx[count++] = kJoinTile;
        uint16_t buzzers = 0;
        if (!devices && !_nearCount(v, buzzers)) {
            // Under the hubs' tiles and Gerät aufnehmen.
            const uint8_t per = _land ? 4 : kDevCols;
            const int16_t ty =
                (int16_t)(top + (count + per - 1) / per * (kDevTileH + kDevGap) + 26);
            if (_noKey(v))
                _wrap(kFontBody, kPad, ty, W - 2 * kPad, 22,
                      "Ohne Funknetz hört kein Gerät auf diesen Hub. Richte es in Jetzt ein.",
                      _c.muted);
            else
                _wakeHelp(v, kPad, (int16_t)(ty - 16), W - 2 * kPad, (int16_t)(_tabY - ty + 12));
            if (!count) return;
        }
        // Querformat: four columns, and the dots' line for the tiles where
        // all fit on one page (owner, 2026-12-19: all nine without paging).
        const uint8_t cols = _land ? 4 : kDevCols;
        const int16_t dotsH = 22;
        int16_t rows = (int16_t)((_tabY - top - dotsH + kDevGap) / (kDevTileH + kDevGap));
        const int16_t all = (int16_t)((_tabY - top - 4 + kDevGap) / (kDevTileH + kDevGap));
        if (_land && count <= cols * all) rows = all;
        if (rows < 1) rows = 1;
        const uint16_t per = (uint16_t)(cols * rows);
        const uint16_t pages = (uint16_t)((count + per - 1) / per);
        if (_devPage >= pages) _devPage = 0;
        _devPages = pages;
        if (pages > 1)
            _swipeArea(0, top, W, (int16_t)(rows * (kDevTileH + kDevGap)), Swipe::Devices);
        const int16_t tw = (W - 2 * kPad - (cols - 1) * kDevColGap) / cols;
        for (uint16_t k = 0; k < per; k++) {
            const uint16_t at = (uint16_t)(_devPage * per + k);
            if (at >= count) break;
            const int16_t x = (int16_t)(kPad + (k % cols) * (tw + kDevColGap));
            const int16_t y = (int16_t)(top + (k / cols) * (kDevTileH + kDevGap));
            if (idx[at] == kJoinTile)
                // Alone in four columns it takes two, for its whole text.
                _joinTile(v, x, y, count == 1 && cols > 2 ? 2 * tw + kDevColGap : tw, kDevTileH);
            else if (idx[at] & 0x80)
                _hubTile(v, idx[at] & 0x7F, x, y, tw, kDevTileH);
            else {
                _devTile(v, idx[at], x, y, tw, kDevTileH);
                _devAt(idx[at], (int16_t)(x + kDevTileH / 2), (int16_t)(y + kDevTileH / 2));
            }
        }
        _dots((int16_t)(_tabY - dotsH / 2 - 2), _devPage, pages, Act::DevPage);
    }

    // Why there is no Zufallsfrage, in the place of its categories.
    static const char* _noQuiz(const HubView& v) {
        return v.quizState == 1   ? "Katalog lädt"
               : v.quizState == 3 ? "Keine Fragen"
               : v.cardAtLaptop   ? "SD-Karte am Laptop"
                                  : "Keine SD-Karte";
    }

    // Where the SD card is, for the lines that need it.
    static const char* _noCard(const HubView& v) {
        return v.cardAtLaptop ? "Die SD-Karte ist am Laptop." : "Keine SD-Karte.";
    }
    static const char* _cardState(const HubView& v) {
        return v.groupCard ? "steckt" : v.cardAtLaptop ? "am Laptop" : "keine";
    }

    // The hub has the radio core but no network key: the devices do not
    // hear it (docs/protocol.md, "Security").
    static bool _noKey(const HubView& v) { return v.joinAvailable && !v.joinKeyed; }

    // The header's note, "" without one.
    void _headNote(const HubView& v, char* note, size_t len) {
        note[0] = 0;
        if (_note[0] && _now - _noteAt < kNoteMs) {
            strlcpy(note, _note, len);
        } else if (v.operatedBy) {
            // An operator went on (#573): "WEITER: FUCHS".
            char who[20];
            const HubDev* d = v.byNumber(v.operatedBy);
            if (d)
                _shortName(*d, who, sizeof(who));
            else
                snprintf(who, sizeof(who), "%u", v.operatedBy);
            for (unsigned char* p = (unsigned char*)who; *p; p++) {
                // ä, ö, ü as Ä, Ö, Ü (UTF-8 0xC3 0xA4/0xB6/0xBC)
                if (p[0] == 0xC3 && (p[1] == 0xA4 || p[1] == 0xB6 || p[1] == 0xBC)) p[1] -= 0x20;
                *p = (unsigned char)toupper(*p);
            }
            snprintf(note, len, "WEITER: %s", who);
        } else if (_noKey(v)) {
            strlcpy(note, "KEIN NETZ", len);
        } else if (v.session && v.logFail) {
            // A row of the session log failed (owner, 2026-12-08); Info says more.
            strlcpy(note, "SD!", len);
        }
    }

    // The header (owner, 2026-12-19: narrower and new): an island in the
    // middle, dark like the device, with the hub's name and the gear; a tap
    // drops Einstellungen in from the top. Left and right of it the band in
    // the colour of what lies below: at the left the session as a tag in
    // its colour (TUTOR on a tutor hub), at the right the hub's own battery
    // (percent or runtime, Einstellungen > Anzeige) and the card's logo in
    // the corner. A note after a button (GESENDET …), an operator going on,
    // KEIN NETZ and SD! show in the accent beside the tag, else in its place.
    void _drawHeader(const HubView& v) {
        const bool tutor = v.role == game::kHubRoleTutor;
        // Einstellungen open: the gear in amber closes them; the header opens
        // nothing else.
        const bool sets = _inSettings();
        const Colours keep = _c;
        // A tutor hub's band is light in ink (owner, 2026-12-10).
        _fill(0, 0, W, kHeadH, tutor ? keep.text2 : _zoneCol[1]);
        if (tutor) _c.text = _c.text2 = _c.muted = _c.accent = _c.line2 = _c.ink;
        const int16_t base = (int16_t)((kHeadH + AaText::capHeight(kFontLabel)) / 2);

        // The island: the name, the gear. The name gives way to a note that
        // has no room beside it.
        char note[28];
        _headNote(v, note, sizeof(note));
        char name[sizeof(v.selfName) + 4];
        strlcpy(name, v.selfName, sizeof(name));
        _fitText(kFontLabel, name, 112, 1);
        const int16_t ih = kHeadH - 4, iy = 2;
        auto islandW = [&](int16_t n) { return (int16_t)((n ? 12 + n + 8 : 8) + 2 * kGearR + 9); };
        int16_t nw = name[0] ? _w(kFontLabel, name, 1) : 0;
        // Left of it the least Pause or Tasten takes, and TUTOR.
        if (note[0] && kPillMin + _w(kFontLabel, note) + 6 > (W - islandW(nw)) / 2) nw = 0;
        const int16_t iw = islandW(nw);
        const int16_t ix = (int16_t)((W - iw) / 2), ir = (int16_t)(ix + iw);
        _frame->fillRoundRect(ix, iy, iw, ih, ih / 2, _zoneCol[0]);
        if (nw) _textL(kFontLabel, ix + 12, base, name, keep.text, 1);
        _gear(sets ? keep.accent : keep.text2, (int16_t)(ir - 8 - kGearR), (int16_t)(kHeadH / 2));

        // Right: the logo in the corner, left of it the battery.
        int16_t right = W - 6;
        if (const HubLook::Logo* l = _look ? _look->logo(1) : nullptr) {
            const int16_t lw = _logoW(*l, 52, ih - 4);
            if (right - lw > ir + 70) {
                _logo(*l, (int16_t)(right - 52), iy + 2, 52, ih - 4, true, _c.text2);
                right = (int16_t)(right - lw - 10);
            }
        }
        const HubBattery::State bat = _ownBattery();
        if (bat.known && bat.r.present) {
            char txt[12];
            const bool charging = bat.r.usb && bat.r.charging;
            if (_batTime && !charging && bat.runtimeMin)
                _runtime(bat.runtimeMin, txt, sizeof(txt));
            else
                snprintf(txt, sizeof(txt), "%u%%", bat.r.percent);
            const bool low = _ownLow(bat);
            right = (int16_t)(right - _w(kFontLabel, txt));
            _textL(kFontLabel, right, base, txt, low ? _c.accent : _c.text2);
            right = (int16_t)(right - 5 - 22);
            _cell(right, (int16_t)(base - 11), bat.r.percent, low, charging);
        }
        if (right > ir + 4)
            _hit((int16_t)(right - 6), 0, W - right + 6, kHeadH, Act::Sheet,
                 (uint8_t)Sheet::Settings);
        _hit((int16_t)(ix - 4), 0, (int16_t)(iw + 8), kHeadH, Act::Sheet, (uint8_t)Sheet::Settings);

        // Left: the tag and the note.
        // The tag: SITZUNG A, the letter alone where that does not fit;
        // TUTOR on a tutor hub. In the session's colour: the room's
        // (game::room; yellow for the standard session, a breakout's own).
        char tag[24] = "";
        if (tutor)
            strlcpy(tag, "TUTOR", sizeof(tag));
        else if (v.session)
            // Owner (2026-12-15): a letter for people, the number stays inside.
            snprintf(tag, sizeof(tag), "SITZUNG %c", game::room::letter(v.roomColor));
        const uint16_t tagCol = hex565(game::room::screenRgb(
            game::room::valid(v.roomColor) ? v.roomColor : (uint8_t)game::Color::Yellow));
        // Pause or Tasten first, at the same place on every page (owner,
        // 2026-12-21).
        // Its word gives way to a note and to TUTOR when they need the room.
        const int16_t noteW = note[0] ? _w(kFontLabel, note, 1) + 8 : 0;
        auto tagW = [&]() -> int16_t { return tag[0] ? _w(kFontLabel, tag, 1) + 14 : 0; };
        const int16_t keepW = noteW ? noteW : tutor ? tagW() : (int16_t)0;
        int16_t x = _pausePill(v, (int16_t)(ix - 6 - keepW), base, _zoneCol[0]);
        const int16_t tagX = x;
        const int16_t room = (int16_t)(ix - 6 - x);
        if (tag[0] && !tutor && tagW() + noteW > room)
            snprintf(tag, sizeof(tag), "%c", game::room::letter(v.roomColor));
        // Too little room for the note beside the tag: it takes the tag's place.
        if (noteW && tagW() + noteW > room) tag[0] = 0;
        if (tag[0]) {
            const int16_t w = tagW();
            _frame->fillRoundRect(x, 4, w, kHeadH - 8, 4, tutor ? keep.ink : tagCol);
            _textL(kFontLabel, x + 7, base, tag, tutor ? keep.text2 : keep.ink, 1);
            x = (int16_t)(x + w + 8);
        }
        // The session sheet opens from the tag, on every page.
        if ((v.session || v.quizOn) && !sets && !tutor)
            _hit((int16_t)(tagX - 2), 0, (int16_t)(ix - 2 - tagX), kHeadH, Act::Sheet,
                 (uint8_t)Sheet::Session);
        if (note[0]) {
            // Untracked before a word is cut.
            const int16_t nr = (int16_t)(ix - 6 - x);
            const int8_t tr = _w(kFontLabel, note, 1) <= nr ? 1 : 0;
            _fitText(kFontLabel, note, nr, tr);
            _textL(kFontLabel, x, base, note, _c.accent, tr);
        }
        if (!tutor && !_zonesOn) _hline(0, kHeadH - kLine, W, _c.line);
        _c = keep;
    }

    // One device as a tile of t px at x/y: its mark; around it a ring when
    // it answered, green or copper after the resolution, dashed when out of
    // reach; a bolt while it charges, a stroke when parked, a second ring
    // for a teacher, an amber bar for a weak battery and a white bar over
    // the device whose card is open.
    void _tile(const HubDev& d, int16_t x, int16_t y, int16_t t, bool roundOpen, bool sel) {
        int16_t cx = x + t / 2, cy = y + t / 2, r = t / 2;
        bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
        _devMark(cx, cy, r - 3, d, reach, t >= 22 && d.n < 100 ? kFontLabel : kFontSmall);
        // No ring for pressed, right or wrong (owner, 2026-12-19): a player's
        // place says it, Alle Geräte marks the whole row.
        (void)roundOpen;
        if (!reach && d.state != HubDev::State::Charging)
            for (uint8_t i = 0; i < 12; i += 2)
                _segment(cx, cy, r, r - 2, i * 30.0f, i * 30.0f + 15, _c.grey);
        if (d.teacher) _ring(cx, cy, r + 3, r + 1, _c.text2);
        if (d.operates) _operatorHook(cx, cy, r);
        if (d.state == HubDev::State::Charging) {
            // A bolt on a disc at the lower right.
            float bx = cx + r * 0.62f, by = cy + r * 0.62f;
            _disc((int16_t)bx, (int16_t)by, 6, _c.bg);
            float a[6] = {bx + 1.5f, by - 5, bx - 3, by + 1, bx + 0.5f, by + 1};
            float b[6] = {bx - 1.5f, by + 5, bx + 3, by - 1, bx - 0.5f, by - 1};
            _poly(a, 3, _c.accent);
            _poly(b, 3, _c.accent);
        }
        if (d.state == HubDev::State::Parked)
            _stroke(x + 4, y + t - 4, x + t - 4, y + 4, 2.5f, _c.text2);
        if (_low(d)) _fill(x + 4, y + t + 1, t - 8, 3, _c.accent);
        if (sel) _fill(x + 3, y - 5, t - 6, 3, _c.text);
    }

    // The sheets of one device (the strip marks it).
    bool _devSheet() const {
        Sheet s = _sheet == Sheet::Confirm ? _confirmBack : _sheet;
        return s == Sheet::Device || s == Sheet::Lage || s == Sheet::Role || s == Sheet::Details ||
               s == Sheet::DevMore || s == Sheet::DevUpdates || s == Sheet::DevEquip ||
               s == Sheet::Events;
    }

    // Every device as a tile, by number: the Geräteleiste, under the header
    // over a sheet, else Geräte schmal (zone). In a round the ones that
    // answered fade, a new press lights white for kFlashMs (owner,
    // 2026-12-19).
    static constexpr uint32_t kFlashMs = 700;
    uint32_t _flashAt[HubView::kMaxDevs] = {};
    uint64_t _flashSeen = 0;  // answered in _flashRound, by index of v.dev
    uint16_t _flashRound = 0;
    uint16_t _flashSize = 0;  // the devices and the players behind them, when they share
    uint32_t _flashUntil = 0;
    void _keepFlash(const HubView& v) {
        const uint16_t size =
            v.players() > v.devCount ? (uint16_t)(v.devCount << 8 | v.players()) : 0;
        if (v.round != _flashRound || size != _flashSize) {
            _flashRound = v.round;
            _flashSize = size;
            _flashSeen = 0;
            for (uint8_t i = 0; i < v.players() && i < 64; i++)
                if (v.dev[i].answered) _flashSeen |= 1ull << i;
            return;
        }
        for (uint8_t i = 0; i < v.players() && i < 64; i++) {
            const uint64_t bit = 1ull << i;
            if (!v.dev[i].answered) {
                _flashSeen &= ~bit;
                continue;
            }
            if (_flashSeen & bit) continue;
            _flashSeen |= bit;
            // The persons at a shared buzzer light and leave at its place.
            const uint8_t at = (uint8_t)(&v.deviceOf(v.dev[i]) - v.dev);
            _flashAt[at] = _now ? _now : 1;
            _flashUntil = _now + kFlashMs;
            if (_zonesOn && _hasAnswer(v, v.dev[i]) &&
                !(_big == Zone::Devices && _numbersShown(v, v.dev[i])))
                _startFlight(i, at);
        }
    }

    // A player's place in a round (owner, 2026-12-19): once it answered it
    // leaves the Geräteleiste and Geräte groß and stands at its answer in
    // Jetzt, so who is missing is who is still in the strip. The Presenter
    // stays, a shared buzzer until everyone at it answered.
    static bool _hasAnswer(const HubView& v, const HubDev& d) {
        if (v.type == game::RoundType::Idle || v.type == game::RoundType::Move || d.teacher)
            return false;
        if (v.phase != game::Phase::Open && !v.opened) return false;
        return d.answered || d.outcome == 1 || d.outcome == 2;
    }
    static bool _atAnswer(const HubView& v, const HubDev& d) {
        return _hasAnswer(v, d) && (d.people < 2 || v.allInAt(d));
    }

    // A visible Skala (owner, 2026-12-21: everybody sees the own number):
    // Geräte groß keeps who answered, after the ones still missing, with the
    // number large beside the name.
    static bool _ownNumber(const HubView& v, const HubDev& d) {
        return _numbersShown(v, d) && d.answered && _atAnswer(v, d);
    }
    static bool _numbersShown(const HubView& v, const HubDev& d) {
        return v.type == game::RoundType::Scale && !v.anonymous && !d.anonymous && d.inSession;
    }

    // Where each device stood last in the strip or Geräte groß (its centre
    // on the screen, x < 0: not shown), and the answers' places in Jetzt
    // (0 the ring, 1-5 the fields): a device that answers flies from the
    // one to the other.
    int16_t _devAtX[HubView::kMaxDevs] = {}, _devAtY[HubView::kMaxDevs] = {};
    int16_t _ansX[6] = {-1, -1, -1, -1, -1, -1}, _ansY[6] = {};
    struct Flight {
        uint8_t dev;
        uint32_t at;
        int16_t x, y;
    };
    static constexpr uint8_t kFlights = 8;
    static constexpr uint32_t kFlightMs = 400;
    Flight _flights[kFlights] = {};
    void _devAt(uint8_t i, int16_t cx, int16_t cy) {
        if (i >= HubView::kMaxDevs || _stepCatch) return;
        _devAtX[i] = (int16_t)(cx + _vx);
        _devAtY[i] = (int16_t)(cy + _vy);
    }
    void _ansAt(uint8_t value, int16_t cx, int16_t cy) {
        if (value > 5 || _stepCatch) return;
        _ansX[value] = (int16_t)(cx + _vx);
        _ansY[value] = (int16_t)(cy + _vy);
    }
    bool _flying() const {
        for (const Flight& f : _flights)
            if (f.at && _now - f.at < kFlightMs) return true;
        return false;
    }
    void _startFlight(uint8_t i, uint8_t from) {
        if (from >= HubView::kMaxDevs || _devAtX[from] < 0) return;
        Flight* slot = &_flights[0];
        for (Flight& f : _flights)
            if (!f.at || _now - f.at >= kFlightMs) {
                slot = &f;
                break;
            }
        *slot = Flight{i, _now ? _now : 1, _devAtX[from], _devAtY[from]};
    }
    // The flights over the zones: the figure from its place in the strip to
    // its answer, to the ring where it plays anonymously.
    void _drawFlights(const HubView& v) {
        for (Flight& f : _flights) {
            if (!f.at) continue;
            if (_now - f.at >= kFlightMs || f.dev >= v.players()) {
                f.at = 0;
                continue;
            }
            const HubDev& d = v.dev[f.dev];
            const uint8_t to =
                !v.anonymous && d.value >= 1 && d.value <= 5 && _ansX[d.value] >= 0 ? d.value : 0;
            if (_ansX[to] < 0) continue;
            const int32_t t = ZoneLayout::ease(_now - f.at, kFlightMs);
            const int16_t x = (int16_t)(f.x + ((int32_t)(_ansX[to] - f.x) * t) / 256);
            const int16_t y = (int16_t)(f.y + ((int32_t)(_ansY[to] - f.y) * t) / 256);
            _playerDisc(x, y, 10, d, false, kFontLabel, to ? _keyCol[to - 1] : _c.text);
        }
    }

    // Buzzer teilen: a dot per person at the buzzer d, centred on cx; in a
    // round the ones that answered grey, unless it is anonymous.
    void _peopleDots(const HubView& v, const HubDev& d, int16_t cx, int16_t cy, bool asked) {
        const bool show = asked && !v.anonymous && !d.anonymous;
        const int16_t step = 7;
        int16_t x = (int16_t)(cx - (HubView::peopleAt(d) - 1) * step / 2);
        v.eachAt(d, [&](const HubDev& p) {
            _disc(x, cy, 4, _c.bg);
            _disc(x, cy, 3,
                  show && p.answered
                      ? _c.grey
                      : hex565(game::share::personScreen(p.person > 1 ? p.person : 1)));
            x = (int16_t)(x + step);
        });
    }

    void _drawStrip(const HubView& v, int16_t top, int16_t h, bool zone) {
        uint8_t idx[HubView::kMaxDevs];
        uint8_t count = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (!(v.session ? d.inSession : d.state != HubDev::State::Gone)) continue;
            if (zone && _atAnswer(v, d)) continue;
            // By place (owner, 2026-12-15: the right answers of the
            // session), then by number, devices without one last.
            auto key = [&](const HubDev& e) -> uint32_t {
                uint32_t nn = e.n ? e.n : 0xFFFF;
                return ((uint32_t)(255 - v.bestAt(e)) << 16) | nn;
            };
            uint32_t n = key(d);
            uint8_t k = count++;
            while (k > 0 && key(v.dev[idx[k - 1]]) > n) {
                idx[k] = idx[k - 1];
                k--;
            }
            idx[k] = i;
        }
        if (!zone) _hline(0, top + h - kLine, W, _c.line);
        const int16_t avail = W - 2 * kPad;
        // In a session the whole strip makes Geräte groß.
        if (v.session) _hit(0, top, W, h, Act::Zone, (uint8_t)Zone::Devices);
        const bool asked = ((v.type == game::RoundType::Choice && !v.raise) ||
                            v.type == game::RoundType::Scale || v.type == game::RoundType::Votes) &&
                           (v.phase == game::Phase::Open || v.opened);
        const int16_t base = (int16_t)(top + h / 2 + 5);
        if (!count) {
            // Everyone at an answer: nobody is missing.
            const bool allIn = v.session && zone && v.members;
            _textL(kFontSmall, kPad, base,
                   _noKey(v)   ? "Ohne Funknetz hört kein Gerät"
                   : allIn     ? "Alle haben abgegeben."
                   : v.session ? "Noch kein Gerät in der Sitzung"
                               : hubknown::title(v.searching),
                   allIn ? _c.text2 : _c.muted);
            return;
        }
        int16_t t = 26, gap = 3;
        // No tile below 22 px, the figures show from there; "+x" takes the rest.
        if (count * (t + gap) - gap > avail) t = 22, gap = 2;
        uint8_t fits = (uint8_t)((avail + gap) / (t + gap));
        bool more = count > fits;
        uint8_t shown = more ? fits - 1 : count;
        // Geräte schmal pages sideways (owner, 2026-12-19: "Kann ich die
        // Spieler auch durchwischen?"); "+x" counts the ones further on.
        uint8_t from = 0;
        if (zone) {
            _stripPages = more ? (uint16_t)((count + shown - 1) / shown) : 1;
            if (_stripPage >= _stripPages) _stripPage = (uint16_t)(_stripPages - 1);
            from = (uint8_t)(_stripPage * shown);
            if (from + shown > count) shown = (uint8_t)(count - from);
            if (_stripPages > 1) _swipeArea(0, top, W, h, Swipe::Strip);
        }
        int16_t y = (int16_t)(top + (h - t) / 2 - 1);
        bool roundOpen = v.phase == game::Phase::Open;
        const HubDev* sel = _devSheet() ? _sel(v) : nullptr;
        for (uint8_t k = 0; k < shown; k++) {
            const uint8_t i = idx[from + k];
            const HubDev& d = v.dev[i];
            int16_t x = kPad + k * (t + gap);
            const bool flash = i < 64 && _flashAt[i] && _now - _flashAt[i] < kFlashMs;
            if (flash)
                _disc((int16_t)(x + t / 2), (int16_t)(y + t / 2), (int16_t)(t / 2 + 1), _c.text);
            _tile(d, x, y, t, roundOpen, &d == sel);
            if (zone) _devAt(i, (int16_t)(x + t / 2), (int16_t)(y + t / 2));
            if (d.people > 1) _peopleDots(v, d, (int16_t)(x + t / 2), (int16_t)(y + t - 2), asked);
            if (asked && _atAnswer(v, d) && !flash && v.phase == game::Phase::Open)
                for (int16_t py = y - 1; py < y + t + 1; py++)
                    for (int16_t px = x - 1; px < x + t + 1; px++) _blend(px, py, _c.bg, 9);
            if (!v.session) _hit((int16_t)(x - 1), top, (int16_t)(t + gap), h, Act::Card, i);
        }
        const uint8_t after = (uint8_t)(count - from - shown);
        if (after) {
            char m[8];
            snprintf(m, sizeof(m), "+%u", after);
            int16_t x = kPad + (fits - 1) * (t + gap);
            _textC(kFontLabel, (int16_t)(x + t / 2), (int16_t)(y + (t + 11) / 2), m, _c.muted);
            if (!v.session) _hit(x, top, t, h, Act::Zone, (uint8_t)Zone::Devices);
        }
        // Small page dots under the tiles of Geräte schmal.
        if (zone && _stripPages > 1 && _stripPages <= 12) {
            const int16_t dy = (int16_t)(y + t + (top + h - y - t) / 2);
            const int16_t x0 = (int16_t)(W / 2 - (_stripPages - 1) * 4);
            for (uint16_t p = 0; p < _stripPages; p++)
                _disc((int16_t)(x0 + p * 8), dy, p == _stripPage ? 2 : 1,
                      p == _stripPage ? _c.text : _c.muted);
        }
    }

    // What the strip's marks mean, each on a sample tile.
    void _drawLegend() {
        _title("Zeichen erklärt", true);
        const int16_t top =
            _wrap(kFontSmall, kPad, kBodyY + 60, W - 2 * kPad, 17,
                  "Die Leiste oben zeigt jedes Gerät der Sitzung, ohne Sitzung jedes in "
                  "Reichweite. Wer in einer Runde gedrückt hat, steht bei seiner Antwort.",
                  _c.muted) +
            2;
        struct Sample {
            const char* text;
            HubDev::State state;
            uint8_t look;  // 1 answered, 2 right, 3 wrong, 4 teacher, 5 low, 6 open, 7 help key
        };
        // The short words at the left, the long ones at the right, where
        // they have the room (#629).
        static const Sample kSamples[] = {
            {"Presenter", HubDev::State::Playing, 4},
            {"in Reichweite", HubDev::State::Nearby, 0},
            {"geparkt", HubDev::State::Parked, 0},
            {"Akku schwach", HubDev::State::Playing, 5},
            {"am Kabel", HubDev::State::Charging, 0},
            {"nicht erreichbar", HubDev::State::Away, 0},
            {"Hilfe-Taste", HubDev::State::Playing, 7},
            {"gerade geöffnet", HubDev::State::Playing, 6},
        };
        // In Querformat half the width each.
        const bool wide = W > HubBoard::kWidth;
        const int16_t colW = wide ? (int16_t)((W - 2 * kPad) / 2) : 128, t = 26,
                      step = wide ? 40 : 50;
        const uint8_t count = sizeof(kSamples) / sizeof(kSamples[0]);
        for (uint8_t i = 0; i < count; i++) {
            const Sample& s = kSamples[i];
            const int16_t x = kPad + (i % 2) * colW + 2, y = top + (i / 2) * step;
            _textL(kFontBody, x + t + 10, y + 19, s.text, _c.text);
            if (s.look == 7) {
                _helpKey(x + t / 2, y + t / 2, t);
                continue;
            }
            HubDev d{};
            d.n = (uint16_t)(i + 1);
            d.nameNo = d.n;
            d.state = s.state;
            d.battery = s.look == 5 ? 12 : game::kNoBattery;
            d.answered = s.look == 1;
            d.outcome = s.look == 2 ? 1 : s.look == 3 ? 2 : 0;
            d.teacher = s.look == 4;
            _tile(d, x, y, t, s.look == 1, s.look == 6);
        }
        _wrap(kFontSmall, kPad, (int16_t)(top + count / 2 * step + (wide ? 4 : -4)), W - 2 * kPad,
              17,
              "Hilfe holen: V2 hat dafür die rote Taste R1 an der Unterkante. Bei V1 hältst du "
              "Hoch und Runter 2 s zusammen.",
              _c.muted);
    }

    // A round is open in the session: its answers or its result wait on
    // Sitzung.
    static bool _roundRuns(const HubView& v) {
        return v.session && v.type != game::RoundType::Idle && v.type != game::RoundType::Move &&
               v.phase != game::Phase::Closed;
    }

    // Body title with an optional close cross at the right.
    void _title(const char* s, bool close) {
        _textL(kFontTitle, kPad, kBodyY + 36, s, _c.text);
        if (close) {
            int16_t x = _sw - kPad - 36, y = kBodyY + 10;
            bool down = _pressed(x - 8, y - 6, 52, 44);
            _frame->fillRoundRect(x, y, 36, 32, kRadius, down ? _c.line2 : _c.line);
            _stroke(x + 11, y + 9, x + 25, y + 23, 2.6f, _c.text);
            _stroke(x + 25, y + 9, x + 11, y + 23, 2.6f, _c.text);
            _hit(x - 8, y - 6, 52, 44, Act::Close);
        }
    }

    // Back arrow at the top left; returns the x after it.
    int16_t _back() {
        int16_t x = kPad, y = kBodyY + 10;
        bool down = _pressed(x - 6, y - 6, 48, 46);
        _frame->fillRoundRect(x, y, 32, 32, kRadius, down ? _c.line2 : _c.line);
        _tri(x + 15, y + 16, 3, 13, _c.text);
        _hit(x - 6, y - 6, 48, 46, Act::Close);
        return x + 44;
    }

    // A row's ground: rounded, filled, without a frame.
    void _panel(int16_t x, int16_t y, int16_t w, int16_t h, bool down = false) {
        _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line : _c.panel);
    }

    // The frame of what is picked: kLine px in the accent, rounded.
    void _picked(int16_t x, int16_t y, int16_t w, int16_t h) { _frameRect(x, y, w, h, _c.accent); }

    // A frame kLine px wide in c, rounded.
    void _frameRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        for (int16_t i = 0; i < kLine; i++)
            _frame->drawRoundRect(x + i, y + i, w - 2 * i, h - 2 * i, kRadius - i, c);
    }

    // ── Sitzung (owner, 2026-12-15) ──────────────────────────────────────────
    // After "Sitzung starten" the hub waits between rounds (_waitPage). The
    // settings line under the strip holds Anonym, Zeit and Auflösung for the
    // session's rounds, also while one runs; "Aktion wählen" opens the four
    // Kategorien below it, a tap on one starts its round.
    struct Cat {
        const char* name;
        uint8_t n;
        const char* var[3];
        HubPreset preset[3];
        bool quiz;  // asks for the right answer (Quizfrage)
    };
    static const Cat* _cats() {
        static const Cat k[4] = {
            {"Quizfrage",
             3,
             {"4 Antworten", "3 Antworten", "Wahr/Falsch"},
             {HubPreset::Choice4, HubPreset::Choice3, HubPreset::YesNo},
             true},
            {"Abstimmung",
             3,
             {"Ja / Nein", "3 Antworten", "4 Antworten"},
             {HubPreset::YesNo, HubPreset::Choice3, HubPreset::Choice4},
             false},
            {"Skala",
             3,
             {"1 bis 10", "1 bis 5", "0 bis 10"},
             {HubPreset::Scale, HubPreset::Scale5, HubPreset::Scale0},
             false},
            {"Hot Button",
             2,
             {"Schnellrunde", "Melden", ""},
             {HubPreset::Race, HubPreset::Raise},
             false},
        };
        return k;
    }
    uint8_t _catVar[4] = {};  // the variant each tile shows
    // Kachel Frage (owner, 2026-12-19): its rows as last chosen.
    // _qAnswers 2-4; _qRight 0 Abstimmung, 1 Quizfrage (its right answers
    // marked during the question); _qVotes 1 or kHubVotesEach (Stimmen
    // verteilen), for an Abstimmung. The first time 4 Antworten, Quizfrage,
    // 1 Stimme.
    uint8_t _qAnswers = 4, _qRight = 1, _qVotes = 1;
    uint8_t _planSel = 0xFF;  // Regie: the flow's row with Früher, Später, Entfernen
    // Its id (HubView::planId); after Rückgängig 0 until the list has
    // _planNew cards again.
    uint8_t _planSelId = 0, _planNew = 0;
    // Rückgängig after Entfernen (owner, 2026-12-19): the card that left
    // and its place, for kUndoMs.
    static constexpr uint32_t kUndoMs = 5000;
    uint8_t _undoStep = 0, _undoSet = 0, _undoAt = 0, _undoId = 0;
    uint32_t _undoFrom = 0;
    // Once it is out: a Tutor-Hub keeps it in grey until then.
    bool _undoOn(const HubView& v) const {
        for (uint8_t i = 0; i < v.planCount; i++)
            if (v.planId[i] == _undoId) return false;
        return _undoFrom && _now - _undoFrom < kUndoMs;
    }
    uint8_t _pastSel = 0xFF;  // a past round picked in Ablauf groß: Nochmal
    // The card sheet: a new card at the end, as the next one, or Ändern of
    // card _planAt; _pSet its Zeit, Anonym and Auflösung (PlanSet).
    static constexpr uint8_t kPlanEnd = 0xFE, kPlanFront = 0xFD;
    uint8_t _planAt = kPlanEnd, _planAtId = 0;
    uint8_t _pSet = 0;
    HubCmd _planCmd(uint8_t step) const {
        if (_planAt < HubView::kPlanMax) {
            HubCmd c = _cmd(HubCmd::Kind::PlanEdit, step, (uint16_t)(_planAt | (_pSet << 8)));
            c.mac[0] = _planAtId;
            return c;
        }
        return _cmd(HubCmd::Kind::PlanAdd, step,
                    (uint16_t)((_planAt == kPlanFront ? 1 : 0) | (_pSet << 8)));
    }
    // The open list of a settings line: 1 Anonym, 2 Zeit, 3 Auflösung, 4 Töne
    // (the session's); from kAllDrop Lautstärke, Helligkeit, Ladeziel,
    // Vibration (Alle Geräte), from kDevDrop the same for one device (Gerät >
    // Mehr), each in the order of HubStandards' kinds; from kCardDrop the
    // card's fields.
    static constexpr uint8_t kAllDrop = 5, kDevDrop = 9;
    uint8_t _drop = 0;

    // A round's variant as the screen names it in a line: a Quizfrage with
    // mehrere richtige says so instead of its number of answers, Stimmen
    // verteilen names the votes each person has.
    static void _varText(uint8_t cat, uint8_t var, bool multi, char* out, size_t len,
                         uint8_t votes = 0) {
        if (votes && cat == 1)
            snprintf(out, len, "%u Stimmen", votes);
        else
            strlcpy(out, multi && cat == 0 ? "mehrere richtig" : _cats()[cat].var[var], len);
    }

    // The Kategorie and variant of a hub round; false for another's round.
    static bool _catOf(uint8_t preset, bool quiz, uint8_t& cat, uint8_t& var) {
        for (uint8_t c = 0; c < 4; c++) {
            const Cat& k = _cats()[c];
            if (c < 2 && k.quiz != quiz) continue;
            for (uint8_t i = 0; i < k.n; i++)
                if ((uint8_t)k.preset[i] == preset) {
                    cat = c;
                    var = i;
                    return true;
                }
        }
        return false;
    }

    // A round of the preset with the settings line; multi: a Quizfrage with
    // mehrere richtige; votes: an Abstimmung with Stimmen verteilen.
    static HubCmd _startCmd(const HubView& v, HubPreset p, bool quiz, bool multi = false,
                            bool votes = false) {
        const bool anonOk = p != HubPreset::Race && p != HubPreset::Raise;
        const uint8_t a =
            (uint8_t)((uint8_t)p | (quiz ? kHubQuiz : 0) | (quiz && multi ? kHubMulti : 0) |
                      (!quiz && votes ? kHubVotes : 0) |
                      (anonOk && v.anonLevel ? kHubAnonymous : 0));
        return _cmd(HubCmd::Kind::RoundStart, a, kHubTimes[v.timeIdx & 3]);
    }

    // The symbol of a kind of round (owner, 2026-12-19, "Form und Grün für
    // Wissen"): a speech bubble for a question asked at the hub, its dots
    // the answers in the keys' colours; a die for a Zufallsfrage; bars for
    // a Skala; a button for Hot Button; a hand for Melden. What has a
    // right answer carries the green check, Stimmen verteilen three dots.
    // step: kHubPlanRandom or HubPreset | kHubQuiz | kHubVotes; bg: the
    // ground it stands on.
    void _kindGlyph(uint8_t step, int16_t cx, int16_t cy, uint16_t ink, uint16_t bg) {
        const bool random = step == kHubPlanRandom;
        const HubPreset p = (HubPreset)(step & kHubPresetMask);
        const bool question = !random && (p == HubPreset::YesNo || p == HubPreset::Choice3 ||
                                          p == HubPreset::Choice4);
        if (random) {
            _die(cx, cy, ink);
        } else if (question) {
            _frame->fillRoundRect(cx - 12, cy - 11, 24, 18, 6, ink);
            _frame->fillRoundRect(cx - 10, cy - 9, 20, 14, 4, bg);
            const float t[6] = {(float)cx - 8, (float)cy + 5, (float)cx - 2,
                                (float)cy + 5, (float)cx - 9, (float)cy + 12};
            _poly(t, 3, ink);
            // Oben and unten, then rechts, then links.
            static const uint8_t kDir[3][4] = {{0, 2}, {0, 1, 2}, {0, 1, 2, 3}};
            const uint8_t n = p == HubPreset::YesNo ? 2 : p == HubPreset::Choice3 ? 3 : 4;
            const int16_t x0 = (int16_t)(cx - (n - 1) * 5 / 2);
            for (uint8_t i = 0; i < n; i++)
                _disc((int16_t)(x0 + i * 5), (int16_t)(cy - 2), 2, _keyCol[kDir[n - 2][i]]);
        } else if (hubIsScale(p)) {
            for (uint8_t i = 0; i < 5; i++) {
                const int16_t bh = (int16_t)(5 + i * 4);
                _frame->fillRoundRect((int16_t)(cx - 12 + i * 5), (int16_t)(cy + 10 - bh), 4, bh, 1,
                                      ink);
            }
        } else if (p == HubPreset::Race) {
            _ring(cx, cy, 12, 9, ink);
            _disc(cx, cy, 6, ink);
        } else {
            // Melden: a hand up.
            _frame->fillRoundRect(cx - 6, cy - 1, 13, 12, 4, ink);
            static const int8_t kTop[4] = {-9, -12, -11, -8};
            for (uint8_t i = 0; i < 4; i++)
                _frame->fillRoundRect((int16_t)(cx - 6 + i * 3 + (i ? 1 : 0)),
                                      (int16_t)(cy + kTop[i]), 3, (int16_t)(6 - kTop[i]), 1, ink);
            _frame->fillRoundRect(cx - 10, cy + 1, 5, 4, 2, ink);
        }
        if (random || (question && (step & kHubQuiz))) {
            _disc((int16_t)(cx + 10), (int16_t)(cy + 9), 7, bg);
            _disc((int16_t)(cx + 10), (int16_t)(cy + 9), 6, _c.right);
            _check((int16_t)(cx + 10), (int16_t)(cy + 9), 10, _c.text);
        } else if (question && (step & kHubVotes)) {
            _disc((int16_t)(cx + 10), (int16_t)(cy + 9), 8, bg);
            _disc((int16_t)(cx + 10), (int16_t)(cy + 9), 7, ink);
            _disc((int16_t)(cx + 7), (int16_t)(cy + 11), 2, bg);
            _disc((int16_t)(cx + 13), (int16_t)(cy + 11), 2, bg);
            _disc((int16_t)(cx + 10), (int16_t)(cy + 6), 2, bg);
        }
    }

    // A die: a question from the catalog.
    void _die(int16_t cx, int16_t cy, uint16_t ink) {
        _rect(cx - 10, cy - 10, 20, 20, ink);
        _disc(cx - 5, cy - 5, 2, ink);
        _disc(cx, cy, 2, ink);
        _disc(cx + 5, cy + 5, 2, ink);
    }

    // The buzzer's ring (owner, 2026-12-15: one closed ring, it lights in
    // colours): the first part `frac` (0-1, clockwise from the top) in on,
    // the rest in off.
    void _arc(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn, float frac, uint16_t on,
              uint16_t off) {
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;
        if (frac >= 1 || frac <= 0 || on == off) {
            _ring(cx, cy, rOut, rIn, frac > 0 ? on : off);
        } else {
            const float ends[2] = {360.0f * frac, 360.0f};
            const uint16_t cols[2] = {on, off};
            _ringParts(cx, cy, rOut, rIn, ends, cols, 2);
        }
        _texture(cx, cy, rOut, rIn);
    }

    // The ring's texture (owner, 2026-12-16: "visuell spannender", radial
    // and coarse): 48 radial lines 2 px wide across the ring, a thin edge
    // left whole inside and outside, so the ring still reads as one.
    void _texture(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn) {
        const float tau = 6.2831853f, n = 48, half = 1.0f;
        for (int16_t y = cy - rOut; y <= cy + rOut; y++)
            for (int16_t x = cx - rOut; x <= cx + rOut; x++) {
                const float dx = x - cx, dy = y - cy, r = sqrtf(dx * dx + dy * dy);
                if (r < rIn + 1.3f || r > rOut - 1.3f) continue;
                float t = (atan2f(dy, dx) / tau + 0.5f) * n;
                t -= floorf(t);
                const float d = fabsf(t - 0.5f) * tau * r / n;  // px from the line
                float a = half + 0.5f - d;
                a = a < 0 ? 0 : a > 1 ? 1 : a;
                if (a > 0) _blend(x, y, _c.bg, (uint8_t)(a * 6));
            }
    }

    // ── The settings line ────────────────────────────────────────────────────
    static constexpr int16_t kBarY = kStripY + kStripH, kBarH = 44;
    // Only where the hub leads its session (not on the quiz's questions).
    // Not over a question that stands in Jetzt with its text, nor over the
    // Proberunde: they keep the room.
    static bool _barOn(const HubView& v) {
        return v.session && v.leads && !v.quizAsking && !v.meetAsking && !v.practice;
    }
    // In Querformat the left column has the fields in 2 x 2.
    static constexpr int16_t kBarH2 = 68, kField2H = 30;
    int16_t _barH(const HubView& v) const { return _barOn(v) ? (_cols ? kBarH2 : kBarH) : 0; }
    void _caret(int16_t cx, int16_t cy, uint16_t c) { _tri(cx, cy, 2, 7, c); }

    // ── Einstellungen: one look everywhere (owner, 2026-12-16) ────────────────
    // A setting is a field in a line: its name above, its value below with a
    // caret. A tap opens its list right under the line: whom it holds for
    // (the tag), what it says, its choices with what each means or its
    // steps, and when it takes effect. The session's Einstellungszeile and
    // the standards of Alle Geräte are made of the same parts.
    struct SetField {
        const char* label;
        const char* value;
        const char* widest;  // the widest value: the field keeps its width
        uint16_t ink;        // the value's colour: accent where it is not the standard
        uint8_t drop;        // the list it opens (_drop)
        bool on;             // changeable now; else no caret
        bool lock;           // a lock in the caret's place
        bool hi = false;     // in the accent's frame: a card set it (owner, 2026-12-19)
    };
    static constexpr int16_t kCaretW = 11;
    // The fields side by side in x0..x0+w, each as wide as its name or its
    // widest value needs, the rest shared out.
    // even: all as wide (the 2 x 2 of Querformat, in columns).
    void _fieldLine(int16_t x0, int16_t y, int16_t w, int16_t h, const SetField* f, uint8_t n,
                    bool even = false) {
        const int16_t gap = 4;
        int16_t need[4], sum = 0;
        for (uint8_t i = 0; i < n; i++) {
            const int16_t lw = _w(kFontLabel, f[i].label);
            const int16_t vw = _w(kFontLabel, f[i].widest) + kCaretW;
            need[i] = even ? 0 : lw > vw ? lw : vw;
            sum += need[i];
        }
        const int16_t extra = (int16_t)((w - sum - gap * (n - 1)) / n);
        int16_t x = x0;
        for (uint8_t i = 0; i < n; i++) {
            const int16_t fw = i + 1 == n ? (int16_t)(x0 + w - x) : (int16_t)(need[i] + extra);
            const bool open = _drop == f[i].drop;
            // A setting, outlined: no button that leads on (owner, 2026-12-17).
            const uint16_t ground = open ? _c.line2 : _c.bg;
            _frame->fillRoundRect(x, y, fw, h, kRadius, ground);
            if (f[i].hi)
                _frameRect(x, y, fw, h, _c.accent);
            else if (!open)
                _frame->drawRoundRect(x, y, fw, h, kRadius, _c.line2);
            const int16_t cx = x + fw / 2, ly = y + h / 2 - 3, vy = y + h / 2 + 12;
            _textC(kFontLabel, cx, ly, f[i].label, _c.muted);
            const int16_t vw = _w(kFontLabel, f[i].value);
            const int16_t vx = cx - (vw + (f[i].on || f[i].lock ? kCaretW : 0)) / 2;
            _textL(kFontLabel, vx, vy, f[i].value, f[i].ink);
            if (f[i].lock)
                _smallLock(vx + vw + 7, vy - 5, _c.muted, ground);
            else if (f[i].on)
                _caret(vx + vw + 7, vy - 5, open ? _c.accent : _c.muted);
            if (f[i].on) _hit(x, y, fw, h, Act::Drop, f[i].drop);
            x += fw + gap;
        }
    }

    // The fields of Alle bedienen and Gerät > Mehr: in one line of height h
    // where each keeps kFieldRoom beside its name and value, else two by two
    // (four of them in Hochformat). Returns the height they take.
    static constexpr int16_t kFieldRoom = 12, kFieldGridH = 34;
    int16_t _fieldBlock(int16_t y, int16_t h, const SetField* f, uint8_t n) {
        const int16_t w = W - 2 * kPad;
        int16_t need = (int16_t)(4 * (n - 1));
        for (uint8_t i = 0; i < n; i++) {
            const int16_t lw = _w(kFontLabel, f[i].label);
            const int16_t vw = _w(kFontLabel, f[i].widest) + kCaretW;
            need += (int16_t)((lw > vw ? lw : vw) + kFieldRoom);
        }
        if (n <= 2 || need <= w) {
            _fieldLine(kPad, y, w, h, f, n);
            return h;
        }
        const uint8_t top = (uint8_t)((n + 1) / 2);
        _fieldLine(kPad, y, w, kFieldGridH, f, top, true);
        _fieldLine(kPad, (int16_t)(y + kFieldGridH + 2), w, kFieldGridH, f + top,
                   (uint8_t)(n - top), true);
        return (int16_t)(2 * kFieldGridH + 2);
    }

    // A vibration level 0-3 in a field (lower case, as "voll") and as a
    // list's step.
    static const char* _vibeWord(uint8_t level) {
        static const char* kW[vibration::kLevelMax + 1] = {"aus", "leicht", "mittel", "stark"};
        return kW[level <= vibration::kLevelMax ? level : vibration::kLevelDefault];
    }
    static const char* _vibeName(uint8_t level) {
        static const char* kN[vibration::kLevelMax + 1] = {"Aus", "Leicht", "Mittel", "Stark"};
        return kN[level <= vibration::kLevelMax ? level : vibration::kLevelDefault];
    }

    // Anonym, Zeit, Auflösung, Töne; each opens its list. In a round Zeit
    // shows the time left.
    void _bar(const HubView& v, bool round) {
        static const char* kT[4] = {"ohne", "15 s", "30 s", "60 s"};
        static const char* kA[3] = {"sichtbar", "anonym", "Hardware"};
        static const char* kS[game::kTonesCount] = {"alle", "Sieger:in", "aus"};  // a game::Tones
        if (!_barOn(v)) return;
        const int16_t y = kBarY, h = _barH(v);
        _fill(0, y, W, h, _c.bg);
        _hline(0, y + h - kLine, W, _c.line);
        const bool closed = round && v.phase == game::Phase::Closed;
        const bool left = round && !closed && v.countdownMs;
        char t[16];
        strlcpy(t, kT[v.timeIdx & 3], sizeof(t));
        if (left) _mmss(t, sizeof(t), v.remainingMs + 999);
        SetField f[4] = {
            {"ANONYM", kA[v.anonLevel % 3], "Hardware", v.anonLevel ? _c.accent : _c.text, 1, true,
             false},
            {left ? "NOCH" : "ZEIT", t, "ohne", v.timeIdx ? _c.accent : _c.text, 2,
             !closed && !v.raise, closed},
            {"AUFLÖSUNG", v.share ? "an alle" : "nur Hub", "nur Hub", v.share ? _c.text : _c.accent,
             3, true, false},
            {"TÖNE", kS[v.tones % game::kTonesCount], "Sieger:in",
             v.tones == (uint8_t)game::Tones::Winners ? _c.text : _c.accent, 4, true, false}};
        // The card of this round set these (owner, 2026-12-19): marked so
        // one sees the line changed.
        if (round) {
            f[0].hi = v.setHi & PlanSet::kAnon;
            f[1].hi = v.setHi & PlanSet::kTime;
            f[2].hi = v.setHi & PlanSet::kReveal;
        }
        if (_cols) {
            _fieldLine(kPad, y + 3, W - 2 * kPad, kField2H, f, 2, true);
            _fieldLine(kPad, y + 3 + kField2H + 2, W - 2 * kPad, kField2H, f + 2, 2, true);
            return;
        }
        _fieldLine(kPad, y + 4, W - 2 * kPad, h - 9, f, 4);
    }

    // How many lines _wrap takes for s.
    uint8_t _wrapN(const AaFont& f, int16_t maxW, const char* s) {
        uint8_t n = 0;
        char line[96];
        size_t len = 0;
        const char* p = s;
        while (*p) {
            const char* word = p;
            while (*p && *p != ' ') p++;
            size_t wl = (size_t)(p - word);
            char trial[96];
            int tl =
                len ? snprintf(trial, sizeof(trial), "%.*s %.*s", (int)len, line, (int)wl, word)
                    : snprintf(trial, sizeof(trial), "%.*s", (int)wl, word);
            if (tl < 0) tl = 0;
            if (len && _w(f, trial) > maxW) {
                n++;
                int l = snprintf(line, sizeof(line), "%.*s", (int)wl, word);
                len = l < 0 ? 0 : (size_t)l < sizeof(line) ? (size_t)l : sizeof(line) - 1;
            } else {
                len = (size_t)tl < sizeof(line) ? (size_t)tl : sizeof(line) - 1;
                memcpy(line, trial, len);
            }
            while (*p == ' ') p++;
        }
        return (uint8_t)(n + (len ? 1 : 0));
    }

    // The list of one setting, under its line from y0: the setting's name and
    // whom it holds for (the tag, in the colour of what it holds for), what
    // it says, then its choices, each with what it means, or its steps, and
    // at the foot when it takes effect. Choices close it; steps keep it
    // open, so a few taps go up or down.
    struct SetOpt {
        const char* name;
        const char* text;
        bool warn;
    };
    struct SetList {
        const char* title;  // as the field says it
        const char* scope;  // FÜR SITZUNG A, FÜR ALLE GERÄTE
        uint16_t scopeFill;
        const char* about;  // what the setting says
        const SetOpt* opt;  // the choices; nullptr: steps
        uint8_t n;          // choices or steps
        uint8_t sel;
        const uint16_t* val;   // the command's value per choice; nullptr: the index
        bool zero;             // steps: the first step shows no segment (0 = silent)
        const char* stepText;  // steps: the current step in words
        const char* lo;        // steps: the scale's ends
        const char* hi;
        const char* foot;  // when it takes effect, nullptr: none
        HubCmd::Kind kind;
        uint8_t field;       // the command's a
        const uint8_t* mac;  // the command's device, nullptr: none
        bool card;           // the card sheet's: a choice sets the card (Act::PlanSetPick)
        bool start;          // Zeit: below the choices when it starts (_startSwitch)
        bool readFirst;      // HubView::readFirst
    };
    // When the time starts (owner, 2026-12-21): with the round, or once it
    // was read aloud ("Zeit starten").
    void _startSwitch(bool readFirst, int16_t x, int16_t y, int16_t w, int16_t h) {
        static const char* const kName[2] = {"sofort", "nach dem Vorlesen"};
        const int16_t w0 = (int16_t)(w * 34 / 100);
        for (uint8_t i = 0; i < 2; i++) {
            const int16_t sx = i ? (int16_t)(x + w0) : x, sw = i ? (int16_t)(w - w0) : w0;
            const bool on = readFirst == (i != 0), down = !on && _pressed(sx, y, sw, h);
            _fill(sx, y, sw, h, on ? _c.accent : down ? _c.line2 : _c.panel);
            _rect(sx, y, sw, h, on ? _c.accent : _c.line2);
            char name[24];
            strlcpy(name, kName[i], sizeof(name));
            _fitText(kFontSmall, name, sw - 6);
            _textC(kFontSmall, sx + sw / 2, y + (h + AaText::capHeight(kFontSmall)) / 2, name,
                   on ? _c.ink : _c.text2);
            if (on) continue;
            if (Hit* t = _hit(sx, y, sw, h, Act::Cmd)) t->cmd = _cmd(HubCmd::Kind::RoundSet, 4, i);
        }
    }
    static constexpr int16_t kStartH = 48;
    void _setList(int16_t y0, const SetList& l) {
        for (int16_t y = y0; y < _tabY; y++)
            for (int16_t x = 0; x < W; x++) _blend(x, y, _c.bg, 11);
        _hit(0, y0, W, _tabY - y0, Act::Drop, 0);
        const int16_t px = kPad - 4, pw = W - 2 * px, tx = px + 12, tw = pw - 24;
        const int16_t aboutH = l.about ? (int16_t)(17 * _wrapN(kFontSmall, tw, l.about)) : 0;
        const int16_t headH = 30 + aboutH + 8;
        int16_t rhs[5] = {};
        int16_t bodyH = 0;
        if (l.opt) {
            for (uint8_t i = 0; i < l.n && i < 5; i++) {
                rhs[i] = l.opt[i].text[0]
                             ? (int16_t)(28 + 17 * _wrapN(kFontSmall, tw, l.opt[i].text))
                             : 34;
                bodyH += rhs[i];
            }
        } else {
            bodyH = 92;
        }
        if (l.start) bodyH += kStartH;
        int16_t footH = l.foot ? (int16_t)(8 + 17 * _wrapN(kFontSmall, tw, l.foot)) : 4;
        // The foot only where the list keeps on the screen.
        const bool foot = l.foot && y0 + 4 + headH + bodyH + footH <= _tabY - 2;
        if (!foot) footH = 4;
        const int16_t ph = 4 + headH + bodyH + footH;
        _frame->fillRoundRect(px, y0, pw, ph, kRadius, _c.line2);
        _frame->fillRoundRect(px + kLine, y0 + kLine, pw - 2 * kLine, ph - 2 * kLine,
                              kRadius - kLine, _c.bg);
        _hit(px, y0, pw, ph, Act::Drop, 0xFF);
        // The head: name, tag, what it says.
        int16_t y = y0 + 4;
        _textL(kFontBodyBold, tx, y + 22, l.title, _c.text);
        const int16_t sw = _w(kFontLabel, l.scope, 1) + 14;
        _frame->fillRoundRect(px + pw - 10 - sw, y + 4, sw, 24, 4, l.scopeFill);
        _textL(kFontLabel, px + pw - 10 - sw + 7, y + 22, l.scope, _c.ink, 1);
        if (l.about) _wrap(kFontSmall, tx, y + 42, tw, 17, l.about, _c.text2);
        y += headH;
        _hline(px + 8, y - 5, pw - 16, _c.line);
        if (l.opt) {
            for (uint8_t i = 0; i < l.n && i < 5; i++) {
                const int16_t rh = rhs[i];
                if (i == l.sel) {
                    _frame->fillRoundRect(px + 4, y, pw - 8, rh - 2, kRadius, _c.panel);
                    _check(px + pw - 22, y + 15, 14, _c.accent);
                }
                _textL(kFontBodyBold, tx, y + 21, l.opt[i].name,
                       l.opt[i].warn ? _c.accent : _c.text);
                if (l.opt[i].text[0])
                    _wrap(kFontSmall, tx, y + 38, tw, 17, l.opt[i].text, _c.text2);
                if (l.card) {
                    _hit(px, y, pw, rh, Act::PlanSetPick, (uint8_t)(l.field << 4 | i));
                } else if (Hit* hh = _hit(px, y, pw, rh, Act::Cmd)) {
                    hh->cmd = _cmd(l.kind, l.field, l.val ? l.val[i] : i, l.mac);
                }
                y += rh;
            }
            if (l.start) {
                _textL(kFontSmall, tx, y + 25, "Startet", _c.text2);
                _startSwitch(l.readFirst, tx + 58, y + 1, tw - 58, 40);
                y += kStartH;
            }
        } else {
            // Steps: − the step in words +, under it the scale; a tap on
            // the scale takes that step.
            const int16_t bw = 52, bh = 40, cx = px + pw / 2;
            const uint8_t top = (uint8_t)(l.n - 1);
            // Fewer and more, as signs drawn on the buttons.
            for (uint8_t k = 0; k < 2; k++) {
                const int16_t kx = k ? tx + tw - bw : tx, kc = kx + bw / 2, ky = y + 2 + bh / 2;
                const bool can = k ? l.sel < top : l.sel > 0;
                _cmdButton(kx, y + 2, bw, bh, "", can ? Btn::Secondary : Btn::Off,
                           _cmd(l.kind, l.field, k ? l.sel + 1 : l.sel - 1, l.mac));
                const uint16_t ink = can ? _c.text : _c.grey;
                _stroke(kc - 7, ky, kc + 7, ky, 2.6f, ink);
                if (k) _stroke(kc, ky - 7, kc, ky + 7, 2.6f, ink);
            }
            _textC(kFontHead, cx, y + 31, l.stepText, _c.text);
            const uint8_t segs = (uint8_t)(l.zero ? l.n - 1 : l.n);
            const int16_t g = 3, sy = y + 54, shh = 12;
            const int16_t segW = (int16_t)((tw - g * (segs - 1)) / segs);
            for (uint8_t i = 0; i < segs; i++) {
                const int16_t sx = tx + i * (segW + g);
                const bool lit = l.zero ? i < l.sel : i <= l.sel;
                _frame->fillRoundRect(sx, sy, segW, shh, 2, lit ? _c.accent : _c.line);
                Hit* hh = _hit(sx, sy - 10, segW + g, shh + 20, Act::Cmd);
                if (hh) hh->cmd = _cmd(l.kind, l.field, l.zero ? i + 1 : i, l.mac);
            }
            _textL(kFontSmall, tx, sy + 30, l.lo, _c.muted);
            _textR(kFontSmall, tx + tw, sy + 30, l.hi, _c.muted);
            y += bodyH;
        }
        if (foot) _wrap(kFontSmall, tx, y + 13, tw, 17, l.foot, _c.muted);
    }

    // Anonym, Zeit and Auflösung: the choices, for Jetzt and the card sheet.
    static constexpr SetOpt kOptAnon[3] = {
        {"Sichtbar", "Hub und Leinwand zeigen, wer was drückt.", false},
        {"Anonym", "Nur Summen, der Stand alle 5 s. Auch im Protokoll stehen nur Summen.", false},
        {"Hardware-anonym",
         "Vorsicht: Niemand speichert, wer was drückt, auch kein Programm. Keine Auswertung "
         "je Person, keine Korrektur einzelner Antworten.",
         true}};
    static constexpr SetOpt kOptTime[4] = {{"ohne", "Die Runde läuft, bis du sie schließt.", false},
                                           {"15 s", "", false},
                                           {"30 s", "", false},
                                           {"60 s", "", false}};
    static constexpr SetOpt kOptShare[2] = {
        {"An alle", "Jeder Buzzer zeigt nach dem Auflösen, ob er richtig lag.", false},
        {"Nur am Hub",
         "Hub und Protokoll kennen die richtige Antwort, die Buzzer zeigen nur die eigene "
         "Wahl. So sammelst du erst Antworten.",
         false}};

    // The list of the session's line: Anonym, Zeit, Auflösung or Töne.
    // In Querformat the list opens over the whole screen under the header
    // once the zones are drawn (_drawZones): Jetzt groß is too low for it.
    bool _dropLate = false;
    void _dropList(const HubView& v, int16_t y0 = kBarY + kBarH - 2) {
        if (!_drop || _drop > 4 || !_barOn(v)) return;
        if (_cols) {
            _dropLate = true;
            return;
        }
        const SetOpt* const kAnon = kOptAnon;
        const SetOpt* const kTime = kOptTime;
        const SetOpt* const kShare = kOptShare;
        static const SetOpt kTones[3] = {
            {"Nur Sieger:innen",
             "Nur wer richtig liegt oder die Schnellrunde gewinnt, hört einen Ton.", false},
            {"Alle",
             "Jeder Buzzer piept beim Drücken, in den letzten 5 s und bei richtig oder falsch.",
             false},
            {"Aus", "Kein Buzzer piept.", false}};
        static const char* kTitle[4] = {"Anonym", "Zeit", "Auflösung", "Töne"};
        static const char* kAbout[4] = {
            "Wer sehen kann, wer was drückt.", "Wie lange eine Runde offen bleibt.",
            "Was die Buzzer nach dem Auflösen zeigen.", "Wann die Buzzer piepen."};
        static const uint16_t kShareVal[2] = {1, 0};
        static const uint16_t kTonesVal[3] = {
            (uint16_t)game::Tones::Winners, (uint16_t)game::Tones::All, (uint16_t)game::Tones::Off};
        const uint8_t tonesSel = v.tones == (uint8_t)game::Tones::All   ? 1
                                 : v.tones == (uint8_t)game::Tones::Off ? 2
                                                                        : 0;
        // In a running round: Zeit runs from the tap, anonymous goes off
        // only for the next round.
        const bool running = v.type != game::RoundType::Idle && v.phase == game::Phase::Open;
        const uint8_t k = (uint8_t)(_drop - 1);
        // Auflösung also moves the result that shows (#587).
        const bool shown = k == 2 && v.type == game::RoundType::Choice &&
                           v.phase == game::Phase::Closed && v.rights;
        const char* foot =
            k == 3     ? "Gilt sofort. Nur Bauart V2 hat einen Summer; die "
                         "Lautstärke steht unter Alle bedienen."
            : shown    ? "Gilt schon für diese Runde."
            : !running ? "Gilt ab der nächsten Runde, bis du es änderst."
            : k == 1 && v.readFirst && !v.countdownMs && v.type != game::RoundType::Race
                ? "Die Zeit läuft ab „Zeit starten“."
            : k == 1                ? "Die Zeit läuft ab jetzt."
            : k == 0 && v.anonymous ? "Diese Runde bleibt anonym."
                                    : "Gilt schon für diese Runde.";
        char scope[24];
        snprintf(scope, sizeof(scope), "FÜR SITZUNG %c", game::room::letter(v.roomColor));
        SetList l = {};
        l.title = kTitle[k];
        l.scope = scope;
        l.scopeFill = hex565(game::room::screenRgb(
            game::room::valid(v.roomColor) ? v.roomColor : (uint8_t)game::Color::Yellow));
        l.about = k == 1 && v.readFirst ? "Ab „Zeit starten“, Schnellrunde sofort." : kAbout[k];
        l.opt = k == 0 ? kAnon : k == 1 ? kTime : k == 2 ? kShare : kTones;
        l.n = k == 0 ? 3 : k == 1 ? 4 : k == 2 ? 2 : 3;
        l.sel = k == 0   ? v.anonLevel % 3
                : k == 1 ? (v.timeIdx & 3)
                : k == 2 ? (v.share ? 0 : 1)
                         : tonesSel;
        l.val = k == 2 ? kShareVal : k == 3 ? kTonesVal : nullptr;
        l.foot = foot;
        l.kind = HubCmd::Kind::RoundSet;
        l.field = k;
        l.start = k == 1;
        l.readFirst = v.readFirst;
        _setList(y0, l);
    }

    // ── Aktion wählen ────────────────────────────────────────────────────────
    // Skala or Hot Button as a flat tile (owner, 2026-12-19): the upper part
    // with the name starts the variant shown; the darker strip below pages
    // through the variants with its two arrows.
    void _catTile(const HubView& v, uint8_t i, int16_t x, int16_t y, int16_t w, int16_t h,
                  bool add = false) {
        const Cat& c = _cats()[i];
        const uint8_t k = _catVar[i] % c.n;
        const int16_t sh = 24, mh = h - sh;
        const bool down = _pressed(x, y, w, mh);
        _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line2 : _c.line);
        _frame->fillRoundRect(x, y + mh, w, sh, kRadius, _c.panel);
        _fill(x, y + mh, w, kRadius, _c.panel);
        _textL(kFontLabel, x + 10, y + mh / 2 + 8, c.name, _c.text);
        _kindGlyph((uint8_t)c.preset[k], (int16_t)(x + w - 24), (int16_t)(y + mh / 2), _c.text,
                   down ? _c.line2 : _c.line);
        const int16_t aw = 22, ay = y + mh + 2, ah = sh - 4;
        const bool lDown = _pressed(x, y + mh, w / 2, sh);
        const bool rDown = _pressed(x + w / 2, y + mh, w - w / 2, sh);
        _frame->fillRoundRect(x + 3, ay, aw, ah, 4, lDown ? _c.line2 : _c.line);
        _frame->fillRoundRect(x + w - 3 - aw, ay, aw, ah, 4, rDown ? _c.line2 : _c.line);
        _tri(x + 3 + aw / 2 - 1, ay + ah / 2, 3, 8, _c.text);
        _tri(x + w - 3 - aw / 2 + 1, ay + ah / 2, 1, 8, _c.text);
        char var[24];
        strlcpy(var, c.var[k], sizeof(var));
        _fitText(kFontSmall, var, w - 2 * (aw + 5));
        _textC(kFontSmall, x + w / 2, y + mh + 17, var, _c.text);
        uint8_t lc = 0, lv = 0;
        if (!add && _catOf(v.lastPreset, v.lastQuiz, lc, lv) && lc == i) _picked(x, y, w, h);
        Hit* hh = _hit(x, y, w, mh, Act::Cmd);
        if (hh && add)
            hh->cmd = _planCmd((uint8_t)c.preset[k]);
        else if (hh)
            hh->cmd = _startCmd(v, c.preset[k], false);
        _hit(x, y + mh, w / 2, sh, Act::CatVar, (uint8_t)(i * 2));
        _hit(x + w / 2, y + mh, w - w / 2, sh, Act::CatVar, (uint8_t)(i * 2 + 1));
    }

    // The keys of 2, 3 or 4 answers as a small cross (oben and unten, then
    // rechts, then links); the directions not in use as outlines. dim: in
    // the text colour instead of the keys' colours.
    void _answerCross(int16_t cx, int16_t cy, float s, uint8_t answers, bool dim, uint16_t fill) {
        const bool on[4] = {true, answers >= 3, true, answers >= 4};
        const float o = s + 1;
        const int16_t px[4] = {cx, (int16_t)(cx + o), cx, (int16_t)(cx - o)};
        const int16_t py[4] = {(int16_t)(cy - o), cy, (int16_t)(cy + o), cy};
        for (uint8_t d = 0; d < 4; d++) {
            if (on[d]) {
                _tri(px[d], py[d], d, s, dim ? _c.text2 : _keyCol[d]);
            } else {
                _tri(px[d], py[d], d, s, _c.line2);
                _tri(px[d], py[d], d, s - 3, fill);
            }
        }
        _disc(cx, cy, s > 7 ? 3 : 2, _c.muted);
    }

    // The round the Kachel Frage starts as it stands: HubPreset, Quizfrage.
    HubPreset _qPreset() const {
        return _qAnswers <= 2   ? HubPreset::YesNo
               : _qAnswers == 3 ? HubPreset::Choice3
                                : HubPreset::Choice4;
    }

    // Kachel Frage (owner, 2026-12-19, "Aktionen am Hub modular wählen"):
    // the upper part starts and names what the round becomes, in amber;
    // the darker part shows the rows with every value, a tap chooses.
    // Antworten 2, 3, 4; Richtige Antworten 0 (Abstimmung) or ab 1
    // (Quizfrage, its right answers tapped during the question); Stimmen 1
    // or kHubVotesEach (Stimmen verteilen), for 0 richtige only.
    static constexpr int16_t kQuestionTileH = 159;
    void _questionTile(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h, bool add) {
        const int16_t mh = 40;
        const bool down = _pressed(x, y, w, mh);
        const bool votes = !_qRight && _qVotes > 1;
        _frame->fillRoundRect(x, y, w, h, kRadius, _c.line);
        _frame->fillRoundRect(x, y + mh, w, h - mh, kRadius, _c.panel);
        _fill(x, y + mh, w, kRadius, _c.panel);
        _textL(kFontHead, x + 10, y + 28, "Frage", _c.text);
        const HubPreset p = _qPreset();
        uint8_t c = 0, var = 0;
        _catOf((uint8_t)p, _qRight != 0, c, var);
        char sub[40];
        if (_qAnswers <= 2)
            strlcpy(sub, _cats()[c].var[var], sizeof(sub));
        else
            snprintf(sub, sizeof(sub), "%u Antworten", _qAnswers);
        if (votes) {
            const size_t at = strlen(sub);
            snprintf(sub + at, sizeof(sub) - at, ", %u Stimmen", kHubVotesEach);
        }
        // Starten (owner, 2026-12-19, from the Bedientest): an amber button
        // names the round and its answers and starts it, in „In den Ablauf“
        // it adds it; the whole upper part takes the tap.
        const int16_t bx = x + 20 + _w(kFontHead, "Frage"), by0 = y + 4;
        const int16_t bw = x + w - 4 - bx, sh = mh - 8;
        // In the Ablauf's card sheet white, amber only for Jetzt.
        _frame->fillRoundRect(bx, by0, bw, sh, kRadius,
                              down  ? _c.text2
                              : add ? _c.text
                                    : _c.accent);
        _tri(bx + 13, by0 + sh / 2, 1, 10, _c.ink);
        char go[32];
        snprintf(go, sizeof(go), "%s %s", _cats()[c].name,
                 !add                          ? "starten"
                 : _planAt < HubView::kPlanMax ? "übernehmen"
                 : _planAt == kPlanFront       ? "als Nächstes"
                                               : "anhängen");
        _fitText(kFontLabel, go, bw - 30);
        _fitText(kFontSmall, sub, bw - 30);
        _textL(kFontLabel, bx + 24, by0 + 14, go, _c.ink);
        _textL(kFontSmall, bx + 24, by0 + sh - 3, sub, _c.ink);
        // The last round of the hub was a Frage.
        if (!add && _catOf(v.lastPreset, v.lastQuiz, c, var) && c < 2) _picked(x, y, w, h);
        if (Hit* hh = _hit(x, y, w, mh, Act::Cmd)) {
            const uint8_t step =
                (uint8_t)((uint8_t)p | (_qRight ? kHubQuiz : 0) | (votes ? kHubVotes : 0));
            hh->cmd = add ? _planCmd(step) : _startCmd(v, p, _qRight != 0, false, votes);
        }
        // Row Antworten: 2, 3, 4, each with its cross.
        const int16_t gx = 4, sx0 = x + 4, sw = (w - 8 - 2 * gx) / 3;
        int16_t ty = y + mh + 13;
        _textL(kFontSmall, x + 10, ty, "ANTWORTEN", _c.muted);
        const int16_t ay = ty + 3, ah = 24;
        for (uint8_t i = 0; i < 3; i++) {
            const uint8_t n = (uint8_t)(i + 2);
            const bool sel = _qAnswers == n;
            const int16_t sx = sx0 + i * (sw + gx);
            const bool pr = _pressed(sx, ay, sw, ah);
            _frame->fillRoundRect(sx, ay, sw, ah, kRadius, sel || pr ? _c.line2 : _c.line);
            char t[4];
            snprintf(t, sizeof(t), "%u", n);
            _textL(kFontLabel, sx + sw / 2 - 18, ay + 18, t, sel ? _c.text : _c.text2);
            _answerCross(sx + sw / 2 + 12, ay + ah / 2, 4, n, !sel, sel || pr ? _c.line2 : _c.line);
            if (sel) _picked(sx, ay, sw, ah);
            _hit(sx, ay, sw, ah, Act::QRow, n);
        }
        // Row Richtige Antworten: none, or one or more, marked during the
        // question (owner, 2026-12-19); each with what it makes.
        ty = ay + ah + 14;
        _textL(kFontSmall, x + 10, ty, "RICHTIGE ANTWORTEN", _c.muted);
        const int16_t by = ty + 3, bh = 34;
        static const char* kNum[2] = {"0", "ab 1, in der Frage antippen"};
        for (uint8_t i = 0; i < 2; i++) {
            const bool sel = (_qRight != 0) == (i != 0);
            const int16_t sx = sx0 + i * (sw + gx), cw = i ? (int16_t)(2 * sw + gx) : sw;
            const bool pr = _pressed(sx, by, cw, bh);
            _frame->fillRoundRect(sx, by, cw, bh, kRadius, sel || pr ? _c.line2 : _c.line);
            const char* what = i ? "Quizfrage" : "Abstimmung";
            _textC(kFontSmall, sx + cw / 2, by + 13, kNum[i], sel ? _c.text : _c.text2);
            _textC(kFontLabel, sx + cw / 2, by + bh - 6, what, sel ? _c.accent : _c.text2);
            if (sel) _picked(sx, by, cw, bh);
            _hit(sx, by, cw, bh, Act::QRow, (uint8_t)(8 + i));
        }
        // Row Stimmen under the Abstimmung: 1 or kHubVotesEach each person,
        // a dot per vote; with a right answer out of use.
        const int16_t vy = by + bh + 4, vh = h - (vy - y) - 4;
        const bool vOff = _qRight != 0;
        _textL(kFontSmall, x + 10, vy + vh / 2 + 5, "STIMMEN", vOff ? _c.grey : _c.muted);
        static const uint8_t kVotes[2] = {1, kHubVotesEach};
        for (uint8_t i = 0; i < 2; i++) {
            const uint8_t n = kVotes[i];
            const bool sel = !vOff && _qVotes == n;
            const int16_t sx = sx0 + (i + 1) * (sw + gx);
            const bool pr = !vOff && _pressed(sx, vy, sw, vh);
            if (vOff)
                _frameRect(sx, vy, sw, vh, _c.line);
            else
                _frame->fillRoundRect(sx, vy, sw, vh, kRadius, sel || pr ? _c.line2 : _c.line);
            const uint16_t ink = vOff ? _c.grey : sel ? _c.text : _c.text2;
            char t[4];
            snprintf(t, sizeof(t), "%u", n);
            const int16_t dots = n * 9 - 3, gw = _w(kFontLabel, t) + 8 + dots;
            const int16_t gx0 = sx + (sw - gw) / 2;
            _textL(kFontLabel, gx0, vy + vh / 2 + 6, t, ink);
            for (uint8_t k = 0; k < n; k++) _disc(gx0 + gw - dots + 3 + k * 9, vy + vh / 2, 3, ink);
            if (sel) _picked(sx, vy, sw, vh);
            if (!vOff) _hit(sx, vy, sw, vh, Act::QRow, (uint8_t)(16 + n));
        }
    }

    // Zufallsfrage: the die starts the questions from the catalog; the
    // darker part names their categories and level and changes them.
    void _randomRow(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                    bool add = false) {
        // Two parts side by side; in a narrow column one above the other
        // (Querformat), the Katalog below.
        const bool stack = w < 240;
        const int16_t lw = stack ? w : 146, lh = stack ? (int16_t)(h / 2) : h;
        const int16_t cx = stack ? x : (int16_t)(x + lw), cy = stack ? (int16_t)(y + lh) : y,
                      cw = (int16_t)(x + w - cx), ch = (int16_t)(y + h - cy);
        // On a Tutor-Hub it goes into the Ablauf as the next card (#593); the
        // Kategorien are the main hub's.
        const bool tutor = v.role == game::kHubRoleTutor;
        const bool known = !tutor || v.planShared;
        const bool ok =
            v.quizState == 2 && !v.console && known && (!tutor || v.planCount < HubView::kPlanMax);
        const bool down = ok && _pressed(x, y, lw, lh);
        _frame->fillRoundRect(x, y, w, h, kRadius, _c.panel);
        _frame->fillRoundRect(x, y, lw, lh, kRadius, down ? _c.line2 : _c.line);
        if (stack)
            _fill(x, y + lh - kRadius, lw, kRadius, down ? _c.line2 : _c.line);
        else
            _fill(x + lw - kRadius, y, kRadius, h, down ? _c.line2 : _c.line);
        const uint16_t ink = ok ? _c.text : _c.grey;
        _kindGlyph(kHubPlanRandom, x + 20, y + lh / 2, ink, down ? _c.line2 : _c.line);
        _textL(kFontLabel, x + 38, y + lh / 2 - 1, "Zufallsfrage", ink);
        _textL(kFontSmall, x + 38, y + lh / 2 + 15,
               tutor && !add ? "als Nächstes" : "aus dem Katalog", ok ? _c.text2 : _c.grey);
        char cat[40];
        const char* name = v.quizAll.name;
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) name = v.quizCats[i].name;
        strlcpy(cat,
                !known             ? "nur am Haupt-Hub"
                : v.quizState == 2 ? (name && name[0] ? name : "Alle Kategorien")
                                   : _noQuiz(v),
                sizeof(cat));
        _fitText(kFontLabel, cat, cw - 10 - (tutor ? 8 : 40));
        _textL(kFontLabel, cx + 10, cy + ch / 2 - (known ? 2 : -5), cat, _c.text);
        if (known && v.quizState == 2)
            _textL(kFontSmall, cx + 10, cy + ch / 2 + 14, quizLevelName(v.quizLevel), _c.accent);
        if (!tutor) _rowButton(x + w - 5, cy + ch / 2, RowIcon::Pencil, false);
        if (ok) {
            Hit* hh = _hit(x, y, lw, lh, Act::Cmd);
            if (hh)
                hh->cmd =
                    add     ? _planCmd(kHubPlanRandom)
                    : tutor ? _cmd(HubCmd::Kind::PlanAdd, kHubPlanRandom, PlanAddArg::make(0, true))
                            : _cmd(HubCmd::Kind::QuizStart, v.quizCat);
        }
        if (!tutor) _hit(cx, cy, cw, ch, Act::Sheet, (uint8_t)Sheet::Quiz);
    }

    // The Kategorien over the page, below the settings line; a start closes
    // it. add: over Regie, "In den Ablauf": a tap puts it at the flow's end.
    void _actionOverlay(const HubView& v, bool add = false) {
        const uint8_t below = _hitCount;
        const uint8_t keep = (uint8_t)_sheet;
        _sheet = Sheet::None;
        const uint8_t drop = _drop;
        _drop = 0;
        _bodyPage(v);
        _drop = drop;
        _sheet = (Sheet)keep;
        _hitCount = below;
        const int16_t top = kBarY + (add ? 0 : _barH(v));
        // The settings line stays usable above it.
        if (!add) _bar(v, false);
        for (int16_t y = top; y < _tabY; y++)
            for (int16_t x = 0; x < W; x++) _blend(x, y, _c.bg, 11);
        _hit(0, top, W, _tabY - top, Act::Close);
        // A card of the Ablauf in grey, never to be taken for Jetzt (owner,
        // 2026-12-19); Jetzt's own in its blue.
        const Colours live = _c;
        if (add) _greyLook();
        const int16_t px = 4, py = top + 4, pw = W - 2 * px, ph = _tabY - 4 - py;
        _frame->fillRoundRect(px, py, pw, ph, kRadius, add ? _c.line2 : _c.accent);
        _frame->fillRoundRect(px + kLine, py + kLine, pw - 2 * kLine, ph - 2 * kLine,
                              kRadius - kLine, _c.bg);
        _hit(px, py, pw, ph, Act::Drop, 0);
        const bool edit = add && _planAt < v.planCount;
        const char* title = !add                    ? "Aktion wählen"
                            : edit                  ? "Karte ändern"
                            : _planAt == kPlanFront ? "Als Nächstes"
                                                    : "In den Ablauf";
        const int16_t tx = _textL(kFontTitle, kPad, py + 32, title, _c.text);
        if (edit) {
            char at[24];
            snprintf(at, sizeof(at), "Karte %u von %u", _planAt + 1, v.planCount);
            _textL(kFontSmall, kPad + tx + 10, py + 32, at, _c.text2);
        }
        _cardClose(W - kPad - 36, py + 6);
        if (add) _cardSets(kPad, py + 44, W - 2 * kPad, 38);
        const int16_t gap = 6, tw = (W - 2 * kPad - gap) / 2;
        const int16_t rowH = 42, y = py + (add ? 88 : 44);
        if (W > HubBoard::kWidth) {
            // Querformat (owner, 2026-12-20: all on one page): the Kachel
            // Frage at the left, Skala, Hot Button and the Zufallsfrage one
            // above the other at the right.
            const int16_t fw = 276, rx = kPad + fw + gap, rw = (int16_t)(W - kPad - rx);
            const int16_t h = (int16_t)(_tabY - 8 - y), rh = 70;
            const int16_t th = (int16_t)((h - rh - 2 * gap) / 2);
            _questionTile(v, kPad, y, fw, h, add);
            for (uint8_t i = 2; i < 4; i++)
                _catTile(v, i, rx, (int16_t)(y + (i - 2) * (th + gap)), rw, th, add);
            _randomRow(v, rx, (int16_t)(_tabY - 8 - rh), rw, rh, add);
            // The Kennenlernfrage beside the title.
            const int16_t mx = (int16_t)(kPad + tx + 14);
            if (!add) _meetRow(v, mx, py + 3, (int16_t)(W - kPad - 44 - mx), 40);
        } else {
            // Owner, 2026-12-19: the Kachel Frage gets the room, Skala and
            // Hot Button stay flat below it.
            const int16_t mh = add ? 0 : rowH + gap;
            const int16_t bottom = _tabY - 8 - mh - rowH - gap;
            int16_t th = 48, fh = (int16_t)(bottom - y - gap - th);
            if (fh > kQuestionTileH) {
                th += fh - kQuestionTileH;
                fh = kQuestionTileH;
            }
            _questionTile(v, kPad, y, W - 2 * kPad, fh, add);
            for (uint8_t i = 2; i < 4; i++)
                _catTile(v, i, kPad + (i % 2) * (tw + gap), y + fh + gap, tw, th, add);
            _randomRow(v, kPad, _tabY - 8 - mh - rowH, W - 2 * kPad, rowH, add);
            if (!add) _meetRow(v, kPad, _tabY - 8 - rowH, W - 2 * kPad, rowH);
        }
        // In Querformat the list opens from the top, as in Jetzt.
        if (add)
            _cardList(W > HubBoard::kWidth ? (int16_t)(kBodyY + 2) : (int16_t)(py + 44 + 38 - 2));
        _c = live;
        if (!add) _dropList(v);
    }

    // The Ablauf's card sheet in grey (owner, 2026-12-19).
    void _greyLook() {
        _c.bg = hex565(0x2b2c36);
        _c.panel = hex565(0x3a3b47);
        _c.line = hex565(0x4a4b58);
        _c.line2 = hex565(0x5f6070);
    }

    // The card's own Zeit, Anonym and Auflösung: "wie vorher" takes the
    // settings line as it is when the card starts; a set one overrides it
    // then, in the accent's frame here. A tap opens its list as in Jetzt
    // (owner, 2026-12-19), "wie vorher" first (_cardList).
    static constexpr uint8_t kCardDrop = 13;  // _drop of the card's fields: 13, 14, 15
    void _cardSets(int16_t x, int16_t y, int16_t w, int16_t h) {
        static const char* kA[4] = {"wie vorher", "sichtbar", "anonym", "Hardware"};
        static const char* kT[5] = {"wie vorher", "ohne", "15 s", "30 s", "60 s"};
        static const char* kR[3] = {"wie vorher", "an alle", "nur Hub"};
        const uint8_t a = PlanSet::anon(_pSet), t = PlanSet::time(_pSet),
                      r = PlanSet::reveal(_pSet);
        SetField f[3] = {
            {"ANONYM", kA[a], "wie vorher", a ? _c.accent : _c.text2, kCardDrop, true, false},
            {"ZEIT", kT[t % 5], "wie vorher", t ? _c.accent : _c.text2, kCardDrop + 1, true, false},
            {"AUFLÖSUNG", kR[r % 3], "wie vorher", r ? _c.accent : _c.text2, kCardDrop + 2, true,
             false}};
        for (uint8_t i = 0; i < 3; i++) f[i].hi = f[i].ink == _c.accent;
        _fieldLine(x, y, w, h, f, 3);
    }

    // The list of a field of the card sheet under its line: the choices of
    // the settings line, "wie vorher" first. A choice sets the card only.
    void _cardList(int16_t y0) {
        if (_drop < kCardDrop || _drop > kCardDrop + 2) return;
        const uint8_t k = (uint8_t)(_drop - kCardDrop);
        static const SetOpt kKeep = {"Wie vorher", "Übernimmt die Einstellungszeile beim Start.",
                                     false};
        SetOpt opt[5] = {kKeep};
        const SetOpt* from = k == 0 ? kOptAnon : k == 1 ? kOptTime : kOptShare;
        const uint8_t n = k == 0 ? 3 : k == 1 ? 4 : 2;
        for (uint8_t i = 0; i < n; i++) opt[i + 1] = from[i];
        static const char* kTitle[3] = {"Anonym", "Zeit", "Auflösung"};
        SetList l = {};
        l.title = kTitle[k];
        l.scope = "FÜR DIESE KARTE";
        l.scopeFill = _c.text2;
        l.opt = opt;
        l.n = (uint8_t)(n + 1);
        l.sel = k == 0   ? PlanSet::anon(_pSet)
                : k == 1 ? PlanSet::time(_pSet)
                         : PlanSet::reveal(_pSet);
        l.foot = "Gilt ab dem Start der Karte, auch für die Runden danach.";
        l.field = k;
        l.card = true;
        _setList(y0, l);
    }

    // ── Between rounds ───────────────────────────────────────────────────────
    // Nochmal: the round the hub started last, with the settings line.
    bool _againButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        if (v.lastPreset >= kHubPresetCount) {
            _button(x, y, w, h, "Nochmal", Btn::Off, Act::Cmd);
            return false;
        }
        _cmdButton(x, y, w, h, "Nochmal", Btn::Secondary,
                   _startCmd(v, (HubPreset)v.lastPreset, v.lastQuiz, v.lastMulti, v.lastVotes));
        return true;
    }

    // Weiter: the console's next step, the flow's first step (named on the
    // button), the quiz's next question, else back to the session (the
    // devices go blank).
    void _weiter(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h, Btn style) {
        if (!v.console) _tagRoom(v, PresenterDo::Weiter);
        if (v.console)
            _cmdButton(x, y, w, h, "Weiter", style, _cmd(HubCmd::Kind::Next));
        else if (v.planCount)
            _nextButton(v, x, y, w, h, "Weiter", _cmd(HubCmd::Kind::PlanGo));
        else if (v.quizOn && !v.quizOnce)
            _cmdButton(x, y, w, h, "Weiter", style, _cmd(HubCmd::Kind::QuizNext));
        else
            _cmdButton(x, y, w, h, "Weiter", style, _cmd(HubCmd::Kind::Ready));
        if (!v.console) _buzzTag(v, PresenterDo::Weiter, x, y, w, h);
    }

    // A step of the flow in two lines: what it is and its variant, the
    // Zufallsfrage's category (the drawn question's once it is first).
    void _stepText(const HubView& v, uint8_t i, char* l1, char* l2, size_t len) const {
        const uint8_t step = v.plan[i];
        if (step == kHubPlanRandom) {
            strlcpy(l1, "Zufallsfrage", len);
            const char* name = nullptr;
            if (i == 0 && v.nextQ) name = v.nextQ->category;
            for (uint8_t k = 0; !name && k < v.quizCatCount; k++)
                if (v.quizCats[k].id == v.quizCat) name = v.quizCats[k].name;
            strlcpy(l2, name && name[0] ? name : "Alle Kategorien", len);
            return;
        }
        uint8_t c = 0, var = 0;
        if (!_catOf(step & kHubPresetMask, (step & kHubQuiz) != 0, c, var)) {
            l1[0] = l2[0] = 0;
            return;
        }
        strlcpy(l1, _cats()[c].name, len);
        _varText(c, var, (step & kHubQuiz) && (step & kHubMulti), l2, len,
                 !(step & kHubQuiz) && (step & kHubVotes) ? kHubVotesEach : 0);
    }

    // "Weiter" with the flow's first step beside it in small type.
    void _nextButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                     const char* label, const HubCmd& c) {
        if (_waits(v, 0)) {
            // The main hub has not answered for this card yet (#593).
            _button(x, y, w, h, label, Btn::Off, Act::Cmd);
            return;
        }
        // With Play in Ablauf an option in Jetzt, in its frame.
        const bool quiet = _playHas(c);
        const int16_t tagR = _tagR;
        const bool down = _pressed(x, y, w, h);
        Hit* t = nullptr;
        if (quiet)
            t = _button(x, y, w, h, "", Btn::Secondary, Act::Cmd);
        else
            _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.text2 : _c.accent);
        _tagR = 0;
        const uint16_t ink = quiet ? _c.text : _c.ink;
        const int16_t base = y + (h + AaText::capHeight(kFontHead)) / 2;
        char l1[32], l2[32];
        _stepText(v, 0, l1, l2, sizeof(l1));
        // The step beside the label where there is room for it.
        const int16_t lw = _w(kFontHead, label), tx = x + 12 + lw + 10, tw = x + w - 8 - tagR - tx;
        if (tw < 48) {
            _textC(kFontHead, x + (w - tagR) / 2, base, label, ink);
        } else {
            _textL(kFontHead, x + 12, base, label, ink);
            _fitText(kFontSmall, l1, tw);
            _fitText(kFontSmall, l2, tw);
            _textL(kFontSmall, tx, y + h / 2 - 2, l1, ink);
            _textL(kFontSmall, tx, y + h / 2 + 14, l2, quiet ? _c.text2 : _c.ink);
        }
        _tagWas = tagR > 0;
        if (!quiet) t = _keepStep(_hit(x, y, w, h, Act::Cmd), label, l1);
        if (t) t->cmd = c;
    }

    // What the last round of the hub gave, in one line.
    void _lastResult(const HubView& v, char* out, size_t len) {
        out[0] = 0;
        if (v.lastPreset >= kHubPresetCount && !_last.random) return;
        const HubPreset p = (HubPreset)v.lastPreset;
        if (_last.round == 0) return;
        if (_last.quiz && _last.correct)
            snprintf(out, len, "%u von %u richtig", _last.right, _last.of);
        else if (_last.votes)
            snprintf(
                out, len, "%u Stimmen",
                (unsigned)(_last.counts[1] + _last.counts[2] + _last.counts[3] + _last.counts[4]));
        else if (p == HubPreset::YesNo && !_last.quiz)
            snprintf(out, len, "%u Ja, %u Nein", _last.counts[1], _last.counts[3]);
        else
            snprintf(out, len, _last.answered == 1 ? "1 Antwort" : "%u Antworten", _last.answered);
    }

    // The round shown last, kept for "Zuletzt" once the devices went blank.
    struct Last {
        uint16_t round, no;
        bool quiz;
        bool meet;        // a Kennenlernfrage: Zuletzt offers the next one
        bool votes;       // Stimmen verteilen: counts are votes
        uint8_t correct;  // the right answers as a mask, 0 = not resolved
        uint16_t right, of, answered;
        uint16_t counts[5];
        bool random;  // a Zufallsfrage, of this category
        char category[32];
    };
    Last _last = {};
    void _keepLast(const HubView& v) {
        if (v.type == game::RoundType::Idle || v.type == game::RoundType::Move || !v.round ||
            v.phase != game::Phase::Closed || v.practice ||
            (v.roundPreset >= kHubPresetCount && !v.quizAsking && !v.meetAsking))
            return;
        _last.meet = v.meetAsking;
        _last.round = v.round;
        _last.no = v.roundNo;
        _last.random = v.quizAsking;
        strlcpy(_last.category, v.quizAsking && v.roundQ ? v.roundQ->category : "",
                sizeof(_last.category));
        _last.quiz = v.roundQuiz || v.quizAsking;
        _last.votes = v.type == game::RoundType::Votes;
        _last.correct = v.rights;
        _last.right = v.rightCount();
        _last.of = v.inRound();
        _last.answered = v.answered;
        for (uint8_t i = 0; i < 5; i++) _last.counts[i] = v.counts[i];
    }

    // Login (#621): the devices in reach that are not in the session yet,
    // teachers left out, and their names into out (if given) as far as
    // they go.
    uint16_t _notIn(const HubView& v, char* out = nullptr, size_t len = 0) const {
        uint16_t n = 0;
        size_t at = 0;
        if (out && len) out[0] = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (d.inSession || d.teacher || d.feedback()) continue;
            if (d.state != HubDev::State::Nearby && d.state != HubDev::State::Standby) continue;
            n++;
            if (!out || at >= len) continue;
            char who[20];
            _shortName(d, who, sizeof(who));
            at += snprintf(out + at, len - at, "%s%s", at ? ", " : "", who);
        }
        return n;
    }
    // While login is open: x of those in reach in the ring; below what to
    // press, then the low batteries (when the page has no battery row) and
    // who in reach is not in yet (#621). Returns the y after it.
    int16_t _loginLines(const HubView& v, int16_t y, bool battery) {
        char names[64], buf[96];
        _textC(kFontSmall, W / 2, y, "Großen Knopf drücken, dann dabei", _c.text2);
        const bool low = battery && v.lowBattery;
        if (!_notIn(v, names, sizeof(names)) && !low) return y + 18;
        y += 18;
        int16_t x = kPad;
        if (low) {
            x += _warn(x, y);
            snprintf(buf, sizeof(buf), "%u Akku", v.lowBattery);
            x += _textL(kFontSmall, x, y, buf, _c.accent) + 10;
        }
        if (names[0]) {
            snprintf(buf, sizeof(buf), "Noch nicht dabei: %s", names);
            _fitText(kFontSmall, buf, W - kPad - x);
            if (low)
                _textL(kFontSmall, x, y, buf, _c.muted);
            else
                _textC(kFontSmall, W / 2, y, buf, _c.muted);
        }
        return y + 18;
    }

    // The hub's session between rounds (owner, 2026-12-15 23:21): how many
    // are in large inside the ring in the middle, what ran last below it;
    // at the bottom "Aktion wählen".
    void _waitPage(const HubView& v) {
        char buf[48];
        _bar(v, false);
        const int16_t top = kBarY + _barH(v), by = _tabY - 56;
        // Querformat: the head line left over the buttons; Sitzung, the
        // ring and Zuletzt in the right column.
        const int16_t hy = _cols ? top + 18 : top + 26;
        if (v.login) {
            _disc(kPad + 4, hy - 5, 4, _c.accent);
            _label(kPad + 14, hy, "ANMELDUNG OFFEN", _c.accent);
        } else {
            if (_last.round)
                snprintf(buf, sizeof(buf), "NACH RUNDE %u", _last.no);
            else
                strlcpy(buf, "BEREIT FÜR RUNDE 1", sizeof(buf));
            _label(kPad, hy, buf);
        }
        _colRight();
        const int16_t ty = _cols ? kBodyY : top;
        _button(W - kPad - 88, ty + 6, 88, 30, "Sitzung", Btn::Secondary, Act::Sheet,
                (uint8_t)Sheet::Session);
        // The ring: who is in of the session's players; smaller with the
        // Presenter-Zeile and in Jetzt groß, so Zuletzt keeps its place.
        const bool tight = _tight();
        const int16_t rr = _cols           ? 30
                           : tight         ? 30
                           : _tabY < kTabY ? 40
                                           : 48,
                      cx = _cols ? kPad + rr + 2 : W / 2,
                      cy = _cols ? ty + 8 + rr
                                 : top +
                                       (tight           ? 32
                                        : _tabY < kTabY ? 44
                                                        : 50) +
                                       rr;
        const uint16_t all = v.login                 ? v.present + _notIn(v)
                             : v.members > v.present ? v.members
                                                     : v.present;
        _arc(cx, cy, rr, rr - 6, all ? (float)v.present / all : 0, v.login ? _c.accent : _c.text,
             _c.line);
        snprintf(buf, sizeof(buf), "%u/%u", v.present, all);
        _countIn(cx, cy, rr, buf, "dabei", _c.muted);
        if (v.role == game::kHubRoleTutor)
            _hit(cx - rr, cy - rr, 2 * rr, 2 * rr, Act::Sheet, (uint8_t)Sheet::Missing);
        else
            _hit(cx - rr, cy - rr, 2 * rr, 2 * rr, Act::Zone, (uint8_t)Zone::Devices);
        int16_t y = cy + rr + (_cols ? 16 : tight ? 18 : 22);
        // The right column ends at the zone's foot, the one column above
        // the buttons; who is missing beside the ring there.
        const int16_t end = _cols ? _tabY - 4 : by;
        if (v.login) {
            y = _loginLines(v, y, !_powerWarns(v)) - 8;
        } else if (_cols) {
            _presence(v, cx + rr + 12, cy + 18, false, !_powerWarns(v));
            y = cy + rr;
        } else {
            _presence(v, kPad, y, false, !_powerWarns(v));
            y += 10;
        }
        if ((!_cols || y + kRowH <= end) && _powerWarn(v, y)) y += kRowStep;
        uint8_t lc = 0, lv = 0;
        const int16_t lastH = tight ? 40 : 44;
        // Before the first round the Proberunde; after a Kennenlernfrage the
        // next one.
        const bool room = y + 22 + lastH <= end;
        if (room && !_last.round && !_pastN(v) && v.leads && v.role != game::kHubRoleTutor) {
            _practiceRow(v, (int16_t)(y + 16), lastH);
        } else if (room && _last.round && _last.meet) {
            _meetLast(v, (int16_t)(y + 16), lastH);
        } else if (room && _last.round &&
                   (_last.random || _catOf(v.lastPreset, v.lastQuiz, lc, lv))) {
            y += 16;
            _label(kPad, y, "ZULETZT");
            _lastResult(v, buf, sizeof(buf));
            _textR(kFontSmall, W - kPad, y, buf, _c.text2);
            const int16_t ry = y + 6, rh = lastH, x = kPad, w = W - 2 * kPad;
            _panel(x, ry, w, rh);
            const Cat& c = _cats()[lc];
            const bool random = _last.random;
            _kindGlyph(random ? kHubPlanRandom
                              : (uint8_t)((uint8_t)c.preset[lv] | (v.lastQuiz ? kHubQuiz : 0) |
                                          (v.lastVotes ? kHubVotes : 0)),
                       x + 22, ry + rh / 2, _c.text2, _c.panel);
            _textL(kFontSmall, x + 46, ry + rh / 2 - 4, random ? "Zufallsfrage" : c.name, _c.text);
            char var[40];
            if (random)
                strlcpy(var, _last.category, sizeof(var) - 3);
            else
                _varText(lc, lv, v.lastMulti, var, sizeof(var), v.lastVotes ? kHubVotesEach : 0);
            _fitText(kFontSmall, var, w - 46 - (random ? 12 : 100));
            _textL(kFontSmall, x + 46, ry + rh / 2 + 14, var, _c.text2);
            // Nochmal starts the hub's last own round, no Zufallsfrage.
            if (!random) _againButton(v, x + w - 92, ry + 6, 86, rh - 12);
        } else if (v.consoleWaits && y + 24 <= end) {
            _textC(kFontSmall, W / 2, end - 14, "Der Laptop wartet, bis du hier beendest.",
                   _c.muted);
        }
        _colLeft();
        if (v.planCount) {
            // Regie has a flow: Weiter starts its first step.
            _button(kPad, by, 108, 48, "Aktion", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::RoundPick);
            _tagRoom(v, PresenterDo::PlanGo);
            _nextButton(v, kPad + 116, by, W - 2 * kPad - 116, 48, "Weiter",
                        _cmd(HubCmd::Kind::PlanGo));
            _buzzTag(v, PresenterDo::PlanGo, kPad + 116, by, W - 2 * kPad - 116, 48);
        } else if (v.quizOn && !v.quizOnce) {
            // A Tutor-Hub in the main hub's Zufallsquiz: its next question.
            _button(kPad, by, 108, 48, "Aktion", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::RoundPick);
            _tagRoom(v, PresenterDo::Offer);
            _cmdButton(kPad + 116, by, W - 2 * kPad - 116, 48, "Frage stellen",
                       v.nextQ && !_waits(v, 0) ? Btn::Primary : Btn::Off,
                       _cmd(HubCmd::Kind::QuizNext));
            _buzzTag(v, PresenterDo::Offer, kPad + 116, by, W - 2 * kPad - 116, 48);
        } else {
            _button(kPad, by, W - 2 * kPad, 48, "Aktion wählen", Btn::Primary, Act::Sheet,
                    (uint8_t)Sheet::RoundPick);
        }
        _dropList(v);
    }

    // The laptop leads: its content, Zurück and Weiter; a round of the
    // hub's own in between. Who is in as on the hub's own session.
    // The hub and the program on the cable do not fit (game::LinkFit): which
    // one is older and what to do, nullptr while they do.
    static const char* _fitWords(const HubView& v) {
        switch ((game::LinkFit)v.linkFit) {
            case game::LinkFit::HubOld:
                return "Hub ist älter als das Programm auf dem Laptop. Update: Einstellungen, "
                       "Firmware.";
            case game::LinkFit::ProgramOld:
                return "Das Programm auf dem Laptop ist älter als der Hub. Aktualisiere es am "
                       "Laptop.";
            default:
                return nullptr;
        }
    }

    void _laptopPage(const HubView& v) {
        char buf[40];
        const int16_t top = kBodyY;
        if (v.login) {
            _disc(kPad + 4, top + 21, 4, _c.accent);
            _label(kPad + 14, top + 26, "ANMELDUNG OFFEN", _c.accent);
        } else if (v.round) {
            snprintf(buf, sizeof(buf), "NACH RUNDE %u", v.roundNo);
            _label(kPad, top + 26, buf);
        } else {
            _label(kPad, top + 26, "DER LAPTOP FÜHRT");
        }
        // Querformat: Sitzung, the ring and the tiles in the right column.
        _colRight();
        _button(W - kPad - 88, top + 6, 88, 30, "Sitzung", Btn::Secondary, Act::Sheet,
                (uint8_t)Sheet::Session);
        const bool tight = _tight();
        const int16_t rr = _cols   ? 30
                           : tight ? 32
                                   : 44,
                      cx = _cols ? kPad + rr + 2 : W / 2,
                      cy = _cols ? top + 8 + rr : top + (tight ? 40 : 46) + rr;
        const uint16_t all = v.login                 ? v.present + _notIn(v)
                             : v.members > v.present ? v.members
                                                     : v.present;
        _arc(cx, cy, rr, rr - 6, all ? (float)v.present / all : 0, v.login ? _c.accent : _c.text,
             _c.line);
        snprintf(buf, sizeof(buf), "%u/%u", v.present, all);
        _countIn(cx, cy, rr, buf, "dabei", _c.muted);
        if (v.role == game::kHubRoleTutor)
            _hit(cx - rr, cy - rr, 2 * rr, 2 * rr, Act::Sheet, (uint8_t)Sheet::Missing);
        else
            _hit(cx - rr, cy - rr, 2 * rr, 2 * rr, Act::Zone, (uint8_t)Zone::Devices);
        int16_t y = cy + rr + (tight ? 14 : 20);
        // With the Presenter-Zeile the buttons are lower.
        const int16_t bh = _tabY < kTabY ? 48 : 64, ah = _tabY < kTabY ? 40 : 44;
        const int16_t by = _tabY - 12 - bh;
        if (_cols) {
            if (v.login) {
                _loginLines(v, cy + rr + 16, true);
            } else {
                _presence(v, cx + rr + 12, cy + 18, false);
                y = cy + rr + 8;
                if (y + kRowH <= _tabY - 4) _sessionTiles(v, y);
            }
            _colLeft();
            _button(kPad, by - ah - 8, W - 2 * kPad, ah, "Aktion wählen", Btn::Secondary,
                    Act::Sheet, (uint8_t)Sheet::RoundPick);
            _cmdButton(kPad, by, 92, bh, "Zurück", Btn::Secondary, _cmd(HubCmd::Kind::Back));
            _cmdButton(kPad + 100, by, W - 2 * kPad - 100, bh, "Weiter", Btn::Primary,
                       _cmd(HubCmd::Kind::Next));
            return;
        }
        // The battery row only where it fits; else the line names the low ones.
        const bool row = _powerWarns(v) && y + 26 + 46 + kRowH <= by - 52;
        if (v.login) {
            // In place of the console's line while login is open (#621).
            _loginLines(v, y, !row);
        } else {
            if (_presence(v, kPad, y, false) != kPad) y += 20;
            // In Jetzt groß Ablauf says who leads.
            if (!tight)
                _wrap(kFontSmall, kPad, y, W - 2 * kPad, 18,
                      v.linkFit ? _fitWords(v)
                                : "Fragen, Folien und Quiz kommen von der Konsole. Weiter und "
                                  "Zurück steuern sie.",
                      _c.text2);
            else
                y -= 24;
        }
        if (y + 26 + kRowH <= by - ah - 12) _sessionTiles(v, y + 26);
        if (row) _powerWarn(v, y + 26 + 46);
        _button(kPad, by - ah - 8, W - 2 * kPad, ah, "Aktion wählen", Btn::Secondary, Act::Sheet,
                (uint8_t)Sheet::RoundPick);
        _cmdButton(kPad, by, 104, bh, "Zurück", Btn::Secondary, _cmd(HubCmd::Kind::Back));
        _cmdButton(kPad + 112, by, W - 2 * kPad - 112, bh, "Weiter", Btn::Primary,
                   _cmd(HubCmd::Kind::Next));
    }

    // ── Round: a choice (owner, 2026-12-15 23:21) ────────────────────────────
    // The share of those who answered large in the middle, inside the
    // buzzer's ring; the answers around it as on the device's cross, up
    // above it, down below, right and left beside it. Where the round shows
    // who answered, their figures gather at their answer, nearest to the
    // middle first.
    uint16_t _shownRound = 0;
    uint32_t _shownAt = 0;
    uint16_t _shown[HubView::kMaxValue + 1] = {};
    // An anonymous round's counts at the hub: every 5 s and only with 3 new
    // answers or more, so no single press shows its answer; once closed as
    // they are.
    // Stimmen verteilen comes with the counts shown (HubGame, 3 persons).
    uint16_t _count(const HubView& v, uint8_t value) {
        if (value > HubView::kMaxValue) return 0;
        if (!v.anonymous || v.phase != game::Phase::Open || v.type == game::RoundType::Votes)
            return v.counts[value];
        if (v.round != _shownRound) {
            _shownRound = v.round;
            memset(_shown, 0, sizeof(_shown));
            _shownAt = _now;
        }
        uint32_t sum = 0, was = 0;
        for (uint8_t k = 0; k <= HubView::kMaxValue; k++) {
            sum += v.counts[k];
            was += _shown[k];
        }
        if (_now - _shownAt >= 5000 && sum >= was + 3) {
            for (uint8_t k = 0; k <= HubView::kMaxValue; k++) _shown[k] = v.counts[k];
            _shownAt = _now;
        }
        return _shown[value];
    }

    // The ring around the middle: the time left while a time runs, else how
    // many answered; closed grey, resolved the share of right answers in green.
    // Anonymous (owner, 2026-12-15 23:22: "oder den Stand") the counts so
    // far in the answers' colours, the rest dark.
    void _roundRing(const HubView& v, int16_t cx, int16_t cy, int16_t r, bool closed, bool resolved,
                    uint16_t right) {
        const int16_t ri = r - 6;
        const uint16_t all = v.inRound();
        const bool votes = v.type == game::RoundType::Votes;
        if (v.anonymous && !resolved && (v.type == game::RoundType::Choice || votes) && all) {
            static const uint8_t kVal[4] = {1, 2, 3, 4};
            // Stimmen verteilen: the share of all votes there are.
            const uint32_t of = votes ? (uint32_t)all * (v.max ? v.max : 1) : all;
            float ends[5];
            uint16_t cols[5];
            uint8_t n = 0;
            float at = 0;
            for (uint8_t k = 0; k < 4; k++) {
                const float part = 360.0f * _count(v, kVal[k]) / of;
                if (part <= 0) continue;
                at += part;
                ends[n] = at, cols[n++] = _keyCol[k];
            }
            if (at < 360) ends[n] = 360, cols[n++] = _c.line;
            ends[n - 1] = 360;
            _ringParts(cx, cy, r, ri, ends, cols, n);
            return _texture(cx, cy, r, ri);
        }
        if (resolved) {
            _arc(cx, cy, r, ri, all ? (float)right / all : 0, _c.right, _c.line2);
        } else if (closed) {
            _ring(cx, cy, r, ri, _c.line2);
            _texture(cx, cy, r, ri);
        } else if (v.countdownMs) {
            _arc(cx, cy, r, ri, (float)v.remainingMs / v.countdownMs, _c.text, _c.line);
        } else {
            _arc(cx, cy, r, ri, all ? (float)v.answered / all : 0, _c.text, _c.line);
        }
    }

    // The answers' fields around the ring (owner, 2026-12-16): the same size
    // while empty, each grows with the figures lined up in it, away from the
    // ring; where its room ends, its last place counts the rest ("+x"). As
    // in the strip, the figures are 20 px while all fit, else 16 px.
    static constexpr int16_t kFieldPad = 4, kFieldGap = 4;
    struct Field {
        int16_t x, y, w, h, hw;  // the box; hw: its key's part
        int16_t p;               // a figure's place
        uint8_t cols, rows;
        uint16_t room;  // places for figures
    };

    // Field d (0 up, 1 right, 2 down, 3 left) for n figures, its key hw
    // wide, in x0..x1, y0..y1 around the ring at cx/cy (radius rr). Up and
    // down line the figures up beside the key and take rows away from the
    // ring; the sides put them below the key, within the ring's height.
    static Field _field(uint8_t d, uint16_t n, int16_t hw, int16_t p, int16_t x0, int16_t y0,
                        int16_t x1, int16_t y1, int16_t cx, int16_t cy, int16_t rr) {
        Field f{};
        f.hw = hw;
        f.p = p;
        const int16_t near = rr + kFieldGap, kh = 30, sh = 26;
        const bool row = d == 0 || d == 2;
        int16_t maxC, maxR;
        if (row) {
            maxC = (x1 - x0 - hw - kFieldPad) / p;
            maxR = ((d == 0 ? cy - near - y0 : y1 - cy - near) - 2 * kFieldPad) / p;
        } else {
            maxC = ((d == 1 ? x1 - cx - near : cx - near - x0) - 2 * kFieldPad) / p;
            maxR = (2 * (near - kFieldGap) - sh - kFieldPad) / p;
        }
        if (maxC < 1) maxC = 1;
        if (maxR < 1) maxR = 1;
        if (n > maxC * maxR) n = (uint16_t)(maxC * maxR);
        f.rows = n ? (uint8_t)((n + maxC - 1) / maxC) : 0;
        f.cols = n ? (uint8_t)((n + f.rows - 1) / f.rows) : 0;
        f.room = n;
        if (row) {
            f.w = hw + (f.cols ? f.cols * p + kFieldPad : 0);
            f.h = f.rows > 1 ? f.rows * p + 2 * kFieldPad : kh;
            f.x = cx - f.w / 2;
            f.y = d == 0 ? cy - near - f.h : cy + near;
        } else {
            const int16_t gw = f.cols * p + 2 * kFieldPad;
            f.w = gw > hw ? gw : hw;
            f.h = f.rows ? sh + f.rows * p + kFieldPad : kh;
            f.x = d == 1 ? cx + near : cx - near - f.w;
            f.y = cy - f.h / 2;
        }
        return f;
    }

    // Mehrere richtige while devices of an older firmware play (owner,
    // 2026-12-19): the round resolves at the hub only, the hub names them.
    // Their count; out: their names.
    uint8_t _oldMulti(const HubView& v, char* out, size_t len) const {
        uint8_t n = 0;
        size_t at = 0;
        out[0] = 0;
        if (!v.multi || !v.leads) return 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (!d.inSession || d.teacher || !caps::lacks(d.ident, caps::kMulti)) continue;
            char who[16];
            _shortName(d, who, sizeof(who));
            if (at < len) at += snprintf(out + at, len - at, "%s%s", n ? ", " : "", who);
            n++;
        }
        return n;
    }

    // Stimmen verteilen while devices of an older firmware are in the
    // session (owner, 2026-12-19): they sit the round out, the hub names
    // them. Their count; out: their names.
    uint8_t _oldVotes(const HubView& v, char* out, size_t len) const {
        uint8_t n = 0;
        size_t at = 0;
        out[0] = 0;
        if (v.type != game::RoundType::Votes || !v.leads) return 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (!d.inSession || d.teacher || !caps::lacks(d.ident, caps::kVotes)) continue;
            char who[16];
            _shortName(d, who, sizeof(who));
            if (at < len) at += snprintf(out + at, len - at, "%s%s", n ? ", " : "", who);
            n++;
        }
        return n;
    }

    // The figures device d puts at answer value: one at its answer; in
    // Stimmen verteilen one per vote it put there.
    static uint8_t _figuresAt(const HubView& v, const HubDev& d, uint8_t value) {
        if (!d.inSession || !d.answered) return 0;
        if (v.type != game::RoundType::Votes) return d.value == value ? 1 : 0;
        uint8_t c[game::votes::kAnswers];
        if (value < 1 || value > game::votes::kAnswers || !game::votes::decode(d.value, c))
            return 0;
        return c[value - 1];
    }

    // The answers resolve at the hub only: Auflösung Nur am Hub, or
    // _oldMulti.
    bool _resolvesHere(const HubView& v) const {
        char none[2];
        return !v.share || (game::maskCount(v.marks) > 1 && _oldMulti(v, none, sizeof(none)));
    }

    void _choiceRound(const HubView& v) {
        char buf[48];
        const bool closed = v.phase == game::Phase::Closed;
        const bool resolved = closed && v.rights;
        uint8_t ci = 0, vi = 0;
        const bool votes = v.type == game::RoundType::Votes;
        const bool vote =
            (_catOf(v.roundPreset, v.roundQuiz, ci, vi) && !v.roundQuiz) || v.roundPoll || votes;
        _bar(v, true);
        const int16_t top = kBarY + _barH(v);
        // Jetzt groß with little room (owner, 2026-12-19, the zones): the
        // lines closer, the ring as large as the fields leave room for.
        const bool tight = _tight();
        // Querformat: the head over the ring in the right column.
        if (!_cols) _roundHead(v, top + (tight ? 18 : 22));
        // One line: what to do now, else how fresh the counts are.
        const int16_t y1 = _cols ? top + 18 : top + (tight ? 36 : 42);
        const int16_t below = tight ? 6 : 8, below2 = tight ? 4 : 6;
        int16_t ay = top + (tight ? 26 : 30);
        // The fields are buttons where a tap sets the right answer (owner,
        // 2026-12-17); due: the answer is missing, the fields lead on.
        // The catalog resolves a Zufallsfrage by itself (a Tutor-Hub).
        const bool tappable = !vote && (closed || _marks(v)) && (resolved || !v.quizAsking);
        // Due until one is marked (game::marksResolve); more can follow.
        const bool due = tappable && v.leads && !resolved && !game::marksResolve(v.marks);
        if (v.closesIn) {
            _closingLine(v, kPad, y1, W - 2 * kPad);
            ay = y1 + below2;
        } else if (due) {
            _textL(kFontBodyBold, kPad, y1 + 2, "Richtige Antwort antippen", _c.accent);
            ay = y1 + below;
        } else if (!vote && v.leads && !resolved && v.marks) {
            const uint8_t n = game::maskCount(v.marks);
            // Querformat's left column is narrower: the short words.
            snprintf(buf, sizeof(buf),
                     n == 1  ? (_cols ? "1 richtige, weitere gehen auch."
                                      : "1 richtige angetippt, weitere gehen auch.")
                     : _cols ? "%u richtige, nochmal nimmt zurück."
                             : "%u richtige angetippt, nochmal nimmt zurück.",
                     n);
            _textL(kFontSmall, kPad, y1, buf, _c.muted);
            ay = y1 + below2;
        } else if (resolved) {
            snprintf(buf, sizeof(buf), "%u von %u richtig", v.rightCount(), v.inRound());
            _textL(kFontBodyBold, kPad, y1 + 2, buf, _c.rightHi);
            if (v.hubOnly) _textR(kFontSmall, W - kPad, y1 + 2, "nur am Hub", _c.accent);
            ay = y1 + below;
        } else if (votes && (closed || !v.anonymous)) {
            // Stimmen verteilen: how many of all votes there are were cast.
            uint32_t cast = 0;
            for (uint8_t k = 1; k <= 4; k++) cast += v.counts[k];
            snprintf(buf, sizeof(buf), "%lu von %lu Stimmen vergeben", (unsigned long)cast,
                     (unsigned long)v.inRound() * v.max);
            _textL(kFontSmall, kPad, y1, buf, _c.text2);
            ay = y1 + below2;
        } else if (!closed && v.anonymous) {
            _textL(kFontSmall, kPad, y1, "Anonym: der Stand alle 5 s", _c.accent);
            ay = y1 + below2;
        }
        static const game::Key kKeys[4] = {game::Key::Up, game::Key::Right, game::Key::Down,
                                           game::Key::Left};
        bool has[4] = {};
        for (uint8_t d = 0; d < 4; d++) has[d] = (v.keyMask & (1u << (uint8_t)kKeys[d])) != 0;
        char old[64];
        const uint8_t nOld = votes                              ? _oldVotes(v, old, sizeof(old))
                             : vote || (resolved && !v.hubOnly) ? 0
                                                                : _oldMulti(v, old, sizeof(old));
        const int16_t by = _tabY - (tight ? 54 : 56);
        _colRight();
        if (_cols) _roundHead(v, kBodyY + 16);
        const int16_t x0 = kPad, x1 = W - kPad, y0 = _cols ? kBodyY + 20 : ay,
                      yb = (_cols ? _tabY - 4 : by - (tight ? 6 : 8)) - (nOld ? 20 : 0);
        if (nOld) {
            char line[96];
            snprintf(line, sizeof(line),
                     votes ? "Nicht dabei, alte Firmware: %s" : "Nur am Hub, alte Firmware: %s",
                     old);
            _fitText(kFontSmall, line, W - 2 * kPad);
            _textL(kFontSmall, kPad, _cols ? _tabY - 8 : by - 12, line, _c.accent);
        }
        if (vote && closed) {
            _voteBars(v, has, y0, yb);
            _colLeft();
            _afterRound(v, by);
            return _dropList(v);
        }
        int16_t rr = 48;
        if (tight) {
            rr = (int16_t)((yb - y0) / 2 - 30 - kFieldGap - 1);
            const int16_t least = _cols ? 28 : 34;
            rr = rr < least ? least : rr > 48 ? 48 : rr;
        }
        const int16_t cx = W / 2, cy = (y0 + yb) / 2;
        const bool anon = v.anonymous;
        // The answers' fields: the key with its count, the figures that chose
        // it lined up beside it.
        uint16_t cnt[5] = {}, need[4] = {};
        if (!anon)
            for (uint8_t i = 0; i < v.players(); i++)
                for (uint8_t d = 0; d < 4; d++)
                    need[d] += _figuresAt(v, v.dev[i], (uint8_t)(d + 1));
        Field fd[4] = {};
        int16_t fr = 10;
        for (;;) {
            bool fits = true;
            for (uint8_t d = 0; d < 4; d++) {
                if (!has[d]) continue;
                cnt[d] = _count(v, (uint8_t)(d + 1));
                snprintf(buf, sizeof(buf), "%u", cnt[d]);
                const bool mark = ((resolved ? v.rights : v.marks) >> d) & 1;
                fd[d] = _field(d, need[d],
                               38 + _w(kFontHead, buf) +
                                   (tappable ? 26
                                    : mark   ? 22
                                             : 0),
                               2 * fr + 4, x0, y0, x1, yb, cx, cy, rr);
                fits = fits && fd[d].room >= need[d];
            }
            if (fits || fr == 8) break;
            fr = 8;
        }
        _ansAt(0, cx, cy);
        for (uint8_t d = 0; d < 4; d++) {
            if (!has[d]) continue;
            const Field& f = fd[d];
            const uint8_t value = (uint8_t)(d + 1);
            _ansAt(value, (int16_t)(f.x + f.w / 2), (int16_t)(f.y + f.h / 2));
            const bool right = resolved && ((v.rights >> d) & 1);
            const bool other = resolved && !right;
            const bool marked = !resolved && ((v.marks >> d) & 1);
            _frame->fillRoundRect(f.x, f.y, f.w, f.h, kRadius,
                                  right      ? _c.right
                                  : tappable ? _c.line
                                             : _c.panel);
            if (due) {
                _frame->drawRoundRect(f.x, f.y, f.w, f.h, kRadius, _c.accent);
                _frame->drawRoundRect(f.x + 1, f.y + 1, f.w - 2, f.h - 2, kRadius - 1, _c.accent);
            }
            if (marked) {
                _frame->drawRoundRect(f.x, f.y, f.w, f.h, kRadius, _c.rightHi);
                _frame->drawRoundRect(f.x + 1, f.y + 1, f.w - 2, f.h - 2, kRadius - 1, _c.rightHi);
            }
            snprintf(buf, sizeof(buf), "%u", cnt[d]);
            const uint16_t keyCol = right ? _c.text : other ? _c.grey : _keyCol[d];
            const uint16_t numCol = other ? _c.muted : _c.text;
            const uint16_t tick = right ? _c.text : _c.rightHi;
            const bool row = d == 0 || d == 2;
            const int16_t hx0 = row ? f.x : f.x + (f.w - f.hw) / 2,
                          hy = row ? f.y + f.h / 2 : f.y + 15;
            // A tappable field starts with its Auswahlkreis.
            const int16_t hx = tappable ? hx0 + 24 : hx0;
            _tri(hx + 16, hy, d, 12, keyCol);
            const int16_t nw = _textL(kFontHead, hx + 30, hy + 8, buf, numCol);
            if (tappable) {
                // A round choice mark: empty, or filled with the tick.
                const int16_t rx = hx0 + 15;
                if (marked || right) {
                    _disc(rx, hy, 9, right ? _c.text : _c.rightHi);
                    _rightMark(rx, hy, 11, _c.ink);
                } else {
                    _ring(rx, hy, 9, 7, due ? _c.accent : _c.text2);
                }
            } else if (marked || right) {
                _check(hx + 30 + nw + 16, hy, 12, tick);
            }
            // The figures in their answer's colour, from the ring outwards;
            // after the resolution the right ones green, the others faded.
            // In Stimmen verteilen a figure per vote.
            bool full = false;
            for (uint16_t i = 0, k = 0; i < v.players() && k < f.room && !full; i++) {
                const HubDev& dv = v.dev[i];
                for (uint8_t t = need[d] ? _figuresAt(v, dv, value) : 0; t && k < f.room; t--) {
                    const int16_t col = (int16_t)(k % f.cols), line = (int16_t)(k / f.cols);
                    int16_t sx, sy;
                    if (row) {
                        sx = f.x + f.hw + f.p / 2 + col * f.p;
                        sy = d == 0 ? f.y + f.h - kFieldPad - f.p / 2 - line * f.p
                                    : f.y + kFieldPad + f.p / 2 + line * f.p;
                    } else {
                        sx = f.x + (f.w - f.cols * f.p) / 2 + f.p / 2 + col * f.p;
                        sy = f.y + 26 + f.p / 2 + line * f.p;
                    }
                    if (k + 1 == f.room && need[d] > f.room) {
                        snprintf(buf, sizeof(buf), "+%u", need[d] - k);
                        _textC(kFontLabel, sx, sy + AaText::capHeight(kFontLabel) / 2, buf,
                               right ? _c.text : _c.muted);
                        full = true;
                        break;
                    }
                    _playerDisc(sx, sy, fr, dv, other, fr > 8 ? kFontLabel : kFontSmall,
                                right   ? _c.rightHi
                                : other ? _c.grey
                                        : _keyCol[d]);
                    k++;
                }
            }
        }
        // The middle: x of y inside the ring. Where Mitte is an answer too,
        // its count stands below instead of the word.
        const bool mitte = (v.keyMask & (1u << (uint8_t)game::Key::Enter)) != 0;
        const uint16_t right = resolved ? v.rightCount() : 0;
        _disc(cx, cy, rr + 2, _c.bg);
        _roundRing(v, cx, cy, rr, closed, resolved, right);
        const int16_t wy = _ringCount(v, cx, cy, rr, resolved ? right : v.answered,
                                      mitte           ? ""
                                      : resolved      ? "richtig"
                                      : closed        ? "zu"
                                      : v.countdownMs ? "noch Zeit"
                                                      : "dabei",
                                      resolved ? _c.rightHi : _c.muted);
        if (mitte) {
            const bool on = ((resolved ? v.rights : v.marks) >> 4) & 1;
            snprintf(buf, sizeof(buf), "%u", _count(v, 5));
            const int16_t tw = _w(kFontSmall, buf), mx = cx - (tw + 14) / 2 + 5;
            _mitte(mx, wy - 5, 10, on ? _c.rightHi : _c.muted);
            _textL(kFontSmall, mx + 9, wy, buf, on ? _c.rightHi : _c.text2);
        }
        // A tap towards an answer marks it (open) or resolves with it
        // (closed); an Abstimmung has no right answer.
        if (tappable) {
            const bool sides = has[1] || has[3];
            for (uint8_t d = 0; d < 4; d++) {
                if (!has[d]) continue;
                int16_t hx = x0, hy = y0, hw = x1 - x0, hh = 0;
                if (d == 0) hh = (sides ? cy - rr / 2 : cy) - y0;
                if (d == 2) hy = sides ? cy + rr / 2 : cy, hh = yb - hy;
                if (d == 1 || d == 3) {
                    hx = d == 1 ? cx + rr : x0, hy = cy - rr, hw = cx - rr - x0, hh = 2 * rr;
                }
                if (Hit* h = _hit(hx, hy, hw, hh, Act::Cmd))
                    h->cmd = _cmd(HubCmd::Kind::Correct, (uint8_t)(d + 1));
            }
            if (mitte)
                if (Hit* h = _hit(cx - rr, cy - rr, 2 * rr, 2 * rr, Act::Cmd))
                    h->cmd = _cmd(HubCmd::Kind::Correct, 5);
        }
        _colLeft();
        if (!closed)
            _closeRound(v, by);
        else
            _afterRound(v, by);
        _dropList(v);
    }

    // An Abstimmung once closed (owner, 2026-12-17): x of y in a smaller
    // ring, below it one bar per answer in the order of the cross. A bar is
    // as long as its count against the most chosen answer's, in the key's
    // colour (the most chosen full, the others fainter), with its count and
    // its share of all answers at the right; the figures that chose it line
    // up in it, "+x" where it ends.
    void _voteBars(const HubView& v, const bool has[4], int16_t y0, int16_t y1) {
        char buf[16];
        uint8_t val[5], n = 0;
        for (uint8_t d = 0; d < 4; d++)
            if (has[d]) val[n++] = (uint8_t)(d + 1);
        if (v.keyMask & (1u << (uint8_t)game::Key::Enter)) val[n++] = 5;
        if (!n) return;
        uint16_t cnt[5] = {}, most = 0;
        for (uint8_t i = 0; i < n; i++) {
            cnt[i] = _count(v, val[i]);
            if (cnt[i] > most) most = cnt[i];
        }
        uint8_t pct[5];
        shares(cnt, n, pct);
        // The ring and the bars as one block, centred in the room; in
        // Querformat's right column the ring left of the bars.
        const bool side = _cols;
        const int16_t rr = side ? 26 : 46, gap = 6, ringH = side ? 0 : 2 * rr + 14, room = y1 - y0;
        int16_t rh = (int16_t)((room - ringH - (n - 1) * gap) / n);
        if (rh > 40) rh = 40;
        const int16_t top = y0 + (room - ringH - n * rh - (n - 1) * gap) / 2;
        const int16_t cx = side ? kPad + rr : W / 2, cy = side ? y0 + room / 2 : top + rr;
        _roundRing(v, cx, cy, rr, true, false, 0);
        _ringCount(v, cx, cy, rr, v.answered, "zu", _c.muted);
        const int16_t fr = rh >= 32 ? 10 : 8, p = 2 * fr + 4;
        const int16_t lx = side ? (int16_t)(kPad + 2 * rr + 8) : kPad, tail = side ? 70 : 78;
        const int16_t bx = lx + 24, bw = W - kPad - tail - bx;
        int16_t y = top + ringH;
        for (uint8_t i = 0; i < n; i++, y += rh + gap) {
            const uint8_t value = val[i];
            const bool lead = cnt[i] && cnt[i] == most;
            const int16_t mid = y + rh / 2;
            const int16_t len =
                _answerBar(value, cnt[i], pct[i], most, lead, lx, y, W - kPad - lx, rh, tail);
            // In Stimmen verteilen a figure per vote.
            uint16_t need = 0;
            if (!v.anonymous)
                for (uint8_t k = 0; k < v.players(); k++) need += _figuresAt(v, v.dev[k], value);
            const uint16_t slots = len > 4 + p ? (uint16_t)((len - 4) / p) : 0;
            bool full = false;
            for (uint16_t k = 0, j = 0; j < v.players() && k < slots && need && !full; j++) {
                const HubDev& d = v.dev[j];
                for (uint8_t t = _figuresAt(v, d, value); t && k < slots; t--) {
                    const int16_t sx = bx + 2 + p / 2 + k * p;
                    if (k + 1 == slots && need > slots) {
                        snprintf(buf, sizeof(buf), "+%u", need - k);
                        _textC(kFontLabel, sx, mid + AaText::capHeight(kFontLabel) / 2, buf,
                               lead ? _c.ink : _c.text);
                        full = true;
                        break;
                    }
                    _playerDisc(sx, mid, fr, d, false, fr > 8 ? kFontLabel : kFontSmall, 0);
                    k++;
                }
            }
        }
    }
    // One answer as a bar from x, w wide: its key, the bar against the most
    // chosen one's (lead: in the key's full colour), the count and the share
    // in the last `tail` px. Also a past round's (HubEndSheet.h). Returns the
    // bar's length.
    int16_t _answerBar(uint8_t value, uint16_t count, uint8_t pct, uint16_t most, bool lead,
                       int16_t x, int16_t y, int16_t w, int16_t h, int16_t tail) {
        const uint16_t key = value <= 4 ? _keyCol[value - 1] : _c.text;
        const int16_t bx = (int16_t)(x + 24), bw = (int16_t)(w - 24 - tail), mid = y + h / 2;
        if (value <= 4)
            _tri(x + 9, mid, value - 1, 12, key);
        else
            _mitte(x + 9, mid, 14, key);
        _frame->fillRoundRect(bx, y, bw, h, kRadius, _c.panel);
        int16_t len = most ? (int16_t)((int32_t)bw * count / most) : 0;
        if (count && len < h) len = h;
        if (len)
            _frame->fillRoundRect(bx, y, len, h, kRadius,
                                  lead ? key : AaText::blend(_c.panel, key, 7));
        char buf[8];
        snprintf(buf, sizeof(buf), "%u", count);
        _textL(kFontHead, bx + bw + 8, mid + 8, buf, lead ? _c.text : _c.text2);
        snprintf(buf, sizeof(buf), "%u %%", pct);
        _textR(kFontSmall, x + w, mid + 6, buf, _c.muted);
        return len;
    }

    // ── Live ─────────────────────────────────────────────────────────────────
    void _drawLive(const HubView& v) {
        if (!v.session && !v.quizOn) return _drawReady(v);
        if (v.pick && v.phase == game::Phase::Open) return _drawPick(v);
        _keepLast(v);
        bool round = v.type != game::RoundType::Idle && v.type != game::RoundType::Move;
        if (round && (v.phase != game::Phase::Closed || v.opened)) {
            // The quiz's question; the hub's own rounds also in the quiz
            // (owner, 2026-12-15: mixed).
            if (v.practice) return _drawPractice(v);
            if (v.meetAsking && v.roundQ) return _drawMeetRound(v);
            if (v.quizAsking && v.quizQ) return _drawQuiz(v);
            if ((v.type == game::RoundType::Choice || v.type == game::RoundType::Votes) &&
                !v.raise && v.phase != game::Phase::Announced)
                return _choiceRound(v);
            return _drawRound(v);
        }
        if (v.console) return _laptopPage(v);
        // Between two questions of the quiz the next one, unless the flow
        // has a round of the hub's own first.
        // On a Tutor-Hub Ablauf shows it.
        if (v.quizOn && !v.quizOnce && (!v.planCount || v.plan[0] == kHubPlanRandom) &&
            v.role != game::kHubRoleTutor)
            return _drawQuiz(v);
        _waitPage(v);
    }

    // A step's name and its variant in one line, the variant smaller.
    void _stepLine(int16_t x, int16_t base, int16_t w, const char* name, const char* var,
                   uint16_t ink) {
        char a[32], b[32];
        strlcpy(a, name, sizeof(a));
        _fitText(kFontBodyBold, a, w);
        const int16_t nw = _textL(kFontBodyBold, x, base, a, ink);
        if (!var || !var[0] || nw + 20 >= w) return;
        strlcpy(b, var, sizeof(b));
        _fitText(kFontSmall, b, w - nw - 8);
        _textL(kFontSmall, x + nw + 8, base - 1, b, _c.text2);
    }

    // The allowed categories and their level under "+ Zufallsfrage"; the
    // pencil changes them.
    void _catBox(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        // A Tutor-Hub names them; the main hub changes them.
        const bool ok = v.quizState == 2, tutor = v.role == game::kHubRoleTutor;
        const bool down = ok && !tutor && _pressed(x, y, w, h);
        _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line : _c.panel);
        char buf[48];
        const char* name = "Alle Kategorien";
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) name = v.quizCats[i].name;
        strlcpy(buf, ok ? name : _noQuiz(v), sizeof(buf));
        _fitText(kFontLabel, buf, w - 10 - (tutor ? 8 : 36));
        _textL(kFontLabel, x + 8, y + h / 2 - 3, buf, ok ? _c.text : _c.muted);
        if (!ok) return;
        _textL(kFontSmall, x + 8, y + h - 8, quizLevelName(v.quizLevel), _c.accent);
        if (tutor) return;
        _rowButton(x + w - 4, y + h / 2, RowIcon::Pencil, down);
        _hit(x, y, w, h, Act::Sheet, (uint8_t)Sheet::Quiz);
    }

    // Regie with a laptop: its console leads the flow.
    void _regieConsole(const HubView& v) {
        char buf[112];
        _label(kPad, kBodyY + 24, "ABLAUF");
        snprintf(buf, sizeof(buf), "Den Ablauf führt die Konsole am Laptop, Modus %s.",
                 hubModeName(v.mode));
        int16_t y = _wrap(kFontBody, kPad, kBodyY + 52, W - 2 * kPad, 22, buf, _c.text2);
        if (_consoleSettings(v)) {
            _consoleLine(v, y);
            y += kRowStep;
        }
        if (!v.session) {
            _wrap(kFontSmall, kPad, y + 14, W - 2 * kPad, 18,
                  "Die Sitzung startet die Konsole. Danach gehen Weiter und Zurück auch hier.",
                  _c.muted);
            return;
        }
        const int16_t by = _tabY - 56;
        // Gespielte Runden above both, in Querformat between them.
        const int16_t rw = W > HubBoard::kWidth && _pastN(v) ? 158 : 0;
        if (rw)
            _roundsButton(v, kPad + 104, by, rw - 8, 48);
        else
            _roundsButton(v, kPad, by - 50, W - 2 * kPad, 44);
        _cmdButton(kPad, by, 96, 48, "Zurück", Btn::Secondary, _cmd(HubCmd::Kind::Back));
        _cmdButton(kPad + 104 + rw, by, W - 2 * kPad - 104 - rw, 48, "Weiter", Btn::Primary,
                   _cmd(HubCmd::Kind::Next));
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

    // "Presenter: Wal (7)" with the double circle, as a button to add one.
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
    // with "…" at the cut; tr: the letter spacing it is drawn with.
    void _fitText(const AaFont& f, char* s, int16_t w, int8_t tr = 0) {
        if (_w(f, s, tr) <= w) return;
        size_t l = strlen(s);
        while (l > 0) {
            do l--;
            while (l > 0 && ((uint8_t)s[l] & 0xC0) == 0x80);
            memcpy(s + l, "…", 4);
            if (_w(f, s, tr) <= w) return;
        }
    }

    // The first of two types the words fit in w with, else the smaller one.
    const AaFont& _typeFor(const char* s, int16_t w, const AaFont& big, const AaFont& small) {
        return _w(big, s) <= w ? big : small;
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
    }

    // The small button at the right end of a row (owner, 2026-12-08: an
    // icon instead of ÄNDERN): a pencil to change, a plus to add. The row's
    // hit covers it.
    enum class RowIcon : uint8_t { Pencil, Plus, Trash };
    void _rowButton(int16_t xr, int16_t cy, RowIcon icon, bool down) {
        const int16_t s = 30, x = xr - s, y = cy - s / 2;
        _frame->fillRoundRect(x, y, s, s, kRadius, down ? _c.line2 : _c.line);
        float cx = x + s / 2.0f, my = y + s / 2.0f;
        if (icon == RowIcon::Plus) {
            _stroke(cx - 7, my, cx + 7, my, 2.6f, _c.accent);
            _stroke(cx, my - 7, cx, my + 7, 2.6f, _c.accent);
            return;
        }
        if (icon == RowIcon::Trash) {
            // A bin: lid with its handle, the body narrowing down, two ribs.
            _stroke(cx - 8, my - 6, cx + 8, my - 6, 2.2f, _c.accent);
            _stroke(cx - 3, my - 9, cx + 3, my - 9, 2.2f, _c.accent);
            _stroke(cx - 6, my - 4, cx - 5, my + 8, 2.2f, _c.accent);
            _stroke(cx + 6, my - 4, cx + 5, my + 8, 2.2f, _c.accent);
            _stroke(cx - 5, my + 8, cx + 5, my + 8, 2.2f, _c.accent);
            _stroke(cx - 2, my - 2, cx - 2, my + 5, 1.6f, _c.accent);
            _stroke(cx + 2, my - 2, cx + 2, my + 5, 1.6f, _c.accent);
            return;
        }
        // A pencil from the lower left to the upper right, its tip down.
        _stroke(cx - 3, my + 3, cx + 6, my - 6, 4.2f, _c.accent);
        float tip[6] = {cx - 8, my + 8, cx - 6.2f, my + 2.2f, cx - 2.2f, my + 6.2f};
        _poly(tip, 3, _c.accent);
    }

    // The mark of the console's settings: three sliders in 20 x 16 px.
    void _sliders(int16_t x, int16_t y, uint16_t c) {
        static const int8_t knob[3] = {6, 14, 9};
        for (uint8_t i = 0; i < 3; i++) {
            int16_t ly = (int16_t)(y + 1 + i * 6);
            _fill(x, ly, 20, kLine, c);
            _disc(x + knob[i], ly + 1, 4, _c.bg);
            _ring(x + knob[i], ly + 1, 4, 2, c);
        }
    }

    // "KONSOLE" with the title of its settings; opens them.
    void _consoleLine(const HubView& v, int16_t y) {
        char buf[HubSettings::kTitle + 4];
        bool down = _pressed(kPad, y, W - 2 * kPad, kRowH);
        _panel(kPad, y, W - 2 * kPad, kRowH, down);
        _sliders(kPad + 10, y + 12, _c.text2);
        _label(kPad + 42, y + 17, "KONSOLE");
        strlcpy(buf, v.settings->title, sizeof(buf) - 3);
        _fitText(kFontBodyBold, buf, W - 2 * kPad - 42 - 48);
        _textL(kFontBodyBold, kPad + 42, y + 34, buf, _c.text);
        _rowButton(W - kPad - 5, y + kRowH / 2, RowIcon::Pencil, down);
        _hit(kPad, y, W - 2 * kPad, kRowH, Act::Sheet, (uint8_t)Sheet::Console);
    }

    // The group level the next session plays at (owner, 2026-12-07); picked
    // before a session.
    // w: its width from kPad (0 = the screen's).
    void _groupLine(const HubView& v, int16_t y, bool change, int16_t w = 0) {
        char buf[64];
        if (!w) w = (int16_t)(W - 2 * kPad);
        bool down = change && _pressed(kPad, y, w, 40);
        _panel(kPad, y, w, 40, down);
        _folder(kPad + 10, y + 12, v.group[0] ? _c.text2 : _c.grey);
        _label(kPad + 42, y + 17, "GRUPPE");
        _groupFit(kFontBodyBold, v.group, buf, sizeof(buf) - 3, (int16_t)(w - 42 - 48));
        _textL(kFontBodyBold, kPad + 42, y + 34, buf, v.group[0] ? _c.text : _c.muted);
        if (!change) return;
        _rowButton(kPad + w - 5, y + 20, RowIcon::Pencil, down);
        _hit(kPad, y, w, 40, Act::Sheet, (uint8_t)Sheet::Group);
    }

    // The group levels on the card, the top level first; tapping one picks
    // it. In the hub's own session only picking: the session's folder moves
    // to the group picked (owner, 2026-12-15).
    void _drawGroupPick(const HubView& v) {
        if (v.session && !v.leads && _groupSheetsGone(v)) return _drawPage(v);
        const bool edit = !v.session;
        char buf[64], up[48];
        _title("Gruppe", true);
        if (!v.groupCard) {
            _textL(kFontBody, kPad, kBodyY + 96, _noCard(v), _c.text);
            if (v.cardAtLaptop) {
                _textL(kFontSmall, kPad, kBodyY + 120, "Dort auswerfen, dann liest der Hub sie.",
                       _c.muted);
                return;
            }
            _textL(kFontSmall, kPad, kBodyY + 120, "Gruppen sind Ordner auf der SD-Karte,",
                   _c.muted);
            _textL(kFontSmall, kPad, kBodyY + 138, "zum Beispiel /gruppen/Schule/5A.", _c.muted);
            return;
        }
        _textL(kFontSmall, kPad, kBodyY + 60,
               edit ? "Antippen wählt, der Stift bearbeitet."
                    : "Antippen wählt. Die laufende Sitzung zieht mit.",
               _c.muted);
        const int16_t rowH = 36, step = 40, top = kBodyY + 70, pen = 52;
        uint8_t count = (uint8_t)(v.groupCount + 1);
        const uint8_t perPage = _groupPerPage(v);
        uint8_t pages = (uint8_t)((count + perPage - 1) / perPage);
        if ((int32_t)(_groupFollowUntil - _now) > 0) _groupPage = _groupPageOf(v);
        if (_groupPage >= pages) _groupPage = 0;
        for (uint8_t k = 0; k < perPage; k++) {
            uint8_t at = (uint8_t)(_groupPage * perPage + k);
            if (at >= count) break;
            int16_t y = top + k * step;
            bool cur = at == 0 ? v.groupAt < 0 : v.groupAt == at - 1;
            uint8_t depth = at == 0 ? 0 : (uint8_t)(v.groupDepth[at - 1] + 1);
            int16_t x = kPad + depth * 16;
            bool pdown = edit && _pressed(W - kPad - pen, y, pen, rowH);
            _panel(kPad, y, W - 2 * kPad, rowH, !pdown && _pressed(kPad, y, W - 2 * kPad, rowH));
            if (cur) _picked(kPad, y, W - 2 * kPad, rowH);
            _folder(x + 10, y + 10, cur ? _c.accent : _c.text2);
            int16_t tx = x + 40, room = W - kPad - (edit ? pen : 8) - tx;
            // A subgroup whose group is on an earlier page names it.
            int16_t parent = at == 0 ? -1 : _parentOf(v, at - 1);
            if (parent >= 0 && (parent + 1) / perPage != _groupPage) {
                _levelPath(v, parent, buf, sizeof(buf));
                _groupText(buf, up, sizeof(up) - 6);
                strlcat(up, " / ", sizeof(up));
                _fitText(kFontSmall, up, room / 2);
                int16_t uw = _textL(kFontSmall, tx, y + 24, up, _c.muted);
                tx += uw + 2;
                room -= uw + 2;
            }
            strlcpy(buf, at == 0 ? "Ohne Gruppe" : v.groups[at - 1], sizeof(buf) - 3);
            _fitText(kFontBodyBold, buf, room);
            _textL(kFontBodyBold, tx, y + 24, buf, _c.text);
            uint8_t idx = at == 0 ? 0xFF : (uint8_t)(at - 1);
            Hit* h = _hit(kPad, y, W - 2 * kPad - (edit ? pen : 0), rowH, Act::Cmd);
            if (h) h->cmd = _cmd(HubCmd::Kind::GroupPick, idx);
            if (!edit) continue;
            _rowButton(W - kPad - 4, y + rowH / 2, RowIcon::Pencil, pdown);
            _hit(W - kPad - pen, y, pen, rowH, Act::GroupEdit, idx);
        }
        int16_t by = _tabY - 52;
        if (edit && v.groupCount < HubView::kGroups)
            _button(kPad, by, W - 2 * kPad, 44, "Neue Gruppe", Btn::Secondary, Act::KbOpen,
                    (uint8_t)Kb::New);
        if (pages > 1) _pager(top + 4 * step, 36, _groupPage, pages, Act::GroupPage);
    }

    uint8_t _groupPerPage(const HubView& v) const { return v.groupCount + 1 > 5 ? 4 : 5; }
    // The page of the group list with the picked group.
    uint8_t _groupPageOf(const HubView& v) const {
        return (uint8_t)((v.groupAt + 1) / _groupPerPage(v));
    }

    // The level right above level i, -1 = the top level.
    static int16_t _parentOf(const HubView& v, int16_t i) {
        if (i < 0 || i >= v.groupCount || !v.groupDepth[i]) return -1;
        for (int16_t k = i - 1; k >= 0; k--)
            if (v.groupDepth[k] < v.groupDepth[i]) return k;
        return -1;
    }

    // Level i's path below /gruppen ("Schule/5A"), "" for the top level.
    static void _levelPath(const HubView& v, int16_t i, char* out, size_t len) {
        out[0] = 0;
        if (i < 0 || i >= v.groupCount) return;
        int16_t chain[HubGroups::kDepth];
        uint8_t n = 0;
        for (int16_t k = i; k >= 0 && n < HubGroups::kDepth; k = _parentOf(v, k)) chain[n++] = k;
        while (n--) {
            if (out[0]) strlcat(out, "/", len);
            strlcat(out, v.groups[chain[n]], len);
        }
    }

    // Groups change between sessions only: a session that starts (also from
    // the console) closes their sheets.
    bool _groupSheetsGone(const HubView& v) {
        if (!v.session) return false;
        _sheet = Sheet::None;
        _depth = 0;
        return true;
    }

    // A row that opens a choice: label above the value, a pencil or plus
    // at the right; without act a plain row.
    Hit* _choiceRow(int16_t y, const char* label, const char* value, uint16_t c, RowIcon icon,
                    bool act, Act a, uint8_t arg = 0) {
        char buf[64];
        bool down = act && _pressed(kPad, y, W - 2 * kPad, kRowH);
        _panel(kPad, y, W - 2 * kPad, kRowH, down);
        _label(kPad + 12, y + 17, label);
        strlcpy(buf, value, sizeof(buf) - 3);
        const int16_t vw = (int16_t)(W - 2 * kPad - 12 - (act ? 48 : 12));
        const AaFont& f = _typeFor(buf, vw, kFontBodyBold, kFontSmall);
        _fitText(f, buf, vw);
        _textL(f, kPad + 12, y + 34, buf, c);
        if (!act) return nullptr;
        _rowButton(W - kPad - 5, y + kRowH / 2, icon, down);
        return _hit(kPad, y, W - 2 * kPad, kRowH, a, arg);
    }

    // The level the edit sheet shows: the one whose sessions are listed,
    // -1 = the top level.
    int16_t _editLevel(const HubView& v) const {
        if (v.sessListed) return v.sessLevel;
        return _editAt == 0xFF ? -1 : (int16_t)_editAt;
    }
    bool _editWaiting(const HubView& v) const {
        int16_t want = _editAt == 0xFF ? -1 : (int16_t)_editAt;
        return (!v.sessListed || v.sessLevel != want) && (int32_t)(_editUntil - _now) > 0;
    }

    // The sheet opened from a group's pencil (owner, 2026-12-08: what the
    // hub makes, the hub changes): its name, its sessions, its subgroups,
    // deleting it. The pick stays as it is.
    void _drawGroupEdit(const HubView& v) {
        if (_groupSheetsGone(v)) return _drawPage(v);
        char buf[96], val[64];
        const int16_t at = _editLevel(v);
        const bool top = at < 0 || at >= v.groupCount;
        const bool waiting = _editWaiting(v);
        strlcpy(buf, waiting ? "Gruppe" : top ? "Ohne Gruppe" : v.groups[at], sizeof(buf) - 3);
        _fitText(kFontTitle, buf, W - 2 * kPad - 56);
        _title(buf, true);
        if (!v.groupCard) {
            _textL(kFontBody, kPad, kBodyY + 96, _noCard(v), _c.text);
            return;
        }
        if (waiting) {
            _textL(kFontBody, kPad, kBodyY + 96, "Einen Moment …", _c.muted);
            return;
        }
        if (top) {
            strlcpy(buf, "Alles, was ohne Gruppe gespielt wird.", sizeof(buf));
        } else {
            char path[HubGroups::kPathLen];
            _levelPath(v, at, path, sizeof(path));
            _groupText(path, val, sizeof(val));
            snprintf(buf, sizeof(buf), "Ordner: %s", val);
            _fitText(kFontSmall, buf, W - 2 * kPad);
        }
        _textL(kFontSmall, kPad, kSubY, buf, _c.muted);
        int16_t y = kTopY;
        if (!top) {
            _choiceRow(y, "NAME", v.groups[at], _c.text, RowIcon::Pencil, true, Act::KbOpen,
                       (uint8_t)Kb::Rename);
            y += kRowStep;
        }
        // Protokoll (#622): how many sessions, the newest one's day.
        if (!v.sessListed) {
            strlcpy(val, "werden gelesen …", sizeof(val));
        } else if (!v.sessTotal) {
            strlcpy(val, "keine Sitzung", sizeof(val));
        } else {
            char when[40], what[8];
            HubSessionText::label(v.sessName[0], when, sizeof(when), what, sizeof(what));
            // The day without the year and time: "15.12."
            if (char* comma = strchr(when, ',')) *comma = 0;
            if (strlen(when) == 10 && when[2] == '.' && when[5] == '.') when[6] = 0;
            if (v.sessTotal == 1)
                snprintf(val, sizeof(val), "1 Sitzung, zuletzt %s", when);
            else
                snprintf(val, sizeof(val), "%u Sitzungen, zuletzt %s", v.sessTotal, when);
        }
        _choiceRow(y, "PROTOKOLL", val, v.sessTotal ? _c.text : _c.muted, RowIcon::Pencil,
                   v.sessListed && v.sessTotal, Act::Sheet, (uint8_t)Sheet::Sessions);
        y += kRowStep;
        // Subgroups: the levels right inside, adding one.
        uint8_t depth = top ? 0 : (uint8_t)(v.groupDepth[at] + 1);
        uint8_t kids = 0;
        size_t len = 0;
        val[0] = 0;
        for (int16_t i = top ? 0 : at + 1; i < v.groupCount; i++) {
            if (!top && v.groupDepth[i] < depth) break;
            if (v.groupDepth[i] != depth) continue;
            kids++;
            if (len < sizeof(val) - 1)
                len += snprintf(val + len, sizeof(val) - len, "%s%s", kids > 1 ? ", " : "",
                                v.groups[i]);
        }
        if (!kids) strlcpy(val, "keine", sizeof(val));
        bool canAdd = depth < HubGroups::kDepth && v.groupCount < HubView::kGroups;
        _choiceRow(y, top ? "GRUPPEN" : "UNTERGRUPPEN", val, kids ? _c.text : _c.muted,
                   RowIcon::Plus, canAdd, Act::KbOpen, (uint8_t)Kb::New);
        y += kRowStep;
        if (top) return;
        // Questions from a computer in the group's own fragen folder.
        if (!v.sessListed)
            strlcpy(val, "…", sizeof(val));
        else if (v.groupOwn)
            snprintf(val, sizeof(val), v.groupOwn == 1 ? "1 Datei" : "%u Dateien", v.groupOwn);
        else
            strlcpy(val, "keine", sizeof(val));
        _choiceRow(y, "EIGENE FRAGEN", val, v.groupOwn ? _c.text : _c.muted, RowIcon::Pencil, false,
                   Act::Cmd);
        // Deleting: what the hub made; a computer deletes the rest.
        int16_t by = _tabY - 52;
        const char* why = nullptr;
        if (v.groupSubs)
            why = "Erst die Untergruppen löschen.";
        else if (v.groupOwn)
            why = "Mit eigenen Fragen nur am Laptop löschbar.";
        if (why || !v.sessListed) {
            if (why) _textL(kFontSmall, kPad, by - 8, why, _c.muted);
            _button(kPad, by, W - 2 * kPad, 44, "Gruppe löschen", Btn::Off, Act::Cmd);
        } else {
            _confirmButton(kPad, by, W - 2 * kPad, 44, "Gruppe löschen", Btn::Secondary,
                           _cmd(HubCmd::Kind::GroupDelete, (uint8_t)at));
        }
    }

    // Protokoll (#622): a group's sessions, newest first; the bin deletes one
    // after a confirmation, and its questions count as not played again.
    // Opened from Sitzung the group can change here; from a group's sheet
    // it stays that group. Below: how to get to the file.
    void _drawSessions(const HubView& v) {
        if (_groupSheetsGone(v)) return _drawPage(v);
        char buf[96], when[40], what[96], path[HubGroups::kPathLen];
        _title("Protokoll", true);
        const bool fromGroup = _depth && _stack[_depth - 1] == Sheet::GroupEdit;
        // In Querformat the way to the file beside the group, and the
        // sessions in two columns.
        const bool side = W > HubBoard::kWidth;
        const int16_t helpW = side ? 250 : (int16_t)(W - 2 * kPad),
                      gw = side ? (int16_t)(W - 2 * kPad - 8 - helpW) : (int16_t)(W - 2 * kPad);
        // The group, changeable unless a group's sheet opened the list.
        int16_t y = kBodyY + 54;
        {
            const bool change = !fromGroup && v.groupCard;
            const bool down = change && _pressed(kPad, y, gw, kRowH);
            _levelPath(v, v.sessListed ? v.sessLevel : v.groupAt, path, sizeof(path));
            _panel(kPad, y, gw, kRowH, down);
            _folder(kPad + 10, y + 12, path[0] ? _c.text2 : _c.grey);
            _label(kPad + 42, y + 17, "GRUPPE");
            _groupFit(kFontBodyBold, path, buf, sizeof(buf) - 3, (int16_t)(gw - 42 - 48));
            _textL(kFontBodyBold, kPad + 42, y + 34, buf, _c.text);
            if (change) {
                _rowButton(kPad + gw - 5, y + kRowH / 2, RowIcon::Pencil, down);
                _hit(kPad, y, gw, kRowH, Act::Sheet, (uint8_t)Sheet::Group);
            }
        }
        // How to get to the file, at the foot of every state.
        const int16_t helpX = side ? (int16_t)(kPad + gw + 8) : kPad,
                      helpY = side ? y : (int16_t)(_tabY - kRowH - 6);
        {
            static const char* const kHelp = "So kommst du an die Auswertung";
            const bool down = _pressed(helpX, helpY, helpW, kRowH);
            _panel(helpX, helpY, helpW, kRowH, down);
            const AaFont& hf = _w(kFontBodyBold, kHelp) <= helpW - 24 ? kFontBodyBold : kFontSmall;
            _textL(hf, helpX + 12, helpY + 26, kHelp, _c.text);
            _tri(helpX + helpW - 11, helpY + kRowH / 2, 1, 7, _c.muted);
            _hit(helpX, helpY, helpW, kRowH, Act::Sheet, (uint8_t)Sheet::LogHelp);
        }
        const int16_t textY = y + kRowH + 30;
        if (!v.groupCard) {
            _textL(kFontBody, kPad, textY, _noCard(v), _c.text);
            return;
        }
        if (!v.sessListed) {
            _textL(kFontBody, kPad, textY, "Werden gelesen …", _c.muted);
            return;
        }
        if (!v.sessCount) {
            _textL(kFontBody, kPad, textY, "Noch keine Sitzung in dieser Gruppe.", _c.text2);
            _wrap(kFontSmall, kPad, textY + 24, W - 2 * kPad, 18,
                  "Der Hub schreibt jede Sitzung von selbst mit, sobald sie läuft.", _c.muted);
            return;
        }
        const int16_t top = y + kRowH + 26, rowH = 46, step = 50;
        const uint8_t down = 2, perPage = side ? 4 : 3;
        const int16_t rw = side ? (int16_t)((W - 2 * kPad - 8) / 2) : (int16_t)(W - 2 * kPad);
        uint8_t pages = (uint8_t)((v.sessCount + perPage - 1) / perPage);
        if (_sessPage >= pages) _sessPage = pages - 1;
        // The hint; on the last page the older ones the hub does not list.
        if (v.sessTotal > v.sessCount && _sessPage + 1 == pages)
            snprintf(buf, sizeof(buf), "Dazu %u ältere, nur am Laptop.", v.sessTotal - v.sessCount);
        else
            strlcpy(buf, "Antippen zeigt Runden und Ergebnisse.", sizeof(buf));
        _textL(kFontSmall, kPad, top - 8, buf, _c.muted);
        for (uint8_t k = 0; k < perPage; k++) {
            uint8_t i = (uint8_t)(_sessPage * perPage + k);
            if (i >= v.sessCount) break;
            const int16_t rx = side ? (int16_t)(kPad + k / down * (rw + 8)) : kPad,
                          ry = (int16_t)(top + (side ? k % down : k) * step);
            const int16_t bx = rx + rw - 48;
            bool pressed = _pressed(bx, ry, 48, rowH);
            _panel(rx, ry, rw, rowH, _pressed(rx, ry, bx - rx, rowH));
            HubSessionText::label(v.sessName[i], when, sizeof(when), what, sizeof(what));
            // The catalog questions it played: free again once deleted. A
            // column has no room beside what the session holds; the question
            // before deleting says it too.
            int16_t qw = 0;
            if (v.sessPlayed[i] && !side) {
                snprintf(buf, sizeof(buf), v.sessPlayed[i] == 1 ? "1 Quizfrage" : "%u Quizfragen",
                         v.sessPlayed[i]);
                qw = _w(kFontSmall, buf) + 8;
                _textR(kFontSmall, bx, ry + 20, buf, _c.text2);
            }
            strlcpy(buf, when, sizeof(buf) - 3);
            // Released (owner, 2026-12-12): a check beside the free line's
            // text, amber when the log has rows the released table lacks.
            const uint8_t rel = v.sessReleased[i];
            _fitText(kFontBodyBold, buf, bx - rx - 12 - (side ? (rel ? 22 : 0) : qw));
            _textL(kFontBodyBold, rx + 12, ry + 20, buf, _c.text);
            if (rel) _check(bx - 9, ry + (side ? 14 : 32), 14, rel == 1 ? _c.rightHi : _c.accent);
            _fitText(kFontSmall, what, bx - rx - 12 - (!side && rel ? 22 : 0));
            _textL(kFontSmall, rx + 12, ry + 38, what, _c.muted);
            // Only the bin deletes (#622): the row opens its rounds (#589).
            _hit(rx, ry, bx - rx, rowH, Act::SessOpen, i);
            _rowButton(rx + rw - 5, ry + rowH / 2, RowIcon::Trash, pressed);
            Hit* h = _hit(bx, ry, 48, rowH, Act::Confirm);
            if (h) h->cmd = _cmd(HubCmd::Kind::SessionDelete, v.sessSerial, i);
        }
        if (pages > 1)
            _pager((int16_t)(top + (side ? down : perPage) * step), 36, _sessPage, pages,
                   Act::SessPage);
    }

    // Protokoll > Auswertung (owner, 2026-12-16, #622): how the hub writes
    // the log and where a computer finds it for the listed group.
    void _drawLogHelp(const HubView& v) {
        char path[HubGroups::kPathLen], buf[HubGroups::kPathLen + 24];
        _title("Auswertung", true);
        // In Querformat the key beside the title, so all of it fits.
        if (W <= HubBoard::kWidth)
            _laptopCard(v, _tabY - kRowH - 6);
        else if (v.cardOffer && !v.session)
            _laptopButton(v, W - kPad - 48 - 160, kBodyY + 6, 150, 40);
        int16_t y = kBodyY + (W > HubBoard::kWidth ? 66 : 72);
        _label(kPad, y, "SO ENTSTEHT DAS PROTOKOLL");
        y = _wrap(kFontSmall, kPad, y + 22, W - 2 * kPad, 18,
                  "Der Hub schreibt jede Sitzung von selbst mit, auch ohne Laptop: je Runde eine "
                  "Zeile mit Summen und Ergebnis. Wer was gewählt hat, steht nicht darin. Die "
                  "Sitzung kommt zur Gruppe, die beim Start gewählt ist.",
                  _c.text2);
        y += 14;
        _label(kPad, y, "SO KOMMST DU AN DIE AUSWERTUNG");
        if (!v.cardLogs) {
            // A card with two parts (CardLayout.h): the logs stay on the hub.
            y = _wrap(kFontSmall, kPad, y + 22, W - 2 * kPad, 18,
                      "Tippe die Sitzung im Protokoll an, dann „Mitnehmen“. Die Tabelle "
                      "protokoll.csv, die Excel und Numbers öffnen, liegt dann im Laufwerk hier. "
                      "Alles andere bleibt auf dem Hub.",
                      _c.text2);
            _textL(kFontBodyBold, kPad, y + 8, "ergebnisse", _c.text);
            return;
        }
#if defined(FEATURE_USB_DRIVE) && FEATURE_USB_DRIVE
        const char* how =
            "Jede Sitzung ist ein Ordner mit der Datei protokoll.csv, die Excel und Numbers "
            "öffnen. Laptop per USB anstecken und „An Laptop“ tippen. Im Laufwerk liegen die "
            "Ordner hier:";
#else
        const char* how =
            "Jede Sitzung ist ein Ordner mit der Datei protokoll.csv, die Excel und Numbers "
            "öffnen. Die SD-Karte in einen Kartenleser am Laptop stecken. Dort liegen die Ordner "
            "hier:";
#endif
        y = _wrap(kFontSmall, kPad, y + 22, W - 2 * kPad, 18, how, _c.text2);
        // The listed level's folder; the picked one before the list came.
        _levelPath(v, v.sessListed ? v.sessLevel : v.groupAt, path, sizeof(path));
        if (path[0])
            snprintf(buf, sizeof(buf), "gruppen/%s/sitzungen", path);
        else
            strlcpy(buf, "sitzungen", sizeof(buf));
        const AaFont& f = _w(kFontBodyBold, buf) <= W - 2 * kPad ? kFontBodyBold : kFontSmall;
        _fitText(f, buf, W - 2 * kPad);
        _textL(f, kPad, y + 8, buf, _c.text);
    }

    // ── Gespielte Runden (#589, docs/glossary.md "Corrections") ──────────────
    // The rounds that are over, of the session or of a saved one, and one of
    // them: Korrigieren for its right answers, the Urteil on each player of a
    // Schnellrunde, Streichen. From Ablauf and from Protokoll.
    const PastRound* _fixList(const HubView& v, uint8_t& n) const {
        if (!_fixSaved) {
            n = !_fixKept ? _pastN(v) : v.end ? v.pastKept : 0;
            return v.past;
        }
        n = v.savedAt == _fixSess ? v.savedCount : 0;
        return v.saved;
    }
    // The round Sheet::Round shows, nullptr = gone.
    const PastRound* _fixPast(const HubView& v) const {
        uint8_t n;
        const PastRound* r = _fixList(v, n);
        for (uint8_t i = 0; i < n; i++)
            if (_fixSaved ? i == _fixRound : r[i].round == _fixRound) return &r[i];
        return nullptr;
    }

    // "Gespielte Runden" where another hub or the laptop leads the Ablauf.
    void _roundsButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        if (_pastN(v))
            _button(x, y, w, h, "Gespielte Runden", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Rounds);
    }

    // Player n of a past round: the name, in an anonymous one the number.
    void _pastWho(const HubView& v, const PastRound& p, uint16_t n, char* out, size_t len) const {
        // After the end the numbers are free again: the names as they were.
        const EndPlayer* e = _fixKept && !p.anonymous ? _endPlayer(v, n) : nullptr;
        const HubDev* d = _fixKept || p.anonymous ? nullptr : v.byNumber(n);
        if (e)
            _endName(*e, out, len);
        else if (d)
            _shortName(*d, out, len);
        else
            snprintf(out, len, "Nr. %u", n);
    }

    // How a past round went, with rights as its right answers.
    void _pastOutcome(const HubView& v, const PastRound& p, uint8_t rights, char* out,
                      size_t len) const {
        if (_fixSaved && p.type == game::RoundType::Race) {
            strlcpy(out, p.text, len);
            return;
        }
        if (!p.race()) return pastResult(p, rights, out, len);
        char who[28];
        if (const uint16_t n = pastWinner(p)) {
            _pastWho(v, p, n, who, sizeof(who));
            snprintf(out, len, "%s richtig", who);
        } else {
            strlcpy(out,
                    !p.orderCount   ? "Niemand hat gedrückt"
                    : pastNobody(p) ? "Niemand richtig"
                                    : "Ohne Urteil",
                    len);
        }
    }

    static const char* _pastTag(const PastRound& p) {
        return p.struck ? "gestrichen" : p.fixed ? "korrigiert" : "";
    }

    void _drawPastList(const HubView& v) {
        if (_fixSaved && _groupSheetsGone(v)) return _drawPage(v);
        char buf[140], when[40], what[96];
        uint8_t n;
        const PastRound* r = _fixList(v, n);
        _title("Gespielte Runden", true);
        const bool side = W > HubBoard::kWidth;
        // A saved one keeps the last row for its release.
        const uint8_t rows = (uint8_t)((side ? 4 : 6) - (_fixSaved ? 1 : 0)),
                      perPage = (uint8_t)(side ? 2 * rows : rows);
        const int16_t top = kBodyY + 68, rowH = side ? 42 : 46, step = side ? 46 : 50;
        const int16_t rw = side ? (int16_t)((W - 2 * kPad - 8) / 2) : (int16_t)(W - 2 * kPad);
        if (!n) {
            const bool reading = _fixSaved && v.savedAt != _fixSess;
            _wrap(kFontBody, kPad, top + 14, W - 2 * kPad, 22,
                  !reading ? (_fixSaved ? "In dieser Sitzung steht keine Runde."
                                        : "Noch keine Runde gespielt.")
                  : (int32_t)(_fixUntil - _now) > 0
                      ? "Wird gelesen …"
                      : "Das Protokoll dieser Sitzung lässt sich nicht lesen.",
                  _c.text2);
            return;
        }
        const uint8_t pages = (uint8_t)((n + perPage - 1) / perPage);
        if (_roundsPage >= pages) _roundsPage = pages - 1;
        if (!_fixSaved) {
            strlcpy(buf, "Antippen zeigt das Ergebnis.", sizeof(buf));
        } else if (v.savedMore && _roundsPage + 1 == pages) {
            strlcpy(buf, "Die ersten Runden stehen nur am Laptop.", sizeof(buf));
        } else {
            HubSessionText::label(v.sessName[_fixSess], when, sizeof(when), what, sizeof(what));
            snprintf(buf, sizeof(buf), what[0] ? "%s, %s" : "%s", when, what);
            if (_w(kFontSmall, buf) > W - 2 * kPad) strlcpy(buf, when, sizeof(buf));
        }
        _fitText(kFontSmall, buf, W - 2 * kPad);
        _textL(kFontSmall, kPad, kBodyY + 56, buf, _c.muted);
        // The last round first.
        for (uint8_t k = 0; k < perPage && _roundsPage * perPage + k < n; k++) {
            const uint8_t i = (uint8_t)(n - 1 - _roundsPage * perPage - k);
            const PastRound& p = r[i];
            const int16_t x = (int16_t)(kPad + k / rows * (rw + 8)),
                          y = (int16_t)(top + k % rows * step);
            const bool down = _pressed(x, y, rw, rowH);
            _panel(x, y, rw, rowH, down);
            const uint16_t ink = p.struck ? _c.muted : _c.text;
            const uint8_t glyph = pastStep(p);
            if (glyph != PastRound::kNoStep)
                _kindGlyph(glyph, x + 24, y + rowH / 2, p.struck ? _c.grey : _c.text2,
                           down ? _c.line : _c.panel);
            // Querformat's columns have no room for the arrow.
            if (!side) _tri(x + rw - 11, y + rowH / 2, 1, 7, _c.muted);
            const int16_t tx = x + (side ? 44 : 48), xr = x + rw - (side ? 8 : 24);
            const char* tag = _pastTag(p);
            _textR(kFontSmall, xr, y + rowH - 8, tag, p.struck ? _c.text : _c.text2);
            // The question names the round best, else its kind.
            const bool asked = p.text[0] && p.type == game::RoundType::Choice;
            if (asked)
                snprintf(what, sizeof(what), "%s", p.text);
            else
                pastKind(p, what, sizeof(what) - 3);
            snprintf(buf, sizeof(buf) - 3, "%u  %s", p.no, what);
            _fitText(kFontBodyBold, buf, xr - tx);
            _textL(kFontBodyBold, tx, y + 19, buf, ink);
            _pastOutcome(v, p, p.rights, buf, sizeof(buf) - 3);
            _fitText(kFontSmall, buf, xr - tx - (tag[0] ? _w(kFontSmall, tag) + 6 : 0));
            _textL(kFontSmall, tx, y + rowH - 8, buf, _c.muted);
            _hit(x, y, rw, rowH, Act::PastOpen, i);
        }
        if (_fixSaved) _takeRow(v, kPad, (int16_t)(top + rows * step), W - 2 * kPad, rowH);
        if (pages > 1) _pager(_tabY - 40, 36, _roundsPage, pages, Act::RoundsPage);
    }

    // Mitnehmen for the saved session on show (owner, 2026-12-21), which
    // releases its result; Freigabe zurücknehmen beside it once released.
    void _takeRow(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        const bool rel = v.sessReleased[_fixSess] != 0;
        const int16_t half = (int16_t)((w - 8) / 2);
        if (rel)
            _confirmButton(x, y, half, h, "Freigabe zurücknehmen", Btn::Secondary,
                           _cmd(HubCmd::Kind::SessionRelease, v.sessSerial,
                                (uint16_t)(_fixSess | kHubTakeBack)));
        _button(rel ? (int16_t)(x + half + 8) : x, y, rel ? half : w, h, "Mitnehmen",
                Btn::Secondary, Act::TakeOpen, _fixSess);
    }

    // A cell of the round's sheet: an answer with its Auswahlkreis, key and
    // count.
    void _fixAnswer(const PastRound& p, uint8_t value, int16_t x, int16_t y, int16_t w, int16_t h,
                    bool on) {
        const int16_t cy = y + h / 2;
        const bool marked = (_fixMask >> (value - 1)) & 1;
        _panel(x, y, w, h, on && _pressed(x, y, w, h));
        if (on && marked) {
            _disc(x + 20, cy, 9, _c.rightHi);
            _rightMark(x + 20, cy, 11, _c.ink);
        } else if (on) {
            _ring(x + 20, cy, 9, 7, _c.text2);
        }
        if (marked) _frameRect(x, y, w, h, _c.rightHi);
        const int16_t kx = on ? x + 52 : x + 24;
        if (value <= 4)
            _tri(kx, cy, value - 1, 13, _keyCol[value - 1]);
        else
            _disc(kx, cy, 7, _keyCol[4]);
        char buf[8];
        snprintf(buf, sizeof(buf), "%u", p.counts[value]);
        _textR(kFontHead, x + w - 14, cy + 8, buf, _c.text);
        if (on) _hit(x, y, w, h, Act::FixMark, value);
    }
    // One of a Schnellrunde's arrivals with its Urteil.
    void _fixArrival(const HubView& v, const PastRound& p, uint8_t i, int16_t x, int16_t y,
                     int16_t w, int16_t h, bool on) {
        const int16_t cy = y + h / 2;
        char who[36];
        _panel(x, y, w, h, on && _pressed(x, y, w, h));
        if (on && _fixWho == p.order[i]) _frameRect(x, y, w, h, _c.text);
        const EndPlayer* e = _fixKept && !p.anonymous ? _endPlayer(v, p.order[i]) : nullptr;
        const HubDev* d = _fixKept || p.anonymous ? nullptr : v.byNumber(p.order[i]);
        if (e)
            _endFigure(*e, x + 20, cy, 15);
        else if (d)
            _figureDisc(x + 20, cy, 15, _figureNo(*d), d->n, false, kFontLabel);
        else
            _figureDisc(x + 20, cy, 15, 0, p.order[i], false, kFontLabel);
        _pastWho(v, p, p.order[i], who, sizeof(who) - 3);
        const int16_t tw = (int16_t)(w - 42 - (p.verdict[i] ? 28 : 6));
        const AaFont& f = _w(kFontBody, who) <= tw ? kFontBody : kFontSmall;
        _fitText(f, who, tw);
        _textL(f, x + 42, cy + 6, who, _c.text);
        _verdictMark(x + w - 16, cy, (Verdict)p.verdict[i]);
        if (on) _hit(x, y, w, h, Act::FixWho, i);
    }
    // An Urteil as a small mark: a green tick, a red cross; open none.
    void _verdictMark(int16_t cx, int16_t cy, Verdict verdict) {
        if (verdict == Verdict::Open) return;
        const bool right = verdict == Verdict::Right;
        _disc(cx, cy, 8, right ? _c.rightHi : _c.wrong);
        if (right) return _rightMark(cx, cy, 10, _c.ink);
        _stroke(cx - 3, cy - 3, cx + 3, cy + 3, 2.2f, _c.text);
        _stroke(cx - 3, cy + 3, cx + 3, cy - 3, 2.2f, _c.text);
    }

    // A Skala's answers as bars over their values, the count on each.
    void _fixBars(const PastRound& p, int16_t x, int16_t y, int16_t w, int16_t h) {
        const uint8_t top = p.max < HubView::kMaxValue ? p.max : HubView::kMaxValue;
        if (top < p.min) return;
        const uint8_t n = (uint8_t)(top - p.min + 1);
        uint16_t most = 1;
        for (uint8_t i = 0; i < n; i++)
            if (p.counts[p.min + i] > most) most = p.counts[p.min + i];
        const int16_t bh = (int16_t)(h - 40), base = (int16_t)(y + 20 + bh);
        _hline(x, base, w, _c.line2);
        char buf[8];
        for (uint8_t i = 0; i < n; i++) {
            const uint16_t c = p.counts[p.min + i];
            const int16_t x0 = (int16_t)(x + (int32_t)w * i / n),
                          x1 = (int16_t)(x + (int32_t)w * (i + 1) / n), cx = (x0 + x1) / 2;
            const int16_t len = (int16_t)((int32_t)bh * c / most);
            const game::Rgb rgb = game::scaleDefaultRgb(!p.min, n, i);
            if (len)
                _fill(x0 + 2, base - len, x1 - x0 - 4, len,
                      p.struck ? _c.grey : rgb565(rgb.r, rgb.g, rgb.b));
            snprintf(buf, sizeof(buf), "%u", c);
            if (c) _textC(kFontSmall, cx, base - len - 5, buf, _c.text);
            // More than eleven values: only the ends are named.
            snprintf(buf, sizeof(buf), "%u", p.min + i);
            if (n <= 11 || !i || i + 1 == n) _textC(kFontSmall, cx, base + 17, buf, _c.muted);
        }
    }

    void _drawPastRound(const HubView& v) {
        if (_fixSaved && _groupSheetsGone(v)) return _drawPage(v);
        char buf[112], who[28];
        const PastRound* at = _fixPast(v);
        if (!at) {
            _title("Runde", true);
            _wrap(kFontBody, kPad, kBodyY + 72, W - 2 * kPad, 22,
                  v.session || _fixSaved
                      ? "Diese Runde ist nicht mehr da."
                      : "Die Sitzung ist zu Ende. Korrigieren geht jetzt unter Protokoll.",
                  _c.text2);
            return;
        }
        const PastRound& p = *at;
        // Changed meanwhile, here or elsewhere: the marks start from there.
        if (p.rights != _fixWas) _fixMask = _fixWas = p.rights;
        _title("Korrigieren", true);
        // Querformat: what was asked and how it went at the left, what can
        // change at the right, the buttons below both.
        const bool side = W > HubBoard::kWidth;
        const bool choice = p.type == game::RoundType::Choice, race = p.race();
        const bool scale = p.type == game::RoundType::Scale && p.answered;
        const uint8_t n = race ? p.orderCount : game::maskCount(p.keys);
        const int16_t by = _tabY - 56, lw = !side || (!n && !scale) ? (int16_t)(W - 2 * kPad)
                                            : race                  ? 164
                                                                    : 208;
        const bool change = !p.struck;
        int16_t y = kBodyY + 58;
        const int ks = snprintf(buf, sizeof(buf), "Runde %u, ", p.no);
        pastKind(p, buf + ks, sizeof(buf) - (size_t)ks);
        if (_pastTag(p)[0]) {
            strlcat(buf, ", ", sizeof(buf));
            strlcat(buf, _pastTag(p), sizeof(buf));
        }
        _textL(kFontSmall, kPad, y, buf, _c.muted);
        y += 10;
        static const AaFont* const kQ[1] = {&kFontBody};
        static const int16_t kQH[1] = {20};
        if (p.text[0]) y += _textBox(p.text, kPad, y + 4, lw, 62, _c.text, false, kQ, kQH, 1) + 6;
        const int16_t gx = side ? (int16_t)(kPad + lw + 12) : kPad, gw = (int16_t)(W - kPad - gx);
        int16_t gy = side ? (int16_t)(kBodyY + 52) : (int16_t)(y + 8);
        // What can change, in two columns: the answers or the arrivals.
        const uint8_t lines = (uint8_t)((n + 1) / 2);
        const int16_t foot = side ? 6 : 58;
        int16_t step = lines ? (int16_t)((by - foot - gy) / lines) : 0;
        step = step > 60 ? 60 : step < 42 ? 42 : step;
        const int16_t cw = (int16_t)((gw - 8) / 2), ch = (int16_t)(step - 6);
        uint8_t k = 0;
        for (uint8_t i = 0; race ? i < n : i < 5; i++) {
            if (!race && !(p.keys & (1u << i))) continue;
            const int16_t x = (int16_t)(gx + (k & 1) * (cw + 8)), cy = (int16_t)(gy + k / 2 * step);
            if (race)
                _fixArrival(v, p, i, x, cy, cw, ch, change);
            else
                _fixAnswer(p, (uint8_t)(i + 1), x, cy, cw, ch, change && choice && p.ask);
            k++;
        }
        if (scale) _fixBars(p, gx, gy, gw, 150);
        if (!side) y = (int16_t)(gy + (scale ? 158 : lines * step));
        // How it went; with other answers marked how it will.
        const bool other = change && choice && p.ask && _fixMask != p.rights;
        const uint16_t asked = race && change ? _fixWho : 0;
        if (asked) {
            _pastWho(v, p, asked, who, sizeof(who));
            snprintf(buf, sizeof(buf), "Ist %s richtig?", who);
        } else if (p.type == game::RoundType::Race && _fixSaved) {
            buf[0] = 0;  // the result stands above as the round's text
        } else {
            char res[80];
            _pastOutcome(v, p, _fixMask, res, sizeof(res));
            snprintf(buf, sizeof(buf), other ? "Dann %s" : "%s", res);
        }
        const AaFont& rf = _w(kFontHead, buf) <= lw ? kFontHead : kFontBodyBold;
        _fitText(rf, buf, lw);
        _textL(rf, kPad, y + 22, buf, p.struck ? _c.muted : _c.text);
        const char* hint = p.struck ? "Zählt nirgends, bleibt aber im Protokoll."
                           : race && _fixSaved
                               ? "Urteile ändern geht nur, solange die Sitzung läuft."
                           : asked             ? ""
                           : race && n         ? "Tippe an, um ein Urteil zu ändern."
                           : !choice || !p.ask ? ""
                           : _fixSaved ? "Im Protokoll stehen Summen, keine Punkte je Person."
                           : other     ? "Die Punkte rechnet der Hub neu."
                                       : "Tippe an, was richtig ist.";
        _wrap(kFontSmall, kPad, y + (buf[0] ? 42 : 22), lw, 17, hint, _c.muted);
        // Below: Streichen, and the change that waits.
        const auto pastCmd = [&](HubCmd::Kind live, HubCmd::Kind saved, uint8_t a) {
            return _cmd(_fixSaved ? saved : live, a, _fixRound);
        };
        const int16_t fw = (int16_t)(W - 2 * kPad);
        if (p.struck) {
            _cmdButton(kPad, by, fw, 48, "Streichen zurücknehmen", Btn::Secondary,
                       pastCmd(HubCmd::Kind::PastStrike, HubCmd::Kind::LogStrike, 0));
            return;
        }
        if (asked) {
            uint8_t has = 0;
            for (uint8_t i = 0; i < p.orderCount; i++)
                if (p.order[i] == asked) has = p.verdict[i];
            static const char* const kSay[3] = {"Urteil zurück", "Ja", "Nein"};
            static const uint8_t kOrder3[3] = {(uint8_t)Verdict::Wrong, (uint8_t)Verdict::Open,
                                               (uint8_t)Verdict::Right};
            const uint8_t m = has ? 3 : 2;
            const int16_t bw = (int16_t)((fw - (m - 1) * 8) / m);
            uint8_t c = 0;
            for (const uint8_t to : kOrder3) {
                if (!to && !has) continue;
                HubCmd cmd = _cmd(HubCmd::Kind::PastVerdict, to, p.round);
                cmd.mac[0] = (uint8_t)asked;
                cmd.mac[1] = (uint8_t)(asked >> 8);
                _cmdButton((int16_t)(kPad + c++ * (bw + 8)), by, bw, 48, kSay[to],
                           to == has                       ? Btn::Off
                           : to == (uint8_t)Verdict::Wrong ? Btn::Wrong
                           : to == (uint8_t)Verdict::Right ? Btn::Right
                                                           : Btn::Secondary,
                           cmd);
            }
            return;
        }
        const HubCmd strike = pastCmd(HubCmd::Kind::PastStrike, HubCmd::Kind::LogStrike, 1);
        if (!choice || !p.ask) {
            _cmdButton(kPad, by, fw, 48, "Streichen", Btn::Secondary, strike);
            return;
        }
        _cmdButton(kPad, by, 116, 48, "Streichen", Btn::Secondary, strike);
        _cmdButton(kPad + 124, by, fw - 124, 48,
                   other && !_fixMask ? "Auflösung zurücknehmen" : "Korrigieren",
                   other ? Btn::Primary : Btn::Off,
                   pastCmd(HubCmd::Kind::PastCorrect, HubCmd::Kind::LogCorrect, _fixMask));
    }

    // ── Keyboard: names for groups ───────────────────────────────────────────
    // Ten keys a row (HubKeys.h). Codes: row * 10 + column for a key that
    // types; the rest below.
    static constexpr uint8_t kKeyShift = 100, kKeyLayer = 101, kKeySpace = 102, kKeyDash = 103,
                             kKeyBack = 104;

    // A WiFi name and password take every sign and stand as typed; the most
    // bytes the text may have.
    bool _kbWlan() const { return _kbFor == Kb::WlanName || _kbFor == Kb::WlanPass; }
    size_t _kbMax() const {
        return _kbFor == Kb::WlanPass   ? sizeof(_wlanOutPass) - 1
               : _kbFor == Kb::WlanName ? sizeof(_wlanSsid) - 1
                                        : HubGroups::kNameMax;
    }

    void _kbKey(uint8_t code) {
        size_t len = strlen(_kb);
        switch (code) {
            case kKeyShift:
                _kbShift = !_kbShift;
                return;
            case kKeyLayer:
                _kbLayer = _kbLayer == KeyLayer::Letters               ? KeyLayer::Digits
                           : _kbLayer == KeyLayer::Digits && _kbWlan() ? KeyLayer::Signs
                                                                       : KeyLayer::Letters;
                return;
            case kKeyBack:
                if (!len) return;
                do len--;
                while (len > 0 && ((uint8_t)_kb[len] & 0xC0) == 0x80);
                memset(_kb + len, 0, sizeof(_kb) - len);
                _kbShift = len == 0 && _kbFor != Kb::WlanPass;
                _kbShowTo = 0;
                return;
            default: {
                const char* t = code == kKeySpace  ? " "
                                : code == kKeyDash ? "-"
                                                   : hubKeyText(_kbLayer, _kbShift, code);
                if (!t[0] || len + strlen(t) > _kbMax()) return;
                strlcat(_kb, t, sizeof(_kb));
                _kbShift = false;
                _kbShowTo = _now + kKbShowMs;
                return;
            }
        }
    }

    static constexpr uint32_t kKbShowMs = 1000;  // the character just typed of a password
    static constexpr int16_t kKbDot = 11;        // from dot to dot

    static void _trimmed(const char* s, char* out, size_t len) {
        while (*s == ' ') s++;
        strlcpy(out, s, len);
        size_t l = strlen(out);
        while (l > 0 && out[l - 1] == ' ') out[--l] = 0;
    }

    // 0 fine, 1 empty, 2 not allowed, 3 a level beside it has the name,
    // 4 too long for the folder path.
    uint8_t _kbCheck(const HubView& v, const char* name) const {
        // An empty password: only a network typed by its name can be open.
        if (_kbFor == Kb::WlanPass) return wlanPassOk(name) && (name[0] || _wlanHidden) ? 0 : 1;
        if (!name[0]) return 1;
        if (_kbFor == Kb::WlanName) return 0;
        if (_kbFor == Kb::HubName) {
            if (strlen(name) > hubname::kMax) return 4;
            return hubname::valid(name) ? 0 : 2;
        }
        if (!HubGroups::validName(name)) return 2;
        const bool rename = _kbFor == Kb::Rename;
        // The level it goes in (-1 = the top).
        int16_t parent = rename ? _parentOf(v, _kbLevel) : _kbParent;
        char path[HubGroups::kPathLen];
        _levelPath(v, parent, path, sizeof(path));
        size_t len = (path[0] ? strlen(path) + 1 : 0) + strlen(name);
        if (len >= HubGroups::kPathLen) return 4;
        // The deepest level inside a renamed one still fits.
        if (rename && _kbLevel >= 0 && _kbLevel < v.groupCount) {
            size_t old = strlen(v.groups[_kbLevel]);
            for (int16_t i = _kbLevel + 1; i < v.groupCount; i++) {
                if (v.groupDepth[i] <= v.groupDepth[_kbLevel]) break;
                _levelPath(v, i, path, sizeof(path));
                if (strlen(path) - old + strlen(name) >= HubGroups::kPathLen) return 4;
            }
        }
        for (int16_t i = 0; i < v.groupCount; i++) {
            if (_parentOf(v, i) != parent || (rename && i == _kbLevel)) continue;
            if (strcasecmp(v.groups[i], name) == 0) return 3;
        }
        return 0;
    }

    void _drawKeyboard(const HubView& v) {
        const bool hub = _kbFor == Kb::HubName, wlan = _kbWlan(), pass = _kbFor == Kb::WlanPass;
        if (!hub && !wlan && _groupSheetsGone(v)) return _drawPage(v);
        char buf[96], name[sizeof(_kb)];
        const bool rename = _kbFor == Kb::Rename || hub;
        _title(pass     ? "Passwort"
               : wlan   ? "Name des WLANs"
               : hub    ? "Name des Hubs"
               : rename ? "Umbenennen"
                        : "Neue Gruppe",
               true);
        // The field with the text and the cursor; a long name shows its end.
        // Why the name cannot be taken stands at its right.
        if (wlan)
            strlcpy(name, _kb, sizeof(name));
        else
            _trimmed(_kb, name, sizeof(name));
        uint8_t check = _kbCheck(v, name);
        bool same = hub ? strcmp(name, v.selfName) == 0
                        : !wlan && rename && _kbLevel >= 0 && _kbLevel < v.groupCount &&
                              strcmp(name, v.groups[_kbLevel]) == 0;
        const char* why = check == 3   ? "gibt es hier schon"
                          : check == 4 ? "zu lang"
                          : check == 2 ? (hub              ? "geht nicht"
                                          : name[0] == '.' ? "Punkt vorn geht nicht"
                                                           : "Name belegt")
                                       : "";
        // In Querformat Anlegen stands right of the field, so the keys keep
        // their room.
        const bool side = W > HubBoard::kWidth;
        const int16_t fy = kBodyY + 44, fh = 40, gw = side ? 140 : 0,
                      fw = (int16_t)(W - 2 * kPad - (side ? gw + 8 : 0));
        _frame->fillRoundRect(kPad, fy, fw, fh, kRadius, why[0] ? _c.accent : _c.line2);
        _frame->fillRoundRect(kPad + kLine, fy + kLine, fw - 2 * kLine, fh - 2 * kLine,
                              kRadius - kLine, _c.panel);
        int16_t ww = why[0] ? _w(kFontSmall, why) + 12 : 0;
        if (why[0]) _textR(kFontSmall, kPad + fw - 10, fy + 25, why, _c.accent);
        const char* show = _kb;
        int16_t dots = 0;
        if (pass) {
            // Dots; the character just typed stands for a second.
            const char* last = _kb + strlen(_kb);
            for (const char* c = _kb; *c; c++)
                if (((uint8_t)*c & 0xC0) != 0x80) dots++, last = c;
            const bool open = dots && (int32_t)(_kbShowTo - _now) > 0;
            show = open ? last : "";
            if (open) dots--;
            const int16_t most = (int16_t)((fw - 48) / kKbDot);
            if (dots > most) dots = most;
            for (int16_t i = 0; i < dots; i++)
                _disc(kPad + 16 + i * kKbDot, fy + fh / 2, 3, _c.text);
            memset(name, 0, sizeof(name));
        }
        while (*show && _w(kFontHead, show) > fw - 28 - ww) {
            show++;
            while (((uint8_t)*show & 0xC0) == 0x80) show++;
        }
        if (!_kb[0]) _textL(kFontBody, kPad + 16, fy + 26, pass ? "Passwort" : "Name", _c.grey);
        int16_t tx = (int16_t)(kPad + 12 + dots * kKbDot);
        tx = (int16_t)(tx + _textL(kFontHead, tx, fy + 29, show, _c.text));
        _fill(tx + 2, fy + 9, 2, fh - 18, _c.accent);
        // Under the field: where a new group goes.
        const int16_t sy = fy + fh + 6, sh = 30;
        if (pass) {
            snprintf(buf, sizeof(buf),
                     _wlanHidden && !_kb[0] ? "Ist %s offen, lass das Feld leer."
                     : check                ? "Für %s, mindestens 8 Zeichen."
                                            : "Für %s",
                     _wlanSsid);
            _fitText(kFontSmall, buf, W - 2 * kPad);
            _textL(kFontSmall, kPad, sy + 20, buf, _c.muted);
        } else if (wlan) {
            _textL(kFontSmall, kPad, sy + 20, "Genau wie am Router, auch Groß und Klein.",
                   _c.muted);
        } else if (hub) {
            // The host name follows the name from the next start.
            char host[2 * sizeof(_kb)];
            hostname::fromName(name[0] ? name : v.selfName, host, sizeof(host));
            snprintf(buf, sizeof(buf), "Im WLAN nach dem Neustart: %s.local", host);
            _fitText(kFontSmall, buf, W - 2 * kPad);
            _textL(kFontSmall, kPad, sy + 20, buf, _c.muted);
        } else if (rename) {
            _textL(kFontSmall, kPad, sy + 20, "Sitzungen und Fragen bleiben in der Gruppe.",
                   _c.muted);
        } else if (_kbOffer < 0 || _kbOffer >= v.groupCount) {
            _textL(kFontSmall, kPad, sy + 20, "Kommt auf die oberste Ebene.", _c.muted);
        } else {
            snprintf(buf, sizeof(buf), "In %s", v.groups[_kbOffer]);
            _fitText(kFontLabel, buf, (W - 2 * kPad) / 2 - 12);
            const char* names[2] = {"Oberste Ebene", buf};
            _segments(kPad, sy, W - 2 * kPad, sh, names, 2, _kbParent < 0 ? 0 : 1, nullptr, false,
                      Act::KbWhere);
        }
        // The keys: four rows of ten.
        const int16_t ky = sy + sh + 6, kh = side ? 36 : 41, pitch = side ? 40 : 45;
        const float cw = (W - 2 * kPad) / 10.0f;
        auto key = [&](uint8_t col, uint8_t span, uint8_t row, const char* label, uint8_t code,
                       bool on) {
            int16_t x = (int16_t)(kPad + col * cw), x2 = (int16_t)(kPad + (col + span) * cw);
            int16_t y = ky + row * pitch, w = x2 - x;
            bool down = _pressed(x, y, w, kh);
            _frame->fillRoundRect(x + 1, y, w - 2, kh, 4,
                                  on     ? _c.accent
                                  : down ? _c.line2
                                         : _c.line);
            if (label) {
                const AaFont& f = strlen(label) > 2 ? kFontSmall : kFontHead;
                _textC(f, x + w / 2, y + (kh + AaText::capHeight(f)) / 2, label,
                       on ? _c.ink : _c.text);
            }
            _hit(x, y - 2, w, pitch, Act::Key, code);
            return Hit{x, y, w, kh, Act::Key, code, HubCmd{}};
        };
        for (uint8_t row = 0; row < 3; row++)
            for (uint8_t col = 0; col < 10; col++) {
                uint8_t code = (uint8_t)(row * 10 + col);
                if (_kbLayer == KeyLayer::Letters && code == 20) {
                    Hit k = key(col, 1, row, nullptr, kKeyShift, _kbShift);
                    _tri(k.x + k.w / 2.0f, k.y + kh / 2.0f, 0, 14, _kbShift ? _c.ink : _c.text);
                    continue;
                }
                key(col, 1, row, hubKeyText(_kbLayer, _kbShift, code), code, false);
            }
        key(0, 2, 3,
            _kbLayer == KeyLayer::Letters               ? "123"
            : _kbLayer == KeyLayer::Digits && _kbWlan() ? "#+*"
                                                        : "ABC",
            kKeyLayer, false);
        key(2, 5, 3, "Leerzeichen", kKeySpace, false);
        key(7, 1, 3, "-", kKeyDash, false);
        Hit b = key(8, 2, 3, nullptr, kKeyBack, false);
        {
            // Delete: an arrow pointing left.
            float cx = b.x + b.w / 2.0f, cy = b.y + kh / 2.0f;
            _tri(cx - 6, cy, 3, 14, _c.text);
            _stroke(cx - 2, cy, cx + 10, cy, 3.0f, _c.text);
        }
        bool ok = check == 0 && !same;
        const char* go = pass ? "Verbinden" : wlan ? "Weiter" : rename ? "Umbenennen" : "Anlegen";
        if (side) {
            _button((int16_t)(kPad + fw + 8), fy, gw, fh, go, ok ? Btn::Primary : Btn::Off,
                    Act::KbDone);
            return;
        }
        int16_t by = ky + 4 * pitch - 2, bh = _tabY - 2 - by;
        _button(kPad, by, W - 2 * kPad, bh, go, ok ? Btn::Primary : Btn::Off, Act::KbDone);
    }

    // A tile (owner, 2026-12-11): a label above its value, the whole tile one
    // button with an arrow at the right. _tileGround first, then the icon,
    // then _tileText from ix.
    void _tileGround(int16_t x, int16_t y, int16_t w, bool warn = false) {
        _panel(x, y, w, kRowH, _pressed(x, y, w, kRowH));
        if (warn) _frameRect(x, y, w, kRowH, _c.accent);
    }

    Hit* _tileText(int16_t x, int16_t y, int16_t w, int16_t ix, const char* label,
                   const char* value, uint16_t labelInk, uint16_t valueInk, Act act,
                   uint8_t arg = 0) {
        char buf[2 * HubSetting::kLabel];
        const int16_t tw = x + w - 16 - ix;
        strlcpy(buf, label, sizeof(buf) - 3);
        _fitText(kFontLabel, buf, tw, 1);
        _label(ix, y + 17, buf, labelInk);
        // A value too long for its room takes the small type (#629).
        strlcpy(buf, value, sizeof(buf) - 3);
        const AaFont& vf = _w(kFontBodyBold, buf) <= tw ? kFontBodyBold : kFontSmall;
        _fitText(vf, buf, tw);
        _textL(vf, ix, y + 34, buf, valueInk);
        _tri(x + w - 11, y + kRowH / 2, 1, 7, _c.muted);
        return _hit(x, y, w, kRowH, act, arg);
    }

    // The teachers on Geräte (owner, 2026-12-11: set where the devices are).
    // Opens the teacher list, or adding one.
    void _teacherTile(const HubView& v, int16_t x, int16_t y, int16_t w) {
        uint8_t count;
        const HubDev* t = _firstTeacher(v, count);
        char buf[48];
        _tileGround(x, y, w);
        uint16_t ring = t ? _c.text2 : _c.grey;
        _ring(x + 20, y + 20, 8, 6, ring);
        _ring(x + 20, y + 20, 13, 11, ring);
        if (t) {
            char who[28];
            _who(*t, who, sizeof(who));
            if (count > 1)
                snprintf(buf, sizeof(buf), "%s +%u", who, count - 1);
            else
                snprintf(buf, sizeof(buf), "%s", who);
        } else {
            strlcpy(buf, "Keins", sizeof(buf));
        }
        _tileText(x, y, w, x + 38, "PRESENTER", buf, _c.muted, t ? _c.text : _c.muted, Act::Sheet,
                  (uint8_t)(t ? Sheet::Teachers : Sheet::TeacherAdd));
    }

    static const char* _operateName(uint8_t o) {
        static const char* kNames[3] = {"Nur Presenter", "Mit Bediener:innen", "Alle"};
        return kNames[o < 3 ? o : 0];
    }

    // Bedienen on Sitzung (#573): who moves the session on between rounds.
    // The half tile names the Bediener:innen without „Mit“.
    void _operateTile(const HubView& v, int16_t x, int16_t y, int16_t w) {
        _tileGround(x, y, w);
        _tileText(x, y, w, x + 12, "BEDIENEN",
                  v.operate == 1 ? "Bediener:innen" : _operateName(v.operate), _c.muted, _c.text,
                  Act::Sheet, (uint8_t)Sheet::Operate);
    }

    // Bedienen (#573): besides the hub and its Presenter-Buzzer, the Bediener or
    // every device with a name moves the session on while it is ready. Set
    // on the main hub while it leads; a Tutor-Hub shows it.
    void _drawOperate(const HubView& v) {
        if (!v.session) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        static const char* kWhat[3] = {"Hub und Presenter-Buzzer schalten weiter.",
                                       "Dazu die Geräte mit der Rolle Bediener:in.",
                                       "Dazu jedes Gerät mit Namen."};
        char buf[32];
        int16_t x = _back();
        _textL(kFontHead, x, kBodyY + 34, "Bedienen", _c.text);
        snprintf(buf, sizeof(buf), "Sitzung %c", game::room::letter(v.roomColor));
        _textL(kFontSmall, kPad, kSubY, buf, _c.muted);
        const bool can = v.role != game::kHubRoleTutor && v.leads;
        // In Querformat what each does at the right of its button.
        const bool side = W > HubBoard::kWidth;
        const int16_t bw = side ? 190 : (int16_t)(W - 2 * kPad);
        int16_t y = kBodyY + 82;
        for (uint8_t i = 0; i < 3; i++) {
            const Btn style = i == v.operate ? Btn::Primary : can ? Btn::Secondary : Btn::Off;
            if (can)
                _cmdButton(kPad, y, bw, 38, _operateName(i), style, _cmd(HubCmd::Kind::Operate, i));
            else
                _button(kPad, y, bw, 38, _operateName(i), style, Act::Cmd);
            if (side) {
                const int16_t tx = (int16_t)(kPad + bw + 12);
                _wrap(kFontSmall, tx, y + 15, (int16_t)(W - kPad - tx), 17, kWhat[i], _c.muted);
                y += 46;
            } else {
                _textL(kFontSmall, kPad, y + 56, kWhat[i], _c.muted);
                y += 70;
            }
        }
        _wrap(kFontSmall, kPad, y + 6, W - 2 * kPad, 18,
              v.role == game::kHubRoleTutor ? "Bedienen stellt der Haupt-Hub ein."
              : !v.leads                    ? "Gilt, wenn der Hub die Sitzung führt."
                         : "Nur in „Bereit“, wie am Presenter-Buzzer: Großer Knopf stellt Als "
                           "Nächstes, Links und Rechts wählen. Auflösen und Urteile bleiben "
                           "beim Presenter.",
              _c.muted);
    }

    // Buzzer teilen (owner, 2026-12-21, docs/shared-buzzers.md): the option
    // for more people than buzzers. Beside asking the anonymous ones; its
    // sheet says what the people do.
    void _shareTile(const HubView& v, int16_t x, int16_t y, int16_t w) {
        const bool on = v.sharing != game::share::Mode::Off;
        _tileGround(x, y, w);
        _tileText(x, y, w, x + 12, "BUZZER TEILEN",
                  v.sharing == game::share::Mode::Ask ? "Zahl einstellen"
                  : on                                ? "An"
                                                      : "Aus",
                  on ? _c.accent : _c.muted, _c.text, Act::Sheet, (uint8_t)Sheet::Share);
    }

    // The ring of a buzzer that n people share, each part in its person's
    // colour with the number.
    void _shareRing(int16_t cx, int16_t cy, int16_t r, uint8_t n) {
        char num[4];
        for (uint8_t p = 1; p <= n; p++) {
            const uint8_t part = game::share::ringPart(n, p);
            const uint16_t c = hex565(game::share::personScreen(p));
            float mid = 0;
            uint8_t places = 0;
            for (uint8_t i = 0; i < 8; i++) {
                if (!((part >> i) & 1)) continue;
                _segment(cx, cy, r, r - 6, i * 45.0f - 20, i * 45.0f + 20, c);
                mid += i * 45.0f;
                places++;
            }
            const float a = mid / places * 3.14159265f / 180.0f;
            snprintf(num, sizeof(num), "%u", p);
            _textC(kFontLabel, (int16_t)lroundf(cx + sinf(a) * (r - 14)),
                   (int16_t)lroundf(cy - cosf(a) * (r - 14) + AaText::capHeight(kFontLabel) / 2),
                   num, c);
        }
    }

    void _drawShare(const HubView& v) {
        using game::share::Mode;
        if (!v.session) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        static const struct {
            Mode mode;
            const char *name, *what;
        } kModes[3] = {
            {Mode::Off, "Aus", "Jede Person hat ihren Buzzer."},
            {Mode::Ask, "Zahl am Buzzer einstellen", "Hoch und Runter: 1 bis 4 Personen."},
            {Mode::On, "An", "Antworten und weiterreichen."},
        };
        char buf[48];
        int16_t x = _back();
        _textL(kFontHead, x, kBodyY + 34, "Buzzer teilen", _c.text);
        uint16_t shared = 0, people = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (!d.inSession || d.teacher || d.people < 2) continue;
            shared++;
            people += d.people;
        }
        if (v.sharing != Mode::Off && shared)
            snprintf(buf, sizeof(buf), "%u Buzzer geteilt, %u Personen daran", shared, people);
        else
            strlcpy(buf, "Nur bei mehr Personen als Buzzern", sizeof(buf));
        _textL(kFontSmall, kPad, kSubY, buf, _c.muted);
        // In Querformat the pictures at the right of the buttons.
        const bool side = W > HubBoard::kWidth;
        const int16_t bw = side ? 214 : (int16_t)(W - 2 * kPad);
        int16_t y = kBodyY + 78;
        for (uint8_t i = 0; i < 3; i++) {
            _cmdButton(kPad, y, bw, 36, kModes[i].name,
                       kModes[i].mode == v.sharing ? Btn::Primary : Btn::Secondary,
                       _cmd(HubCmd::Kind::Share, (uint8_t)kModes[i].mode));
            _textL(kFontSmall, kPad, y + 52, kModes[i].what, _c.muted);
            y = (int16_t)(y + 62);
        }
        // What the people see and do.
        const int16_t px = side ? (int16_t)(kPad + bw + 22) : kPad, pw = (int16_t)(W - kPad - px);
        int16_t py = side ? (int16_t)(kBodyY + 78) : (int16_t)(y + 4);
        const int16_t r = 24, step = (int16_t)(pw / 3);
        for (uint8_t n = 2; n <= game::share::kMaxPeople; n++)
            _shareRing((int16_t)(px + step * (n - 2) + step / 2), (int16_t)(py + r), r, n);
        py = (int16_t)(py + 2 * r + 18);
        _wrap(kFontSmall, px, py, pw, 17,
              "Der Ring zeigt, wer dran ist: Farbe und Platz. Großer Knopf: nächste Person. "
              "Mitte 1 s halten: Antwort zurück. In anonymen Runden ist der Ring weiß.",
              _c.text2);
    }

    // The battery on Geräte (owner, 2026-12-11): the device that runs out
    // first. Opens the Akku sheet.
    void _powerTile(const HubView& v, int16_t x, int16_t y, int16_t w) {
        char buf[48];
        const HubDev* d = v.weakest >= 0 && v.weakest < v.devCount ? &v.dev[v.weakest] : nullptr;
        const bool warn = v.lowRuntime || (v.needMin && v.shortCount);
        _tileGround(x, y, w, warn);
        if (d) {
            _battery(x + 10, y + 15, *d);
        } else {
            _rect(x + 10, y + 15, 20, 10, _c.grey);
            _fill(x + 30, y + 18, 2, 4, _c.grey);
        }
        if (d && v.weakestMin) {
            char who[20], t[16];
            _shortName(*d, who, sizeof(who));
            _runtime(v.weakestMin, t, sizeof(t));
            snprintf(buf, sizeof(buf), "%s %s", who, t);
        } else {
            strlcpy(buf, "Keine Werte", sizeof(buf));
        }
        _tileText(x, y, w, x + 38, "AKKU", buf, warn ? _c.accent : _c.muted, d ? _c.text : _c.muted,
                  Act::Sheet, (uint8_t)Sheet::Power);
    }

    // The battery on the first page (owner, 2026-12-11): only when a device
    // has less than HubView::kWarnMin left, or a need set at Akku is not
    // met. Returns whether it drew.
    static bool _powerWarns(const HubView& v) {
        const bool known = v.weakest >= 0 && v.weakest < v.devCount;
        return known && v.weakestMin && (v.lowRuntime || (v.needMin && v.shortCount));
    }
    bool _powerWarn(const HubView& v, int16_t y) {
        if (!_powerWarns(v)) return false;
        const HubDev* d = &v.dev[v.weakest];
        char lab[40], buf[48], who[20], t[16];
        if (v.lowRuntime == 1)
            snprintf(lab, sizeof(lab), "AKKU: 1 GERÄT UNTER %u MIN", HubView::kWarnMin);
        else if (v.lowRuntime)
            snprintf(lab, sizeof(lab), "AKKU: %u GERÄTE UNTER %u MIN", v.lowRuntime,
                     HubView::kWarnMin);
        else
            snprintf(lab, sizeof(lab),
                     v.shortCount == 1 ? "AKKU: 1 REICHT NICHT" : "AKKU: %u REICHEN NICHT",
                     v.shortCount);
        _tileGround(kPad, y, W - 2 * kPad, true);
        _battery(kPad + 10, y + 15, *d);
        _shortName(*d, who, sizeof(who));
        _runtime(v.weakestMin, t, sizeof(t));
        snprintf(buf, sizeof(buf), "%s hält noch %s", who, t);
        _tileText(kPad, y, W - 2 * kPad, kPad + 42, lab, buf, _c.accent, _c.text, Act::Sheet,
                  (uint8_t)Sheet::Power);
        return true;
    }

    // What holds in the session, on the first page (owner, 2026-12-11): how
    // anonymous players count, and the console's pinned settings
    // (HubSetting::pin). Each tile opens where it changes.
    void _sessionTiles(const HubView& v, int16_t y) {
        uint8_t pin[HubSettings::kPinned];
        uint8_t n = 0;
        if (_consoleSettings(v))
            for (uint8_t i = 0; i < v.settings->count && n < HubSettings::kPinned; i++)
                if (v.settings->item[i].pin) pin[n++] = i;
        const int16_t gap = 8, tw = (W - 2 * kPad - n * gap) / (n + 1);
        const char* anon =
            n ? (v.secret ? "Hardware-anonym" : "Anonym")
              : (v.secret ? "Hardware-anonym: nichts gespeichert" : "Anonym: nur Summen");
        int16_t x = kPad;
        _tileGround(x, y, tw);
        _tileText(x, y, tw, x + 12, n ? "ANONYM" : "ANONYM HEISST", anon, _c.muted, _c.text,
                  Act::Sheet, (uint8_t)Sheet::Session);
        for (uint8_t k = 0; k < n; k++) {
            x += tw + gap;
            const HubSetting& s = v.settings->item[pin[k]];
            char lab[2 * HubSetting::kLabel], val[48];
            _upper(s.label, lab, sizeof(lab) - 3);
            _settingText(s, v.settings->shown(pin[k]), val, sizeof(val) - 3);
            _tileGround(x, y, tw);
            _tileText(x, y, tw, x + 12, lab, val, _c.muted, s.waiting ? _c.muted : _c.text,
                      Act::SetInfo, pin[k]);
        }
    }

    // Segments in one row, the active one amber; tapping another sends its
    // command. off: grey, without hits.
    // act other than Cmd: hits (act, index) instead of the commands.
    void _segments(int16_t x, int16_t y, int16_t w, int16_t h, const char* const* names, uint8_t n,
                   int8_t active, const HubCmd* cmds, bool off = false, Act act = Act::Cmd) {
        int16_t seg = w / n;
        for (uint8_t i = 0; i < n; i++) {
            int16_t sx = x + i * seg, sw = i == n - 1 ? w - (n - 1) * seg : seg;
            bool on = active == (int8_t)i;
            bool down = !off && _pressed(sx, y, sw, h);
            _fill(sx, y, sw, h, on ? (off ? _c.line2 : _c.accent) : down ? _c.line2 : _c.panel);
            _rect(sx, y, sw, h, on && !off ? _c.accent : _c.line2);
            const AaFont* f = &kFontLabel;
            if (_w(*f, names[i]) > sw - 8) f = &kFontSmall;
            _textC(*f, sx + sw / 2, y + (h + AaText::capHeight(*f)) / 2, names[i],
                   on && !off   ? _c.ink
                   : off && !on ? _c.grey
                                : _c.text2);
            if (!on && !off) {
                Hit* t = _hit(sx, y, sw, h, act, i);
                if (t && cmds) t->cmd = cmds[i];
            }
        }
    }

    // Live without a session: "Bereit" with the start buttons, or what keeps
    // this hub from starting one, with the button that changes it.
    // Another room in reach: a main hub with its own room, or one beside
    // this hub's own room; one running a session first. nullptr = none.
    static const HubView::Room* _neighbour(const HubView& v) {
        const HubView::Room* best = nullptr;
        for (uint8_t i = 0; i < v.roomCount; i++) {
            const HubView::Room& r = v.rooms[i];
            if (r.followed || !(r.ownRoom || v.ownRoom)) continue;
            if (!best || (r.session && !best->session)) best = &r;
        }
        return best;
    }

    void _drawReady(const HubView& v) {
        char buf[160];
        const int16_t by = _tabY - 64, half = (W - 2 * kPad - 8) / 2;
        bool tutor = v.role == game::kHubRoleTutor;
        // A state that needs words: title and text at the top; in
        // Querformat the title over the buttons, the text in the right
        // column. Returns the y under the text.
        auto say = [&](const char* title, const char* text) -> int16_t {
            if (!_cols) {
                _textL(kFontTitle, kPad, kBodyY + 44, title, _c.text);
                return _wrap(kFontBody, kPad, kBodyY + 76, W - 2 * kPad, 22, text, _c.text2);
            }
            char t[40];
            strlcpy(t, title, sizeof(t));
            _fitText(kFontTitle, t, W - 2 * kPad);
            _textL(kFontTitle, kPad, kBodyY + 44, t, _c.text);
            _colRight();
            const int16_t y = _wrap(kFontBody, kPad, kBodyY + 28, W - 2 * kPad, 22, text, _c.text2);
            _colLeft();
            return y;
        };
        if (v.updating) {
            if (v.updatePct >= 0)
                snprintf(buf, sizeof(buf),
                         "Der Hub lädt eine neue Firmware (%d %%) und startet danach neu. Bis "
                         "dahin startet hier keine Sitzung.",
                         v.updatePct);
            else
                snprintf(buf, sizeof(buf),
                         "Der Hub holt eine neue Firmware und startet danach neu. Bis dahin "
                         "startet hier keine Sitzung.");
            say("Update läuft", buf);
            return;
        }
        if (_noKey(v)) {
            // Without a network key nothing reaches the devices.
            if (v.netOther) {
                say("Noch kein Funknetz",
                    "In der Nähe funkt schon ein Netz. Nimm diesen Hub dort auf: am anderen "
                    "Hub unter Geräte, Gerät aufnehmen.");
                _moveButton(v, kPad, by - 56, W - 2 * kPad, 48);
                _button(kPad, by, W - 2 * kPad, 56, "Mehr zum Netz", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::Net);
            } else {
                say("Noch kein Funknetz",
                    "Die Geräte hören erst auf diesen Hub, wenn er ein Netz hat. Richte es hier "
                    "ein: Geräte ohne Netz in der Nähe kommen dann hinein.");
                _moveButton(v, kPad, by - 56, W - 2 * kPad, 48);
                _cmdButton(kPad, by, W - 2 * kPad, 56, "Netz einrichten", _moveNext(v),
                           _cmd(HubCmd::Kind::NetSetup));
            }
            return;
        }
        if (tutor) {
            // The main hub's session shows here once it runs.
            if (v.mainEnded) {
                // Its result lies there; this hub holds none of its data.
                snprintf(
                    buf, sizeof(buf),
                    "Das Ergebnis liegt auf %s. Startet dort die nächste Sitzung, zeigt dieser "
                    "Hub sie von selbst.",
                    v.mainName);
                say("Sitzung beendet", buf);
                _confirmButton(kPad, by, W - 2 * kPad, 56, "Zum Haupt-Hub machen", Btn::Secondary,
                               _cmd(HubCmd::Kind::Role, game::kHubRoleMain));
            } else if (v.mainHeard) {
                snprintf(buf, sizeof(buf), "Haupt-Hub ist %s. %s", v.mainName,
                         v.mainConsole ? "Der Laptop dort startet die Sitzung."
                                       : "Er startet die Sitzung, dieser Hub zeigt sie dann.");
                say("Tutor-Hub", buf);
                _confirmButton(kPad, by, W - 2 * kPad, 56, "Zum Haupt-Hub machen", Btn::Secondary,
                               _cmd(HubCmd::Kind::Role, game::kHubRoleMain));
            } else {
                say("Tutor-Hub allein",
                    "Kein Haupt-Hub in Reichweite. Mach diesen Hub zum Haupt-Hub, dann startet er "
                    "selbst Sitzungen.");
                _cmdButton(kPad, by, W - 2 * kPad, 56, "Zum Haupt-Hub machen", Btn::Primary,
                           _cmd(HubCmd::Kind::Role, game::kHubRoleMain));
            }
            _powerWarn(v, kBodyY + 192);
            return;
        }
        if (v.otherMain) {
            // Owner, 2026-12-08: the button makes this hub the tutor hub.
            // Owner, 2026-12-10: or each hub keeps its own room (two halls).
            const HubView::Room* o = nullptr;
            for (uint8_t i = 0; i < v.roomCount && !o; i++)
                if (!v.rooms[i].ownRoom) o = &v.rooms[i];
            snprintf(buf, sizeof(buf),
                     "Auch %s ist Haupt-Hub. Arbeitet ihr im selben Raum, wird dieser Hub sein "
                     "Tutor-Hub. Sonst bekommt jeder Hub einen eigenen Raum mit eigener Farbe.",
                     v.otherName);
            say("Zwei Haupt-Hubs", buf);
            char tutorLabel[40];
            snprintf(tutorLabel, sizeof(tutorLabel), "Tutor-Hub von %s", v.otherName);
            if (_w(kFontLabel, tutorLabel) > half - 16)
                strlcpy(tutorLabel, "Tutor-Hub", sizeof(tutorLabel));
            _cmdButton(kPad, by, half, 56, tutorLabel, Btn::Primary,
                       _cmd(HubCmd::Kind::Role, game::kHubRoleTutor, 0, o ? o->mac : nullptr));
            _cmdButton(kPad + half + 8, by, half, 56, "Eigener Raum", Btn::Secondary,
                       _cmd(HubCmd::Kind::OwnRoom, 1));
            _powerWarn(v, kBodyY + 192);
            return;
        }
        uint16_t buzzers = 0;
        const uint16_t near = _nearCount(v, buzzers);
        if (!near) return _drawNoBuzzer(v);
        if (v.console) {
            // Owner, 2026-12-08: with the laptop the console starts the
            // session; here it starts anyway, and the console waits.
            // Owner, 2026-12-11: say which buttons start what.
            int16_t y = kBodyY + 192;
            const char* fit = _fitWords(v);
            if (_consoleSettings(v)) {
                // Two lines, so the console's settings fit below.
                y = say(
                    "Laptop verbunden",
                    fit ? fit : "Die Konsole am Laptop startet ihre Sitzung. Am Hub geht es auch.");
                _colRight();
                _consoleLine(v, _cols ? y : kBodyY + 146);
                y = _cols ? y + kRowStep : kBodyY + 192;
            } else {
                y = say(
                    "Laptop verbunden",
                    fit ? fit
                        : "Die Konsole am Laptop startet ihre Sitzung. Startest du hier am Hub, "
                          "führt der Hub, und der Laptop wartet, bis du hier beendest.");
                _colRight();
                y = _cols ? y : kBodyY + 192;
            }
            const int16_t end = _cols ? _tabY : by;
            if (y + kRowH < end && _powerWarn(v, y)) y += kRowStep;
            if (y + kRowH < end && _laptopCard(v, y)) y += kRowStep;
            if (y + kRowH < end) _logTile(v, y);
            _colLeft();
            _cmdButton(kPad, by, _asideBeside(v, by), 56, "Hier am Hub starten", Btn::Secondary,
                       _cmd(HubCmd::Kind::SessionStart));
            return;
        }
        // Querformat's left column: higher, for the label above the button.
        _textC(kFontTitle, W / 2, (int16_t)(kBodyY + (_cols ? 36 : 44)), "Bereit", _c.text);
        hubknown::awake(near, buzzers, v.known, buf, sizeof(buf));
        // Other rooms in reach (owner, 2026-12-10): their hub and colour.
        if (const HubView::Room* r = _neighbour(v)) {
            size_t l = strlen(buf);
            if (game::room::valid(r->color))
                snprintf(buf + l, sizeof(buf) - l, ", nebenan %s (%s)", r->name,
                         game::room::name(r->color));
            else
                snprintf(buf + l, sizeof(buf) - l, ", nebenan %s", r->name);
        }
        _fitText(kFontBody, buf, W - 2 * kPad);
        _textC(kFontBody, W / 2, (int16_t)(kBodyY + (_cols ? 60 : 68)), buf, _c.muted);
        // Querformat: the tiles and the laptop in the right column.
        _colRight();
        int16_t y = _cols ? kBodyY + 6 : kBodyY + 82;
        if (_powerWarn(v, y)) y += kRowStep;
        // The group the next session belongs to (owner, 2026-12-15: no
        // longer behind "Quiz starten").
        if (v.groupCard) {
            _groupLine(v, y, true);
            y += kRowStep;
        }
        if (_logTile(v, y)) y += kRowStep;
        // A program that stopped because the two do not fit: said here, in
        // place of "An Laptop" where both have no room (Einstellungen has it).
        const char* fit = _fitWords(v);
        // Without a laptop, or to take the path up again (#582).
        if ((!v.laptop && !v.cardOffer && !fit) || _start.running()) {
            _startTile(v, y);
            y += kRowStep;
        }
        // Owner, 2026-12-11: both ways to a session, the laptop's and the
        // hub's own; clear at a glance that no laptop is needed.
        // Owner, 2026-12-15: "Sitzung starten" first, the Zufallsquiz in it.
        // Owner, 2026-12-12: with a computer on the cable "An Laptop" gives
        // it the SD card. A Schnellstart under way gives it away itself.
        const int16_t lb = _cols ? y + 96 : by, room = lb - y;
        const int16_t up = fit && room >= 130 ? 38 : 0;
        if (v.cardOffer && room >= 70 && (!fit || up)) {
            if (room >= 92) _label(kPad, (int16_t)(lb - 80 - up), "LAPTOP ANGESTECKT");
            if (up) _wrap(kFontSmall, kPad, lb - 98, W - 2 * kPad, 18, fit, _c.text2);
            _laptopCard(v, lb - 70);
        } else if (_cols ? lb - 24 <= _tabY : room >= 92) {
            _label(kPad, lb - 80, "MIT LAPTOP");
            _wrap(kFontSmall, kPad, lb - 60, W - 2 * kPad, 18,
                  fit ? fit
                      : "Per USB anstecken und die Konsole starten. Sie führt dann die Sitzung.",
                  _c.text2);
        } else if (fit && room >= 70) {
            _wrap(kFontSmall, kPad, y + 14, W - 2 * kPad, 16, fit, _c.text2);
        }
        _colLeft();
        if (_cols) {
            _label(kPad, by - 30, "HIER AM HUB,");
            _label(kPad, by - 14, "AUCH OHNE LAPTOP");
        } else {
            _label(kPad, by - 14, "HIER AM HUB, AUCH OHNE LAPTOP");
        }
        _cmdButton(kPad, by, _asideBeside(v, by), 56, "Sitzung starten", Btn::Primary,
                   _cmd(HubCmd::Kind::SessionStart));
    }

    // "An Laptop" (owner, 2026-12-12, #590): the computer on the cable gets
    // the SD card as a read-only drive; outside a session. Returns whether
    // it drew.
    bool _laptopCard(const HubView& v, int16_t y) {
        if (!v.cardOffer || v.session) return false;
        _laptopButton(v, kPad, y, W - 2 * kPad, kRowH);
        return true;
    }

    // Asks first, once, when old logs are on the drive as well.
    void _laptopButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                       Btn style = Btn::Secondary) {
        Hit* t = _button(x, y, w, h, "An Laptop", style,
                         v.cardLogs && !_driveTold ? Act::Confirm : Act::Cmd);
        if (t) t->cmd = _cmd(HubCmd::Kind::CardToLaptop);
    }

    // "Protokoll" (owner, 2026-12-16, #622; "Ergebnisse löschen" until
    // then): the picked group's saved sessions, to look at and delete one by
    // one, and how to get to the file; outside a session, with an SD card.
    // Beside it the session that just ended, whose Endstand is only here.
    bool _logTile(const HubView& v, int16_t y) {
        if (v.session || (!v.groupCard && !v.end)) return false;
        char g[64], val[80];
        if (v.end) {
            const int16_t half = (int16_t)((W - 2 * kPad - 8) / 2);
            const int16_t x = v.groupCard ? (int16_t)(kPad + half + 8) : kPad,
                          w = v.groupCard ? half : (int16_t)(W - 2 * kPad);
            // Half of Querformat's column: the name on two lines, no folder.
            const bool tight = _cols && v.groupCard;
            _tileGround(x, y, w);
            _tileText(x, y, w, x + (tight ? 8 : 12), tight ? "LETZTE" : "LETZTE SITZUNG",
                      tight           ? "Sitzung"
                      : v.end->points ? "Endstand"
                                      : "Übersicht",
                      _c.muted, _c.text, Act::Sheet, (uint8_t)Sheet::End);
            if (!v.groupCard) return true;
            _tileGround(kPad, y, half);
            if (!tight) _folder(kPad + 10, y + 12, _c.text2);
            _tileText(kPad, y, half, kPad + (tight ? 8 : 42), "PROTOKOLL", "Sitzungen", _c.muted,
                      _c.text, Act::Log);
            return true;
        }
        if (v.group[0]) {
            _groupFit(kFontBodyBold, v.group, g, sizeof(g) - 3,
                      W - 2 * kPad - 42 - 16 - _w(kFontBodyBold, "Sitzungen von "));
            snprintf(val, sizeof(val), "Sitzungen von %s", g);
        } else {
            strlcpy(val, "Sitzungen ohne Gruppe", sizeof(val));
        }
        _tileGround(kPad, y, W - 2 * kPad);
        _folder(kPad + 10, y + 12, _c.text2);
        _tileText(kPad, y, W - 2 * kPad, kPad + 42, "PROTOKOLL", val, _c.muted, _c.text, Act::Log);
        return true;
    }

    // "12 dabei", "Wal fehlt", the low batteries after it unless the page
    // shows the battery row (#621); returns the x after the text.
    int16_t _presence(const HubView& v, int16_t x, int16_t y, bool count, bool battery = true) {
        char buf[40];
        if (count) {
            snprintf(buf, sizeof(buf), "%u dabei", v.present);
            x += _textL(kFontSmall, x, y, buf, _c.text2) + 10;
        }
        uint16_t away = v.members > v.present ? v.members - v.present : 0;
        if (away) {
            const HubDev* gone = nullptr;
            for (uint8_t i = 0; i < v.devCount && !gone; i++)
                if (v.dev[i].inSession && v.dev[i].state == HubDev::State::Away) gone = &v.dev[i];
            char name[20];
            if (away == 1 && gone) {
                _shortName(*gone, name, sizeof(name));
                snprintf(buf, sizeof(buf), "%s fehlt", name);
            } else {
                snprintf(buf, sizeof(buf), away == 1 ? "1 fehlt" : "%u fehlen", away);
            }
            x += _textL(kFontSmall, x, y, buf, _c.accent) + 10;
        }
        if (v.lowBattery && battery) {
            x += _warn(x, y);
            snprintf(buf, sizeof(buf), "%u Akku", v.lowBattery);
            x += _textL(kFontSmall, x, y, buf, _c.accent) + 10;
        }
        return x;
    }

    // The session sheet, from "Sitzung" on the session page: who is in, the
    // teachers, Anmeldung, Figuren wählen, asking the anonymous ones and the
    // end. The settings line holds Anonym, Zeit and Auflösung.
    void _drawSession(const HubView& v) {
        if (!v.session) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        char buf[48];
        snprintf(buf, sizeof(buf), "Sitzung %c", game::room::letter(v.roomColor));
        _title(buf, true);
        int16_t y = kBodyY + 62;
        int16_t x = _presence(v, kPad, y, true);
        if (v.round) {
            if (v.practice)
                strlcpy(buf, "Proberunde", sizeof(buf));
            else
                snprintf(buf, sizeof(buf), "Runde %u", v.roundNo);
            x += _textL(kFontSmall, x, y, buf, _c.muted) + 10;
        }
        if (v.group[0] && W - kPad - x > 40) {
            char g[48];
            _groupFit(kFontSmall, v.group, g, sizeof(g) - 3, W - kPad - x);
            _textR(kFontSmall, W - kPad, y, g, _c.muted);
        }
        // Owner, 2026-12-11 (#573): Bedienen beside the teachers.
        // Two in a row, in Querformat three.
        const uint8_t cols = W > HubBoard::kWidth ? 3 : 2;
        const int16_t half = (W - 2 * kPad - 8) / 2,
                      cell = (int16_t)((W - 2 * kPad - 8 * (cols - 1)) / cols);
        uint8_t at = 0;
        y = kBodyY + 72;
        auto next = [&]() {
            if (at == cols) at = 0, y += 52;
            return (int16_t)(kPad + at++ * (cell + 8));
        };
        _teacherTile(v, next(), y, cell);
        _operateTile(v, next(), y, cell);
        if (cols == 3) _shareTile(v, next(), y, cell);
        int16_t cx = next();
        _cmdButton(cx, y, cell, 44, v.login ? "Anmeldung schließen" : "Anmeldung öffnen",
                   Btn::Secondary, _cmd(HubCmd::Kind::Login, v.login ? 0 : 1));
        cx = next();
        if (v.pickReady)
            _cmdButton(cx, y, cell, 44, "Figuren wählen", Btn::Secondary,
                       _cmd(HubCmd::Kind::PickStart));
        else
            _button(cx, y, cell, 44, "Figuren wählen", Btn::Off, Act::Cmd);
        cx = next();
        uint16_t anon = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].inSession && v.dev[i].anonymous) anon++;
        if (v.ask) {
            snprintf(buf, sizeof(buf), "Noch %u anonym", anon);
            _button(cx, y, cell, 44, buf, Btn::Off, Act::Cmd);
        } else {
            _cmdButton(cx, y, cell, 44, "Anonyme fragen", Btn::Secondary, _cmd(HubCmd::Kind::Ask));
        }
        if (cols == 2) _shareTile(v, next(), y, cell);
        y += 52;
        if (v.quizOn) {
            // Before the quiz's first question the Proberunde beside it.
            const bool practice =
                !_last.round && !_pastN(v) && !v.round && v.leads && v.role != game::kHubRoleTutor;
            _cmdButton(kPad, y, practice ? half : (int16_t)(W - 2 * kPad), 44,
                       "Zufallsquiz beenden", Btn::Secondary, _cmd(HubCmd::Kind::QuizStop));
            if (practice)
                _cmdButton(kPad + half + 8, y, half, 44, "Proberunde", Btn::Secondary,
                           _cmd(HubCmd::Kind::Practice, 1));
            y += 52;
        }
        const int16_t by = _tabY - 56;
        // The power warning only where it fits above the buttons at the bottom.
        if (y + 4 + kRowH <= by - 8) _powerWarn(v, y + 4);
        if (v.role == game::kHubRoleTutor) {
            char call[32];
            snprintf(call, sizeof(call), "Zuruf an %s", v.mainName);
            if (!v.mainName[0] || _w(kFontLabel, call) > half - 8)
                strlcpy(call, "Zuruf", sizeof(call));
            _button(kPad, by, half, 48, call, Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Call);
            _missingButton(v, kPad + half + 8, by, half, 48);
        } else {
            _confirmButton(kPad, by, W - 2 * kPad, 48, "Sitzung beenden", Btn::Secondary,
                           _cmd(HubCmd::Kind::SessionEnd));
        }
    }

    // ── Tutor hub: who is missing, the call (owner, 2026-12-10) ─────────────
    // The session's players out of reach and, in an open round that shows
    // who answered, the ones in reach without a value: those first. Up to
    // max of them into idx (indices in v.dev); returns how many there are.
    static uint8_t _missing(const HubView& v, uint8_t* idx = nullptr, uint8_t max = 0) {
        const bool open = v.phase == game::Phase::Open && !v.anonymous;
        uint8_t n = 0;
        for (uint8_t pass = 0; pass < 2; pass++)
            for (uint8_t i = 0; i < v.devCount; i++) {
                const HubDev& d = v.dev[i];
                if (!d.inSession || d.teacher) continue;
                bool reach = _reach(d);
                if (pass == 0 ? !(reach && open && !d.anonymous && !v.allInAt(d)) : reach) continue;
                if (idx && n < max) idx[n] = i;
                n++;
            }
        return n;
    }

    void _missingButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        char buf[24];
        uint8_t n = _missing(v);
        if (n)
            snprintf(buf, sizeof(buf), "Wer fehlt: %u", n);
        else
            strlcpy(buf, "Wer fehlt", sizeof(buf));
        _button(x, y, w, h, buf, Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Missing);
    }

    // Each one missing with why, the ones in reach with a button to let
    // them blink.
    void _drawMissing(const HubView& v) {
        if (!v.session || v.role != game::kHubRoleTutor) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        _title("Wer fehlt", true);
        char buf[48];
        const bool open = v.phase == game::Phase::Open;
        if (open)
            snprintf(buf, sizeof(buf), v.anonymous ? "Runde %u, anonym" : "Runde %u", v.roundNo);
        else
            snprintf(buf, sizeof(buf), "Sitzung %c", game::room::letter(v.roomColor));
        _textL(kFontSmall, kPad, kBodyY + 60, buf, _c.muted);
        const int16_t top = kBodyY + 70, bottom = _tabY - 8;
        const uint8_t rows = (uint8_t)((bottom - top) / kRowStep);
        // In Querformat two columns, Blinken narrower.
        const bool side = W > HubBoard::kWidth;
        const uint8_t cols = side ? 2 : 1, cap = (uint8_t)(rows * cols);
        const int16_t colW = (int16_t)((W - 2 * kPad - (cols - 1) * 8) / cols),
                      bw = side ? 88 : 112;
        uint8_t idx[HubView::kMaxDevs];
        uint8_t n = _missing(v, idx, HubView::kMaxDevs);
        if (!n) {
            _textL(kFontBody, kPad, top + 28,
                   open && !v.anonymous ? "Alle haben abgegeben." : "Alle sind da.", _c.text2);
            return;
        }
        const uint8_t shown = n > cap ? cap - 1 : n;
        // Down the first column, then the second.
        auto at = [&](uint8_t k, int16_t& x, int16_t& y) {
            x = (int16_t)(kPad + k / rows * (colW + 8));
            y = (int16_t)(top + k % rows * kRowStep);
        };
        int16_t x, y;
        for (uint8_t k = 0; k < shown; k++) {
            at(k, x, y);
            const HubDev& d = v.dev[idx[k]];
            const bool reach = _reach(d);
            const int16_t bx = (int16_t)(x + colW - bw);
            _badge(x + 17, y + kRowStep / 2, 13, d);
            _shortName(d, buf, sizeof(buf));
            _fitText(kFontBodyBold, buf, (int16_t)(colW - 44 - bw - 12));
            _textL(kFontBodyBold, x + 44, y + 20, buf, _c.text);
            if (reach && d.people > 1)
                snprintf(buf, sizeof(buf), "%u von %u Antworten", v.answeredAt(d), d.people);
            else
                strlcpy(buf, reach ? "noch keine Antwort" : _stateText(d), sizeof(buf));
            _textL(kFontSmall, x + 44, y + 37, buf, reach ? _c.muted : _c.accent);
            _hit((int16_t)(x - kPad), y, (int16_t)(bx - 12 - (x - kPad)), kRowStep, Act::Dev,
                 idx[k]);
            if (reach) {
                if (uint32_t left = _blinkLeft(d)) {
                    snprintf(buf, sizeof(buf), "Stopp (%lu s)", (unsigned long)left);
                    _cmdButton(bx, y + 6, bw, 34, buf, Btn::Primary,
                               _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, 0, d.mac));
                } else {
                    _cmdButton(
                        bx, y + 6, bw, 34, "Blinken", Btn::Secondary,
                        _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Identify, kIdentifyS, d.mac));
                }
            }
        }
        if (n > shown) {
            at(shown, x, y);
            snprintf(buf, sizeof(buf), "+%u weitere unter Geräte", n - shown);
            _textL(kFontSmall, x, y + 24, buf, _c.muted);
            _hit((int16_t)(x - kPad), y, (int16_t)(colW + 2 * kPad), kRowStep, Act::Zone,
                 (uint8_t)Zone::Devices);
        }
    }

    static constexpr const char* kCallText[HubSync::kCalls] = {"Zeit!", "Pause?", "Technik",
                                                               "Komm mal"};

    // The calls to the main hub, one tap each.
    void _drawCallPick(const HubView& v) {
        if (!v.session || v.role != game::kHubRoleTutor) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        char buf[40];
        snprintf(buf, sizeof(buf), "Zuruf an %s", v.mainName[0] ? v.mainName : "Haupt-Hub");
        _fitText(kFontTitle, buf, W - 2 * kPad - 48);
        _title(buf, true);
        _wrap(kFontBody, kPad, kBodyY + 64, W - 2 * kPad, 20,
              "Steht am Haupt-Hub oben, bis dort jemand tippt.", _c.muted);
        const int16_t half = (W - 2 * kPad - 8) / 2, top = kBodyY + 112;
        const int16_t bh = W > HubBoard::kWidth ? 64 : 88;  // lower in Querformat
        for (uint8_t i = 0; i < HubSync::kCalls; i++)
            _cmdButton(kPad + (i % 2) * (half + 8), top + (i / 2) * (bh + 8), half, bh,
                       kCallText[i], Btn::Secondary, _cmd(HubCmd::Kind::Call, i + 1));
    }

    // A device's help call (owner, 2026-12-15, #603) over the device strip
    // on every page, until tapped; the oldest first, "+2" for more.
    void _drawHelpBanner(const HubView& v) {
        char buf[48];
        if (v.helpAgeS >= 60)
            snprintf(buf, sizeof(buf), "%s braucht Hilfe (%u min)", v.helpName, v.helpAgeS / 60);
        else
            snprintf(buf, sizeof(buf), "%s braucht Hilfe", v.helpName);
        _fill(0, kStripY, W, kStripH, _c.wrong);
        _fill(0, kStripY, 6, kStripH, _c.accent);
        int16_t right = W - kPad - 52;
        if (v.helpCount > 1) {
            char more[8];
            snprintf(more, sizeof(more), "+%u", v.helpCount - 1);
            right -= _w(kFontLabel, more) + 8;
            _textL(kFontLabel, right, kStripY + 26, more, _c.text);
        }
        _fitText(kFontHead, buf, right - 8 - (kPad + 4));
        _textL(kFontHead, kPad + 4, kStripY + 29, buf, _c.text);
        _frame->fillRoundRect(W - kPad - 52, kStripY + 6, 52, 28, kRadius, _c.text);
        _textC(kFontLabel, W - kPad - 26, kStripY + 26, "OK", _c.wrong, 1);
        if (Hit* t = _hit(0, kStripY, W, kStripH, Act::Cmd))
            t->cmd = _cmd(HubCmd::Kind::HelpOk, 0, 0, v.helpMac);
    }

    // Main hub: the tutor hub's call over the device strip, until tapped.
    void _drawCallBanner(const HubView& v) {
        char buf[48];
        snprintf(buf, sizeof(buf), "%s: %s", v.callFrom,
                 v.call <= HubSync::kCalls ? kCallText[v.call - 1] : "");
        _fill(0, kStripY, W, kStripH, _c.accent);
        _fitText(kFontHead, buf, W - 2 * kPad - 64);
        _textL(kFontHead, kPad, kStripY + 29, buf, _c.ink);
        _frame->fillRoundRect(W - kPad - 52, kStripY + 6, 52, 28, kRadius, _c.ink);
        _textC(kFontLabel, W - kPad - 26, kStripY + 26, "OK", _c.accent, 1);
        _hit(0, kStripY, W, kStripH, Act::CallOk);
    }

    // The teachers: each with its state and a button to make it a player
    // again; below, adding one.
    void _drawTeachers(const HubView& v) {
        _title("Presenter", true);
        _textL(kFontSmall, kPad, kBodyY + 60, "Presenter treten jeder Sitzung von selbst bei.",
               _c.muted);
        // In Querformat the two buttons side by side at the bottom.
        const bool side = W > HubBoard::kWidth;
        const int16_t top = kBodyY + 70, bottom = _tabY - (side ? 60 : 112);
        int16_t y = top;
        uint8_t more = 0;
        char buf[40];
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (!d.teacher || d.state == HubDev::State::Gone) continue;
            if (y + kRowStep > bottom) {
                more++;
                continue;
            }
            _badge(kPad + 17, y + kRowStep / 2, 13, d);
            _shortName(d, buf, sizeof(buf));
            _fitText(kFontBodyBold, buf, W - 2 * kPad - 44 - 136);
            _textL(kFontBodyBold, kPad + 44, y + 20, buf, _c.text);
            _textL(kFontSmall, kPad + 44, y + 37, _stateText(d), _c.muted);
            _hit(0, y, W - kPad - 132, kRowStep, Act::Dev, i);
            bool reach = _reach(d);
            _cmdButton(W - kPad - 124, y + 6, 124, 34, "Wieder mitspielen",
                       reach ? Btn::Secondary : Btn::Off,
                       _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Role, 0, d.mac));
            y += kRowStep;
        }
        if (y == top) _textL(kFontBody, kPad, top + 28, "Kein Presenter-Buzzer", _c.text2);
        if (more) {
            snprintf(buf, sizeof(buf), "+%u weitere unter Geräte", more);
            _textL(kFontSmall, kPad, bottom - 4, buf, _c.muted);
        }
        // What the keys of a Presenter-Buzzer do (#620).
        const int16_t bw = side ? (int16_t)((W - 2 * kPad - 8) / 2) : (int16_t)(W - 2 * kPad);
        _button(kPad, _tabY - (side ? 52 : 104), bw, 44, "Tasten am Presenter-Buzzer",
                Btn::Secondary, Act::Sheet, (uint8_t)Sheet::TeacherKeys);
        _button(side ? (int16_t)(kPad + bw + 8) : kPad, _tabY - 52, bw, 44, "Presenter hinzufügen",
                Btn::Secondary, Act::Sheet, (uint8_t)Sheet::TeacherAdd);
    }

    // Pick round (owner, 2026-12-08): the card's figures on the grid the
    // devices move over, a frame per device in its colour mark. A figure
    // that belongs to a device is faded unless that device's frame is on it.
    void _drawPick(const HubView& v) {
        char buf[40];
        int16_t y = kBodyY + 26;
        _disc(kPad + 4, y - 5, 4, _c.accent);
        _label(kPad + 14, y, "FIGUREN WÄHLEN");
        snprintf(buf, sizeof(buf), "%u von %u mit Figur", v.picked, v.members);
        _textR(kFontSmall, W - kPad, y, buf, _c.muted);

        uint8_t cols = v.pickCols ? v.pickCols : 1;
        uint16_t count = v.pickCount, rows = (uint16_t)((count + cols - 1) / cols);
        int16_t s = _pickCell(cols, rows);
        if (s > 64) s = 64;
        // The disc at a pictogram size from the card (30, 20, 16 px) where it
        // leaves room for a frame.
        int16_t room = s / 2 - 4;
        int16_t r = room >= 15 ? 15 : room >= 10 ? 10 : room >= 8 ? 8 : room;
        if (r < 4) r = 4;
        // Frames 3 px wide (the holder's 4 px) with a gap to the disc.
        int16_t rOut = s / 2 < r + 6 ? s / 2 : r + 6;
        if (rOut < r + 4) rOut = r + 4;
        int16_t thin = rOut - 3, wide = rOut - 4 > r + 1 ? rOut - 4 : r + 1;
        const AaFont& f = r >= 15 ? kFontLabel : kFontSmall;
        int16_t x0 = kPad + (kPickW - cols * s) / 2, y0 = kPickTop + (kPickH - rows * s) / 2;
        for (uint16_t i = 0; i < count; i++) {
            uint8_t nr = (uint8_t)(i + 1);
            int16_t cx = x0 + (i % cols) * s + s / 2, cy = y0 + (i / cols) * s + s / 2;
            const HubDev* on[8];
            uint8_t m = 0;
            const HubDev* holder = nullptr;
            for (uint8_t k = 0; k < v.devCount; k++) {
                const HubDev& d = v.dev[k];
                if (!d.inSession) continue;
                if (d.pickAt == nr && m < 8) on[m++] = &d;
                if (d.avatar == nr) holder = &d;
            }
            _figureDisc(cx, cy, r, nr, nr, holder && holder->pickAt != nr, f);
            // Frames side by side around the place; the holder's is wider.
            float arc = 360.0f / (m ? m : 1), gap = m > 1 ? 8.0f : 0.0f;
            for (uint8_t j = 0; j < m; j++)
                _pickFrame(cx, cy, rOut, on[j] == holder ? wide : thin, j * arc + gap / 2,
                           arc - gap, on[j]->mark);
        }
        _textC(kFontSmall, W / 2, _tabY - 64, "Kreuz wählt, Mitte nimmt die Figur.", _c.muted);
        _cmdButton(kPad, _tabY - 52, W - 2 * kPad, 44, "Fertig", Btn::Primary,
                   _cmd(HubCmd::Kind::RoundClose));
    }

    // The LED colours of the marks (game::Color) on the screen.
    static uint16_t _markColour(game::Color c) {
        uint32_t rgb = game::room::screenRgb((uint8_t)c);
        return rgb == game::room::kNoScreenRgb ? _c.text : hex565(rgb);
    }

    // One device's frame: the arc from a0 over `arc` degrees in its mark's
    // colours, alternating where the mark has two.
    void _pickFrame(int16_t cx, int16_t cy, int16_t rOut, int16_t rIn, float a0, float arc,
                    uint8_t mark) {
        uint16_t ca = _markColour(game::markColorA(mark)), cb = _markColour(game::markColorB(mark));
        if (arc >= 360 && ca == cb) return _ring(cx, cy, rOut, rIn, ca);
        uint8_t n = (uint8_t)(arc / 45 + 0.5f);
        if (n < 2) n = 2;
        float step = arc / n;
        for (uint8_t k = 0; k < n; k++)
            _segment(cx, cy, rOut, rIn, a0 + k * step, a0 + (k + 1) * step, (k & 1) ? cb : ca);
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
            case game::RoundType::Votes:
                return "ABSTIMMUNG";
            default:
                return "RUNDE";
        }
    }

    // A lock as wide as a field's caret (kCaretW), centred at cx/cy.
    void _smallLock(int16_t cx, int16_t cy, uint16_t c, uint16_t ground) {
        _ring(cx, cy - 2, 4, 2, c);
        _fill(cx - 5, cy - 2, 11, 4, ground);
        _fill(cx - 4, cy - 2, 2, 3, c);
        _fill(cx + 3, cy - 2, 2, 3, c);
        _frame->fillRoundRect(cx - 5, cy + 1, 11, 8, 1, c);
    }
    void _lock(int16_t cx, int16_t cy, uint16_t c) { _lock(cx, cy, c, _c.bg); }
    // ground: the colour it is drawn on.
    void _lock(int16_t cx, int16_t cy, uint16_t c, uint16_t ground) {
        _ring(cx, cy - 7, 7, 5, c);
        _fill(cx - 8, cy - 7, 17, 9, ground);
        _fill(cx - 7, cy - 7, 2, 6, c);
        _fill(cx + 6, cy - 7, 2, 6, c);
        _frame->fillRoundRect(cx - 10, cy - 1, 21, 15, 2, c);
    }

    // The round's line: category and variant of a round the hub started or
    // the console called an Abstimmung, else its type; the round's number at
    // the right.
    // Its words from lx on; in Querformat's column the number gives way to
    // them.
    void _roundWords(const HubView& v, int16_t lx, int16_t y, char* var, uint16_t ink) {
        char no[16];
        snprintf(no, sizeof(no), "Runde %u", v.roundNo);
        const int16_t room = (int16_t)(W - kPad - lx);
        if (_w(kFontSmall, var) + 8 + _w(kFontSmall, no) <= room)
            _textR(kFontSmall, W - kPad, y, no, _c.muted);
        else
            _fitText(kFontSmall, var, room);
        _textL(kFontSmall, lx, y, var, ink);
    }
    void _roundHead(const HubView& v, int16_t y) {
        uint8_t ci = 0, vi = 0;
        if (_catOf(v.roundPreset, v.roundQuiz, ci, vi)) {
            const Cat& c = _cats()[ci];
            char up[24], var[40];
            _upper(c.name, up, sizeof(up));
            const int16_t lx = kPad + _label(kPad, y, up) + 10;
            _varText(ci, vi, v.multi, var, sizeof(var),
                     v.type == game::RoundType::Votes ? v.max : 0);
            _roundWords(v, lx, y, var, _c.text2);
        } else if ((v.roundPoll && v.type == game::RoundType::Choice) ||
                   v.type == game::RoundType::Votes) {
            // As the hub's own: Ja / Nein on Up and Down, else the answers;
            // Stimmen verteilen the votes each person has.
            const uint16_t ud = (1u << (uint8_t)game::Key::Up) | (1u << (uint8_t)game::Key::Down);
            uint8_t n = 0;
            for (game::Key k : {game::Key::Up, game::Key::Right, game::Key::Down, game::Key::Left})
                if (v.keyMask & (1u << (uint8_t)k)) n++;
            char var[16] = "Ja / Nein";
            if ((v.keyMask & 0x3E) != ud) snprintf(var, sizeof(var), "%u Antworten", n);
            if (v.type == game::RoundType::Votes) snprintf(var, sizeof(var), "%u Stimmen", v.max);
            const int16_t lx = kPad + _label(kPad, y, "ABSTIMMUNG") + 10;
            _roundWords(v, lx, y, var, _c.text2);
        } else {
            char var[2] = "";
            _roundWords(v,
                        kPad + _label(kPad, y, v.raise ? "MELDEN" : _typeName(v.type, v.keyMask)),
                        y, var, _c.text2);
        }
    }

    // x of y large inside the ring, a word below it.
    // Returns the baseline of the line below the number.
    int16_t _ringCount(const HubView& v, int16_t cx, int16_t cy, int16_t r, uint16_t x,
                       const char* word, uint16_t wc) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%u/%u", x, v.inRound());
        return _countIn(cx, cy, r, buf, word, wc);
    }

    // A count in a ring (owner, 2026-12-16): the number in the title type
    // (in a small ring the head type) and the word below it close together
    // as one block, centred in the ring. An empty word keeps its line for
    // what the caller draws there. Returns that line's baseline.
    int16_t _countIn(int16_t cx, int16_t cy, int16_t r, const char* num, const char* word,
                     uint16_t wc) {
        const AaFont& nf = r < 44 ? kFontHead : kFontTitle;
        const int16_t nh = AaText::capHeight(nf), wh = word ? AaText::capHeight(kFontSmall) : 0;
        const int16_t gap = word ? 5 : 0, top = cy - (nh + gap + wh + 1) / 2;
        _textC(nf, cx, top + nh, num, _c.text);
        const int16_t wy = top + nh + gap + wh;
        if (word && word[0]) _textC(kFontSmall, cx, wy, word, wc);
        return wy;
    }

    // ── Round: Skala, Schnellrunde, Loslassen (owner, 2026-12-15 23:21) ─────
    // As in a choice round x of y large inside the ring in the middle; below
    // it what the round gives.
    void _drawRound(const HubView& v) {
        const bool closed = v.phase == game::Phase::Closed;
        const bool race = v.type == game::RoundType::Race;
        _bar(v, true);
        const int16_t top = kBarY + _barH(v);
        const int16_t by = _tabY - 56;
        if (_cols) return _drawRoundCols(v, top, by, closed, race);
        // A Skala's bars keep their room: the closing line takes the head's.
        const bool closing = v.closesIn && v.type == game::RoundType::Scale;
        if (closing)
            _closingLine(v, kPad, top + 22, W - 2 * kPad);
        else
            _roundHead(v, top + 22);
        if (v.phase == game::Phase::Announced) {
            _textC(kFontTitle, W / 2, (top + by) / 2 + 10, "Gleich geht es los", _c.text);
        } else if (v.raise) {
            _drawRaise(v, top + 36);
        } else if (race && closed) {
            _drawRaceVerdict(v, top);
        } else {
            const int16_t rr = 48, cx = W / 2, cy = top + 44 + rr;
            _roundRing(v, cx, cy, rr, closed, false, 0);
            _ringCount(v, cx, cy, rr, v.answered,
                       closed          ? "zu"
                       : v.countdownMs ? "noch Zeit"
                       : race          ? "gedrückt"
                                       : "dabei",
                       _c.muted);
            int16_t y = cy + rr + 14;
            if (v.type == game::RoundType::Scale) {
                if (!closed && v.anonymous) {
                    _textL(kFontSmall, kPad, y + 6, "Anonym: der Stand alle 5 s", _c.accent);
                    y += 14;
                }
                _drawScale(v, kPad, y, W - 2 * kPad, by - 12 - y, cy);
            } else if (race) {
                _raceFirst(v, (y + by) / 2 + 6);
            }
            if (v.closesIn && !closing) _closingLine(v, kPad, by - 12, W - 2 * kPad);
            if (race || !closed)
                _closeRound(v, by);
            else
                _afterRound(v, by);
        }
        _dropList(v);
    }

    // Querformat: the head and what the round shows in the right column,
    // the settings and the buttons in the left one.
    void _drawRoundCols(const HubView& v, int16_t top, int16_t by, bool closed, bool race) {
        _colRight();
        _roundHead(v, kBodyY + 16);
        const int16_t y0 = kBodyY + 24, y1 = _tabY - 4;
        if (v.phase == game::Phase::Announced) {
            _textC(kFontHead, W / 2, (y0 + y1) / 2 + 8, "Gleich geht es los", _c.text);
            _colLeft();
        } else if (v.raise) {
            _drawRaise(v, y0);
        } else if (race && closed) {
            _drawRaceVerdict(v, y0);
        } else {
            const bool scale = v.type == game::RoundType::Scale;
            int16_t rr = (int16_t)((y1 - y0 - (scale ? 0 : 34)) / 2);
            rr = rr > 48 ? 48 : rr < 26 ? 26 : rr;
            const int16_t cx = scale ? kPad + rr : W / 2, cy = scale ? (y0 + y1) / 2 : y0 + 2 + rr;
            _roundRing(v, cx, cy, rr, closed, false, 0);
            _ringCount(v, cx, cy, rr, v.answered,
                       closed          ? "zu"
                       : v.countdownMs ? "noch Zeit"
                       : race          ? "gedrückt"
                                       : "dabei",
                       _c.muted);
            if (scale) {
                const int16_t sx = kPad + 2 * rr + 12;
                _drawScale(v, sx, y0 + 26, W - kPad - sx, y1 - y0 - 26, y0 + 8);
            } else if (race) {
                _raceFirst(v, cy + rr + 26);
            }
            _colLeft();
            if (v.closesIn)
                _closingLine(v, kPad, top + 18, W - 2 * kPad);
            else if (scale && !closed && v.anonymous)
                _textL(kFontSmall, kPad, top + 18, "Anonym: der Stand alle 5 s", _c.accent);
            if (race || !closed)
                _closeRound(v, by);
            else
                _afterRound(v, by);
        }
        _dropList(v);
    }

    // Melden (owner, 2026-12-15): who has the turn, then the hands up in
    // line with how long each waits, the next one marked. Tapping a hand
    // calls it on; "Alle runter" starts over with every hand down.
    // Querformat: the list in the right column, the buttons in the left.
    void _drawRaise(const HubView& v, int16_t y) {
        char buf[40];
        const bool acts = v.leads || v.role == game::kHubRoleTutor;
        if (const HubDev* d = v.byNumber(v.answering)) {
            _panel(kPad, y, W - 2 * kPad, kRowH, false);
            _fill(kPad, y, 6, kRowH, _c.right);
            _badge(kPad + 28, y + kRowH / 2, 13, *d);
            _shortName(*d, buf, sizeof(buf));
            _fitText(kFontBodyBold, buf, W - 2 * kPad - 56 - 104);
            int16_t w = _textL(kFontSmall, kPad + 50, y + 25, "DRAN ", _c.muted, 1);
            _textL(kFontBodyBold, kPad + 50 + w, y + 25, buf, _c.text);
            if (acts)
                _cmdButton(W - kPad - 96, y + 4, 92, kRowH - 8, "Fertig", Btn::Secondary,
                           _cmd(HubCmd::Kind::CallOn, 0, 0));
            y += kRowStep;
        }
        const int16_t by = _tabY - 56, bottom = _cols ? _tabY - 4 : by - 8;
        if (!v.orderCount && _cols) {
            const int16_t my = (y + bottom) / 2;
            _textC(kFontHead, W / 2, my, "Keine Hand oben", _c.text2);
            _wrap(kFontSmall, kPad, my + 22, W - 2 * kPad, 17,
                  "Großer Knopf: Hand hoch. Mitte halten: runter.", _c.muted);
        } else if (!v.orderCount) {
            _textC(kFontTitle, W / 2, y + 70, "Keine Hand oben", _c.text2);
            _textC(kFontSmall, W / 2, y + 96, "Großer Knopf: Hand hoch. Mitte halten: runter.",
                   _c.muted);
        }
        uint8_t shown = 0;
        for (uint8_t i = 0; i < v.orderCount; i++) {
            if (y + kRowH > bottom - (i + 1 < v.orderCount ? 20 : 0)) break;
            const HubDev* d = v.byNumber(v.order[i]);
            bool next = i == 0;
            _panel(kPad, y, W - 2 * kPad, kRowH, acts && _pressed(kPad, y, W - 2 * kPad, kRowH));
            if (next) _fill(kPad, y, 6, kRowH, _c.accent);
            snprintf(buf, sizeof(buf), "%u", i + 1);
            _textC(kFontHead, kPad + 22, y + 28, buf, next ? _c.accent : _c.text2);
            if (d) {
                _badge(kPad + 56, y + kRowH / 2, 13, *d);
                _shortName(*d, buf, sizeof(buf));
            } else {
                snprintf(buf, sizeof(buf), "Gerät %u", v.order[i]);
            }
            _fitText(kFontBodyBold, buf, W - 2 * kPad - 78 - 96);
            _textL(kFontBodyBold, kPad + 78, y + 26, buf, _c.text);
            uint16_t s = v.orderWaitS[i];
            if (s >= 60)
                snprintf(buf, sizeof(buf), "%u:%02u min", s / 60, s % 60);
            else
                snprintf(buf, sizeof(buf), "%u s", s);
            int16_t tw = _w(kFontBody, buf);
            _textL(kFontBody, W - kPad - 10 - tw, y + 26, buf, next ? _c.text : _c.text2);
            if (acts) {
                if (Hit* t = _hit(kPad, y, W - 2 * kPad, kRowH, Act::Cmd))
                    t->cmd = _cmd(HubCmd::Kind::CallOn, 0, v.order[i]);
            }
            y += kRowStep;
            shown++;
        }
        // HubView::kOrder hands at most; the rest wait unseen here.
        uint16_t up = v.answered > shown ? v.answered : shown;
        if (up > shown) {
            snprintf(buf, sizeof(buf), "+%u weitere", up - shown);
            _textL(kFontSmall, kPad, bottom - 2, buf, _c.muted);
        }
        _colLeft();
        if (!v.leads && v.role != game::kHubRoleTutor) {
            _weiter(v, kPad, by, W - 2 * kPad, 48, Btn::Primary);
            return;
        }
        const int16_t half = (W - 2 * kPad - 8) / 2;
        _cmdButton(kPad, by, half, 48, "Alle runter", Btn::Secondary,
                   _cmd(HubCmd::Kind::RoundStart, (uint8_t)HubPreset::Raise, 0));
        _cmdButton(kPad + half + 8, by, half, 48, "Beenden", Btn::Primary,
                   _cmd(HubCmd::Kind::RoundClose));
    }

    // "Runde schließen"; on a tutor hub beside "Wer fehlt". With the right
    // answer picked a Quizfrage resolves (owner, 2026-12-15 22:46), at
    // the hub only where Auflösung says so.
    void _closeRound(const HubView& v, int16_t by) {
        if (_clockStep(v, by, v.quizAsking ? "Auflösen" : "Schließen")) return;
        if (v.role != game::kHubRoleTutor) {
            const bool ok = game::marksResolve(v.marks);
            const bool resolves = _marks(v) && ok && v.roundQuiz;
            // Without the right answer the fields lead on (_choiceRound).
            const bool need = _marks(v) && !ok && v.roundQuiz;
            _tagRoom(v, PresenterDo::Close);
            _cmdButton(kPad, by, W - 2 * kPad, 48,
                       !resolves           ? "Runde schließen"
                       : !_resolvesHere(v) ? "Auflösen"
                                           : "Auflösen, nur am Hub",
                       need ? Btn::Secondary : Btn::Primary, _cmd(HubCmd::Kind::RoundClose));
            _buzzTag(v, PresenterDo::Close, kPad, by, W - 2 * kPad, 48);
            return;
        }
        const int16_t half = (W - 2 * kPad - 8) / 2;
        // What the main hub does with it: a Zufallsfrage and a marked answer
        // resolve.
        const bool resolves =
            v.quizAsking || (_marks(v) && v.roundQuiz && game::marksResolve(v.marks));
        _cmdButton(kPad, by, half, 48, resolves ? "Auflösen" : "Runde schließen", Btn::Primary,
                   _cmd(HubCmd::Kind::RoundClose));
        _missingButton(v, kPad + half + 8, by, half, 48);
    }

    // The open round's time and end (owner, 2026-12-21), in place of its
    // buttons at by; false: neither holds. The time waits for the reading:
    // "Zeit starten" is the step, close (the round's own word) an option.
    // Everybody has answered: it closes by itself unless it stays open.
    bool _clockStep(const HubView& v, int16_t by, const char* close) {
        const HubCmd shut = _cmd(HubCmd::Kind::RoundClose);
        if (v.clockWait) {
            const int16_t x = kPad + 116, w = W - 2 * kPad - 116;
            _cmdButton(kPad, by, 108, 48, close, Btn::Secondary, shut);
            _tagRoom(v, PresenterDo::StartTime);
            _cmdButton(x, by, w, 48, "Zeit starten", Btn::Primary,
                       _cmd(HubCmd::Kind::RoundClock, 0));
            _buzzTag(v, PresenterDo::StartTime, x, by, w, 48);
            return true;
        }
        if (!v.closesIn) return false;
        const int16_t half = (W - 2 * kPad - 8) / 2, x = kPad + half + 8;
        _cmdButton(kPad, by, half, 48, "Offen lassen", Btn::Secondary,
                   _cmd(HubCmd::Kind::RoundClock, 1));
        _tagRoom(v, PresenterDo::Close);
        _cmdButton(x, by, half, 48, close, Btn::Primary, shut);
        _buzzTag(v, PresenterDo::Close, x, by, half, 48);
        return true;
    }
    void _closingLine(const HubView& v, int16_t x, int16_t base, int16_t w) {
        char buf[64];
        snprintf(buf, sizeof(buf), "Alle haben geantwortet, schließt in %u s", v.closesIn);
        if (_w(kFontSmall, buf) > w)
            snprintf(buf, sizeof(buf), "Alle fertig, schließt in %u s", v.closesIn);
        _textL(kFontSmall, x, base, buf, _c.accent);
    }

    // After a round: with a laptop the session sheet and its next step,
    // else the same again and Weiter.
    void _afterRound(const HubView& v, int16_t y) {
        if (v.console) {
            _button(kPad, y, 108, 48, "Sitzung", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Session);
            _weiter(v, kPad + 116, y, W - 2 * kPad - 116, 48, Btn::Primary);
            return;
        }
        // A Quizfrage closed without its right answer: the fields lead on,
        // going on without one is an option; its words need the room in
        // Querformat's column.
        const bool need = v.leads && v.roundQuiz && v.type == game::RoundType::Choice && !v.rights;
        const int16_t aw = _cols && need ? 90 : 108, x = (int16_t)(kPad + aw + 8),
                      w = (int16_t)(W - kPad - x);
        // A Zufallsfrage does not come again (a Tutor-Hub).
        if (v.quizAsking)
            _button(kPad, y, aw, 48, "Sitzung", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Session);
        else
            _againButton(v, kPad, y, aw, 48);
        // Closed with answers marked, or a Zufallsfrage (a Tutor-Hub): they
        // resolve.
        if (need && (game::marksResolve(v.marks) || v.quizAsking)) {
            _tagRoom(v, PresenterDo::Close);
            _cmdButton(x, y, w, 48,
                       _resolvesHere(v) && !v.quizAsking ? "Auflösen, nur am Hub" : "Auflösen",
                       Btn::Primary, _cmd(HubCmd::Kind::RoundClose));
            _buzzTag(v, PresenterDo::Close, x, y, w, 48);
            return;
        }
        if (need) {
            const HubCmd c = v.planCount               ? _cmd(HubCmd::Kind::PlanGo)
                             : v.quizOn && !v.quizOnce ? _cmd(HubCmd::Kind::QuizNext)
                                                       : _cmd(HubCmd::Kind::Ready);
            _tagRoom(v, PresenterDo::Weiter);
            _cmdButton(x, y, w, 48, "Ohne Auflösung weiter", Btn::Secondary, c);
            _buzzTag(v, PresenterDo::Weiter, x, y, w, 48);
            return;
        }
        _weiter(v, x, y, w, 48, Btn::Primary);
    }

    // Choice, open, the hub leads (Direkt): the right answer can be marked
    // ahead; a console has its own.
    static bool _marks(const HubView& v) {
        return v.type == game::RoundType::Choice && v.phase == game::Phase::Open && v.leads &&
               !v.quizAsking;
    }

    // Race, open (#619): who was first, with the figure, as soon as one
    // pressed; an anonymous round only says that someone did.
    void _raceFirst(const HubView& v, int16_t y) {
        const HubDev* d = v.anonymous || !v.orderCount ? nullptr : v.byNumber(v.order[0]);
        if (!d) {
            _textC(kFontTitle, W / 2, y, v.answered ? "Gedrückt!" : "Wer drückt zuerst?", _c.text);
            return;
        }
        char buf[48], who[28];
        _shortName(*d, who, sizeof(who));
        snprintf(buf, sizeof(buf), "%s war zuerst", who);
        const int16_t r = 15, gap = 10;
        _fitText(kFontHead, buf, W - 2 * kPad - 2 * r - gap);
        const int16_t tw = _w(kFontHead, buf), x = (W - (2 * r + gap + tw)) / 2;
        _badge(x + r, y - AaText::capHeight(kFontHead) / 2, r, *d);
        _textL(kFontHead, x + 2 * r + gap, y, buf, _c.text);
    }

    // A device's figure large, as in the ring of a quick round (#619): the
    // disc in its colour with the pictogram in the middle; the number on
    // `ground` where there is no figure.
    void _bigFigure(int16_t cx, int16_t cy, int16_t r, const HubDev* d, uint16_t n,
                    uint16_t ground) {
        const uint16_t nr = d ? _figureNo(*d) : 0;
        const HubLook::Figure* fig = nr && _look ? _look->figure(nr) : nullptr;
        const int16_t s = 30;
        const uint8_t* icon = fig ? _look->icon(nr, (uint8_t)s) : nullptr;
        if (!icon) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%u", n);
            _disc(cx, cy, r, fig ? fig->colour : ground);
            _textC(kFontNum, cx, cy + 16, buf, fig ? fig->ink : _c.text);
            return;
        }
        _disc(cx, cy, r, fig->colour);
        // Twice the size of the 30 px pictogram.
        for (int16_t y = 0; y < 2 * s; y++)
            for (int16_t x = 0; x < 2 * s; x++)
                if (uint8_t a = icon[(y / 2) * s + x / 2])
                    _blend(cx - s + x, cy - s + y, fig->ink, (uint8_t)(a * 16 / 15));
    }

    // The arrivals of a Schnellrunde in order, each with its Urteil, the one
    // asked about in a ring: a tap asks about a player again (#589).
    void _raceRow(const HubView& v, uint16_t who, int16_t cy) {
        if (v.orderCount < 2 && !v.judged) return;
        int16_t step = (int16_t)((W - 2 * kPad) / (v.orderCount ? v.orderCount : 1));
        if (step > 44) step = 44;
        // 15: the figure shows its pictogram, below that its number.
        const int16_t r = step >= 36 ? 15 : (int16_t)(step / 2 - 3);
        const int16_t x0 = (int16_t)(W / 2 - (v.orderCount - 1) * step / 2);
        for (uint8_t i = 0; i < v.orderCount; i++) {
            const int16_t cx = (int16_t)(x0 + i * step);
            const HubDev* d = v.anonymous ? nullptr : v.byNumber(v.order[i]);
            if (_pressed(cx - step / 2, cy - 22, step, 44)) _disc(cx, cy, r + 4, _c.line2);
            _figureDisc(cx, cy, r, d ? _figureNo(*d) : 0, v.order[i], false, kFontLabel);
            if (v.order[i] == who) _ring(cx, cy, r + 4, r + 2, _c.text);
            _verdictMark(cx + r - 3, cy + r - 2, (Verdict)v.verdicts[i]);
            _hit(cx - step / 2, cy - 22, step, 44, Act::RaceAsk, i);
        }
    }

    // Race, closed: "Ist Wal richtig?" with Ja / Nein, then the result; the
    // round's head is the only heading. The arrivals below it stay to change
    // an Urteil, „Urteil zurück“ takes the last one back.
    void _drawRaceVerdict(const HubView& v, int16_t top) {
        char buf[48], who[28];
        const int16_t by = _tabY - 56;
        if (_askRound != v.round) _askWho = 0;
        const bool tight = _tight();
        const int16_t cy = _cols ? (int16_t)((top + _tabY) / 2 - 24) : top + (tight ? 68 : 100);
        const int16_t rowY = _cols ? (int16_t)(_tabY - 32) : cy + (tight ? 85 : 122);
        const uint16_t ask = _askWho ? _askWho : v.winner;
        const bool right = !_askWho && v.verdictKnown && !v.winnerWrong;
        // Rated, or nobody left to ask about.
        const auto done = [&]() {
            _raceRow(v, right ? v.winner : 0, rowY);
            _colLeft();
            if (v.judged) {
                const int16_t bw = _cols ? (int16_t)(W - 2 * kPad) : 160;
                _cmdButton((int16_t)(W / 2 - bw / 2), by - 48, bw, 40, "Urteil zurück",
                           Btn::Secondary, _cmd(HubCmd::Kind::VerdictBack));
            }
            _afterRound(v, by);
        };
        if (!ask) {
            _textC(_cols ? kFontHead : kFontTitle, W / 2, _cols ? cy : cy + 10,
                   v.orderCount ? "Niemand richtig" : "Niemand hat gedrückt", _c.text);
            return done();
        }
        const HubDev* d = v.byNumber(ask);
        if (d)
            _shortName(*d, who, sizeof(who));
        else
            snprintf(who, sizeof(who), "Nr. %u", ask);
        // The winner's figure in the ring (#619), the ring green once rated
        // right; in Jetzt groß all of it closer.
        // Querformat: the ring at the left of the right column, the words
        // beside it, the arrivals below, Nein and Ja in the left column.
        const int16_t fx = _cols ? kPad + 44 : W / 2;
        const int16_t rr = tight ? 40 : 44;
        _ring(fx, cy, rr, rr - (right ? 6 : 2),
              right                              ? _c.right
              : v.winnerWrong && ask == v.winner ? _c.wrong
                                                 : _c.text2);
        _bigFigure(fx, cy, rr - 8, d, ask, right ? _c.right : _c.bg);
        snprintf(buf, sizeof(buf), right ? "%s richtig" : "Ist %s richtig?", who);
        if (_cols)
            _wrap(kFontHead, fx + 56, cy - 4, W - kPad - fx - 56, 24, buf, _c.text);
        else
            _textC(kFontHead, W / 2, cy + (tight ? 60 : 82), buf, _c.text);
        if (right) return done();
        _raceRow(v, ask, rowY);
        _colLeft();
        int16_t half = (W - 2 * kPad - 8) / 2;
        const int16_t vy = by - (tight ? 10 : 20), vh = tight ? 58 : 68;
        _cmdButton(kPad, vy, half, vh, "Nein", Btn::Wrong, _cmd(HubCmd::Kind::Verdict, 0, ask));
        _cmdButton(kPad + half + 8, vy, half, vh, "Ja", Btn::Right,
                   _cmd(HubCmd::Kind::Verdict, 1, ask));
        // The design's Nein and Ja before the words, when the card has them
        // and the buttons the room.
        if (_cols) return;
        _symbol(HubLook::Symbol::Nein, kPad + kSymbolBig / 2 + 12, by + 14, kSymbolBig, _c.text);
        _symbol(HubLook::Symbol::Ja, kPad + half + 8 + kSymbolBig / 2 + 12, by + 14, kSymbolBig,
                _c.text);
    }

    // ── Quiz mode ────────────────────────────────────────────────────────────
    // Kinder / Jugend / Normal / Hardcore as segments, each as wide as its
    // name needs; the active one amber.
    void _levelSwitch(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h,
                      const AaFont& f0) {
        int16_t need[kQuizLevels], sum = 0;
        auto measure = [&](const AaFont& f) {
            sum = 0;
            for (uint8_t i = 0; i < kQuizLevels; i++)
                sum += need[i] = _w(f, quizLevelName((uint8_t)kQuizLevelOrder[i]));
        };
        measure(f0);
        const AaFont& f = sum + 8 * kQuizLevels <= w ? f0 : kFontSmall;
        measure(f);
        const int16_t extra = (int16_t)((w - sum) / kQuizLevels);
        int16_t sx = x;
        for (uint8_t i = 0; i < kQuizLevels; i++) {
            const uint8_t l = (uint8_t)kQuizLevelOrder[i];
            const int16_t sw =
                i + 1 == kQuizLevels ? (int16_t)(x + w - sx) : (int16_t)(need[i] + extra);
            bool on = v.quizLevel == l;
            bool down = _pressed(sx, y, sw, h);
            _fill(sx, y, sw, h, on ? _c.accent : down ? _c.line2 : _c.panel);
            _rect(sx, y, sw, h, on ? _c.accent : _c.line2);
            _textC(f, sx + sw / 2, y + (h + AaText::capHeight(f)) / 2, quizLevelName(l),
                   on ? _c.ink : _c.text2);
            if (!on) {
                Hit* t = _hit(sx, y, sw, h, Act::Cmd);
                if (t) t->cmd = _cmd(HubCmd::Kind::QuizLevel, l);
            }
            sx += sw;
        }
    }

    // The categories the Zufallsfragen come from now.
    static const HubView::QuizCat& _quizCatOf(const HubView& v) {
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) return v.quizCats[i];
        return v.quizAll;
    }
    // Why there is no Zufallsfrage: the SD-Karte has none for the level (an
    // older catalog knows no Jugend), or all are played.
    static const char* _noQuestion(const HubView& v) {
        if (!quizLevelYoung(v.quizLevel) || _quizCatOf(v).total)
            return "Alle Fragen dieser Auswahl sind gespielt.";
        const bool kids = v.quizLevel == (uint8_t)QuizLevel::Kinder;
        if (v.quizAll.total)
            return kids ? "In dieser Kategorie sind keine Kinderfragen."
                        : "In dieser Kategorie sind keine Jugendfragen.";
        return kids ? "Auf dieser SD-Karte sind keine Kinderfragen."
                    : "Auf dieser SD-Karte sind keine Jugendfragen.";
    }
    // Then the step: played questions come free, else other categories.
    void _emptyStep(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        if (_quizCatOf(v).total)
            _confirmButton(x, y, w, h, "Fragen freigeben", Btn::Primary,
                           _cmd(HubCmd::Kind::QuizReset, v.quizCat));
        else
            _button(x, y, w, h, "Auswahl ändern", Btn::Primary, Act::Sheet, (uint8_t)Sheet::Quiz);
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
                if (!n) {
                    // A word wider than the line: one line, cut.
                    char cut[208];
                    strlcpy(cut, s, sizeof(cut) - 3);
                    _fitText(*fonts[k], cut, w);
                    const int16_t base = y + AaText::capHeight(*fonts[k]);
                    if (centre)
                        _textC(*fonts[k], x + w / 2, base, cut, c);
                    else
                        _textL(*fonts[k], x, base, cut, c);
                    return lineH[k];
                }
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

    void _drawQuiz(const HubView& v) {
        char buf[48];
        const QuizQuestion* q = v.quizQ;
        const int16_t by = _tabY - 56;
        const bool asking = v.quizAsking && q;
        if (!asking && v.quizOffer && q) return _drawQuizOffer(v, *q);
        // Row 1: what it is, the level switch. In Jetzt groß (owner,
        // 2026-12-19, the zones) an asked question keeps the room: the
        // category beside it, the round's number at the right as for every
        // round (one count, owner, 2026-12-19), the level in Ablauf's box.
        const bool tight = asking && _tight();
        if (asking && tight)
            strlcpy(buf, "ZUFALLSFRAGE", sizeof(buf));
        else if (asking)
            snprintf(buf, sizeof(buf), "RUNDE %u", v.roundNo);
        else
            snprintf(buf, sizeof(buf), "QUIZ");
        const bool closing = asking && v.closesIn;
        if (closing) _closingLine(v, kPad, kBodyY + 20, W - 2 * kPad - (tight ? 64 : 0));
        const int16_t lw = closing ? 0 : _label(kPad, kBodyY + (tight ? 20 : 24), buf);
        if (!asking && _cols) return _quizWaitCols(v, by);
        if (!tight && !closing) _levelSwitch(v, W - kPad - 192, kBodyY + 6, 192, 26, kFontSmall);
        const char* catName = "Alle Kategorien";
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) catName = v.quizCats[i].name;

        if (!asking) {
            _textL(kFontTitle, kPad, kBodyY + 82, catName, _c.text);
            if (v.quizEmpty) {
                _wrap(kFontBody, kPad, kBodyY + 112, W - 2 * kPad, 22, _noQuestion(v), _c.text2);
                _emptyStep(v, kPad + 116, by, W - 2 * kPad - 116, 48);
            } else {
                snprintf(buf, sizeof(buf), "%u", v.present);
                int16_t nx = kPad + _textL(kFontHuge, kPad - 2, kBodyY + 196, buf, _c.text) + 6;
                _textL(kFontHead, nx, kBodyY + 160, "dabei", _c.text);
                if (v.login)
                    _textL(kFontSmall, nx, kBodyY + 184, "Wer mitspielt: Großer Knopf", _c.muted);
                _cmdButton(kPad + 116, by, W - 2 * kPad - 116, 48,
                           v.quizNo ? "Nächste Frage" : "Erste Frage", Btn::Primary,
                           _cmd(HubCmd::Kind::QuizNext));
            }
            // Quiz beenden sits on the session sheet (owner, 2026-12-19).
            _button(kPad, by, 108, 48, "Sitzung", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Session);
            return;
        }

        const bool closed = v.phase == game::Phase::Closed;
        const bool resolved = closed && (v.rights & 0x0F);
        if (tight && !closing) {
            char cat[40];
            strlcpy(cat, q->category, sizeof(cat) - 3);
            _roundWords(v, (int16_t)(kPad + lw + 10), kBodyY + 20, cat, _c.muted);
        } else if (tight) {
            char none[2] = "";
            _roundWords(v, kPad, kBodyY + 20, none, _c.muted);
        } else {
            _textL(kFontSmall, kPad, kBodyY + 48, q->category, _c.muted);
        }
        // Once resolved, the question offered next below (owner, 2026-12-15:
        // in sight before Weiter), with Überspringen; the question, already
        // read out, then takes less room. In Jetzt groß Ablauf shows it.
        const bool next = !tight && closed && v.nextQ && _nextRandom(v);
        static const AaFont* const kQ[3] = {&kFontHead, &kFontBodyBold, &kFontSmall};
        static const int16_t kQH[3] = {25, 20, 16};
        // Querformat: the question over the buttons in the left column, the
        // answers around the ring in the right one.
        int16_t y0 = kBodyY + (tight ? 30 : 56);
        const int16_t qh = resolved ? 32 : 62;
        y0 += _textBox(q->question, kPad, y0, W - 2 * kPad,
                       _cols && by - 8 - y0 < qh ? by - 8 - y0 : qh, _c.text, false,
                       resolved ? kQ + 2 : kQ, resolved ? kQH + 2 : kQH, resolved ? 1 : 3);
        // Once resolved, the catalog's solution under it.
        const int16_t sh = _cols && by - 8 - y0 < 32 ? by - 8 - y0 : 32;
        if (resolved && q->solution[0] && sh >= 16) {
            static const AaFont* const kSol[1] = {&kFontSmall};
            static const int16_t kSolH[1] = {16};
            y0 += 4 + _textBox(q->solution, kPad, y0 + 4, W - 2 * kPad, sh, _c.rightHi, false, kSol,
                               kSolH, 1);
        }
        const int16_t ny = by - 66;
        _colRight();
        if (_cols)
            _quizCross(v, *q, kBodyY + 6, _tabY - 4, true);
        else
            _quizCross(v, *q, y0 + 8, next ? ny - 6 : by - 8, true);
        _colLeft();

        if (!closed && _clockStep(v, by, "Auflösen")) return;
        if (!closed && v.role == game::kHubRoleTutor) return _closeRound(v, by);
        // Closed by the time or since everybody has answered: the right
        // answer still comes.
        if (!closed || !resolved) {
            // Auflösen alone: Quiz beenden sits on the session sheet (owner,
            // 2026-12-19, from the Bedientest).
            _tagRoom(v, PresenterDo::Close);
            _cmdButton(kPad, by, W - 2 * kPad, 48, "Auflösen", Btn::Primary,
                       _cmd(HubCmd::Kind::RoundClose));
            _buzzTag(v, PresenterDo::Close, kPad, by, W - 2 * kPad, 48);
            return;
        }
        if (next) _nextPreview(v, *v.nextQ, ny, by - 4);
        // The session sheet ends the quiz; Weiter asks the question shown
        // below, starts the flow's next step or goes back.
        _button(kPad, by, 108, 48, "Sitzung", Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Session);
        _weiter(v, kPad + 116, by, W - 2 * kPad - 116, 48, Btn::Primary);
    }

    // The quiz between two questions in Querformat: its category and the
    // buttons left, the level and who is there right.
    void _quizWaitCols(const HubView& v, int16_t by) {
        char buf[48];
        const char* catName = "Alle Kategorien";
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) catName = v.quizCats[i].name;
        strlcpy(buf, catName, sizeof(buf));
        _fitText(kFontTitle, buf, W - 2 * kPad);
        _textL(kFontTitle, kPad, kBodyY + 60, buf, _c.text);
        if (v.quizEmpty) {
            _wrap(kFontSmall, kPad, kBodyY + 82, W - 2 * kPad, 17, _noQuestion(v), _c.text2);
            _emptyStep(v, kPad + 116, by, W - 2 * kPad - 116, 48);
        } else {
            _cmdButton(kPad + 116, by, W - 2 * kPad - 116, 48,
                       v.quizNo ? "Nächste Frage" : "Erste Frage", Btn::Primary,
                       _cmd(HubCmd::Kind::QuizNext));
        }
        _button(kPad, by, 108, 48, "Sitzung", Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Session);
        _colRight();
        _levelSwitch(v, kPad, kBodyY + 6, W - 2 * kPad, 26, kFontSmall);
        snprintf(buf, sizeof(buf), "%u", v.present);
        const int16_t base = _tabY - 16;
        const int16_t nx = kPad + _textL(kFontHuge, kPad - 2, base, buf, _c.text) + 6;
        _textL(kFontHead, nx, base - 36, "dabei", _c.text);
        if (v.login) _textL(kFontSmall, nx, base - 12, "Wer mitspielt: Großer Knopf", _c.muted);
        _colLeft();
    }

    // A Zufallsfrage's answers around the ring (owner, 2026-12-17: as in the
    // other rounds), from y0 to y1: each field with its key, its answer and
    // its count, the figures that chose it lined up in it. Up and down span
    // the width, the figures beside the answer, then in rows; right and left
    // stand beside the ring, the answer below the key, the figures below
    // it. Before it is asked the ring counts who is there.
    void _quizCross(const HubView& v, const QuizQuestion& q, int16_t y0, int16_t y1, bool asked) {
        char buf[96];
        const bool closed = asked && v.phase == game::Phase::Closed;
        const bool resolved = closed && (v.rights & 0x0F);
        uint8_t slotOf[5] = {};
        for (uint8_t k = 1; k <= q.count && k <= 4; k++) slotOf[quizSlot(q.count, k)] = k;
        const bool sides = slotOf[2] || slotOf[4];
        uint16_t cnt[4] = {}, need[4] = {};
        if (asked)
            for (uint8_t d = 0; d < 4; d++)
                if (slotOf[d + 1]) cnt[d] = _count(v, (uint8_t)(d + 1));
        if (asked && !v.anonymous)
            for (uint8_t i = 0; i < v.players(); i++) {
                const HubDev& d = v.dev[i];
                if (d.inSession && d.answered && d.value >= 1 && d.value <= 4) need[d.value - 1]++;
            }
        const int16_t x0 = kPad, x1 = W - kPad, cx = W / 2, kh = 28, all = y1 - y0;
        // Up and down first: their answer and the figures that fit beside
        // it; where more chose it, one row is kept for them. Right and left
        // then take the middle row up to what is left, up and down the rest.
        // The figures 20 px while all fit, else 16 px.
        struct Box {
            int16_t x, y, w, h;
            int16_t lx, l1;  // line 1: where its figures start, how many fit
            uint8_t cols, rows, lines;
            uint16_t room;
        };
        Box bx[4] = {};
        int16_t fr = 10, mid = 0, rr = 26, cy = 0;
        for (;;) {
            const int16_t p = 2 * fr + 4;
            int16_t keep[4] = {}, want[4] = {};
            for (uint8_t d = 0; d < 4; d += 2) {
                const uint8_t k = slotOf[d + 1];
                if (!k) continue;
                Box& b = bx[d];
                b = Box{};
                snprintf(buf, sizeof(buf), "%u", cnt[d]);
                const int16_t cw = (asked ? _w(kFontHead, buf) + 10 : 0) +
                                   (resolved && ((v.rights >> d) & 1) ? 24 : 0);
                b.x = x0, b.w = x1 - x0;
                strlcpy(buf, q.answers[k - 1], sizeof(buf));
                _fitText(kFontLabel, buf, b.w - 30 - cw);
                b.lx = b.x + 30 + _w(kFontLabel, buf) + 8;
                const int16_t end = b.x + b.w - 6 - cw;
                b.l1 = end > b.lx ? (end - b.lx) / p : 0;
                b.cols = (uint8_t)((b.w - 2 * kFieldPad) / p);
                const uint16_t rest = need[d] > (uint16_t)b.l1 ? need[d] - b.l1 : 0;
                const int16_t rows = (int16_t)((rest + b.cols - 1) / b.cols);
                keep[d] = kh + kFieldGap + (rows ? p + kFieldPad : 0);
                want[d] = kh + kFieldGap + (rows ? rows * p + kFieldPad : 0);
            }
            const int16_t room = all - keep[0] - keep[2];  // the middle row at most
            rr = room / 2;
            if (rr > 40) rr = 40;
            if (rr < 26) rr = 26;
            const int16_t sw = cx - rr - kFieldGap - x0;
            bool fits = true;
            mid = 2 * rr;
            for (uint8_t d = 1; d < 4; d += 2) {
                const uint8_t k = slotOf[d + 1];
                if (!k) continue;
                Box& b = bx[d];
                b = Box{};
                b.w = sw, b.x = d == 1 ? x1 - sw : x0;
                uint16_t at[2], len[2];
                b.lines = _wrap(kFontSmall, q.answers[k - 1], b.w - 12, 2, at, len);
                if (!b.lines) b.lines = 2;
                const int16_t th = 22 + b.lines * 14 + 2;
                b.cols = (uint8_t)((b.w - 2 * kFieldPad) / p);
                const int16_t rows = room > th + kFieldPad ? (room - th - kFieldPad) / p : 0;
                b.rows = (uint8_t)(need[d] ? (need[d] + b.cols - 1) / b.cols : 0);
                if (b.rows > rows) b.rows = (uint8_t)rows;
                b.room = (uint16_t)(b.rows * b.cols);
                b.h = th + (b.rows ? b.rows * p + kFieldPad : 0);
                if (b.h > mid) mid = b.h;
                fits = fits && b.room >= need[d];
            }
            // Up and down: what they want, else what is left; the whole
            // block centred between y0 and y1.
            int16_t left = all - mid, band[4] = {};
            band[0] = want[0] < left - keep[2] ? want[0] : left - keep[2];
            band[2] = want[2] < left - band[0] ? want[2] : left - band[0];
            const int16_t top = y0 + (left - band[0] - band[2]) / 2;
            cy = top + band[0] + mid / 2;
            for (uint8_t d = 0; d < 4; d++) {
                if (!slotOf[d + 1]) continue;
                Box& b = bx[d];
                if (d == 1 || d == 3) {
                    b.y = cy - b.h / 2;
                    continue;
                }
                const int16_t h = band[d] - kFieldGap;
                const int16_t rows = h > kh + kFieldPad ? (h - kh - kFieldPad) / p : 0;
                const uint16_t rest = need[d] > (uint16_t)b.l1 ? need[d] - b.l1 : 0;
                b.rows = (uint8_t)(rest ? (rest + b.cols - 1) / b.cols : 0);
                if (b.rows > rows) b.rows = (uint8_t)rows;
                b.room = (uint16_t)(b.l1 + b.rows * b.cols);
                b.h = kh + (b.rows ? b.rows * p + kFieldPad : 0);
                b.y = d == 0 ? cy - mid / 2 - kFieldGap - b.h : cy + mid / 2 + kFieldGap;
                fits = fits && b.room >= need[d];
            }
            if (fits || fr == 8) break;
            fr = 8;
        }
        const int16_t p = 2 * fr + 4;
        if (asked) _ansAt(0, cx, cy);
        for (uint8_t d = 0; d < 4; d++) {
            const uint8_t k = slotOf[d + 1];
            if (!k) continue;
            const Box& b = bx[d];
            const uint8_t value = (uint8_t)(d + 1);
            if (asked) _ansAt(value, (int16_t)(b.x + b.w / 2), (int16_t)(b.y + b.h / 2));
            const bool right = resolved && ((v.rights >> d) & 1);
            const bool other = resolved && !right;
            const bool row = d == 0 || d == 2;
            _frame->fillRoundRect(b.x, b.y, b.w, b.h, kRadius, right ? _c.right : _c.panel);
            const uint16_t keyCol = right ? _c.text : other ? _c.grey : _keyCol[d];
            const int16_t ky = b.y + (row ? kh / 2 : 13);
            _tri(b.x + 15, ky, d, 11, keyCol);
            int16_t cr = b.x + b.w - 8;
            if (asked) {
                snprintf(buf, sizeof(buf), "%u", cnt[d]);
                _textR(kFontHead, cr, ky + 8, buf, other ? _c.muted : _c.text);
                cr -= _w(kFontHead, buf) + 8;
            }
            if (right) {
                _rightMark(cr - 8, ky, 12, _c.text);
                cr -= 24;
            }
            const uint16_t tc = other ? _c.muted : _c.text;
            if (row) {
                strlcpy(buf, q.answers[k - 1], sizeof(buf));
                _fitText(kFontLabel, buf, cr - b.x - 30);
                _textL(kFontLabel, b.x + 30, ky + AaText::capHeight(kFontLabel) / 2, buf, tc);
            } else {
                static const AaFont* const kA[1] = {&kFontSmall};
                static const int16_t kAH[1] = {14};
                _textBox(q.answers[k - 1], b.x + 6, b.y + 24, b.w - 12, b.lines * 14, tc, false, kA,
                         kAH, 1);
            }
            // The figures in their answer's colour; after the resolution the
            // right ones green, the others faded.
            for (uint16_t i = 0, n = 0; i < v.players() && n < b.room; i++) {
                const HubDev& dv = v.dev[i];
                if (!dv.inSession || !dv.answered || dv.value != value || v.anonymous) continue;
                int16_t sx, sy;
                if (row && n < (uint16_t)b.l1) {
                    sx = b.lx + p / 2 + n * p, sy = ky;
                } else {
                    const uint16_t m = row ? n - b.l1 : n;
                    const int16_t top = row ? b.y + kh : b.y + 22 + b.lines * 14 + 2;
                    sx = b.x + kFieldPad + p / 2 + (m % b.cols) * p;
                    sy = top + p / 2 + (m / b.cols) * p;
                }
                if (n + 1 == b.room && need[d] > b.room) {
                    snprintf(buf, sizeof(buf), "+%u", need[d] - n);
                    _textC(kFontLabel, sx, sy + AaText::capHeight(kFontLabel) / 2, buf,
                           right ? _c.text : _c.muted);
                    break;
                }
                _playerDisc(sx, sy, fr, dv, other, fr > 8 ? kFontLabel : kFontSmall,
                            right   ? _c.rightHi
                            : other ? _c.grey
                                    : _keyCol[d]);
                n++;
            }
        }
        // The middle: x of y inside the ring; before the question who is there.
        _disc(cx, cy, rr + 2, _c.bg);
        if (!asked) {
            _ring(cx, cy, rr, rr - 6, _c.line2);
            _texture(cx, cy, rr, rr - 6);
            snprintf(buf, sizeof(buf), "%u", v.present);
            _countIn(cx, cy, rr, buf, "dabei", _c.muted);
            return;
        }
        const uint16_t good = resolved ? v.rightCount() : 0;
        _roundRing(v, cx, cy, rr, closed, resolved, good);
        _ringCount(v, cx, cy, rr, resolved ? good : v.answered,
                   resolved        ? "richtig"
                   : closed        ? "zu"
                   : v.countdownMs ? "noch Zeit"
                                   : "dabei",
                   resolved ? _c.rightHi : _c.muted);
    }

    // The flow's next step is a Zufallsfrage: the one offered next.
    static bool _nextRandom(const HubView& v) {
        return v.planCount ? v.plan[0] == kHubPlanRandom : v.quizOn && !v.quizOnce;
    }

    // The question offered next in a box from y0 to y1: its category, its
    // text in one or two lines (only on this hub), Überspringen.
    void _nextPreview(const HubView& v, const QuizQuestion& q, int16_t y0, int16_t y1) {
        const int16_t x = kPad, w = W - 2 * kPad, h = y1 - y0, bw = 104;
        _fill(x, y0, w, h, _c.panel);
        _frameRect(x, y0, w, h, _c.line2);
        const int16_t lx = x + 8 + _label(x + 8, y0 + 16, "ALS NÄCHSTES", _c.accent) + 8;
        char buf[48];
        strlcpy(buf, q.category, sizeof(buf));
        _fitText(kFontSmall, buf, x + w - bw - 10 - lx);
        _textL(kFontSmall, lx, y0 + 16, buf, _c.text2);
        if (v.operating) {
            snprintf(buf, sizeof(buf), "Runde %u", v.roundNo + 1);
            _textL(kFontBodyBold, x + 8, y0 + 38, buf, _c.text);
        } else {
            static const AaFont* const kQ[1] = {&kFontSmall};
            static const int16_t kQH[1] = {16};
            _textBox(q.question, x + 8, y0 + 22, w - bw - 22, h - 26, _c.text, false, kQ, kQH, 1);
        }
        _cmdButton(x + w - bw - 6, y0 + (h - 32) / 2, bw, 32, "Überspringen", Btn::Secondary,
                   _cmd(HubCmd::Kind::QuizSkip));
    }

    // Ready between two questions (owner, 2026-12-08): the question offered
    // next with its answers, the time per question; the teacher device's
    // Left and Right offer another one, Buzz asks it.
    void _drawQuizOffer(const HubView& v, const QuizQuestion& q) {
        char buf[48];
        const int16_t by = _tabY - 56;
        // In Jetzt groß (owner, 2026-12-19, the zones) the level sits in
        // Ablauf's box, the category beside the number, the question in two
        // lines at most.
        const bool tight = _tight();
        // The settings line stands on another page: say here that the round
        // will be anonymous, before what is still open.
        const char* anon = !v.anonLevel ? nullptr : v.anonLevel == 2 ? "Hardware-anonym" : "Anonym";
        const int16_t lw = _label(kPad, kBodyY + (tight ? 20 : 24),
                                  tight && _cols && v.anonLevel == 2 ? "FRAGE" : "ZUFALLSFRAGE");
        if (!tight) _levelSwitch(v, W - kPad - 192, kBodyY + 6, 192, 26, kFontSmall);
        const HubView::QuizCat* cat = &v.quizAll;
        for (uint8_t i = 0; i < v.quizCatCount; i++)
            if (v.quizCats[i].id == v.quizCat) cat = &v.quizCats[i];
        char open[24];
        snprintf(open, sizeof(open), "noch %u offen", cat->open);
        const int16_t ly = kBodyY + (tight ? 20 : 48);
        const int16_t aw = anon ? _w(kFontSmall, anon) + 10 : 0;
        int16_t rx = W - kPad;
        if (!anon || rx - _w(kFontSmall, open) - 10 - aw >= (tight ? kPad + lw : kPad - 10)) {
            _textR(kFontSmall, rx, ly, open, _c.muted);
            rx = (int16_t)(rx - _w(kFontSmall, open) - 10);
        }
        if (anon) _textR(kFontSmall, rx, ly, anon, _c.accent);
        rx = (int16_t)(rx - aw);
        strlcpy(buf, q.category, sizeof(buf));
        const int16_t cx = tight ? kPad + lw + 10 : kPad;
        if (rx - cx > 30) {
            _fitText(kFontSmall, buf, rx - cx);
            _textL(kFontSmall, cx, ly, buf, _c.muted);
        }
        if (v.operating) {
            // Bediener look on (#573): category and number only.
            snprintf(buf, sizeof(buf), "Runde %u", v.roundNo + 1);
            _textL(kFontTitle, kPad, kBodyY + 92, buf, _c.text);
            _wrap(kFontBody, kPad, kBodyY + 124, W - 2 * kPad, 22,
                  "Die Bediener:innen sind dran. Die Frage zeigt der Hub, sobald sie läuft.",
                  _c.text2);
        } else if (_cols) {
            // The question left over the time, its answers right.
            static const AaFont* const kQ[2] = {&kFontBodyBold, &kFontSmall};
            static const int16_t kQH[2] = {20, 16};
            const int16_t qy = kBodyY + 28;
            const int16_t qh = by - 36 - qy;
            _textBox(q.question, kPad, qy, W - 2 * kPad, qh, _c.text, false, kQ, kQH, 2);
            _colRight();
            _quizCross(v, q, kBodyY + 6, _tabY - 4, false);
            _colLeft();
        } else {
            _quizOfferCross(v, q, by - (tight ? 34 : 38), tight);
        }
        // Time per question, for every question until changed; with one,
        // beside it, whether it starts nach dem Vorlesen.
        const int16_t th = tight ? 22 : 24, ty = by - (tight ? 28 : 30);
        const int16_t sw = !v.quizSeconds ? 0 : _cols ? 62 : 100, sx = sw && _cols ? 0 : 42;
        if (sx) _label(kPad, by - (tight ? 11 : 12), "ZEIT");
        _timeSwitch(v, kPad + sx, ty, W - 2 * kPad - sx - (sw ? sw + 4 : 0), th);
        if (sw) _readSwitch(v, W - kPad - sw, ty, sw, th);
        // Quiz beenden sits on the session sheet (the header opens it).
        _cmdButton(kPad, by, 108, 48, "Überspringen", Btn::Secondary, _cmd(HubCmd::Kind::QuizSkip));
        _cmdButton(kPad + 116, by, W - 2 * kPad - 116, 48, "Frage stellen", Btn::Primary,
                   _cmd(v.planCount ? HubCmd::Kind::PlanGo : HubCmd::Kind::QuizNext));
    }

    // The question offered with its answers around the ring as the round
    // will show them; the ring counts who is there.
    void _quizOfferCross(const HubView& v, const QuizQuestion& q, int16_t y1, bool tight = false) {
        static const AaFont* const kQ[3] = {&kFontHead, &kFontBodyBold, &kFontSmall};
        static const int16_t kQH[3] = {25, 20, 16};
        const int16_t qy = kBodyY + (tight ? 28 : 56);
        const int16_t y0 =
            qy + _textBox(q.question, kPad, qy, W - 2 * kPad, tight ? 44 : 62, _c.text, false,
                          tight ? kQ + 1 : kQ, tight ? kQH + 1 : kQH, tight ? 2 : 3);
        _quizCross(v, q, y0 + (tight ? 6 : 8), y1, false);
    }

    // "nach dem Vorlesen" on and off beside the quiz's time.
    void _readSwitch(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        const bool on = v.readFirst, down = _pressed(x, y, w, h);
        _fill(x, y, w, h, on ? _c.accent : down ? _c.line2 : _c.panel);
        _rect(x, y, w, h, on ? _c.accent : _c.line2);
        _textC(kFontSmall, x + w / 2, y + (h + AaText::capHeight(kFontSmall)) / 2,
               w < 90 ? "Vorlesen" : "nach Vorlesen", on ? _c.ink : _c.text2);
        if (Hit* t = _hit(x, y, w, h, Act::Cmd))
            t->cmd = _cmd(HubCmd::Kind::RoundSet, 4, on ? 0 : 1);
    }

    void _timeSwitch(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        static const char* kNames[4] = {"ohne", "15 s", "30 s", "60 s"};
        int16_t seg = w / 4;
        for (uint8_t i = 0; i < 4; i++) {
            int16_t sx = x + i * seg, sw = i == 3 ? w - 3 * seg : seg;
            bool on = v.quizSeconds == kTimes[i];
            bool down = _pressed(sx, y, sw, h);
            _fill(sx, y, sw, h, on ? _c.accent : down ? _c.line2 : _c.panel);
            _rect(sx, y, sw, h, on ? _c.accent : _c.line2);
            _textC(kFontSmall, sx + sw / 2, y + (h + AaText::capHeight(kFontSmall)) / 2, kNames[i],
                   on ? _c.ink : _c.text2);
            if (!on) {
                Hit* t = _hit(sx, y, sw, h, Act::Cmd);
                if (t) t->cmd = _cmd(HubCmd::Kind::QuizTime, (uint8_t)kTimes[i]);
            }
        }
    }

    // Without a catalog, also for who borrowed the hub.
    static constexpr const char* kOwnAsk =
        "Eigene Fragen gehen trotzdem: In der Sitzung „Aktion wählen“ tippen, dann bei Frage auf "
        "„Starten“. Du fragst laut, der Hub zählt die Antworten.";

    // Quizmodus: level, then a category; it starts at once.
    void _drawQuizPick(const HubView& v) {
        char buf[64];
        // In a running quiz it picks the categories of the questions to come
        // (Regie, owner 2026-12-12).
        _title(v.quizOn || _big == Zone::Flow ? "Erlaubte Kategorien" : "Zufallsquiz", true);
        // The group also in the hub's own session: its folder moves along
        // (owner, 2026-12-15).
        // In Querformat the level beside the group, and three columns of
        // cells.
        const bool side = W > HubBoard::kWidth;
        const int16_t half = (int16_t)((W - 2 * kPad - 8) / 2);
        _groupLine(v, kBodyY + 52, !v.session || v.leads, side ? half : 0);
        const int16_t dy = side ? 0 : kRowStep;
        if (side)
            _levelSwitch(v, (int16_t)(kPad + half + 8), kBodyY + 55, half, 34, kFontLabel);
        else
            _levelSwitch(v, kPad, kBodyY + 52 + dy, W - 2 * kPad, 34, kFontLabel);
        const int16_t listY = kBodyY + 116 + dy;
        switch (v.quizState) {
            case 0:
                if (v.cardAtLaptop) {
                    _textL(kFontBody, kPad, kBodyY + 116 + dy, "Die SD-Karte ist am Laptop.",
                           _c.text2);
                    _textL(kFontSmall, kPad, kBodyY + 138 + dy,
                           "Dort auswerfen, dann liest der Hub", _c.muted);
                    _textL(kFontSmall, kPad, kBodyY + 156 + dy, "die Fragen.", _c.muted);
                    return;
                }
                _textL(kFontBody, kPad, kBodyY + 116 + dy, "Keine SD-Karte im Hub.", _c.text2);
                _wrap(kFontSmall, kPad, kBodyY + 138 + dy, W - 2 * kPad, 18, kOwnAsk, _c.muted);
                return;
            case 1:
                snprintf(buf, sizeof(buf), "Fragen werden gelesen (%u von %u)", v.quizFilesDone,
                         v.quizFiles);
                _textL(kFontBody, kPad, kBodyY + 116 + dy, buf, _c.text2);
                return;
            case 3:
                _textL(kFontBody, kPad, kBodyY + 116 + dy, "Auf der SD-Karte sind keine Fragen.",
                       _c.text2);
                _wrap(kFontSmall, kPad, kBodyY + 138 + dy, W - 2 * kPad, 18, kOwnAsk, _c.muted);
                return;
            default:
                break;
        }
        const bool young = quizLevelYoung(v.quizLevel);
        bool youngEmpty = false, allPlayed = v.quizAll.total && !v.quizAll.open;
        for (uint8_t i = 0; i < v.quizCatCount; i++) {
            if (young && v.quizCats[i].total == 0) youngEmpty = true;
            if (v.quizCats[i].total && !v.quizCats[i].open) allPlayed = true;
        }
        _textL(kFontSmall, kPad, kBodyY + 106 + dy,
               young && !v.quizAll.total ? _noQuestion(v)
               : youngEmpty              ? v.quizLevel == (uint8_t)QuizLevel::Kinder
                                               ? "Grau: Kategorie ohne Kinderfragen."
                                               : "Grau: Kategorie ohne Jugendfragen."
               : allPlayed               ? "Bei 0 ist alles gespielt, Antippen gibt frei."
               : v.quizOn                ? "Antippen wählt, woher die Fragen kommen."
                                         : "Antippen startet das Quiz. Zahl = neue Fragen",
               _c.muted);
        // Columns of cells; "Alle Kategorien" first, then the regular
        // categories, then a row "Bonus" and the Bonus categories (#592).
        const uint8_t cols = side ? 3 : 2;
        const int16_t cellH = 32, colW = (int16_t)((W - 2 * kPad - 8 * (cols - 1)) / cols);
        const uint8_t perPage = side ? 9 : 8;
        uint8_t regular = 0;
        while (regular < v.quizCatCount && !v.quizCats[regular].bonus) regular++;
        const uint8_t bonusCount = (uint8_t)(v.quizCatCount - regular);
        // Slots: 0 "Alle", 1..regular the regular ones; the Bonus row starts
        // a row of its own and takes all its cells.
        uint8_t headAt = bonusCount ? (uint8_t)((regular + cols) / cols * cols) : 0xFF;
        // Not alone in the last row of a page: with its categories on the next.
        if (bonusCount && headAt % perPage == perPage - cols) headAt = (uint8_t)(headAt + cols);
        const uint16_t slots = bonusCount ? headAt + cols + bonusCount : regular + 1;
        uint8_t pages = (uint8_t)((slots + perPage - 1) / perPage);
        if (_quizPage >= pages) _quizPage = 0;
        for (uint8_t k = 0; k < perPage; k++) {
            uint16_t at = (uint16_t)(_quizPage * perPage + k);
            if (at >= slots) break;
            int16_t x = kPad + (k % cols) * (colW + 8), y = listY + (k / cols) * (cellH + 4);
            if (at == headAt) {
                int16_t hw = _textL(kFontLabel, x + 2, y + 21, "Bonus", _c.accent);
                _textL(kFontSmall, x + hw + 10, y + 21,
                       !young ? "Vorsicht, nicht für jede Zielgruppe"
                       : v.quizLevel == (uint8_t)QuizLevel::Kinder ? "Bei Kinder gesperrt"
                                                                   : "Bei Jugend gesperrt",
                       _c.muted);
                continue;
            }
            if (at > headAt && at < headAt + cols) continue;
            const HubView::QuizCat* cp;
            if (at == 0)
                cp = &v.quizAll;
            else if (at <= regular)
                cp = &v.quizCats[at - 1];
            else if (bonusCount && at >= headAt + 2)
                cp = &v.quizCats[regular + (at - headAt - 2)];
            else
                continue;  // the empty cell before the Bonus row
            const HubView::QuizCat& c = *cp;
            if (c.bonus) {
                _bonusCell(v, c, x, y, colW, cellH);
                continue;
            }
            bool none = c.total == 0, done = !none && c.open == 0;
            if (none)
                _rect(x, y, colW, cellH, _c.line);
            else
                _panel(x, y, colW, cellH, _pressed(x, y, colW, cellH));
            snprintf(buf, sizeof(buf), "%u", c.open);
            int16_t nw = _w(kFontLabel, buf);
            _textL(kFontLabel, x + colW - 8 - nw, y + 21, buf, none || done ? _c.grey : _c.text2);
            _cellName(c.name, x + 8, y + 21, colW - 24 - nw,
                      none   ? _c.grey
                      : done ? _c.muted
                             : _c.text);
            if (none) continue;
            Hit* t = _hit(x, y, colW, cellH, done ? Act::Confirm : Act::Cmd);
            if (t) t->cmd = _quizPickCmd(v, c, done);
        }
        int16_t py = _tabY - 44;
        if (pages > 1) _pager(py, 36, _quizPage, pages, Act::QuizPage);
    }

    // A category's name in the cell: in the small type when it is too
    // long, cut with "…" only when even that does not fit (#629).
    void _cellName(const char* src, int16_t x, int16_t y, int16_t maxW, uint16_t col) {
        char name[40];
        strlcpy(name, src, sizeof(name) - 3);
        const AaFont& f = _w(kFontLabel, name) <= maxW ? kFontLabel : kFontSmall;
        _fitText(f, name, maxW);
        _textL(f, x, y, name, col);
    }

    // Tapping a category: start the quiz with it, pick it in a running quiz,
    // or (played out) free its questions after a confirmation.
    // From Regie the pick only sets the allowed categories for the flow's
    // Zufallsfragen (owner, 2026-12-15).
    HubCmd _quizPickCmd(const HubView& v, const HubView::QuizCat& c, bool done) {
        const bool set = v.quizOn || _big == Zone::Flow;
        return done  ? _cmd(HubCmd::Kind::QuizReset, c.id, set ? 2 : 1)
               : set ? _cmd(HubCmd::Kind::QuizCat, c.id)
                     : _cmd(HubCmd::Kind::QuizStart, c.id);
    }

    // A Bonus category (#592): off, a tap switches it on; on, it works as any
    // category and the field at the right switches it off. Locked at Kinder and Jugend.
    void _bonusCell(const HubView& v, const HubView::QuizCat& c, int16_t x, int16_t y, int16_t w,
                    int16_t h) {
        char buf[8];
        const int16_t sw = 34;  // the switch at the right
        if (quizLevelYoung(v.quizLevel)) {
            _rect(x, y, w, h, _c.line);
            _cellName(c.name, x + 8, y + 21, w - 16, _c.grey);
            return;
        }
        if (c.bonus == 1) {
            _rect(x, y, w, h, _c.line2);
            _textC(kFontSmall, x + w - sw / 2, y + 21, "aus", _c.muted);
            _cellName(c.name, x + 8, y + 21, w - sw - 12, _c.text2);
            Hit* t = _hit(x, y, w, h, Act::Cmd);
            if (t) t->cmd = _cmd(HubCmd::Kind::QuizBonus, c.id, 1);
            return;
        }
        bool none = c.total == 0, done = !none && c.open == 0;
        const int16_t mw = w - sw;
        if (none)
            _rect(x, y, mw, h, _c.line);
        else
            _panel(x, y, mw, h, _pressed(x, y, mw, h));
        _fill(x + mw, y, sw, h, _c.accent);
        _textC(kFontSmall, x + mw + sw / 2, y + 21, "an", _c.ink);
        snprintf(buf, sizeof(buf), "%u", c.open);
        int16_t nw = _w(kFontLabel, buf);
        _textL(kFontLabel, x + mw - 8 - nw, y + 21, buf, none || done ? _c.grey : _c.text2);
        _cellName(c.name, x + 8, y + 21, mw - 24 - nw, none ? _c.grey : done ? _c.muted : _c.text);
        Hit* off = _hit(x + mw, y, sw, h, Act::Cmd);
        if (off) off->cmd = _cmd(HubCmd::Kind::QuizBonus, c.id, 0);
        if (none) return;
        Hit* t = _hit(x, y, mw, h, done ? Act::Confirm : Act::Cmd);
        if (t) t->cmd = _quizPickCmd(v, c, done);
    }

    // The scale's bars in the values' colours on the buzzers
    // (game::scaleDefaultRgb); in an anonymous round as _count shows them.
    // Up to 10 values the figures stand in their value's bar from the bottom
    // (owner, 2026-12-17), one place each, "+x" in the top place when full.
    // The average stands at the right on the height avgY (the ring's row).
    void _drawScale(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h, int16_t avgY) {
        char buf[24];
        uint8_t lo = v.max ? v.min : 1, hi = v.max > lo ? v.max : lo;
        if (hi > HubView::kMaxValue) hi = HubView::kMaxValue;
        uint8_t steps = (uint8_t)(hi - lo + 1);
        uint16_t n[HubView::kMaxValue + 1] = {};
        uint32_t sum = 0, count = 0;
        uint16_t most = 1;
        for (uint8_t s = lo; s <= hi; s++) {
            n[s] = _count(v, s);
            sum += (uint32_t)s * n[s];
            count += n[s];
            if (n[s] > most) most = n[s];
        }
        if (count) {
            uint32_t tenth = (sum * 10 + count / 2) / count;
            snprintf(buf, sizeof(buf), "Ø %lu,%lu", (unsigned long)(tenth / 10),
                     (unsigned long)(tenth % 10));
        } else {
            snprintf(buf, sizeof(buf), "Ø –");
        }
        _textR(kFontHead, x + w, avgY + AaText::capHeight(kFontHead) / 2, buf, _c.text);
        int16_t gy = y, gh = h - 18;
        int16_t bw = w / steps;
        // One place per figure, as high as the most chosen value lets all
        // fit (16 to 24 px); at most `places` in a bar.
        int16_t p = bw - 4 > 24 ? 24 : bw - 4;
        if (most && (gh - 16) / most < p) p = (int16_t)((gh - 16) / most);
        if (p < 16) p = bw - 4 >= 16 ? 16 : bw - 4;
        const bool figures = !v.anonymous && steps <= 11 && p >= 16;
        uint16_t places = figures ? (uint16_t)((gh - 16) / p) : 0;
        // One place alone would only say "+3" again: a bar by its count.
        if (places < 2 && most > places) places = 0;
        _hline(x, gy + gh, w, _c.line2);
        for (uint8_t s = lo; s <= hi; s++) {
            game::Rgb c = game::scaleDefaultRgb(lo == 0, steps, (uint8_t)(s - lo));
            uint16_t col = rgb565(c.r, c.g, c.b);
            int16_t bh = (int16_t)((int32_t)(gh - 16) * n[s] / most);
            if (places) bh = (int16_t)((n[s] < places ? n[s] : places) * p);
            int16_t bx = x + (s - lo) * bw;
            _fill(bx + 2, gy + gh - bh, bw - 4, bh, col);
            for (uint16_t i = 0, k = 0; places && i < v.players() && k < places; i++) {
                const HubDev& d = v.dev[i];
                if (!d.inSession || !d.answered || d.value != s) continue;
                const int16_t sx = bx + bw / 2, sy = gy + gh - p / 2 - k * p;
                if (k + 1 == places && n[s] > places) {
                    snprintf(buf, sizeof(buf), "+%u", n[s] - k);
                    _textC(kFontLabel, sx, sy + AaText::capHeight(kFontLabel) / 2, buf, _c.ink);
                    break;
                }
                _playerDisc(sx, sy, (p - 4) / 2, d, false, p >= 20 ? kFontLabel : kFontSmall, 0);
                k++;
            }
            if (steps <= 12 && n[s]) {
                snprintf(buf, sizeof(buf), "%u", n[s]);
                _textC(kFontLabel, bx + bw / 2, gy + gh - bh - 4, buf, _c.text);
            }
            // 0 to 10 in Querformat: every second value has the room.
            if ((steps <= 12 && (bw > 10 || !((s - lo) & 1))) || s == lo || s == hi) {
                snprintf(buf, sizeof(buf), "%u", s);
                _textC(kFontSmall, bx + bw / 2, gy + gh + 15, buf, _c.muted);
            }
        }
    }

    // ── Aktion wählen (owner, 2026-12-15 23:10) ─────────────────────────────
    void _drawRoundPick(const HubView& v) { _actionOverlay(v); }

    // ── Devices ──────────────────────────────────────────────────────────────
    // One list row; returns nothing. Tapping does `act` with the index.
    void _devRow(const HubView& v, uint8_t i, int16_t y, Act act, bool selected) {
        const HubDev& d = v.dev[i];
        char buf[40];
        if (selected) {
            _fill(0, y, W, kRowStep - 2, _c.panel);
            _fill(0, y, 4, kRowStep - 2, _c.accent);
        } else if (d.teacher) {
            _fill(0, y, W, kRowStep - 2, _c.panel);
        }
        _badge(kPad + 17, y + kRowStep / 2, 15, d);
        _shortName(d, buf, sizeof(buf));
        bool reach = d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby;
        int16_t nx =
            kPad + 44 + _textL(kFontBodyBold, kPad + 44, y + 20, buf, reach ? _c.text : _c.muted);
        // The runtime left goes in the first line at the right.
        bool runtime = d.battery != game::kNoBattery && !d.usb && d.runtimeMin;
        // The firmware version beside the name, "veraltet" in the accent.
        char ver[24];
        if (_version(d, ver, sizeof(ver))) {
            char fit[40];
            snprintf(fit, sizeof(fit) - 3, d.outdated ? "veraltet: %s" : "%s", ver);
            _fitText(kFontSmall, fit, W - kPad - (runtime ? 100 : 40) - (nx + 8));
            _textL(kFontSmall, nx + 8, y + 20, fit, d.outdated ? _c.accent : _c.muted);
        }
        // Battery and signal at the right (owner, 2026-12-08): on the cable
        // LÄDT while current flows into the battery, else VOLL (owner,
        // 2026-12-15); USB-MODE only with a computer on its data lines. On
        // battery the percentage and the runtime left (HubEnergy).
        int16_t rx = W - kPad - 12;
        char bat[16] = "";
        if (d.battery != game::kNoBattery) {
            if (runtime)
                _runtime(d.runtimeMin, bat, sizeof(bat));
            else
                snprintf(bat, sizeof(bat),
                         d.usbData    ? "USB-MODE"
                         : d.charging ? "LÄDT"
                         : d.usb      ? "VOLL"
                                      : "%u %%",
                         d.battery);
        }
        // State line, up to the text at the right.
        char where[40];
        size_t len = snprintf(buf, sizeof(buf), "%s", _stateText(v, d, where, sizeof(where)));
        if ((d.teacher || d.operates) && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, ", %s", _roleName(d));
        if (d.dark && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, ", Licht aus");
        if (d.lage && reach && len < sizeof(buf))
            len += snprintf(buf + len, sizeof(buf) - len, ", %s", _lageText(d.lage));
        char path[24];
        if (len < sizeof(buf) && _meshPath(v, d, path, sizeof(path)))
            snprintf(buf + len, sizeof(buf) - len, ", %s", path);
        int16_t bw = bat[0] ? _w(kFontSmall, bat) + 8 : 0;
        _fitText(kFontSmall, buf, rx - 30 - bw - (kPad + 44));
        _textL(kFontSmall, kPad + 44, y + 37, buf, _c.muted);
        _signal(rx - 22, y + 10, d.rssi, reach);
        _battery(rx - 22, y + 29, d);
        if (bat[0]) {
            uint16_t ink = _low(d) || d.warn ? _c.accent : _c.muted;
            // "!" (owner, 2026-12-08): it will not last, or a weak cell.
            const char* mark = d.warn ? "! " : "";
            if (runtime) {
                snprintf(buf, sizeof(buf), "%s%u %%", mark, d.battery);
                _textR(kFontSmall, rx - 30, y + 20, buf, ink);
                _textR(kFontSmall, rx - 30, y + 39, bat, ink);
            } else {
                snprintf(buf, sizeof(buf), "%s%s", mark, bat);
                _textR(kFontSmall, rx - 30, y + 39, buf, ink);
            }
        }
        _tri(W - kPad - 3, y + kRowStep / 2, 1, 8, _c.muted);
        _hit(0, y, W, kRowStep, act, i);
    }

    // The device's way to the hub while the hub is the mesh's root:
    // "direkt", "über Wal", "kein Funkweg"; false without a tree or when the
    // tree does not know the device.
    bool _meshPath(const HubView& v, const HubDev& d, char* out, size_t len) const {
        if (!_mesh || !_mesh->isRoot()) return false;
        for (uint8_t i = 0; i < meshnet::kMaxNodes; i++) {
            const meshnet::Router::Node& n = _mesh->nodes()[i];
            if (!n.used || memcmp(n.mac, d.mac, 6) != 0) continue;
            if (_mesh->nodeLost(n, _now) || n.hops == meshnet::kNoHops) {
                snprintf(out, len, "kein Funkweg");
            } else if (memcmp(n.parent, _mesh->mac(), 6) == 0) {
                snprintf(out, len, "direkt");
            } else if (const HubDev* p = v.anyByMac(n.parent)) {
                char name[20];
                _shortName(*p, name, sizeof(name));
                snprintf(out, len, "über %s", name);
            } else {
                snprintf(out, len, "Stufe %u", n.hops);
            }
            return true;
        }
        return false;
    }

    // Paged list of all devices from y; returns the y after it.
    int16_t _devList(const HubView& v, int16_t y, int16_t bottom, Act act) {
        uint8_t idx[HubView::kMaxDevs];
        uint8_t count = 0;
        // Teachers first (owner, 2026-12-11), then the order of the view.
        for (uint8_t pass = 0; pass < 2; pass++)
            for (uint8_t i = 0; i < v.devCount; i++)
                if (v.dev[i].state != HubDev::State::Gone && v.dev[i].teacher == (pass == 0))
                    idx[count++] = i;
        int16_t per = (bottom - y - 42) / kRowStep;
        if (count <= (bottom - y) / kRowStep) per = (bottom - y) / kRowStep;
        if (per < 1) per = 1;
        uint16_t pages = count ? (uint16_t)((count + per - 1) / per) : 1;
        if (_devPage >= pages) _devPage = 0;
        if (!count) {
            if (_noKey(v)) {
                _wrap(kFontBody, kPad, y + 40, W - 2 * kPad, 22,
                      "Ohne Funknetz hört kein Gerät auf diesen Hub. Richte es in Jetzt ein.",
                      _c.muted);
                return y;
            }
            _textC(kFontBody, W / 2, y + 60, "Kein Gerät in Reichweite", _c.muted);
            return y;
        }
        for (int16_t k = 0; k < per; k++) {
            uint16_t at = (uint16_t)(_devPage * per + k);
            if (at >= count) break;
            bool sel =
                act == Act::TeacherPick && _selValid && memcmp(v.dev[idx[at]].mac, _selMac, 6) == 0;
            _devRow(v, idx[at], y + k * kRowStep, act, sel);
        }
        if (pages > 1) _pager(bottom - 40, 36, _devPage, pages, Act::DevPage);
        return y + per * kRowStep;
    }

    // Paging (owner, 2026-12-08): "Seite 1/2" in the middle, back and
    // forward as arrows left and right of it.
    void _pager(int16_t y, int16_t h, uint16_t page, uint16_t pages, Act act) {
        char buf[16];
        snprintf(buf, sizeof(buf), "Seite %u/%u", page + 1, pages);
        _textC(kFontBody, W / 2, y + (h + AaText::capHeight(kFontBody)) / 2, buf, _c.text2);
        // Inside the margins of a column too.
        const int16_t out = (int16_t)(W / 2 - kPad < 124 ? W / 2 - kPad : 124);
        _arrowButton(W / 2 - out, y, 64, h, 3, page > 0, (uint8_t)(page - 1), act);
        _arrowButton(W / 2 + out - 64, y, 64, h, 1, page + 1 < pages, (uint8_t)(page + 1), act);
    }

    void _arrowButton(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t dir, bool on,
                      uint8_t page, Act act = Act::DevPage) {
        bool down = on && _pressed(x, y, w, h);
        if (on)
            _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line2 : _c.line);
        else
            for (int16_t i = 0; i < kLine; i++)
                _frame->drawRoundRect(x + i, y + i, w - 2 * i, h - 2 * i, kRadius - i, _c.line);
        _tri(x + w / 2, y + h / 2, dir, 13, on ? _c.text : _c.grey);
        if (on) _hit(x, y, w, h, act, page);
    }

    // ── Geräte (owner, 2026-12-15: at least 10 per page, 30 and more in
    // sight; two columns, the tile in the device's colour with its
    // pictogram, the hubs first in a look of their own) ──────────────────────
    // The page holds the devices alone: tiles of kDevCols x kDevRows, first
    // the other hubs (main hubs, then tutor hubs), then the teachers, then
    // the rest. A tap opens the card over the page with every fact and
    // action. Presenter, Akku and "Alle aktualisieren" sit in Alle Geräte.
    static constexpr uint8_t kDevCols = 2, kDevRows = 7;
    static constexpr int16_t kDevTileH = 34, kDevGap = 4, kDevColGap = 6;
    // A hub's tile and card: main hub black with a blue frame, tutor hub
    // white with a black frame (owner, 2026-12-15), square.
    static constexpr uint16_t kHubBlack = 0x0000, kHubWhite = 0xFFFF;
    static constexpr uint16_t kHubBlue = hex565(0x3d5fb6);

    // The update of the outdated devices (#623): how many are outdated and
    // how many of them update now, with the first one's name.
    struct UpdState {
        uint16_t outdated = 0, updating = 0, gone = 0;  // gone: outdated, out of reach
        char first[20] = "", firstUpd[20] = "", firstGone[20] = "";
        bool self = false;  // this hub is one of the outdated
    };
    UpdState _updState(const HubView& v) const {
        UpdState u;
        for (uint8_t i = 0; i < v.devCount + v.hubCount; i++) {
            const HubDev& d = i < v.devCount ? v.dev[i] : v.hubs[i - v.devCount];
            if (!d.outdated) continue;
            if (d.state == HubDev::State::Gone) {
                if (!u.gone++) _shortName(d, u.firstGone, sizeof(u.firstGone));
                continue;
            }
            if (!u.outdated++) _shortName(d, u.first, sizeof(u.first));
            if (d.state == HubDev::State::Updating && !u.updating++)
                _shortName(d, u.firstUpd, sizeof(u.firstUpd));
        }
        if (v.upd && v.upd->selfOld) {
            u.self = true;
            if (!u.outdated++)
                snprintf(u.first, sizeof(u.first), "%s", v.selfName[0] ? v.selfName : "Hub");
        }
        return u;
    }

    // The title, Alle Geräte and the counts as words with room between them
    // (no dots as separators). "veraltet" opens Alle Geräte, where they get
    // the update. Returns the y where the tiles start.
    // In Querformat the counts beside the title, one line less.
    int16_t _devHead(const HubView& v) {
        const int16_t tw = _textL(kFontHead, kPad, kBodyY + 24, "Geräte", _c.text);
        // Alle Geräte as a button with an arrow (owner, 2026-12-15: in a
        // test it went unseen as a plain label).
        {
            const int16_t bw = 128, bh = 28, bx = W - kPad - bw, by = kBodyY + 4;
            const bool down = _pressed(bx, by, bw, bh);
            _frame->fillRoundRect(bx, by, bw, bh, kRadius, down ? _c.line2 : _c.line);
            _textL(kFontLabel, bx + 10, by + (bh + AaText::capHeight(kFontLabel)) / 2,
                   "ALLE GERÄTE", _c.text, 1);
            _tri(bx + bw - 13, by + bh / 2, 1, 8, _c.accent);
            _hit(bx, by, bw, bh, Act::Sheet, (uint8_t)Sheet::DevAll);
        }
        uint16_t in = 0, near = 0, away = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& d = v.dev[i];
            if (d.inSession && d.state == HubDev::State::Away)
                away++;
            else if (d.inSession)
                in++;
            else if (d.state != HubDev::State::Gone && !(v.session && d.feedback()))
                near++;
        }
        char buf[32];
        int16_t x = _land ? kPad + tw + 14 : kPad;
        const int16_t y = kBodyY + (_land ? 22 : 46);
        auto part = [&](const char* s, uint16_t ink) {
            x += _textL(kFontSmall, x, y, s, ink) + 14;
        };
        if (v.session) {
            snprintf(buf, sizeof(buf), "%u dabei", in);
            part(buf, _c.text2);
            if (away) {
                snprintf(buf, sizeof(buf), away == 1 ? "1 fehlt" : "%u fehlen", away);
                part(buf, _c.accent);
            }
            if (near) {
                snprintf(buf, sizeof(buf), "%u nicht dabei", near);
                part(buf, _c.muted);
            }
        } else {
            snprintf(buf, sizeof(buf), "%u in Reichweite", near);
            part(buf, _c.text2);
        }
        if (v.outdated) {
            // One by name where it fits: "1 veraltet: Hummer" (#623).
            const int16_t x0 = x;
            const UpdState u = _updState(v);
            snprintf(buf, sizeof(buf), "%u veraltet", v.outdated);
            if (v.outdated == 1 && u.first[0]) {
                char named[40];
                snprintf(named, sizeof(named), "1 veraltet: %s", u.first);
                if (x + _w(kFontSmall, named) <= W - kPad) strlcpy(buf, named, sizeof(buf));
            }
            part(buf, _c.accent);
            _hit(x0 - 8, y - 18, x - x0, 26, Act::Sheet, (uint8_t)Sheet::DevAll);
        }
        return kBodyY + (_land ? 34 : 54);
    }

    // A player's state in the round for its tile, nullptr outside one.
    const char* _roundWord(const HubView& v, const HubDev& d, char* buf, size_t len,
                           uint16_t& ink) const {
        if (v.type == game::RoundType::Idle || v.type == game::RoundType::Move) return nullptr;
        if (d.people > 1) {
            // Buzzer teilen: how many of them.
            const uint8_t right = v.rightAt(d);
            const bool open = v.phase == game::Phase::Open;
            if (!right && !open && d.outcome != 1 && d.outcome != 2) return nullptr;
            ink = open ? (v.allInAt(d) ? _c.text2 : _c.accent) : right ? _c.rightHi : _c.text2;
            if (open)
                snprintf(buf, len, "%u von %u", v.answeredAt(d), d.people);
            else
                snprintf(buf, len, "%u richtig", right);
            return buf;
        }
        if (d.outcome == 1 || d.outcome == 2) {
            ink = d.outcome == 1 ? _c.rightHi : _c.text2;
            return d.outcome == 1 ? "richtig" : "daneben";
        }
        if (v.phase != game::Phase::Open) return nullptr;
        ink = d.answered ? _c.text2 : _c.accent;
        return d.answered ? "gedrückt" : "fehlt noch";
    }

    // What a device's tile says in place of its battery: fehlt in the
    // accent, nicht dabei, or its state when it is not playing or ready;
    // nullptr for a device that plays or is ready.
    const char* _devNote(const HubView& v, const HubDev& d, char* buf, size_t len,
                         uint16_t& ink) const {
        ink = _c.muted;
        if (d.feedback() && d.state != HubDev::State::Gone) return "Feedback";
        if (d.state == HubDev::State::Away) {
            ink = _c.accent;
            return "fehlt";
        }
        if (v.session && !d.inSession && d.state == HubDev::State::Nearby) return "nicht dabei";
        if (d.state == HubDev::State::Playing || d.state == HubDev::State::Nearby) return nullptr;
        return _stateText(v, d, buf, len);
    }

    // The battery as a word: the runtime left on battery, else the percent;
    // on the cable LÄDT while current flows into it, else VOLL; USB with a
    // computer on its data lines (owner, 2026-12-08/15). "" without a
    // battery. Returns whether it runs low or warns.
    bool _batWord(const HubDev& d, char* out, size_t len) const {
        out[0] = 0;
        if (d.battery == game::kNoBattery) return false;
        if (d.usbData)
            strlcpy(out, "USB", len);
        else if (d.charging)
            strlcpy(out, "LÄDT", len);
        else if (d.usb)
            strlcpy(out, "VOLL", len);
        else if (d.runtimeMin)
            _runtime(d.runtimeMin, out, len);
        else
            snprintf(out, len, "%u %%", d.battery);
        return _low(d) || d.warn;
    }

    // A hub's power as a word: the percent of its cell, Kabel on USB power
    // or without a cell (the C5 hub runs on its cable alone).
    static void _hubPower(const HubDev& d, char* out, size_t len) {
        if (d.usb || d.battery == game::kNoBattery)
            strlcpy(out, "Kabel", len);
        else
            snprintf(out, len, "%u %%", d.battery);
    }

    // The board of a buzzer, its Bauart: V1 (rev 1) or V2 (rev 2); nullptr
    // for another board or none reported.
    static const char* _bauart(const HubDev& d) {
        return d.ident.board == caps::kBoardBuzzerRev1   ? "V1"
               : d.ident.board == caps::kBoardBuzzerRev2 ? "V2"
                                                         : nullptr;
    }
    // The Bauart as a tag right-aligned at xr, framed in ink: "V2" on a
    // tile, "Bauart V2" on the card (#625). Returns the width it takes,
    // with a gap; 0 without a Bauart.
    int16_t _revTag(const HubDev& d, int16_t xr, int16_t y, uint16_t ink, uint16_t fill,
                    bool word = false) {
        const char* b = _bauart(d);
        if (!b) return 0;
        char t[12];
        snprintf(t, sizeof(t), word ? "Bauart %s" : "%s", b);
        const int16_t w = _w(kFontSmall, t) + 8, h = 14;
        _frame->fillRoundRect(xr - w, y, w, h, 3, ink);
        _textC(kFontSmall, xr - w / 2, y + 11, t, fill);
        return w + 4;
    }

    // An amber dot at the top right of a tile for old firmware, on a disc
    // in the ground so it shows on every colour.
    void _oldDot(int16_t x, int16_t y, int16_t w) {
        _disc(x + w - 8, y + 8, 5, _c.bg);
        _disc(x + w - 8, y + 8, 3, _c.accent);
    }

    // One device as a tile in its figure's colour with its pictogram (owner,
    // 2026-12-15); without a figure on the card the panel with its number.
    // Out of reach or not in the session the colour fades. Name above,
    // below the battery or what is up with it; a warning sits on a dark
    // pill so it reads on every colour.
    void _devTile(const HubView& v, uint8_t i, int16_t x, int16_t y, int16_t w, int16_t h) {
        const HubDev& d = v.dev[i];
        char buf[40];
        const uint16_t nr = _figureNo(d);
        const HubLook::Figure* fig = nr && _look ? _look->figure(nr) : nullptr;
        const bool faded = !_reach(d) || (v.session && !d.inSession);
        uint16_t fill, ink;
        if (fig) {
            fill = faded ? AaText::blend(_c.bg, fig->colour, 5) : fig->colour;
            ink = faded ? _c.text2 : fig->ink;
        } else {
            fill = faded ? _c.bg : _c.panel;
            ink = faded ? _c.muted : _c.text;
        }
        _frame->fillRoundRect(x, y, w, h, kRadius, fill);
        if (!fig) _frameRect(x, y, w, h, faded ? _c.line : _c.line2);
        const bool sel = _sheet == Sheet::Device && _selValid && memcmp(d.mac, _selMac, 6) == 0;
        if (sel || _pressed(x, y, w, h)) _frameRect(x, y, w, h, sel ? _c.accent : _c.text);
        // The pictogram (30 px) at the left, else the number; Querformat's
        // four columns move it and the words closer to the edge.
        const bool slim = w < 120;
        const int16_t cx = x + (slim ? 17 : 18), cy = y + h / 2, r = 15;
        const uint8_t* icon = fig ? _look->icon(nr, (uint8_t)(2 * r)) : nullptr;
        if (icon) {
            for (int16_t py = 0; py < 2 * r; py++)
                for (int16_t px = 0; px < 2 * r; px++)
                    if (uint8_t a = icon[py * 2 * r + px])
                        _blend(cx - r + px, cy - r + py, ink,
                               (uint8_t)(a * (faded ? 10 : 16) / 15));
        } else {
            if (d.anonymous)
                strlcpy(buf, "–", sizeof(buf));
            else
                snprintf(buf, sizeof(buf), "%u", d.n);
            _textC(kFontHead, cx, cy + AaText::capHeight(kFontHead) / 2, buf, ink);
        }
        if (d.teacher) _ring(cx, cy, r + 2, r, ink);
        if (d.operates) _operatorHook(cx, cy, r - 2);
        if (d.kid) {
            const int16_t kx = cx + 11, ky = cy + 10;
            _disc(kx, ky, 7, _c.bg);
            _textC(kFontLabel, kx, ky + 5, "K", _c.accent);
        }
        const int16_t tx = x + (slim ? 34 : 38), tw = x + w - (slim ? 3 : 4) - tx;
        // A player in a session: its right answers at the right (owner,
        // 2026-12-19: Geräte groß in place of Teilnehmende); else V1 or V2
        // (owner, 2026-12-15: old or new at a glance); a name that does
        // not fit beside it keeps the room (#629).
        _shortName(d, buf, sizeof(buf));
        const bool player = v.session && d.inSession && !d.teacher;
        int16_t tag = 0;
        const bool own = _ownNumber(v, d);
        if (own && d.people < 2) {
            char num[8];
            snprintf(num, sizeof(num), "%u", d.value);
            tag = (int16_t)(_w(kFontTitle, num) + 10);
            _textR(kFontTitle, x + w - 7, cy + AaText::capHeight(kFontTitle) / 2, num, ink);
        } else if (player) {
            // At a shared buzzer how many share it, each one's below.
            char sc[8];
            snprintf(sc, sizeof(sc), d.people > 1 ? "x%u" : "%u",
                     d.people > 1 ? d.people : d.score);
            tag = (int16_t)(_w(kFontLabel, sc) + 8);
            _textR(kFontLabel, x + w - 6, y + 15, sc, ink);
        } else {
            const char* bauart = _bauart(d);
            const int16_t tagW = bauart ? _w(kFontSmall, bauart) + 12 : 0;
            tag = _w(kFontLabel, buf) <= tw - tagW ? _revTag(d, x + w - 4, y + 3, ink, fill) : 0;
        }
        _fitText(kFontLabel, buf, tw - tag);
        _textL(kFontLabel, tx, y + 15, buf, ink);
        if (d.outdated) _oldDot(x, y + h - 16, w);
        uint16_t noteInk;
        char note[40];
        const char* n = _devNote(v, d, note, sizeof(note), noteInk);
        // In a round, unless anonymous: gedrückt or fehlt noch, after the
        // resolution richtig or daneben.
        if (!n && player && !v.anonymous && !d.anonymous)
            n = _roundWord(v, d, note, sizeof(note), noteInk);
        bool warn = false;
        if (n) {
            strlcpy(buf, n, sizeof(buf));
            warn = noteInk == _c.accent;
        } else if (d.battery != game::kNoBattery) {
            warn = _batWord(d, buf, sizeof(buf));
        } else {
            buf[0] = 0;
        }
        if ((!n || own) && !warn && player && d.people > 1) {
            _peopleScores(v, d, tx, (int16_t)(y + 18), tw);
            return (void)_hit(x, y, w, h, Act::Dev, i);
        }
        if (!buf[0]) return (void)_hit(x, y, w, h, Act::Dev, i);
        if (warn) {
            _fitText(kFontSmall, buf, tw - 8);
            const int16_t pw = _w(kFontSmall, buf) + 8;
            _frame->fillRoundRect(tx - 2, y + 18, pw, 15, 3, _c.bg);
            _textL(kFontSmall, tx + 2, y + 30, buf, _c.accent);
        } else {
            _fitText(kFontSmall, buf, tw);
            _textL(kFontSmall, tx, y + 30, buf, ink);
        }
        _hit(x, y, w, h, Act::Dev, i);
    }

    // Buzzer teilen: the right answers of each person at the buzzer d, in a
    // visible Skala its own number, on its colour, side by side in w px.
    void _peopleScores(const HubView& v, const HubDev& d, int16_t x, int16_t y, int16_t w) {
        const uint8_t n = HubView::peopleAt(d);
        const int16_t bw = (int16_t)((w - (n - 1) * 2) / n < 20 ? (w - (n - 1) * 2) / n : 20);
        const bool own = _ownNumber(v, d);
        v.eachAt(d, [&](const HubDev& p) {
            char num[6];
            snprintf(num, sizeof(num), "%u", own ? p.value : p.score);
            _frame->fillRoundRect(x, y, bw, 15, 3,
                                  hex565(game::share::personScreen(p.person > 1 ? p.person : 1)));
            _textC(kFontLabel, (int16_t)(x + bw / 2), (int16_t)(y + 12), num, _c.ink);
            x = (int16_t)(x + bw + 2);
        });
    }

    // A hub's mark: a portrait screen in a frame, square like its tile.
    void _hubGlyph(int16_t cx, int16_t cy, uint16_t ink) {
        _rect(cx - 9, cy - 12, 18, 24, ink);
        _fill(cx - 5, cy - 8, 10, 12, ink);
        _fill(cx - 2, cy + 7, 4, 2, ink);
    }

    // The colours of a hub: main hub black with a blue frame, tutor hub
    // white with a black frame; faded out of reach.
    void _hubColours(const HubDev& d, uint16_t& fill, uint16_t& edge, uint16_t& ink,
                     uint16_t& ink2) const {
        const bool tutor = d.hubHeard && d.hubRole == game::kHubRoleTutor;
        fill = tutor ? kHubWhite : kHubBlack;
        edge = tutor ? kHubBlack : kHubBlue;
        ink = tutor ? kHubBlack : kHubWhite;
        ink2 = tutor ? hex565(0x2b2c36) : _c.text2;
        if (d.state == HubDev::State::Gone) {
            fill = AaText::blend(_c.bg, fill, 6);
            ink = ink2 = _c.muted;
        }
    }

    // One of the other hubs as a tile, the same size as a device's.
    void _hubTile(const HubView& v, uint8_t i, int16_t x, int16_t y, int16_t w, int16_t h) {
        const HubDev& d = v.hubs[i];
        uint16_t fill, edge, ink, ink2;
        _hubColours(d, fill, edge, ink, ink2);
        const bool sel = _sheet == Sheet::Device && _selValid && memcmp(d.mac, _selMac, 6) == 0;
        _fill(x, y, w, h, fill);
        _rect(x, y, w, h, sel ? _c.accent : _pressed(x, y, w, h) ? _c.text : edge);
        // Querformat's four columns: the mark further left, the words closer.
        const bool slim = w < 130;
        const int16_t gx = (int16_t)(x + (slim ? 14 : 18));
        _hubGlyph(gx, y + h / 2, ink);
        char buf[24], power[12];
        const int16_t tx = x + (slim ? 27 : 38), tw = x + w - (slim ? 4 : 6) - tx;
        // The name with the power at the right; below the room's colour and
        // the role with the word Hub in it (#628), the dot for old firmware
        // where a device tile has it.
        _hubPower(d, power, sizeof(power));
        const int16_t pw = _w(kFontSmall, power);
        _shortName(d, buf, sizeof(buf));
        // Slim the name goes first; the hub's card names the power too.
        const bool both = !slim || _w(kFontLabel, buf) + 6 + pw <= tw;
        if (both) _textR(kFontSmall, tx + tw, y + 15, power, ink2);
        _fitText(kFontLabel, buf, both ? tw - pw - 6 : tw);
        _textL(kFontLabel, tx, y + 15, buf, ink);
        if (d.outdated) _oldDot(x, y + h - 16, w);
        int16_t lx = tx;
        const char* role = !d.hubHeard                        ? "Hub"
                           : d.hubRole == game::kHubRoleTutor ? "Tutor-Hub"
                                                              : "Haupt-Hub";
        if (d.hubHeard && game::room::valid(d.hubColor)) {
            const uint16_t room = hex565(game::room::screenRgb(d.hubColor));
            if (13 + _w(kFontSmall, role) <= tw) {
                _fill(lx, y + 21, 9, 9, room);
                lx += 13;
            } else {
                // On the mark's screen.
                _fill(gx - 5, y + h / 2 - 8, 10, 12, room);
            }
        }
        _textL(kFontSmall, lx, y + 30, role, ink2);
        _hit(x, y, w, h, Act::HubDev, i);
    }

    // The last tile of the list: Gerät aufnehmen (owner, 2026-12-15: where
    // the devices are, not only under Alle Geräte). Without a network key
    // it opens the network first.
    static constexpr uint8_t kJoinTile = 0xFF;
    void _joinTile(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        const bool down = _pressed(x, y, w, h);
        _frame->fillRoundRect(x, y, w, h, kRadius, down ? _c.line : _c.bg);
        _frameRect(x, y, w, h, down ? _c.text : _c.line2);
        const float cx = x + 14, cy = y + h / 2.0f;
        _stroke(cx - 7, cy, cx + 7, cy, 2.6f, _c.accent);
        _stroke(cx, cy - 7, cx, cy + 7, 2.6f, _c.accent);
        const int16_t tx = x + 28;
        if (tx + _w(kFontLabel, "Gerät aufnehmen") > x + w - 4) {
            // Querformat's four columns: the name on two lines, in the
            // accent while the network comes first.
            const uint16_t ink = v.joinKeyed ? _c.text : _c.accent;
            _textL(kFontLabel, tx, y + 15, "Gerät", ink);
            _textL(kFontLabel, tx, y + 30, "aufnehmen", ink);
        } else {
            _textL(kFontLabel, tx, y + 15, "Gerät aufnehmen", _c.text);
            _textL(kFontSmall, tx, y + 30, v.joinKeyed ? "neu ins Netz" : "erst das Netz",
                   v.joinKeyed ? _c.muted : _c.accent);
        }
        _hit(x, y, w, h, Act::Sheet, (uint8_t)(v.joinKeyed ? Sheet::Join : Sheet::Net));
    }

    // ── Device card ──────────────────────────────────────────────────────────
    // Over the Geräte page (owner, 2026-12-15): the page dims behind a
    // framed card. On top the mark, the name and the cross; then every fact
    // in two columns (Rolle and Lage open where they change); below the
    // actions. The cross or a tap beside the card closes it, back to the
    // same page of tiles. A hub gets a card of its own (_drawHubCard).
    void _drawCard(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) {
            _sheet = Sheet::None;
            return _draw(v);
        }
        const uint8_t below = _hitCount;
        _devicesZone(v);
        _hitCount = below;
        for (int16_t y = kBodyY; y < _tabY; y++)
            for (int16_t x = 0; x < W; x++) _blend(x, y, _c.bg, 11);
        _hit(0, kBodyY, W, _tabY - kBodyY, Act::Close);
        const int16_t px = 6, py = kBodyY + 8, pw = W - 2 * px, ph = _tabY - 6 - py;
        if (d->isHub()) return _drawHubCard(v, *d, px, py, pw, ph);
        _frame->fillRoundRect(px, py, pw, ph, kRadius, _c.line2);
        _frame->fillRoundRect(px + kLine, py + kLine, pw - 2 * kLine, ph - 2 * kLine,
                              kRadius - kLine, _c.bg);
        // The card itself takes the taps that hit no button.
        _hit(px, py, pw, ph, Act::DevPage, (uint8_t)_devPage);
        char buf[64], who[28];
        _badge(px + 26, py + 25, 15, *d);
        _shortName(*d, who, sizeof(who));
        const int16_t tagW = _bauart(*d) ? _w(kFontSmall, "Bauart V2") + 8 : 0;
        _fitText(kFontTitle, who, pw - 52 - 52 - tagW);
        const int16_t nx = px + 50 + _textL(kFontTitle, px + 50, py + 36, who, _c.text) + 8;
        _revTag(*d, nx + tagW, py + 18, _c.text2, _c.bg, true);
        _cardClose(px + pw - 44, py + 8);
        // Facts: label above value, two columns; three in Querformat
        // (owner, 2026-12-20: all on one page), the buttons too.
        const uint8_t cols = W > HubBoard::kWidth ? 3 : 2;
        const int16_t gx = px + 10, gw = (int16_t)((pw - 20 - 8 * (cols - 1)) / cols);
        const int16_t y0 = py + 48;
        int16_t y = y0;
        uint8_t slot = 0;  // the next place in the grid, row by row
        auto at = [&](uint8_t step) {
            y = (int16_t)(y0 + (slot / cols) * step);
            return (int16_t)(gx + (slot++ % cols) * (gw + 8));
        };
        auto fact = [&](uint8_t, const char* label, const char* value, uint16_t ink, Sheet open) {
            const int16_t fx = at(40);
            _cardFact(fx, y, gw, label, value, ink, _reach(*d) ? open : Sheet::None);
        };
        char where[40];
        uint16_t ink = _c.text;
        const char* state = _devNote(v, *d, where, sizeof(where), ink);
        if (!state) state = _stateText(*d), ink = _c.text;
        if (ink == _c.muted) ink = _c.text;
        fact(0, "ZUSTAND", state, ink, Sheet::None);
        fact(1, "ROLLE", _roleName(*d), _c.text, Sheet::Role);
        if (d->battery == game::kNoBattery) {
            strlcpy(buf, "–", sizeof(buf));
        } else {
            char t[16];
            _batWord(*d, t, sizeof(t));
            snprintf(buf, sizeof(buf), "%u %%  %s", d->battery, t);
        }
        // "!" (owner, 2026-12-08): why, in the label.
        const char* akku = d->warn & HubDev::kWarnNeed       ? "AKKU REICHT NICHT"
                           : d->warn & HubDev::kWarnWeakCell ? "AKKU SCHWACH"
                           : d->save >= 2                    ? "AKKU SPART STARK"
                           : d->save == 1                    ? "AKKU SPART"
                                                             : "AKKU";
        fact(0, akku, buf, _low(*d) || d->warn ? _c.accent : _c.text, Sheet::None);
        char path[24] = "";
        _meshPath(v, *d, path, sizeof(path));
        const int16_t sx = at(40);
        _cardSignal(sx, y, gw, d->rssi, _reach(*d), path);
        char ver[24];
        if (!_version(*d, ver, sizeof(ver))) strlcpy(ver, "–", sizeof(ver));
        fact(0, d->outdated ? "FIRMWARE ALT" : "FIRMWARE", ver, d->outdated ? _c.accent : _c.text,
             Sheet::None);
        fact(1, "LAGE", d->lageSet ? _lageText(d->lageSet) : "wie Runde", _c.text, Sheet::Lage);

        // Actions, two columns. With power saving on offer or on, a row for
        // it comes first and the rows get lower.
        const bool power = _reach(*d) && (d->saveOffer || d->save);
        const int16_t bh = power ? 32 : 38, step = power ? 37 : 43;
        const bool parked = d->state == HubDev::State::Parked;
        const bool reach = _reach(*d);
        auto devCmd = [&](HubDevOp op, uint16_t b) {
            return _cmd(HubCmd::Kind::Device, (uint8_t)op, b, d->mac);
        };
        const int16_t by0 = (int16_t)(y + (cols > 2 ? 42 : 46));
        slot = 0;
        auto put = [&](uint8_t, const char* label, Btn style, const HubCmd& c, bool confirm) {
            const int16_t bx = (int16_t)(gx + (slot % cols) * (gw + 8));
            y = (int16_t)(by0 + (slot++ / cols) * step);
            if (style == Btn::Off)
                _button(bx, y, gw, bh, label, Btn::Off, Act::Cmd);
            else if (confirm)
                _confirmButton(bx, y, gw, bh, label, style, c);
            else
                _cmdButton(bx, y, gw, bh, label, style, c);
        };
        const Btn on = reach ? Btn::Secondary : Btn::Off;
        if (power) {
            // Power saving (owner, 2026-12-08): the hub offers gentle first,
            // strong only when gentle does not reach the need (saveOffer).
            char t[16] = "";
            uint16_t min = d->saveOffer ? d->saveMin[d->saveOffer - 1] : 0;
            if (min) _runtime(min, t, sizeof(t));
            const char* what =
                d->saveOffer == 2 ? (d->save ? "Stärker sparen" : "Stark sparen") : "Strom sparen";
            if (d->saveOffer && !d->save) {
                snprintf(buf, sizeof(buf), t[0] ? "%s, hält dann %s" : "%s", what, t);
                _cmdButton(gx, by0, pw - 20, bh, buf, Btn::Primary,
                           devCmd(HubDevOp::Save, d->saveOffer));
                slot = cols;
            } else {
                if (d->saveOffer) {
                    snprintf(buf, sizeof(buf), t[0] ? "%s, %s" : "%s", what, t);
                    put(0, buf, Btn::Primary, devCmd(HubDevOp::Save, d->saveOffer), false);
                } else {
                    put(0, d->save >= 2 ? "Spart stark" : "Spart", Btn::Off, HubCmd{}, false);
                }
                put(1, "Sparen aus", Btn::Secondary, devCmd(HubDevOp::Save, 0), false);
            }
            slot = (uint8_t)((slot + cols - 1) / cols * cols);
        }
        if (uint32_t left = _blinkLeft(*d)) {
            snprintf(buf, sizeof(buf), "Stopp %lu s", (unsigned long)left);
            put(0, buf, Btn::Primary, devCmd(HubDevOp::Identify, 0), false);
        } else {
            put(0, "Blinken", on, devCmd(HubDevOp::Identify, kIdentifyS), false);
        }
        put(1, d->dark ? "Licht an" : "Licht aus", on, devCmd(HubDevOp::Light, d->dark ? 1 : 0),
            false);
        put(0, d->anonymous ? "Ist anonym" : "Anonym schalten", d->anonymous ? Btn::Off : on,
            devCmd(HubDevOp::Anonymous, 1), true);
        if (!v.session)
            put(1, "Reinholen", Btn::Off, HubCmd{}, false);
        else if (d->inSession)
            put(1, "Rausnehmen", Btn::Secondary, _cmd(HubCmd::Kind::Remove, 0, 0, d->mac), true);
        else if (d->state == HubDev::State::Elsewhere)
            // From another room (owner, 2026-12-10): it leaves that session.
            put(1, "Herholen", Btn::Secondary, _cmd(HubCmd::Kind::Add, 0, 1, d->mac), true);
        else
            put(1, "Reinholen", on, _cmd(HubCmd::Kind::Add, 0, 0, d->mac), false);
        if (parked)
            put(0, "Zurückholen", Btn::Primary, devCmd(HubDevOp::Park, 0), false);
        else
            put(0, "Parken", on, devCmd(HubDevOp::Park, 1), true);
        put(1, "Neu starten", reach || parked ? Btn::Secondary : Btn::Off,
            devCmd(HubDevOp::Reboot, 0), true);
        put(0, "Ausschalten", reach || parked ? Btn::Secondary : Btn::Off, devCmd(HubDevOp::Off, 0),
            true);
        const int16_t mx = (int16_t)(gx + (slot % cols) * (gw + 8));
        y = (int16_t)(by0 + (slot / cols) * step);
        _button(mx, y, gw, bh, "Mehr", Btn::Secondary, Act::Sheet, (uint8_t)Sheet::DevMore);
    }

    // The card's cross at x/y.
    void _cardClose(int16_t x, int16_t y) {
        const bool down = _pressed(x - 8, y - 6, 52, 44);
        _frame->fillRoundRect(x, y, 36, 32, kRadius, down ? _c.line2 : _c.line);
        _stroke(x + 11, y + 9, x + 25, y + 23, 2.6f, _c.text);
        _stroke(x + 25, y + 9, x + 11, y + 23, 2.6f, _c.text);
        _hit(x - 8, y - 6, 52, 44, Act::Close);
    }

    // One fact of a card: label above value; with `open` a panel with a
    // triangle that opens that sheet.
    void _cardFact(int16_t x, int16_t y, int16_t w, const char* label, const char* value,
                   uint16_t ink, Sheet open) {
        const int16_t h = 36;
        int16_t ix = x;
        if (open != Sheet::None) {
            _panel(x, y, w, h, _pressed(x, y, w, h));
            _tri(x + w - 9, y + h / 2, 1, 7, _c.muted);
            _hit(x, y, w, h, Act::Sheet, (uint8_t)open);
            ix += 8;
        }
        _label(ix, y + 14, label);
        char t[40];
        strlcpy(t, value, sizeof(t));
        const int16_t avail = w - (ix - x) - (ix > x ? 14 : 2);
        const AaFont& f = _w(kFontBodyBold, t) <= avail ? kFontBodyBold : kFontSmall;
        _fitText(f, t, avail);
        _textL(f, ix, y + 31, t, ink);
    }

    // EMPFANG on a card (#624): bars and a word, the dBm value small at the
    // label's right; the mesh path behind the word when it fits.
    void _cardSignal(int16_t x, int16_t y, int16_t w, int8_t rssi, bool heard, const char* path) {
        static const char* const kWord[5] = {"–", "schwach", "mittel", "gut", "stark"};
        const uint8_t bars = _bars(rssi, heard);
        _label(x, y + 14, "EMPFANG");
        if (!bars) {
            _textL(kFontBodyBold, x, y + 31, kWord[0], _c.text);
            return;
        }
        char t[12];
        snprintf(t, sizeof(t), "%d dBm", rssi);
        _textR(kFontSmall, x + w - 2, y + 14, t, _c.muted);
        _signal(x, y + 18, rssi, true);
        int16_t tx = x + 24;
        tx += _textL(kFontBodyBold, tx, y + 31, kWord[bars], bars == 1 ? _c.accent : _c.text);
        if (path && path[0] && tx + 6 + _w(kFontSmall, path) <= x + w - 2)
            _textL(kFontSmall, tx + 6, y + 31, path, _c.muted);
    }

    // A hub's card (owner, 2026-12-15): its role, session, power, signal,
    // firmware and board; Details and Neu starten. A hub has no light, keys
    // or session seat: the devices' actions stay off its card.
    void _drawHubCard(const HubView& v, const HubDev& d, int16_t px, int16_t py, int16_t pw,
                      int16_t ph) {
        uint16_t fill, edge, ink, ink2;
        _hubColours(d, fill, edge, ink, ink2);
        _fill(px, py, pw, ph, kHubBlue);
        _fill(px + kLine, py + kLine, pw - 2 * kLine, ph - 2 * kLine, _c.bg);
        _hit(px, py, pw, ph, Act::DevPage, (uint8_t)_devPage);
        // The mark as on its tile: a square in the hub's colours.
        _fill(px + 10, py + 10, 32, 32, fill);
        _rect(px + 10, py + 10, 32, 32, edge);
        _hubGlyph(px + 26, py + 26, ink);
        char buf[48], who[28];
        _shortName(d, who, sizeof(who));
        _fitText(kFontTitle, who, pw - 52 - 52);
        _textL(kFontTitle, px + 50, py + 36, who, _c.text);
        _cardClose(px + pw - 44, py + 8);
        const int16_t gx = px + 10, gw = (pw - 20 - 8) / 2;
        int16_t y = py + 48;
        const bool tutor = d.hubHeard && d.hubRole == game::kHubRoleTutor;
        _cardFact(gx, y, gw, "ROLLE",
                  !d.hubHeard ? "–"
                  : tutor     ? "Tutor-Hub"
                              : "Haupt-Hub",
                  _c.text, Sheet::None);
        if (d.hubHeard && d.hubSession) {
            snprintf(buf, sizeof(buf), "%u", d.hubSession);
            const uint16_t c =
                game::room::valid(d.hubColor) ? hex565(game::room::screenRgb(d.hubColor)) : _c.text;
            _cardFact(gx + gw + 8, y, gw, "SITZUNG", buf, c, Sheet::None);
        } else {
            _cardFact(gx + gw + 8, y, gw, "SITZUNG", d.hubHeard ? "keine" : "–", _c.text,
                      Sheet::None);
        }
        y += 40;
        if (d.battery == game::kNoBattery)
            strlcpy(buf, "am Kabel", sizeof(buf));
        else if (d.usb)
            snprintf(buf, sizeof(buf), "%u %%  am Kabel", d.battery);
        else
            snprintf(buf, sizeof(buf), "%u %%", d.battery);
        _cardFact(gx, y, gw, "STROM", buf, _c.text, Sheet::None);
        _cardSignal(gx + gw + 8, y, gw, d.rssi, d.state != HubDev::State::Gone, nullptr);
        y += 40;
        char ver[24];
        if (!_version(d, ver, sizeof(ver))) strlcpy(ver, "–", sizeof(ver));
        _cardFact(gx, y, gw, d.outdated ? "FIRMWARE ALT" : "FIRMWARE", ver,
                  d.outdated ? _c.accent : _c.text, Sheet::None);
        _cardFact(gx + gw + 8, y, gw, "GERÄT",
                  d.ident.board == caps::kBoardHubS3 ? "S3-Hub" : "C5-Hub", _c.text, Sheet::None);
        y += 46;
        // A main hub in its session does not restart from another hub.
        const bool reach = d.state != HubDev::State::Gone;
        const bool busy = !tutor && d.hubSession;
        _button(gx, y, gw, 38, "Details", Btn::Secondary, Act::Sheet, (uint8_t)Sheet::Details);
        _confirmButton(gx + gw + 8, y, gw, 38, "Neu starten",
                       reach && !busy ? Btn::Secondary : Btn::Off,
                       _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Reboot, 0, d.mac));
        y += 60;
        _wrap(kFontSmall, gx, y, pw - 20, 19,
              busy ? "Neu starten geht nach seiner Sitzung. Die Rolle stellst du am Hub selbst "
                     "ein: Zahnrad, Rolle."
                   : "Die Rolle stellst du am Hub selbst ein: Zahnrad, Rolle.",
              _c.muted);
    }

    void _drawLage(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        static const char* kNames[5] = {"Wie die Runde", "Hochkant", "Quer", "Quer links",
                                        "Liegend"};
        char who[28];
        int16_t x = _back();
        _who(*d, who, sizeof(who));
        _textL(kFontHead, x, kBodyY + 34, "Lage festlegen", _c.text);
        _textL(kFontSmall, kPad, kSubY, who, _c.muted);
        // In Querformat in two columns.
        const bool side = W > HubBoard::kWidth;
        const int16_t bw = side ? (int16_t)((W - 2 * kPad - 8) / 2) : (int16_t)(W - 2 * kPad);
        for (uint8_t i = 0; i < 5; i++) {
            const int16_t x = side ? (int16_t)(kPad + i / 3 * (bw + 8)) : kPad,
                          y = (int16_t)(kBodyY + 74 + (side ? i % 3 : i) * 46);
            bool sel = d->lageSet == i;
            _button(x, y, bw, 40, kNames[i], Btn::Secondary, Act::LagePick, i);
            if (sel) _picked(x, y, bw, 40);
        }
        _textL(kFontSmall, kPad, _tabY - 14, "Gilt bis zum Ende der Sitzung.", _c.muted);
    }

    static const char* _roleName(const HubDev& d) {
        return d.teacher ? "Presenter" : d.operates ? "Bediener:in" : "Teilnehmer:in";
    }

    // A device's role (#573): Teilnehmer, Bediener or Presenter, and Kind.
    // Bediener and Kind hold for the session and only the main hub sets
    // them; the Presenter stays stored on the device.
    void _drawRole(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        static const char* kNames[3] = {"Teilnehmer:in", "Bediener:in", "Presenter"};
        int16_t y = _devSheetHead(*d, "Rolle");
        const bool tutor = v.role == game::kHubRoleTutor;
        const bool reach = _reach(*d);
        const bool inSession = v.session && d->inSession;
        const uint8_t role = d->teacher ? 2 : d->operates ? 1 : 0;
        _label(kPad, y + 10, "ROLLE");
        for (uint8_t i = 0; i < 3; i++) {
            const int16_t by = y + 18 + i * 44;
            bool can = reach && (i != 1 || (!tutor && inSession && !d->anonymous));
            if (!can) {
                _button(kPad, by, W - 2 * kPad, 38, kNames[i], i == role ? Btn::Primary : Btn::Off,
                        Act::Cmd);
                continue;
            }
            // A Tutor-Hub sets only the Presenter, on the device as before.
            HubCmd c =
                tutor ? _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Role, i == 2 ? 1 : 0, d->mac)
                      : _cmd(HubCmd::Kind::PlayerRole, i, 0, d->mac);
            _cmdButton(kPad, by, W - 2 * kPad, 38, kNames[i],
                       i == role ? Btn::Primary : Btn::Secondary, c);
        }
        y += 18 + 3 * 44 + 20;
        _label(kPad, y, "KIND");
        const int16_t half = (W - 2 * kPad - 8) / 2;
        const bool canKid = !tutor && inSession && !d->teacher;
        auto put = [&](int16_t bx, const char* label, bool sel, uint8_t on) {
            if (!canKid)
                _button(bx, y + 8, half, 38, label, sel ? Btn::Primary : Btn::Off, Act::Cmd);
            else
                _cmdButton(bx, y + 8, half, 38, label, sel ? Btn::Primary : Btn::Secondary,
                           _cmd(HubCmd::Kind::Kid, on, 0, d->mac));
        };
        put(kPad, "Ja", d->kid, 1);
        put(kPad + half + 8, "Nein", !d->kid, 0);
        const char* hint;
        if (tutor)
            hint = "Bediener:in und Kind stellt der Haupt-Hub ein.";
        else if (!inSession)
            hint = "Bediener:in und Kind gibt es nur in der Sitzung.";
        else if (d->anonymous)
            hint = "Anonyme Geräte bedienen nicht.";
        else if (role == 1 && v.operate == (uint8_t)HubOperate::Teacher)
            hint = "Bediener:innen schalten weiter, wenn Bedienen auf „Mit Bediener:innen“ steht.";
        else
            hint = "Bediener:in und Kind gelten bis zum Ende der Sitzung.";
        _wrap(kFontSmall, kPad, y + 68, W - 2 * kPad, 18, hint, _c.muted);
    }

    void _drawDetails(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        char buf[40], who[28];
        int16_t x = _back();
        _who(*d, who, sizeof(who));
        _textL(kFontHead, x, kBodyY + 34, "Details", _c.text);
        _textL(kFontSmall, kPad, kSubY, who, _c.muted);
        if (d->detailsKnown) {
            uint32_t a = d->detailsAgeS;
            if (a < 60)
                snprintf(buf, sizeof(buf), "Stand vor %lu s", (unsigned long)a);
            else if (a < 3600)
                snprintf(buf, sizeof(buf), "Stand vor %lu min", (unsigned long)(a / 60));
            else
                snprintf(buf, sizeof(buf), "Stand vor %lu h", (unsigned long)(a / 3600));
            _textR(kFontSmall, W - kPad, kSubY, buf, _c.muted);
        }
        int16_t y = kBodyY + 76;
        // In Querformat the rows stand in two columns.
        const int16_t col = W < HubBoard::kWidth ? 98 : 118;
        auto row = [&](const char* k, const char* val) {
            const AaFont& f = _w(kFontBody, val) > W - 2 * kPad - col ? kFontSmall : kFontBody;
            _textL(kFontSmall, kPad, y + 17, k, _c.muted);
            _textL(f, kPad + col, y + 17, val, _c.text);
            y += 24;
        };
        snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", d->mac[0], d->mac[1], d->mac[2],
                 d->mac[3], d->mac[4], d->mac[5]);
        row("MAC", buf);
        if (!_version(*d, buf, sizeof(buf))) {
            if (d->fw)
                snprintf(buf, sizeof(buf), "%08lx", (unsigned long)d->fw);
            else
                snprintf(buf, sizeof(buf), "–");
        }
        row("Firmware", buf);
        if (d->detailsKnown) {
            uint32_t s = d->uptimeS;
            snprintf(buf, sizeof(buf), "%lu h %02lu min", (unsigned long)(s / 3600),
                     (unsigned long)(s / 60 % 60));
            row("Laufzeit", buf);
            row("Letzter Start", _resetText(d->resetReason));
            snprintf(buf, sizeof(buf), "%u KB", d->heapKb);
            row("Speicher frei", buf);
            snprintf(buf, sizeof(buf), "%u", d->channel);
            row("Kanal", buf);
            if (d->hops == 0xFF)
                snprintf(buf, sizeof(buf), "kein Funkweg");
            else
                snprintf(buf, sizeof(buf), "Stufe %u, %+d dBm", d->hops, d->txDbm);
            row("Funkweg", buf);
            snprintf(buf, sizeof(buf), d->errors ? "0x%04x" : "keine", d->errors);
            row("Fehler", buf);
        } else {
            row("Laufzeit", "wird abgefragt …");
        }
        snprintf(buf, sizeof(buf), "%d dBm", d->rssi);
        row("Signal am Hub", buf);
        // The battery (owner, 2026-12-08): state, runtime left, what it draws
        // and the capacity learned so far (HubEnergy).
        if (d->isHub()) {
            // A hub: its cell's percent, on the cable without one (C5 hub).
            if (d->battery == game::kNoBattery)
                strlcpy(buf, "am Kabel", sizeof(buf));
            else
                snprintf(buf, sizeof(buf), d->usb ? "%u %%, am Kabel" : "%u %%", d->battery);
            row("Strom", buf);
        } else if (d->battery != game::kNoBattery) {
            char t[16];
            if (d->usbData)
                snprintf(buf, sizeof(buf), "%u %%, USB-MODE", d->battery);
            else if (d->charging)
                snprintf(buf, sizeof(buf), "%u %%, lädt", d->battery);
            else if (d->usb)
                snprintf(buf, sizeof(buf), "%u %%, voll", d->battery);
            else if (d->runtimeMin) {
                _runtime(d->runtimeMin, t, sizeof(t));
                snprintf(buf, sizeof(buf), "%u %%, noch %s", d->battery, t);
            } else
                snprintf(buf, sizeof(buf), "%u %%", d->battery);
            row("Akku", buf);
            if (d->drainMa || d->capMah) {
                size_t l = d->drainMa ? snprintf(buf, sizeof(buf), "%u mA", d->drainMa)
                                      : snprintf(buf, sizeof(buf), "–");
                if (d->capMah && l < sizeof(buf))
                    snprintf(buf + l, sizeof(buf) - l, ", %u mAh", d->capMah);
                row("Verbrauch", buf);
            }
        }
        _cmdButton(W - kPad - 110, kBodyY + 12, 110, 32, "ABFRAGEN", Btn::Secondary,
                   _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Info, 0, d->mac));
        if (_trace && !d->isHub())
            _button(kPad, y + 6, W - 2 * kPad, 40, "Ereignisse holen",
                    _reach(*d) ? Btn::Secondary : Btn::Off, Act::Sheet, (uint8_t)Sheet::Events);
    }

    // Details > Ereignisse holen (LightWitch #602): the device's event
    // memory, newest first, a line per entry (TraceText.h). Opening asks for
    // it; the technical log on the card gets every entry too.
    void _drawEvents(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d || !_trace) return;
        static constexpr uint8_t kMaxLines = 16;
        HubTrace::Line line[kMaxLines];
        const int16_t step = 26, x = _back();
        const int16_t top = kBodyY + 72, bottom = (int16_t)(_tabY - 44);
        char buf[96], who[28];
        _who(*d, who, sizeof(who));
        _textL(kFontHead, x, kBodyY + 34, "Ereignisse", _c.text);
        _textL(kFontSmall, kPad, kSubY, who, _c.muted);
        int16_t rows = (int16_t)((bottom - top) / step);
        if (rows > kMaxLines) rows = kMaxLines;
        const uint8_t per = (uint8_t)rows;
        const uint32_t now = millis();
        HubTrace::Page p = _trace->page(d->mac, (uint16_t)(_eventPage * per), line, per, now);
        const bool waits = p.state == HubTrace::State::Asked || p.state == HubTrace::State::Coming;
        _textR(kFontSmall, W - kPad, kSubY, traceState(p.state, p.ageDs, buf, sizeof(buf)),
               p.state == HubTrace::State::Silent || p.state == HubTrace::State::Partly ? _c.accent
                                                                                        : _c.muted);
        if (waits || !_reach(*d))
            _button(W - kPad - 110, kBodyY + 5, 110, 40, "Neu holen", Btn::Off, Act::Cmd);
        else
            _cmdButton(W - kPad - 110, kBodyY + 5, 110, 40, "Neu holen", Btn::Secondary,
                       _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Trace, 0, d->mac));
        const uint16_t pages = p.total ? (uint16_t)((p.total + per - 1) / per) : 1;
        if (_eventPage >= pages) _eventPage = 0;
        if (!p.total) {
            const char* hint =
                waits ? "Das Gerät schickt seine letzten Ereignisse. Das dauert ein paar Sekunden."
                : p.state == HubTrace::State::Silent
                    ? "Das Gerät ist außer Reichweite oder hat eine ältere Firmware."
                    : "Das Gerät hat noch nichts gemerkt.";
            _wrap(kFontBody, kPad, top + 30, W - 2 * kPad, 22, hint, _c.text2);
            return;
        }
        const int16_t col = 82;
        for (uint8_t i = 0; i < p.count; i++) {
            const fleet::TraceEntry& e = line[i].e;
            const int16_t y = (int16_t)(top + i * step + 17);
            agoText(line[i].ageDs, buf, sizeof(buf));
            _textL(kFontSmall, kPad, y, buf, _c.muted);
            char via[24];
            const bool named =
                e.kind() == fleet::TraceKind::Parent && _traceVia(v, e.v, via, sizeof(via));
            if (e.kind() == fleet::TraceKind::Crash && p.reason[0] && e.at() == p.crashAt)
                snprintf(buf, sizeof(buf), "Absturz: %s", p.reason);
            else
                traceText(e, named ? via : nullptr, false, buf, sizeof(buf));
            _fitText(kFontSmall, buf, W - 2 * kPad - col);
            const bool strong = e.kind() == fleet::TraceKind::Crash ||
                                e.kind() == fleet::TraceKind::Start ||
                                e.kind() == fleet::TraceKind::Mark;
            _textL(kFontSmall, kPad + col, y, buf, strong ? _c.text : _c.text2);
        }
        if (pages > 1) _pager(bottom + 4, 36, _eventPage, pages, Act::EventPage);
    }

    // The device a Parent entry names by the end of its MAC ("" this hub);
    // false when the hub does not know it.
    bool _traceVia(const HubView& v, uint32_t tail, char* out, size_t len) const {
        out[0] = 0;
        if (_mesh && fleet::traceTail(_mesh->mac()) == (tail & 0xFFFFFF)) return true;
        for (uint8_t i = 0; i < v.allCount(); i++)
            if (fleet::traceTail(v.all(i).mac) == (tail & 0xFFFFFF)) {
                _shortName(v.all(i), out, len);
                return true;
            }
        return false;
    }

    // Device > Mehr: its settings (owner, 2026-12-16: the fields of Alle
    // Geräte for one device, with what the device reports), details,
    // updates, equipment and Netz verlassen.
    static constexpr int16_t kDevLineY = kBodyY + 70, kDevLineH = 36;
    void _drawDevMore(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        static const char* kNames[3] = {"Details", "Updates", "Ausstattung"};
        static const Sheet kSheets[3] = {Sheet::Details, Sheet::DevUpdates, Sheet::DevEquip};
        char who[28];
        int16_t x = _back();
        _who(*d, who, sizeof(who));
        _textL(kFontHead, x, kBodyY + 34, "Gerät", _c.text);
        _textL(kFontSmall, kPad, kSubY, who, _c.muted);
        // Lautstärke, Vibration, Helligkeit, Ladeziel as the device reports
        // them; in the accent where they differ from the standard of Alle
        // Geräte.
        const bool reach = _reach(*d), known = d->setFlags & fleet::kSetKnown;
        const bool piezo = d->setFlags & fleet::kSetPiezo, bat = d->battery != game::kNoBattery;
        const bool vibe = known && (d->setFlags & fleet::kSetVibe);
        const uint8_t vibeLevel = fleet::vibeLevel(d->setFlags);
        char vol[16], bri[8];
        if (known && piezo)
            snprintf(vol, sizeof(vol), "%u von %u", d->volume, sound::kVolumeMax);
        else
            strlcpy(vol, "–", sizeof(vol));
        if (known)
            _levelText(d->bright, bri, sizeof(bri));
        else
            strlcpy(bri, "–", sizeof(bri));
        const char* charge = !bat || d->chargeTarget > 1 ? "–" : _chargeWord(d->chargeTarget);
        const bool volOff = known && piezo && d->volume != v.allVolume;
        const bool briOff =
            known &&
            d->bright != fleet::kBrightnessSteps[v.allBright % sizeof(fleet::kBrightnessSteps)];
        const bool chgOff =
            bat && v.allCharge < 2 && d->chargeTarget <= 1 && d->chargeTarget != v.allCharge;
        const bool chgLock = bat && d->inSession;
        const bool vibeOff = vibe && vibeLevel != v.allVibe;
        const SetField f[4] = {
            {"LAUTSTÄRKE", vol, "10 von 10", volOff ? _c.accent : _c.text, kDevDrop,
             reach && (!known || piezo), false},
            {"VIBRATION", vibe ? _vibeWord(vibeLevel) : "–", "leicht",
             vibeOff ? _c.accent : _c.text, kDevDrop + 3, reach && vibe, false},
            {"HELLIGKEIT", bri, "100 %", briOff ? _c.accent : _c.text, kDevDrop + 1, reach, false},
            {"LADEZIEL", charge, "80 %", chgOff ? _c.accent : _c.text, kDevDrop + 2,
             bat && reach && !chgLock, chgLock}};
        const int16_t lineH = _fieldBlock(kDevLineY, kDevLineH, f, 4);
        // Two by two; the fourth gives the device up for another kit (owner,
        // 2026-12-10): it leaves its session, forgets the network and restarts.
        const int16_t gw = (W - 2 * kPad - 8) / 2, by = kDevLineY + lineH + 10;
        for (uint8_t i = 0; i < 3; i++) {
            int16_t bx = kPad + (i % 2) * (gw + 8), y = by + (i / 2) * 52;
            _button(bx, y, gw, 44, kNames[i], Btn::Secondary, Act::Sheet, (uint8_t)kSheets[i]);
            _tri(bx + gw - 18, y + 22, 1, 10, _c.text2);
        }
        if (reach)
            _confirmButton(kPad + gw + 8, by + 52, gw, 44, "Netz verlassen", Btn::Secondary,
                           _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::Forget, 0, d->mac));
        else
            _button(kPad + gw + 8, by + 52, gw, 44, "Netz verlassen", Btn::Off, Act::Cmd);
        _wrap(kFontSmall, kPad, by + 124, W - 2 * kPad, 17,
              chgLock ? "Die Felder oben gelten nur für dieses Gerät. Das Ladeziel ändert sich "
                        "nach der Sitzung."
                      : "Die Felder oben gelten nur für dieses Gerät. Unter Alle bedienen setzt "
                        "du sie für alle.",
              _c.muted);
        _devList(v, *d, (int16_t)(kDevLineY + lineH + 4));
    }

    // The list of a field of Gerät > Mehr, at y under its fields.
    void _devList(const HubView& v, const HubDev& d, int16_t y) {
        if (_drop < kDevDrop || _drop > kDevDrop + 3) return;
        const uint8_t k = (uint8_t)(_drop - kDevDrop);
        char name[24], scope[32], foot[200], step[16], store[64], event[64], t[16];
        SetOpt opt[2] = {};
        _shortName(d, name, sizeof(name));
        snprintf(scope, sizeof(scope), "FÜR %s", name);
        _upper(scope);
        int n = snprintf(foot, sizeof(foot),
                         "Gilt gleich für %s und bleibt dort gespeichert, bis du es unter Alle "
                         "Geräte für alle setzt.",
                         name);
        if (n < 0) n = 0;
        if (k == 1)
            snprintf(foot + n, sizeof(foot) - n, " Am Buzzer lässt sie sich auch selbst stellen.");
        const bool known = d.setFlags & fleet::kSetKnown;
        SetList l = {};
        l.scope = scope;
        l.scopeFill = _c.text2;
        l.kind = HubCmd::Kind::DevSet;
        l.field = k;
        l.mac = d.mac;
        l.foot = foot;
        if (k == 0) {
            l.title = "Lautstärke";
            l.about = "Wie laut dieser Buzzer piept. 0 ist stumm.";
            l.n = sound::kVolumeMax + 1;
            l.sel = known ? d.volume : v.allVolume;
            l.zero = true;
            snprintf(step, sizeof(step), "%u von %u", l.sel, sound::kVolumeMax);
            l.lo = "stumm";
            l.hi = "laut";
        } else if (k == 1) {
            l.title = "Helligkeit";
            l.about = "Wie hell dieser Buzzer leuchtet.";
            l.n = sizeof(fleet::kBrightnessSteps);
            l.sel = known ? _brightStep(d.bright) : v.allBright;
            if (known)
                _levelText(d.bright, step, sizeof(step));
            else
                _brightText(l.sel, step, sizeof(step));
            l.lo = "dunkel";
            l.hi = "hell";
        } else if (k == 3) {
            l.title = "Vibration";
            l.about = "Wie stark dieser Buzzer vibriert. Aus ist still, auch beim Blinken.";
            l.n = vibration::kLevelMax + 1;
            l.sel = (d.setFlags & fleet::kSetVibe) ? fleet::vibeLevel(d.setFlags) : v.allVibe;
            l.zero = true;
            strlcpy(step, _vibeName(l.sel), sizeof(step));
            l.lo = "aus";
            l.hi = "stark";
        } else {
            int m = snprintf(store, sizeof(store), "Schont den Akku, wenn das Gerät lagert.");
            if (d.fullStoreMin && m > 0) {
                _runtime(d.fullStoreMin, t, sizeof(t));
                snprintf(store + m, sizeof(store) - m, " Hält dann etwa %s.", t);
            }
            m = snprintf(event, sizeof(event), "Für den Einsatz: lädt bis 100 %%.");
            if (d.fullEventMin && m > 0) {
                _runtime(d.fullEventMin, t, sizeof(t));
                snprintf(event + m, sizeof(event) - m, " Hält dann etwa %s.", t);
            }
            opt[0] = {"80 %", store, false};
            opt[1] = {"Voll", event, false};
            l.title = "Ladeziel";
            l.about = "Bis wohin der Akku am Kabel lädt.";
            l.opt = opt;
            l.n = 2;
            l.sel = d.chargeTarget <= 1 ? d.chargeTarget : 0xFF;
        }
        l.stepText = step;
        _setList(y, l);
    }

    // Upper case in place, for a tag: a-z and ä, ö, ü.
    static void _upper(char* s) {
        for (uint8_t* p = (uint8_t*)s; *p; p++) {
            if (*p >= 'a' && *p <= 'z') {
                *p = (uint8_t)(*p - 'a' + 'A');
            } else if (*p == 0xC3 && (p[1] == 0xA4 || p[1] == 0xB6 || p[1] == 0xBC)) {
                p[1] = (uint8_t)(p[1] - 0x20);
                p++;
            }
        }
    }

    // A sheet of one device: back, title, who; returns the y for its rows.
    int16_t _devSheetHead(const HubDev& d, const char* title) {
        char who[28];
        int16_t x = _back();
        _who(d, who, sizeof(who));
        _textL(kFontHead, x, kBodyY + 34, title, _c.text);
        _textL(kFontSmall, kPad, kSubY, who, _c.muted);
        return kBodyY + 78;
    }

    // "35 min", "3:20 h".
    static void _runtime(uint16_t min, char* out, size_t len) {
        if (min < 60)
            snprintf(out, len, "%u min", min);
        else
            snprintf(out, len, "%u:%02u h", min / 60, min % 60);
    }

    // keep: px kept free at the right (a button there); col: where the
    // value starts. A value too long for its room takes the small type.
    void _infoRow(int16_t& y, const char* k, const char* val, uint16_t c, int16_t keep = 0,
                  int16_t col = 118) {
        char buf[64];
        strlcpy(buf, val, sizeof(buf) - 3);
        const int16_t w = W - 2 * kPad - col - keep;
        const AaFont& f = _typeFor(buf, w, kFontBody, kFontSmall);
        _fitText(f, buf, w);
        _textL(kFontSmall, kPad, y + 17, k, _c.muted);
        _textL(f, kPad + col, y + 17, buf, c);
        y += kInfoStep;
    }

    static bool _reach(const HubDev& d) {
        return d.state != HubDev::State::Parked && d.state != HubDev::State::Gone &&
               d.state != HubDev::State::Away;
    }

    static bool _buzzerBoard(const HubDev& d) {
        return d.ident.board == caps::kBoardBuzzerRev1 || d.ident.board == caps::kBoardBuzzerRev2;
    }

    // Device > Updates: its version against the newest, auto-update on or off.
    void _drawDevUpdates(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        char buf[40];
        int16_t y = _devSheetHead(*d, "Updates");
        _infoRow(y, "Firmware", _version(*d, buf, sizeof(buf)) ? buf : "–", _c.text);
        _infoRow(y, "Neuester Stand", fwver::format(v.newest, buf, sizeof(buf)), _c.text);
        _infoRow(y, "Stand",
                 !d->reported  ? "–"
                 : d->outdated ? "veraltet"
                               : "aktuell",
                 d->outdated ? _c.accent : _c.text);
        // The firmware is in, its filesystem broke off (HubDev::uiMissing).
        if (d->uiMissing) _infoRow(y, "Weboberfläche", "wird nachgeladen", _c.text);
        y += 22;
        _label(kPad, y, "AUTO-UPDATE");
        // Buzzerboards take it; it runs on release firmware, outside a
        // session, while the device rests.
        bool can = d->reported && _buzzerBoard(*d) && _reach(*d);
        int16_t half = (W - 2 * kPad - 8) / 2;
        auto put = [&](int16_t bx, const char* label, bool sel, uint8_t on) {
            if (!can)
                _button(bx, y + 8, half, 40, label, Btn::Off, Act::Cmd);
            else
                _cmdButton(bx, y + 8, half, 40, label, sel ? Btn::Primary : Btn::Secondary,
                           _cmd(HubCmd::Kind::Device, (uint8_t)HubDevOp::AutoUpdate, on, d->mac));
        };
        put(kPad, "An", d->autoUpdate, 1);
        put(kPad + half + 8, "Aus", !d->autoUpdate, 0);
        const char* hint;
        if (!d->reported)
            hint = "Noch keine Angaben vom Gerät.";
        else if (!_reach(*d))
            hint = "Das Gerät ist gerade nicht erreichbar.";
        else if (!_buzzerBoard(*d))
            hint = "Hubs kommen mit „Alle aktualisieren“ mit.";
        else if (fwver::channelOf(d->ident.fw) != fwver::Channel::Release)
            hint = "Wirkt nur mit Release-Firmware.";
        else
            hint = "Holt neue Releases selbst, wenn das Gerät ruht.";
        _wrap(kFontSmall, kPad, y + 70, W - 2 * kPad, 17, hint, _c.muted);
    }

    static const char* _boardText(uint8_t board) {
        switch (board) {
            case caps::kBoardBuzzerRev1:
                return "V1 (Buzzerboard Rev 1)";
            case caps::kBoardBuzzerRev2:
                return "V2 (Buzzerboard Rev 2)";
            case caps::kBoardHubC5:
                return "Hub C5";
            case caps::kBoardHubS3:
                return "Hub S3";
            default:
                return "–";
        }
    }

    // Device > Ausstattung: what is fitted (side keys on Rev 1).
    void _drawDevEquip(const HubView& v) {
        const HubDev* d = _sel(v);
        if (!d) return;
        int16_t y = _devSheetHead(*d, "Ausstattung");
        bool known = caps::known(d->ident);
        _infoRow(y, "Bauart", known ? _boardText(d->ident.board) : "–", _c.text);
        y += 22;
        _label(kPad, y, "SEITENTASTEN");
        if (known && d->ident.board == caps::kBoardBuzzerRev1) {
            bool side = d->ident.caps & caps::kSide;
            bool can = _reach(*d);
            int16_t half = (W - 2 * kPad - 8) / 2;
            auto put = [&](int16_t bx, const char* label, bool sel, uint16_t value) {
                if (!can)
                    _button(bx, y + 8, half, 40, label, Btn::Off, Act::Cmd);
                else
                    _cmdButton(bx, y + 8, half, 40, label, sel ? Btn::Primary : Btn::Secondary,
                               _cmd(HubCmd::Kind::Equip, caps::kEquipSide, value, d->mac));
            };
            put(kPad, "Bestückt", side, 1);
            put(kPad + half + 8, "Nicht bestückt", !side, 0);
            _wrap(kFontSmall, kPad, y + 70, W - 2 * kPad, 17,
                  can ? "Das Gerät speichert es." : "Das Gerät ist gerade nicht erreichbar.",
                  _c.muted);
        } else {
            const char* text = !known ? "Noch keine Angaben vom Gerät."
                               : d->ident.board == caps::kBoardBuzzerRev2 ? "Fest eingebaut."
                                                                          : "Keine.";
            _textL(kFontBody, kPad, y + 26, text, _c.text2);
        }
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
        const bool wide = W > HubBoard::kWidth;  // only a sheet of its own fit (_ownFit)
        int16_t y = _wrap(kFontTitle, kPad, kBodyY + (wide ? 36 : 60), W - 2 * kPad, 34,
                          _confirmTitle, _c.text);
        _wrap(kFontBody, kPad, y + 4, W - 2 * kPad, 22, _confirmText, _c.text2);
        int16_t half = (W - 2 * kPad - 8) / 2;
        if (_confirmWlan) {
            // The WiFi first leads on; the update as it is stays possible.
            const int16_t h3 = 44, third = (W - 2 * kPad - 16) / 3, by = _tabY - h3 - 10;
            const int16_t uw = wide ? third : (int16_t)(W - 2 * kPad);
            _button(kPad, by, wide ? third : half, h3, "Abbrechen", Btn::Secondary, Act::Close);
            Hit* u = _button((int16_t)(wide ? kPad + third + 8 : kPad + half + 8), by,
                             wide ? third : half, h3, _confirmKey, Btn::Secondary, Act::Cmd);
            if (u) u->cmd = _confirmCmd;
            _button((int16_t)(wide ? kPad + 2 * (third + 8) : kPad),
                    (int16_t)(wide ? by : by - h3 - 8), uw, h3, "WLAN einrichten", Btn::Primary,
                    Act::WlanOpen);
            return;
        }
        _button(kPad, _tabY - 72, half, 56, "Abbrechen", Btn::Secondary, Act::Close);
        // Deleting from the card: the key in red.
        bool gone = _confirmCmd.kind == HubCmd::Kind::SessionDelete ||
                    _confirmCmd.kind == HubCmd::Kind::GroupDelete ||
                    _confirmCmd.kind == HubCmd::Kind::Reset ||
                    _confirmCmd.kind == HubCmd::Kind::AsideEnd;
        Hit* h = _button(kPad + half + 8, _tabY - 72, half, 56, _confirmKey,
                         gone ? Btn::Wrong : Btn::Primary, Act::Cmd);
        if (h) h->cmd = _confirmCmd;
    }

    // The laptop left a session of the console's (owner, 2026-12-11): over
    // every page and sheet the seconds to the session's end on a ring, until
    // a key is tapped or the laptop is back.
    void _drawLaptopGone(const HubView& v) {
        char buf[72];
        _textL(kFontTitle, kPad, kBodyY + 36, "Laptop getrennt", _c.text);
        snprintf(buf, sizeof(buf), "Kommt der Laptop nicht zurück, endet Sitzung %c von selbst.",
                 game::room::letter(v.roomColor));
        // In Querformat the count at the right of the text.
        const bool side = W > HubBoard::kWidth;
        const int16_t tw = (int16_t)(W - 2 * kPad - (side ? 150 : 0));
        const int16_t ty = _wrap(kFontBody, kPad, kSubY + 4, tw, 22, buf, _c.text2);
        const int16_t cx = side ? W - kPad - 66 : W / 2, cy = kBodyY + (side ? 140 : 166), out = 58,
                      in = 48;
        _arc(cx, cy, out, in, (float)v.laptopGoneS / HubView::kLaptopGoneS, _c.accent, _c.line);
        snprintf(buf, sizeof(buf), "%u", v.laptopGoneS);
        _textC(kFontNum, cx, cy + 10, buf, _c.text);
        _textC(kFontSmall, cx, cy + 32, "Sekunden", _c.muted);
        _wrap(kFontSmall, kPad, side ? ty + 30 : cy + 86, tw, 18,
              "Offen halten: Der Hub führt die Sitzung weiter, bis der Laptop zurück ist.",
              _c.muted);
        const int16_t half = (W - 2 * kPad - 8) / 2, by = _tabY - (side ? 60 : 72),
                      bh = side ? 50 : 56;
        _cmdButton(kPad, by, half, bh, "Sofort beenden", Btn::Secondary,
                   _cmd(HubCmd::Kind::SessionEnd));
        _cmdButton(kPad + half + 8, by, half, bh, "Offen halten", Btn::Primary,
                   _cmd(HubCmd::Kind::KeepOpen));
    }

    // ── Teacher ──────────────────────────────────────────────────────────────
    // The buzzer hochkant, on: the keys in their colour (HubPauseSheet.h).
    void _buzzerPic(int16_t x, int16_t y, float k, uint8_t on, bool buzz) {
        _buzzerPose(x, y, k, false, on, buzz, 0);
    }

    // A key's mark before its label (docs/glossary.md, Pictures): the
    // Großer Knopf white, the keys as caps in their colour, the Kreuz a
    // plus. Size s, centred on cx/cy.
    enum class KeyMark : uint8_t { Buzz, Mitte, Left, Right, Cross, Up, Down };
    void _keyMark(int16_t cx, int16_t cy, int16_t s, KeyMark m) {
        const uint16_t glyph = hex565(0x1d1e26);
        const int16_t h = s / 2;
        switch (m) {
            case KeyMark::Buzz:
                _ring(cx, cy, h, h - 2, hex565(0x3d3e4c));
                _disc(cx, cy, h - 3, hex565(0xe8edf8));
                break;
            case KeyMark::Mitte:
                _frame->fillRoundRect(cx - h, cy - h, s, s, 3, _keyCol[4]);
                _mitte(cx, cy, s * 0.78f, glyph);
                break;
            case KeyMark::Left:
            case KeyMark::Right:
            case KeyMark::Up:
            case KeyMark::Down: {
                const uint8_t d = m == KeyMark::Up      ? 0
                                  : m == KeyMark::Right ? 1
                                  : m == KeyMark::Down  ? 2
                                                        : 3;
                const float o = s * 0.24f;
                _frame->fillRoundRect(cx - h, cy - h, s, s, 3, _keyCol[d]);
                _tri(cx + (d == 1   ? o
                           : d == 3 ? -o
                                    : 0),
                     cy + (d == 2   ? o
                           : d == 0 ? -o
                                    : 0),
                     d, s * 0.35f, glyph);
                break;
            }
            default:
                _fill(cx - h + 1, cy - 1, s - 2, 3, _c.text);
                _fill(cx - 1, cy - h + 1, 3, s - 2, _c.text);
                break;
        }
    }

    // ── Pause (owner, 2026-12-21, HubPauseSheet.h) ───────────────────────────
    // The side keys of the buzzer picture.
    static constexpr uint8_t kSideShoulders = 1u << 0, kSideHelp = 1u << 1, kSideBright = 1u << 2;
    uint32_t _pauseAt = 0;  // the pause shows since then
    bool _pauseSeen = false;
    // The Pausenblatt shows: the pause runs and no sheet lies over it, or
    // the guide is open.
    bool _pausePage(const HubView& v) const {
        return _sheet == Sheet::Guide || (v.paused && _sheet == Sheet::None);
    }
    // Every open sheet closes, their input ends.
    void _closeAll() {
        while (_sheet != Sheet::None) {
            if (_sheet == Sheet::Aside) _asideLeave();
            if (_sheet == Sheet::Pair) _push(_cmd(HubCmd::Kind::PairStop));
            if (_sheet == Sheet::Join) _push(_cmd(HubCmd::Kind::JoinStop));
            if (_sheet == Sheet::Confirm)
                _sheet = _confirmBack;
            else
                _closeSheet();
        }
        _drop = 0;
    }
    // A pause that starts shows its sheet, wherever the hub is.
    void _followPause(const HubView& v) {
        if (v.paused == _pauseSeen) return;
        _pauseSeen = v.paused;
        _pauseAt = _now;
        if (v.paused) _closeAll();
    }
    // ── Schnellstart (#582, HubStartSheet.h) ─────────────────────────────────
    // Which step of which path; lives until the hub restarts, so the sheet
    // can be closed and taken up again.
    HubStart _start;
    bool _startHas = false;    // the files are at the laptop from the last time
    bool _startOut = false;    // C5: the SD card is in the laptop's reader
    uint32_t _startUsbAt = 0;  // power on the cable without a laptop since
    enum class StartDo : uint8_t { Pick, Next, Back, Has, Out, In };
    static const char* _startName(StartPath p, bool full);
    StartIn _startIn(const HubView& v) const;
    void _followStart(const HubView& v);
    void _startEnds();
    void _startAct(const HubView& v, StartDo d, uint8_t a);
    void _startTile(const HubView& v, int16_t y);
    void _drawStart(const HubView& v);
    void _drawStartStep(const HubView& v);
    void _startGlyph(int16_t cx, int16_t cy, StartPath p);
    void _startHub(int16_t cx, int16_t cy, int16_t h);
    void _startLaptop(int16_t cx, int16_t cy, int16_t w);
    void _startCardPic(int16_t cx, int16_t cy, uint16_t c);
    void _startScene(StartStep s, bool done, int16_t x, int16_t y, int16_t w, int16_t h);
    void _startFiles(const StartCard& c, int16_t x, int16_t y, int16_t w);
    // ── Kennenlernfragen and the Proberunde (owner, 2026-12-21,
    // HubMeetSheet.h) ────────────────────────────────────────────────────────
    bool _meetList = false;  // the sheet shows the Kategorien
    uint8_t _meetPage = 0;
    void _meetRow(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    void _meetLast(const HubView& v, int16_t y, int16_t h);
    void _drawMeet(const HubView& v);
    void _drawMeetCats(const HubView& v);
    void _meetPreview(const MeetQuestion& m, bool anon, int16_t x, int16_t y, int16_t w, int16_t h);
    void _meetSteps(const MeetQuestion& m, int16_t x, int16_t y, int16_t w);
    void _meetPoles(const QuizQuestion& q, int16_t x, int16_t base, int16_t w);
    void _drawMeetRound(const HubView& v);
    void _meetRows(const HubView& v, const QuizQuestion& q, int16_t y0, int16_t y1);
    void _meetAfter(const HubView& v, int16_t by);
    void _practiceRow(const HubView& v, int16_t y, int16_t h);
    void _drawPractice(const HubView& v);
    // ── The Ablauf the console leads (#593, HubCardsSheet.h) ─────────────────
    bool _cardsOn = false;    // it is there
    uint8_t _cardSel = 0;     // the key of the card picked, 0 = none
    uint8_t _cardPlace = 0;   // where it stood, for Rückgängig
    uint8_t _cardUndoAt = 0;  // where a card left last, counted from the first that comes
    uint8_t _cardFrom = 0;    // the list on the sheet: 1 + CardList, 0 = none
    uint8_t _cardPage = 0;    // its page
    uint8_t _cardAddAt = 0;   // In den Ablauf: as Act::CardAdd
    uint8_t _cardAfter = 0;   // the card it goes behind
    uint32_t _cardAskAt = 0;  // its text was asked for, 0 = ask
    // The keys there were when something new was asked for; what came in then.
    static constexpr uint8_t kNoneSought = 0xFF;
    uint8_t _cardHad[HubCards::kMax] = {}, _cardHadN = kNoneSought, _cardNew = 0;
    void _followCards(const HubView& v);
    void _cardAct(const HubView& v, Act act, uint8_t a);
    void _cardTapped(const HubView& v, const HubCmd& c);
    HubCmd _cardCmd(CardDo act, uint8_t value = CardTap::kNoValue) const;
    HubCmd _cardAddCmd(CardAdd what, uint8_t value = CardTap::kNoValue) const;
    void _cardsZone(const HubView& v, bool big);
    void _cardsSide(const HubView& v, int16_t axis, uint16_t dot, uint16_t dots, uint8_t pastN,
                    int16_t vw);
    void _cardsRow(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    bool _cardsSay(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    void _sayPanel(const char* s, bool answer, int16_t x, int16_t y, int16_t w, int16_t h);
    static const char* _cardsWho(const HubView& v);
    void _cardBox(const HubView& v, const HubCard& c, int16_t x, int16_t y, int16_t w, int16_t h,
                  bool big);
    void _cardGlyph(HubCard::Kind kind, int16_t cx, int16_t cy, uint16_t ink, uint16_t bg);
    void _cardUndo(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    void _plusDisc(int16_t x, int16_t y, uint8_t how);
    void _drawCardOpen(const HubView& v);
    void _cardText(const HubView& v, const HubCard& c, int16_t x, int16_t y, int16_t w, int16_t h);
    void _cardField(int16_t x, int16_t y, int16_t w, int16_t h, const char* name, const char* value,
                    bool on, CardList list);
    void _drawCardAdd(const HubView& v);
    void _drawCardList(const HubView& v, CardList list, uint32_t mask, uint8_t at);
    // ── Ohne Sitzung (HubAsideSheet.h) ───────────────────────────────────────
    enum class AsidePage : uint8_t { Menu, Feedback, Groups, Crash };
    AsidePage _asidePage = AsidePage::Menu;
    uint8_t _asideGroups = 4, _asideMin = 2;  // as picked for the next game
    static bool _asideOn(const HubView& v);
    int16_t _asideBeside(const HubView& v, int16_t y);
    void _asideTile(const HubView& v, int16_t x, int16_t y, int16_t w);
    void _asideOpens(const HubView& v);
    void _asideTo(const HubView& v, AsidePage p);
    void _asideLeave();
    void _asideHead(const char* title);
    void _asideFields(int16_t y, int16_t w, uint8_t n, uint8_t on, const char* const* names,
                      Act act, uint8_t first);
    const char* _asideName(const HubView& v, const uint8_t* mac, char* buf, size_t len);
    bool _asideCalls(const HubView& v, HubAsideView::Game game, const HubCmd& again);
    void _drawAside(const HubView& v);
    void _drawFeedbackSetup(const HubView& v);
    void _drawFeedback(const HubView& v);
    void _drawGroups(const HubView& v);
    void _drawCrash(const HubView& v);

    void _drawPausePage(const HubView& v);
    int16_t _pausePill(const HubView& v, int16_t room, int16_t base, uint16_t ground);
    static constexpr int16_t kPillMin = 42;  // its room without the word
    int16_t _pausePoses(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h, bool under);
    int16_t _pauseSides(const HubView& v, int16_t x, int16_t y, int16_t w, bool two);
    int16_t _pauseCells(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    void _pauseRow(int16_t x, int16_t y, int16_t w, const PauseRow& r, bool two);
    void _pauseHeld(const PauseHold& h, int16_t x, int16_t cy, bool down);
    void _turnSign(int16_t cx, int16_t cy, int16_t r, uint16_t c);
    template <typename Test>
    void _pauseNames(const HubView& v, char* out, size_t len, uint8_t most, Test test);
    void _buzzerPose(int16_t x, int16_t y, float k, bool across, uint8_t on, bool buzz,
                     uint8_t side, uint8_t people = 0, bool white = false);
    int16_t _pausePersons(const HubView& v, int16_t x, int16_t y, int16_t w, uint8_t people);
    int16_t _poseSign(int16_t x, int16_t cy, int16_t h, PausePose p, uint16_t c, bool draw);
    void _helpKey(int16_t cx, int16_t cy, int16_t s);
    void _brightKey(int16_t cx, int16_t cy, int16_t s);

    // ── Results at the hub (owner, 2026-12-21, HubEndSheet.h) ────────────────
    // The session "Sitzung beendet" and Mitnehmen are about, found again in
    // the listing by its folder's name; level: index in groups, -1 = top.
    struct One {
        char name[sizeof(SessionEnd::name)];
        int16_t level;
        uint32_t askedAt;  // for its level's listing, 0 = not yet
        uint8_t asks;
    };
    One _one = {};
    static constexpr uint32_t kOneAskMs = 3000;   // until the listing is asked for again
    static constexpr uint32_t kReleaseMs = 4000;  // releasing took too long
    static constexpr uint32_t kGiveMs = 5000;     // until the card is offered again
#if defined(FEATURE_USB_DRIVE) && FEATURE_USB_DRIVE
    bool _usbDrive = true;  // this hub gives a laptop its SD card (S3)
#else
    bool _usbDrive = false;
#endif
    uint16_t _endSeen = 0;  // HubView::endGen
    bool _endDue = false;   // its page waits for a sheet to close
    bool _mainEnded = false;
    uint8_t _endPage = 0;
    uint32_t _takeAt = 0, _giveAt = 0;  // the release and the card asked for
    bool _takeAway = false;             // the SD card was at the laptop
    void _followEnd(const HubView& v);
    void _endName(const EndPlayer& p, char* out, size_t len) const;
    const EndPlayer* _endPlayer(const HubView& v, uint16_t n) const;
    void _endFigure(const EndPlayer& p, int16_t cx, int16_t cy, int16_t r);
    void _setOne(const char* name, int16_t level);
    void _setEnd(const SessionEnd& e, int16_t level) {
        // A group's folder that is gone has index -1 as the top level has.
        _setOne(!e.level[0] || level >= 0 ? e.name : "", level);
    }
    int16_t _oneAt(const HubView& v);
    void _leaveOne();
    void _openSaved(const HubView& v, uint8_t i);
    void _openTake(const HubView& v, uint8_t i);
    void _closeTake();
    TakeStep _takeStep(const HubView& v, int16_t at);
    void _drawEnd(const HubView& v);
    void _endPlaces(const HubView& v, const SessionEnd& e, int16_t x, int16_t y, int16_t w,
                    int16_t h);
    void _endStats(const SessionEnd& e, int16_t x, int16_t y, int16_t w, int16_t h);
    void _drawStanding(const HubView& v);
    void _drawResult(const HubView& v);
    void _resultBars(const PastRound& p, const RoundDetail* d, int16_t x, int16_t y, int16_t w,
                     int16_t h);
    void _drawTake(const HubView& v);
    void _keepOrDelete(const HubView& v, int16_t at, int16_t x, int16_t y, int16_t w, int16_t h);
    // ── The hub in a lent kit (HubKitSheets.h) ───────────────────────────────
    // Dim and off by itself: the loop feeds _sleepIn (under _mux), the input
    // task decides, the UI task draws the last minute.
    HubSleep _sleep;
    HubSleep::In _sleepIn;
    volatile HubSleep::State _sleepShown = HubSleep::State::Awake;
    volatile uint8_t _sleepLeft = 0;
    volatile bool _sleepAgain = false;  // the board stayed on: from the start
    // Datum und Uhrzeit: the date picked; + or - held (Act::ClockStep's a)
    // and when it goes on, 0 = none.
    timesync::Civil _clk = {};
    bool _clkAsk = false, _clkAsked = false;
    uint8_t _clkHeld = 0;
    uint32_t _clkHoldAt = 0;
    // Diagnose speichern: when it was tapped, whether it was sent.
    uint32_t _diagAt = 0;
    bool _diagRun = false;
    static uint16_t _nearCount(const HubView& v, uint16_t& buzzers);
    void _wakePic(int16_t x, int16_t y, float k, bool rev2, int16_t shaft);
    void _wakePics(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    void _wakeHelp(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h, int16_t foot = 0);
    void _drawNoBuzzer(const HubView& v);

    // ── Buzzer eines anderen Hubs (HubMoveSheet.h, #586) ─────────────────────
    uint8_t _movePage = 0;
    void _moveButton(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h);
    // The amber step beside _moveButton: not while buzzers ask.
    static Btn _moveNext(const HubView& v) {
        return !v.session && v.move && v.move->open() ? Btn::Secondary : Btn::Primary;
    }
    int16_t _moveStep(int16_t x, int16_t y, int16_t w, uint8_t n, const char* text);
    void _drawMoveHelp(const HubView& v);
    void _drawMove(const HubView& v);
    void _moveRow(const HubMoveDev& d, int16_t x, int16_t y, int16_t w, int16_t h, bool roomy);
    void _sleepFeed(const HubView& v);
    bool _sleepTouch(uint32_t now);
    void _sampleSleep(uint32_t now);
    void _sleepShow(uint32_t now);
    void _drawOffRing(const char* title, uint32_t left, uint32_t of, const char* hint,
                      uint16_t ink);
    void _drawSwitchOff(const HubView& v);
    void _drawSettingsMore(const HubView& v, int16_t y);
    void _clockOpens(const HubView& v, bool ask);
    void _clockStep(uint8_t a);
    void _clockHold();
    void _clockSend();
    void _drawClock(const HubView& v);
    void _clockRow(int16_t y, hubdate::Field f);
    void _diagGoes(const HubView& v);
    void _drawDiag(const HubView& v);

    // Presenter-Zeile (owner, 2026-12-17): while a Presenter-Buzzer is in
    // the session, one line above the tabs says what its keys do now
    // (PresenterKeys.h, the same HubGame acts on); a tap opens its keys. The
    // big key's mark also stands on the hub's button that does the same as
    // Buzz (_buzzTag).
    const HubDev* _presenter(const HubView& v) const {
        uint8_t count;
        return v.session ? _firstTeacher(v, count) : nullptr;
    }
    // With the console connected the held keys are the console's.
    static bool _presenterHolds(const HubView& v) { return v.console; }

    // The words of the hub's buttons that do the same (owner, 2026-12-17).
    const char* _presenterWord(const HubView& v, PresenterDo d) const {
        static char buf[28];
        const PresenterCtx& c = v.presenter;
        switch (d) {
            case PresenterDo::PlanGo:
                return _big == Zone::Flow ? "Stellen" : "Weiter";
            case PresenterDo::PlanSkip:
                return "Überspringen";
            case PresenterDo::PlanBack:
            case PresenterDo::Back:
                return "Zurück";
            case PresenterDo::Offer: {
                if (c.ready == PresenterReady::Quiz) return "Nächste Frage";
                static const char* kOffer[kHubPresetCount] = {
                    "Ja / Nein",  "3 Antworten", "4 Antworten", "Schnellrunde",
                    "Skala 1–10", "Melden",      "Skala 1–5",   "Skala 0–10"};
                snprintf(buf, sizeof(buf), "%s starten",
                         c.offer < kHubPresetCount ? kOffer[c.offer] : "Runde");
                return buf;
            }
            case PresenterDo::OfferStep:
                return c.ready == PresenterReady::Quiz ? "Andere Frage" : "Andere Art";
            case PresenterDo::CallOn:
                return "Drannehmen";
            case PresenterDo::Close:
                if (c.raise) return "Beenden";
                if (c.catalog || (c.choice && game::marksResolve(v.marks) && !_presenterHolds(v)))
                    return "Auflösen";
                return "Schließen";
            case PresenterDo::Mark:
            case PresenterDo::SetRight:
                return "Richtige";
            case PresenterDo::Resolve:
                return "Auflösen";
            case PresenterDo::Weiter:
                return "Weiter";
            case PresenterDo::Change:
                return "Ändern";
            case PresenterDo::Next:
                return "Weiter";
            case PresenterDo::Withdraw:
                return "Zurückziehen";
            case PresenterDo::Reopen:
                return "Öffnen";
            case PresenterDo::Unresolve:
                return "Zurücknehmen";
            case PresenterDo::RateRight:
                return "Ja";
            case PresenterDo::RateWrong:
                return "Nein";
            case PresenterDo::Pause:
                return "Pause";
            case PresenterDo::Resume:
                return "Weiter";
            case PresenterDo::StartTime:
                return "Zeit starten";
            case PresenterDo::RateBack:
                return "Urteil zurück";
            default:
                return "";
        }
    }
    // The big key as a key cap like the others: the buzzer's dark body with
    // the big white button.
    void _bigKey(int16_t cx, int16_t cy, int16_t s) {
        const int16_t h = s / 2;
        _frame->fillRoundRect(cx - h, cy - h, s, s, 3, hex565(0x1d1e26));
        _disc(cx, cy, s * 0.3f, hex565(0xffffff));
    }
    // The answer keys in their colours, for "a direction picks the answer".
    void _crossMark(int16_t cx, int16_t cy, int16_t s, uint16_t keys) {
        using game::Key;
        const int16_t o = s * 0.32f, t = s * 0.26f;
        if (keys & presenterKeyBit(Key::Up)) _tri(cx, cy - o, 0, t, _keyCol[0]);
        if (keys & presenterKeyBit(Key::Right)) _tri(cx + o, cy, 1, t, _keyCol[1]);
        if (keys & presenterKeyBit(Key::Down)) _tri(cx, cy + o, 2, t, _keyCol[2]);
        if (keys & presenterKeyBit(Key::Left)) _tri(cx - o, cy, 3, t, _keyCol[3]);
    }
    // One hint's keys: the width, drawn at x centred on cy when draw.
    int16_t _hintKeys(int16_t x, int16_t cy, const PresenterHint& h, bool draw) {
        using game::Key;
        const int16_t s = 13;
        const bool answer = h.does == PresenterDo::Mark || h.does == PresenterDo::SetRight ||
                            h.does == PresenterDo::Change;
        if (answer) {
            if (draw) _crossMark(x + 8, cy, 17, h.keys);
            return 16;
        }
        static const Key kKeys[6] = {Key::Buzz,  Key::Enter, Key::Left,
                                     Key::Right, Key::Up,    Key::Down};
        int16_t w = 0;
        for (Key k : kKeys) {
            if (!(h.keys & presenterKeyBit(k))) continue;
            if (draw && k == Key::Buzz)
                _bigKey(x + w + s / 2, cy, s);
            else if (draw)
                _keyMark(x + w + s / 2, cy, s,
                         k == Key::Enter  ? KeyMark::Mitte
                         : k == Key::Left ? KeyMark::Left
                         : k == Key::Up   ? KeyMark::Up
                         : k == Key::Down ? KeyMark::Down
                                          : KeyMark::Right);
            w += s + 3;
        }
        return w - 3;
    }
    void _drawKeys(const HubView& v) {
        const HubDev* t = _presenter(v);
        if (!t) return;
        const int16_t y = _tabY, h = kKeysH, cy = y + h / 2;
        _fill(0, y, W, h, _c.panel);
        _hline(0, y, W, _c.line);
        const bool hold = _presenterHolds(v);
        PresenterHint hints[4];
        const uint8_t n = presenterHints(v.presenter, hold, hints);
        // Its last press lights the ring and what the press did (owner,
        // 2026-12-17: which buzzer is in my hand?).
        const uint16_t pressed =
            v.presenterPress ? presenterKeyBit((game::Key)(v.presenterPress - 1)) : 0;
        // The presenter: its figure in the double ring of the Geräteleiste,
        // as on its cap; its name where the keys leave room.
        int16_t x = kPad + 4;
        _figureDisc(x, cy, 8, _figureNo(*t), t->n, false, kFontSmall);
        _ring(x, cy, pressed ? 13 : 12, 10, pressed ? _c.text : _c.text2);
        x += 18;
        constexpr int16_t kGap = 9, kKeyGap = 4;
        int16_t need = hold ? _w(kFontLabel, "1 S HALTEN", 1) + kGap : 0;
        for (uint8_t i = 0; i < n; i++)
            need += _hintKeys(0, 0, hints[i], false) + kKeyGap +
                    _w(kFontSmall, _presenterWord(v, hints[i].does)) + kGap;
        char name[24];
        _shortName(*t, name, sizeof(name));
        const int16_t nw = _w(kFontSmall, name);
        if (name[0] && x + nw + kGap + need <= W - kPad + kGap)
            x += _textL(kFontSmall, x, cy + 5, name, _c.text2) + kGap;
        if (hold) x += _textL(kFontLabel, x, cy + 5, "1 S HALTEN", _c.muted, 1) + kGap;
        for (uint8_t i = 0; i < n; i++) {
            const char* word = _presenterWord(v, hints[i].does);
            const int16_t kw = _hintKeys(0, 0, hints[i], false);
            const int16_t iw = kw + kKeyGap + _w(kFontSmall, word);
            const bool lit = (hints[i].keys & pressed) != 0;
            if (lit) _frame->fillRoundRect(x - 3, y + 4, iw + 6, h - 8, 4, _c.text);
            _hintKeys(x, cy, hints[i], true);
            _textL(kFontSmall, x + kw + kKeyGap, cy + 5, word, lit ? _c.ink : _c.text);
            x += iw + kGap;
        }
        _hit(0, y, W, h, Act::Sheet, (uint8_t)Sheet::TeacherKeys);
    }
    // A hub button does d: the same as Buzz of the Presenter-Buzzer now.
    bool _buzzSame(const HubView& v, PresenterDo d) const {
        // Buzz ends a pause with a console as well.
        return _presenter(v) && (v.paused || !_presenterHolds(v)) &&
               presenterDo(v.presenter, game::Key::Buzz) == d;
    }
    // Room at the right of the next button for the big key's mark.
    int16_t _tagR = 0;
    // With Play in Ablauf the big key's mark is on Play (_drawPlay).
    bool _playTakes() const { return _playOn && !_stepCatch; }
    void _tagRoom(const HubView& v, PresenterDo d) {
        _tagR = (v.paused || !_playTakes()) && _buzzSame(v, d) ? 26 : 0;
    }
    // The big key's mark on such a button.
    void _buzzTag(const HubView& v, PresenterDo d, int16_t x, int16_t y, int16_t w, int16_t h) {
        if ((v.paused || !_playTakes()) && _buzzSame(v, d)) _bigKey(x + w - 18, y + h / 2, 18);
    }

    // Presenter-Buzzer (owner, 2026-12-16, #620): what its keys do, with the
    // buzzer picture of #591. Right after a device became the Presenter-Buzzer
    // and from the sheet Presenter. The keys as in docs/hub.md,
    // "Presenter-Buzzer".
    void _drawTeacherKeys(const HubView& v) {
        char buf[64], who[28];
        _title("Presenter-Buzzer", true);
        const HubDev* d = nullptr;
        if (_keysNew)
            for (uint8_t i = 0; i < v.devCount && !d; i++)
                if (memcmp(v.dev[i].mac, _keysMac, 6) == 0) d = &v.dev[i];
        if (d) {
            _who(*d, who, sizeof(who));
            snprintf(buf, sizeof(buf), "%s ist jetzt Presenter-Buzzer.", who);
        } else {
            strlcpy(buf, "Damit steuerst du, er spielt nicht mit.", sizeof(buf));
        }
        _fitText(kFontSmall, buf, W - 2 * kPad);
        _textL(kFontSmall, kPad, kBodyY + 60, buf, _c.muted);
        // The picture at the left, every key lit; the labels at the right.
        const float k = 1.4f;
        const int16_t px = kPad, py = kBodyY + 72;
        _buzzerPic(px, py, k, 0x1F, true);
        const int16_t lx = px + (int16_t)(65.2f * k) + 12, tw = W - kPad - lx;
        struct Row {
            KeyMark mark;
            const char* name;
            const char* what;
        };
        static const Row kRows[4] = {
            {KeyMark::Buzz, "Großer Knopf",
             "Wie der gelbe Knopf am Hub: stellen, schließen, weiter"},
            {KeyMark::Mitte, "Mitte", "Einen Schritt zurück. 1 s halten: Pause"},
            {KeyMark::Right, "Links, Rechts", "Zurück, überspringen oder eine andere Frage"},
            {KeyMark::Cross, "Kreuz",
             "Die richtige Antwort, in der Schnellrunde oben Ja und unten Nein"},
        };
        // In Querformat two keys side by side.
        const bool side = W > HubBoard::kWidth;
        const int16_t cw = side ? (int16_t)((tw - 12) / 2) : tw;
        int16_t y = py, end = py;
        for (uint8_t i = 0; i < 4; i++) {
            const Row& r = kRows[i];
            const int16_t rx = side ? (int16_t)(lx + i % 2 * (cw + 12)) : lx;
            if (side && i % 2 == 0) y = end;
            int16_t nx = rx + 22;
            if (r.mark == KeyMark::Right) {
                _keyMark(rx + 7, y + 7, 14, KeyMark::Left);
                _keyMark(rx + 25, y + 7, 14, KeyMark::Right);
                nx = rx + 40;
            } else {
                _keyMark(rx + 7, y + 7, 14, r.mark);
            }
            _textL(kFontBodyBold, nx, y + 13, r.name, _c.text);
            const int16_t e = _wrap(kFontSmall, rx, y + 31, cw, 16, r.what, _c.text2) + 4;
            if (!side)
                y = e;
            else if (e > end)
                end = e;
        }
        if (side) y = end;
        // In Querformat the note and Fertig stay right of the picture.
        if (W > HubBoard::kWidth) {
            _textL(kFontSmall, lx, y + 8, "Am Buzzer leuchten nur Tasten, die wirken.", _c.muted);
            if (_keysNew) _button(lx, _tabY - 48, tw, 40, "Fertig", Btn::Primary, Act::Close);
            return;
        }
        const int16_t picEnd = py + (int16_t)(118.2f * k);
        _textL(kFontSmall, kPad, (y > picEnd ? y : picEnd) + 10,
               "Am Buzzer leuchten nur Tasten, die wirken.", _c.muted);
        if (_keysNew)
            _button(kPad, _tabY - 52, W - 2 * kPad, 44, "Fertig", Btn::Primary, Act::Close);
    }

    void _drawTeacherAdd(const HubView& v) {
        _title("Presenter hinzufügen", true);
        uint8_t count;
        const HubDev* t = _firstTeacher(v, count);
        char buf[48], who[28];
        if (t) {
            _who(*t, who, sizeof(who));
            snprintf(buf, sizeof(buf), count > 1 ? "Jetzt: %s und %u weitere" : "Jetzt: %s", who,
                     count - 1);
        } else {
            snprintf(buf, sizeof(buf), "Noch kein Presenter-Buzzer");
        }
        _textL(kFontSmall, kPad, kBodyY + 60, buf, _c.muted);
        // "Am Buzzer selbst" until 2026-12-16 "Buzzer anlehrern" (#620).
        static const char* kTitles[3] = {"Aus der Liste", "Zufälliges Gerät", "Am Buzzer selbst"};
        static const char* kTexts[3] = {"Antippen, es blinkt, dann bestätigen",
                                        "Der Hub wählt eins, wenn es egal ist",
                                        "Mitte und eine kurze Folge drücken"};
        static const Sheet kSheets[3] = {Sheet::TeacherList, Sheet::TeacherRandom, Sheet::Pair};
        // Lower rows in Querformat.
        const int16_t ph = W > HubBoard::kWidth ? 60 : 76, cy = ph / 2;
        for (uint8_t i = 0; i < 3; i++) {
            int16_t y = (int16_t)(kBodyY + 76 + i * (ph + 10));
            _panel(kPad, y, W - 2 * kPad, ph, _pressed(kPad, y, W - 2 * kPad, ph));
            char pos[4];
            snprintf(pos, sizeof(pos), "%u", i + 1);
            _ring(kPad + 24, y + cy, 13, 11, _c.text2);
            _textC(kFontLabel, kPad + 24, y + cy + 6, pos, _c.text);
            _textL(kFontHead, kPad + 48, y + cy - 4, kTitles[i], _c.text);
            _textL(kFontSmall, kPad + 48, y + cy + 18, kTexts[i], _c.muted);
            _tri(W - kPad - 16, y + cy, 1, 10, _c.accent);
            _hit(kPad, y, W - 2 * kPad, ph, Act::Sheet, (uint8_t)kSheets[i]);
        }
    }

    void _drawTeacherList(const HubView& v) {
        _title("Aus der Liste", true);
        _textL(kFontSmall, kPad, kBodyY + 60, "Antippen lässt das Gerät blinken.", _c.muted);
        _devList(v, kBodyY + 68, _tabY - 64, Act::TeacherPick);
        const HubDev* d = _sel(v);
        if (d) {
            char buf[40], who[28];
            _who(*d, who, sizeof(who));
            snprintf(buf, sizeof(buf), "%s als Presenter", who);
            _button(kPad, _tabY - 56, W - 2 * kPad, 48, buf, Btn::Primary, Act::TeacherSet);
        } else {
            _button(kPad, _tabY - 56, W - 2 * kPad, 48, "Als Presenter", Btn::Off, Act::TeacherSet);
        }
    }

    void _drawTeacherRandom(const HubView& v) {
        _title("Zufälliges Gerät", true);
        const HubDev* d = _sel(v);
        if (!d) {
            _textC(kFontBody, W / 2, kBodyY + 160, "Kein Gerät zum Mitspielen erreichbar",
                   _c.muted);
            return;
        }
        char buf[40];
        int16_t cy = kBodyY + 140;
        _ring(W / 2, cy, 48, 45, _c.accent);
        _ring(W / 2, cy, 55, 53, _c.accent);
        snprintf(buf, sizeof(buf), "%u", d->n);
        _textC(kFontNum, W / 2, cy + 16, d->n ? buf : "–", _c.text);
        _shortName(*d, buf, sizeof(buf));
        _textC(kFontTitle, W / 2, cy + 94, buf, _c.text);
        _textC(kFontBody, W / 2, cy + 120, "blinkt jetzt", _c.muted);
        int16_t half = (W - 2 * kPad - 8) / 2;
        _button(kPad, _tabY - 56, half, 48, "Anderes", Btn::Secondary, Act::RandomAgain);
        _button(kPad + half + 8, _tabY - 56, half, 48, "Als Presenter", Btn::Primary,
                Act::TeacherSet);
    }

    // A key symbol for the pairing sequence: Mitte (X) or an arrow.
    void _seqKey(int16_t x, int16_t y, int16_t s, uint8_t key,
                 uint8_t look /*0 todo 1 next 2 done*/) {
        uint16_t fill = look == 2 ? _c.text2 : _c.panel;
        _fill(x, y, s, s, fill);
        if (look == 1) {
            _rect(x - 2, y - 2, s + 4, s + 4, _c.accent);
        } else {
            _rect(x, y, s, s, look == 2 ? _c.text2 : _c.line2);
        }
        uint16_t ink = look == 2 ? _c.ink : _c.text;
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
        _title("Am Buzzer selbst", true);
        int16_t tx = kPad + _textL(kFontBody, kPad, kBodyY + 66, "Am Buzzer ", _c.text2);
        tx += _mitteText(kFontBody, tx, kBodyY + 66, _c.text2);
        _textL(kFontBody, tx, kBodyY + 66, " drücken,", _c.text2);
        _textL(kFontBody, kPad, kBodyY + 86, "dann diese Folge der Reihe nach:", _c.text2);
        if (!v.pairing || !v.pairLen) {
            _textC(kFontBody, W / 2, kBodyY + 160, "Folge wird erstellt …", _c.muted);
            return;
        }
        // The buzzer with the first key lit (#591): beside the steps in
        // Querformat, else in the room under the notes.
        const bool wide = W > HubBoard::kWidth;
        const int16_t s = 40, gap = 8;
        int16_t total = v.pairLen * s + (v.pairLen - 1) * gap;
        int16_t x0 = wide ? kPad : (W - total) / 2, y = kBodyY + 104;
        if (!v.pairDone && wide)
            _buzzerPic(W - kPad - 96, kBodyY + 52, 1.2f, 1u << 4, false);
        else if (!v.pairDone)
            _buzzerPic((int16_t)(W / 2 - 29), kBodyY + 244, 0.9f, 1u << 4, false);
        for (uint8_t i = 0; i < v.pairLen; i++) {
            uint8_t look = v.pairDone || i < v.pairBest ? 2 : i == v.pairBest ? 1 : 0;
            _seqKey(x0 + i * (s + gap), y, s, v.pairSeq[i], look);
        }
        const HubDev* d =
            v.pairBestDev >= 0 && v.pairBestDev < v.devCount ? &v.dev[v.pairBestDev] : nullptr;
        // In Querformat closer, so the notes keep clear of the buttons.
        const bool side = W > HubBoard::kWidth;
        int16_t sy = y + s + (side ? 40 : 46);
        if (v.pairDone && d) {
            _who(*d, who, sizeof(who));
            _disc(kPad + 14, sy - 6, 14, _c.right);
            _check(kPad + 14, sy - 6, 16, _c.text);
            snprintf(buf, sizeof(buf), "%s ist Presenter", who);
            _textL(kFontHead, kPad + 38, sy + 2, buf, _c.text);
            _cmdButton(kPad, _tabY - 56, W - 2 * kPad, 48, "Fertig", Btn::Primary,
                       _cmd(HubCmd::Kind::PairStop));
            return;
        }
        if (d && v.pairBest > 0) {
            _who(*d, who, sizeof(who));
            snprintf(buf, sizeof(buf), "%s: %u von %u", who, v.pairBest, v.pairLen);
            _textL(kFontHead, kPad, sy, buf, _c.text);
        } else {
            int16_t wx = kPad + _textL(kFontHead, kPad, sy, "Warte auf ", _c.muted);
            wx += _mitteText(kFontHead, wx, sy, _c.muted);
            _textL(kFontHead, wx, sy, " …", _c.muted);
        }
        _textL(kFontSmall, kPad, sy + (side ? 24 : 26), "Die Säule am Buzzer zeigt jeden Schritt.",
               _c.muted);
        _textL(kFontSmall, kPad, sy + (side ? 42 : 44), "Eine falsche Taste fängt von vorn an.",
               _c.muted);
        int16_t half = (W - 2 * kPad - 8) / 2;
        const int16_t by = _tabY - (side ? 52 : 56), bh = side ? 44 : 48;
        _cmdButton(kPad, by, half, bh, "Abbrechen", Btn::Secondary, _cmd(HubCmd::Kind::PairStop));
        _cmdButton(kPad + half + 8, by, half, bh, "Neue Folge", Btn::Secondary,
                   _cmd(HubCmd::Kind::PairStart));
    }

    // ── Alle Geräte ──────────────────────────────────────────────────────────
    // Every device as a list (owner, 2026-12-19: the overlay where devices
    // are sorted and picked): by Nr., Name, Farbe, Punkte or Akku. The
    // circle at the left picks a device, the rest of its row opens it.
    // Bedienen acts on the devices picked; with none or all picked on every
    // device (the standards for all, light and power, Funknetz prüfen).
    enum class AllSort : uint8_t { Number, Name, Colour, Score, Battery };
    AllSort _allSort = AllSort::Number;
    uint16_t _allPage = 0, _allPages = 1;
    uint8_t _pickMac[HubView::kMaxDevs][6] = {};
    uint8_t _pickedN = 0;

    bool _isPicked(const uint8_t* mac) const {
        for (uint8_t i = 0; i < _pickedN; i++)
            if (memcmp(_pickMac[i], mac, 6) == 0) return true;
        return false;
    }
    void _togglePick(const uint8_t* mac) {
        for (uint8_t i = 0; i < _pickedN; i++)
            if (memcmp(_pickMac[i], mac, 6) == 0) {
                memmove(_pickMac[i], _pickMac[i + 1], (size_t)(_pickedN - i - 1) * 6);
                _pickedN--;
                return;
            }
        if (_pickedN < HubView::kMaxDevs) memcpy(_pickMac[_pickedN++], mac, 6);
    }
    // The picks of devices still known, as indices into v.dev.
    uint8_t _pickedIdx(const HubView& v, uint8_t* idx) const {
        uint8_t n = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].state != HubDev::State::Gone && _isPicked(v.dev[i].mac)) idx[n++] = i;
        return n;
    }

    // A colour's hue, 0-359, for Farbe; greys after the colours.
    static uint16_t _hue(uint16_t c565) {
        const int r = ((c565 >> 11) & 31) * 255 / 31, g = ((c565 >> 5) & 63) * 255 / 63,
                  b = (c565 & 31) * 255 / 31;
        const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
        const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
        if (hi - lo < 24) return 400 + (uint16_t)hi;
        int h;
        if (hi == r)
            h = 60 * (g - b) / (hi - lo);
        else if (hi == g)
            h = 120 + 60 * (b - r) / (hi - lo);
        else
            h = 240 + 60 * (r - g) / (hi - lo);
        return (uint16_t)(h < 0 ? h + 360 : h);
    }

    // The devices of the list in the order picked; returns how many.
    uint8_t _allIdx(const HubView& v, uint8_t* idx) {
        uint8_t n = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].state != HubDev::State::Gone) idx[n++] = i;
        auto before = [&](uint8_t a, uint8_t b) -> bool {
            const HubDev &x = v.dev[a], &y = v.dev[b];
            switch (_allSort) {
                case AllSort::Name: {
                    char p[24], q[24];
                    _shortName(x, p, sizeof(p));
                    _shortName(y, q, sizeof(q));
                    const int c = strcmp(p, q);
                    if (c) return c < 0;
                    break;
                }
                case AllSort::Colour: {
                    const HubLook::Figure* f = _look ? _look->figure(_figureNo(x)) : nullptr;
                    const HubLook::Figure* g = _look ? _look->figure(_figureNo(y)) : nullptr;
                    const uint16_t hx = f ? _hue(f->colour) : 999, hy = g ? _hue(g->colour) : 999;
                    if (hx != hy) return hx < hy;
                    break;
                }
                case AllSort::Score:
                    if (v.bestAt(x) != v.bestAt(y)) return v.bestAt(x) > v.bestAt(y);
                    break;
                case AllSort::Battery: {
                    const uint16_t bx = x.battery == game::kNoBattery ? 999 : x.battery;
                    const uint16_t by = y.battery == game::kNoBattery ? 999 : y.battery;
                    if (bx != by) return bx < by;
                    break;
                }
                case AllSort::Number:
                    break;
            }
            return (x.n ? x.n : 0xFFFF) < (y.n ? y.n : 0xFFFF);
        };
        for (uint8_t i = 1; i < n; i++)
            for (uint8_t k = i; k > 0 && before(idx[k], idx[k - 1]); k--) {
                const uint8_t t = idx[k];
                idx[k] = idx[k - 1];
                idx[k - 1] = t;
            }
        return n;
    }

    void _drawDevAll(const HubView& v) {
        char buf[48];
        _title("Alle Geräte", true);
        // In Querformat Alle wählen and the sort share a row, how many are
        // picked stands beside the title and the list takes two columns.
        const bool side = W > HubBoard::kWidth;
        // Sorted by: five segments.
        static const char* const kSorts[5] = {"Nr.", "Name", "Farbe", "Punkte", "Akku"};
        const int16_t sy = kBodyY + 52, sh = 30, sg = 4, sx = side ? kPad + 150 : kPad;
        const int16_t sw = (int16_t)((W - kPad - sx - 4 * sg) / 5);
        for (uint8_t i = 0; i < 5; i++)
            _button((int16_t)(sx + i * (sw + sg)), sy, sw, sh, kSorts[i],
                    (uint8_t)_allSort == i ? Btn::Primary : Btn::Secondary, Act::AllSort, i);
        uint8_t idx[HubView::kMaxDevs];
        const uint8_t count = _allIdx(v, idx);
        uint8_t pidx[HubView::kMaxDevs];
        const uint8_t picked = _pickedIdx(v, pidx);
        // Alle wählen, and how many are picked.
        const int16_t py = side ? sy : (int16_t)(sy + sh + 8);
        {
            const bool all = count && picked == count;
            const int16_t rx = kPad + 15, ry = (int16_t)(py + 15);
            if (all) {
                _disc(rx, ry, 9, _c.accent);
                _check(rx, ry, 11, _c.ink);
            } else {
                _ring(rx, ry, 9, 7, _c.text2);
            }
            _textL(kFontBodyBold, kPad + 32, (int16_t)(py + 21),
                   all ? "Keins wählen" : "Alle wählen", _c.text);
            _hit(kPad - 4, py, side ? 146 : 150, 30, Act::AllPickAll, all ? 0 : 1);
            snprintf(buf, sizeof(buf), picked ? "%u von %u gewählt" : "%u Geräte",
                     picked ? picked : count, count);
            if (side)
                _textR(kFontSmall, _sw - kPad - 50, kBodyY + 32, buf, _c.muted);
            else
                _textR(kFontSmall, W - kPad, (int16_t)(py + 20), buf, _c.muted);
        }
        // The list: a row per device, paged by a swipe or the dots; in
        // Querformat down the left column, then down the right one.
        const int16_t ly = (int16_t)(py + 36), rowH = 40, by = (int16_t)(_tabY - 52);
        const int16_t dotsH = 20, cols = side ? 2 : 1;
        const int16_t rowW = (int16_t)((W - 2 * kPad - (cols - 1) * 8) / cols);
        int16_t rows = (int16_t)((by - 6 - dotsH - ly) / rowH);
        if (rows < 1) rows = 1;
        const int16_t per = (int16_t)(rows * cols);
        _allPages = (uint16_t)((count + per - 1) / per);
        if (!_allPages) _allPages = 1;
        if (_allPage >= _allPages) _allPage = 0;
        if (_allPages > 1) _swipeArea(0, ly, W, (int16_t)(rows * rowH), Swipe::AllList);
        for (int16_t r = 0; r < per; r++) {
            const uint16_t at = (uint16_t)(_allPage * per + r);
            if (at >= count) break;
            const HubDev& d = v.dev[idx[at]];
            const int16_t x = (int16_t)(kPad + r / rows * (rowW + 8));
            const int16_t y = (int16_t)(ly + r % rows * rowH);
            const bool on = _isPicked(d.mac);
            const bool down = _pressed(x + 40, y, rowW - 40, rowH - 4);
            // The whole row in the device's state (owner, 2026-12-19): right,
            // wrong, pressed in the open round, out of reach; the strip and
            // the zones show it by place only.
            const bool open = v.phase == game::Phase::Open && _roundRuns(v);
            const bool gone = !_reach(d) || (v.session && !d.inSession);
            // A shared buzzer says how many of its people in words.
            const bool shared = d.people > 1;
            const uint8_t outcome = shared ? 0 : d.outcome;
            const uint16_t fill = outcome == 1                                   ? _c.right
                                  : outcome == 2                                 ? _c.wrong
                                  : down                                         ? _c.line2
                                  : open && (shared ? v.allInAt(d) : d.answered) ? _c.line
                                  : gone                                         ? _c.bg
                                                                                 : _c.panel;
            _frame->fillRoundRect(x, y, rowW, rowH - 4, kRadius, fill);
            if (gone && !outcome) _frameRect(x, y, rowW, rowH - 4, _c.line);
            if (on) _picked(x, y, rowW, rowH - 4);
            const int16_t cy = (int16_t)(y + (rowH - 4) / 2);
            if (on) {
                _disc(x + 18, cy, 9, _c.accent);
                _check(x + 18, cy, 11, _c.ink);
            } else {
                _ring(x + 18, cy, 9, 7, _c.text2);
            }
            _hit(x - 4, y, 44, rowH - 4, Act::AllPick, idx[at]);
            _figureDisc(x + 52, cy, 13, _figureNo(d), d.n, false, kFontLabel);
            if (d.teacher) _ring(x + 52, cy, 16, 14, _c.text2);
            // At the right what it was sorted by; else its battery.
            char val[24] = "";
            if (_allSort == AllSort::Score && v.session && d.inSession && !d.teacher) {
                size_t l = 0;
                v.eachAt(d, [&](const HubDev& p) {
                    if (l < sizeof(val))
                        l += snprintf(val + l, sizeof(val) - l, l ? "/%u" : "%u", p.score);
                });
                if (l < sizeof(val)) snprintf(val + l, sizeof(val) - l, " richtig");
            } else if (d.battery != game::kNoBattery)
                snprintf(val, sizeof(val), "%u %%", d.battery);
            char some[24] = "";
            if (shared && d.inSession && (d.outcome || open) && !v.anonymous && !d.anonymous)
                snprintf(some, sizeof(some), open ? "%u von %u Antworten" : "%u von %u richtig",
                         open ? v.answeredAt(d) : v.rightAt(d), d.people);
            const char* state = d.teacher                            ? "Presenter"
                                : some[0]                            ? some
                                : outcome == 1                       ? "richtig"
                                : outcome == 2                       ? "falsch"
                                : open && d.answered                 ? "hat gedrückt"
                                : d.state == HubDev::State::Parked   ? "geparkt"
                                : d.state == HubDev::State::Charging ? "am Kabel"
                                : d.state == HubDev::State::Away     ? "weg"
                                : v.session && !d.inSession          ? "nicht dabei"
                                                                     : "";
            const int16_t vr = (int16_t)(x + rowW - 10);
            const bool marked = outcome == 1 || outcome == 2;
            // A narrow row and the words of a shared buzzer put the state
            // under the name.
            const bool under = (side || some[0]) && state[0];
            _shortName(d, buf, sizeof(buf));
            _fitText(kFontBodyBold, buf,
                     side ? (int16_t)(vr - x - 82 - (val[0] ? _w(kFontBody, val) : 0)) : 120);
            _textL(kFontBodyBold, x + 74, (int16_t)(cy + (under ? 0 : 6)), buf, _c.text);
            if (val[0])
                _textR(kFontBody, vr, (int16_t)(cy + 6), val,
                       marked    ? _c.text
                       : _low(d) ? _c.accent
                                 : _c.text2);
            if (under) {
                _textL(kFontSmall, x + 74, (int16_t)(cy + 15), state, marked ? _c.text : _c.text2);
            } else if (state[0]) {
                const int16_t tx = (int16_t)(vr - (val[0] ? _w(kFontBody, val) + 10 : 0));
                _textR(kFontSmall, tx, (int16_t)(cy + 5), state, marked ? _c.text : _c.text2);
            }
            _hit(x + 40, y, rowW - 40, rowH - 4, Act::Dev, idx[at]);
        }
        if (!count) _textC(kFontBody, W / 2, (int16_t)(ly + 30), "Kein Gerät bekannt", _c.muted);
        _dots((int16_t)(by - 6 - dotsH / 2), _allPage, _allPages, Act::AllPage);
        // Gerät aufnehmen; Bedienen for the picks, else for every device.
        const int16_t half = (W - 2 * kPad - 8) / 2;
        if (v.joinAvailable) {
            if (v.joinKeyed)
                _button(kPad, by, half, 44, "Gerät aufnehmen", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::Join);
            else
                _button(kPad, by, half, 44, "Erst Netz einrichten", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::Net);
        } else {
            _button(kPad, by, half, 44, "Zeichen erklärt", Btn::Secondary, Act::Sheet,
                    (uint8_t)Sheet::Legend);
        }
        if (picked == 1) {
            _button(kPad + half + 8, by, half, 44, "Öffnen", Btn::Primary, Act::Dev, pidx[0]);
        } else if (picked && picked < count) {
            snprintf(buf, sizeof(buf), "%u bedienen", picked);
            _button(kPad + half + 8, by, half, 44, buf, Btn::Primary, Act::Sheet,
                    (uint8_t)Sheet::DevPicked);
        } else {
            _button(kPad + half + 8, by, half, 44, "Alle bedienen", Btn::Primary, Act::Sheet,
                    (uint8_t)Sheet::DevAllOps);
        }
    }

    // Alle Geräte > n bedienen: what acts on each device picked.
    void _drawDevPicked(const HubView& v) {
        char buf[160];
        uint8_t pidx[HubView::kMaxDevs];
        const uint8_t n = _pickedIdx(v, pidx);
        if (!n) return _drawPage(v);
        snprintf(buf, sizeof(buf), "%u Geräte", n);
        _title(buf, true);
        size_t at = 0;
        buf[0] = 0;
        for (uint8_t i = 0; i < n && at < sizeof(buf) - 24; i++) {
            char who[20];
            _shortName(v.dev[pidx[i]], who, sizeof(who));
            at += snprintf(buf + at, sizeof(buf) - at, "%s%s", i ? ", " : "", who);
        }
        int16_t y = _wrap(kFontSmall, kPad, kBodyY + 64, W - 2 * kPad, 17, buf, _c.muted) + 10;
        const int16_t half = (W - 2 * kPad - 8) / 2;
        // Querformat closer and the buttons lower, so all fits under the
        // title.
        const bool side = W > HubBoard::kWidth;
        const int16_t step = side ? 64 : 72, by = side ? 16 : 18, bh = side ? 36 : kRowH;
        _label(kPad, y + 10, "FINDEN");
        _button(kPad, y + by, W - 2 * kPad, bh, "Blinken", Btn::Secondary, Act::PickedDo, 0);
        y += step;
        _label(kPad, y + 10, "LICHT");
        _button(kPad, y + by, half, bh, "Licht aus", Btn::Secondary, Act::PickedDo, 1);
        _button(kPad + half + 8, y + by, half, bh, "Licht an", Btn::Secondary, Act::PickedDo, 2);
        y += step;
        _label(kPad, y + 10, "PARKEN");
        _textR(kFontSmall, W - kPad, y + 10, "geparkt spielt ein Gerät nicht mit", _c.muted);
        _button(kPad, y + by, half, bh, "Parken", Btn::Secondary, Act::PickedDo, 3);
        _button(kPad + half + 8, y + by, half, bh, "Zurückholen", Btn::Secondary, Act::PickedDo, 4);
    }

    // What Bedienen does to each device picked (_drawDevPicked).
    void _pickedDo(const HubView& v, uint8_t what) {
        uint8_t pidx[HubView::kMaxDevs];
        const uint8_t n = _pickedIdx(v, pidx);
        static const HubDevOp kOp[5] = {HubDevOp::Identify, HubDevOp::Light, HubDevOp::Light,
                                        HubDevOp::Park, HubDevOp::Park};
        static const uint8_t kArg[5] = {kIdentifyS, 0, 1, 1, 0};
        if (what >= 5) return;
        for (uint8_t i = 0; i < n; i++)
            _push(_cmd(HubCmd::Kind::Device, (uint8_t)kOp[what], kArg[what], v.dev[pidx[i]].mac));
        _say(what == 0 ? "BLINKEN" : "GESENDET");
    }

    // Alle Geräte > Alle bedienen: the standards for all (owner,
    // 2026-12-16), Presenter and Akku, the update of the outdated devices,
    // light and power for all, Funknetz prüfen and the signs. Presenter
    // hinzufügen is on the Presenter sheet.
    void _drawDevAllOps(const HubView& v) {
        char buf[48];
        _title("Alle bedienen", true);
        const int16_t third = (W - 2 * kPad - 16) / 3, half = (W - 2 * kPad - 8) / 2;
        // In Querformat closer, and Funknetz prüfen in the row at the bottom.
        const bool side = W > HubBoard::kWidth;
        // The standards: Lautstärke, Vibration, Helligkeit, Ladeziel, each
        // with its list.
        char vol[16], bri[8];
        snprintf(vol, sizeof(vol), "%u von %u", v.allVolume, sound::kVolumeMax);
        _brightText(v.allBright, bri, sizeof(bri));
        const SetField f[4] = {
            {"LAUTSTÄRKE", vol, "10 von 10", _c.text, kAllDrop, true, false},
            {"VIBRATION", _vibeWord(v.allVibe), "leicht", _c.text, kAllDrop + 3, true, false},
            {"HELLIGKEIT", bri, "100 %", _c.text, kAllDrop + 1, true, false},
            {"LADEZIEL", _chargeWord(v.allCharge), "Einsatzzeit", _c.text, kAllDrop + 2, true,
             false}};
        const int16_t lineH = _fieldBlock(kAllLineY, kAllLineH, f, 4);
        int16_t y = kAllLineY + lineH + (side ? 6 : 8);
        _teacherTile(v, kPad, y, half);
        _powerTile(v, kPad + half + 8, y, half);
        y += kRowStep;
        {
            // Every outdated device to the newest version the hub knows,
            // outside a session (devices take updates only there). The row
            // stays when all are current, so nothing below moves; while
            // devices update it says so, and the button goes (#623).
            char nv[24];
            fwver::format(v.newest, nv, sizeof(nv));
            const UpdState u = _updState(v);
            // The queue runs, waits or lacks devices: the sheet Firmware.
            const bool queue = v.upd && v.upd->run != HubUpdateQueue::State::Off &&
                               (v.upd->run != HubUpdateQueue::State::Over || v.upd->sum.failed);
            const bool offer = u.outdated && !u.updating && !queue;
            const int16_t bw = queue ? 108 : 152, bx = W - kPad - bw;
            const int16_t tw = (offer || queue ? bx - 8 : W - kPad) - kPad;
            uint16_t ink = _c.accent;
            const char* sub = "neu";  // before the version; nullptr: out of reach
            if (queue) {
                snprintf(buf, sizeof(buf), "%u von %u fertig", v.upd->sum.done, v.upd->sum.all);
                ink = v.upd->active() ? _c.text : _c.accent;
                sub = "auf";
            } else if (u.updating == 1) {
                snprintf(buf, sizeof(buf), "%s wird aktualisiert", u.firstUpd);
                ink = _c.text;
            } else if (u.updating) {
                snprintf(buf, sizeof(buf), "%u Geräte werden aktualisiert", u.updating);
                ink = _c.text;
            } else if (u.outdated == 1 && u.first[0]) {
                snprintf(buf, sizeof(buf), "%s veraltet", u.first);
            } else if (u.outdated) {
                snprintf(buf, sizeof(buf), "%u Geräte veraltet", u.outdated);
            } else if (u.gone == 1 && u.firstGone[0]) {
                snprintf(buf, sizeof(buf), "%s veraltet", u.firstGone);
                ink = _c.text2;
                sub = nullptr;
            } else if (u.gone) {
                snprintf(buf, sizeof(buf), "%u Geräte veraltet", u.gone);
                ink = _c.text2;
                sub = nullptr;
            } else {
                strlcpy(buf, "Alle aktuell", sizeof(buf));
                ink = _c.text2;
                sub = "Stand";
            }
            const AaFont& f = _w(kFontBodyBold, buf) <= tw ? kFontBodyBold : kFontSmall;
            _fitText(f, buf, tw);
            _textL(f, kPad, y + 18, buf, ink);
            if (sub)
                snprintf(buf, sizeof(buf), "%s: %s", sub, nv);
            else
                strlcpy(buf, "nicht erreichbar", sizeof(buf));
            _fitText(kFontSmall, buf, tw);
            _textL(kFontSmall, kPad, y + 35, buf, _c.muted);
            if (queue)
                _button(bx, y + 2, bw, 40, "Zeigen", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::Firmware);
            else if (offer)
                _updateAllKey(v, bx, y + 2, bw, 40);
            y += 48;
        }
        y += side ? 12 : 16;
        _label(kPad, y, "LICHT UND STROM");
        const int16_t ly = (int16_t)(y + (side ? 4 : 6)), lh = side ? 36 : 40;
        _cmdButton(kPad, ly, third, lh, "Licht aus", Btn::Secondary,
                   _cmd(HubCmd::Kind::AllLight, 0));
        _cmdButton(kPad + third + 8, ly, third, lh, "Licht an", Btn::Secondary,
                   _cmd(HubCmd::Kind::AllLight, 1));
        if (v.session) {
            _button(kPad + 2 * (third + 8), ly, third, lh, "Ausschalten", Btn::Off, Act::Cmd);
            _textR(kFontSmall, W - kPad, y, "nach der Sitzung", _c.muted);
        } else {
            _button(kPad + 2 * (third + 8), ly, third, lh, "Ausschalten", Btn::Secondary,
                    Act::Sheet, (uint8_t)Sheet::Off);
        }
        y += 54;
        // Funknetz prüfen opens its own sheet. The bottom row: in Hochformat
        // Gerät aufnehmen and Zeichen erklärt, in Querformat Funknetz prüfen
        // first.
        const int16_t by = side ? (int16_t)(_tabY - 44) : (int16_t)(_tabY - 50),
                      bh = side ? 40 : 44, fw = side ? 166 : (int16_t)(W - 2 * kPad),
                      bw = side ? (int16_t)((W - 2 * kPad - fw - 16) / 2) : half,
                      bx = side ? (int16_t)(kPad + fw + 8) : kPad;
        {
            const int16_t fy = side ? by : y;
            const bool down = _pressed(kPad, fy, fw, kRowH);
            const bool test = _mesh && _mesh->testActive();
            _panel(kPad, fy, fw, kRowH, down);
            _textL(kFontBodyBold, kPad + 12, fy + (side && test ? 19 : 26), "Funknetz prüfen",
                   _c.text);
            if (test) {
                char left[12];
                _mmss(left, sizeof(left), _mesh->testLeftMs(_now));
                snprintf(buf, sizeof(buf), "läuft, noch %s", left);
                if (side)
                    _textL(kFontSmall, kPad + 12, fy + 35, buf, _c.accent);
                else
                    _textR(kFontSmall, W - kPad - 28, fy + 26, buf, _c.accent);
            }
            _tri(kPad + fw - 14, fy + kRowH / 2, 1, 8, _c.muted);
            _hit(kPad, fy, fw, kRowH, Act::Sheet, (uint8_t)Sheet::Mesh);
        }
        if (v.joinAvailable) {
            if (v.joinKeyed)
                _button(bx, by, bw, bh, "Gerät aufnehmen", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::Join);
            else
                _button(bx, by, bw, bh, "Erst Netz einrichten", Btn::Primary, Act::Sheet,
                        (uint8_t)Sheet::Net);
        }
        _button((int16_t)(bx + bw + 8), by, bw, bh, "Zeichen erklärt", Btn::Secondary, Act::Sheet,
                (uint8_t)Sheet::Legend);
        _allList(v, (int16_t)(kAllLineY + lineH + 4));
    }

    static constexpr int16_t kAllLineY = kBodyY + 52, kAllLineH = 36;
    // A step of fleet::kBrightnessSteps in percent of full.
    static void _brightText(uint8_t step, char* out, size_t n) {
        constexpr uint8_t kN = sizeof(fleet::kBrightnessSteps);
        _levelText(fleet::kBrightnessSteps[step < kN ? step : kN - 1], out, n);
    }
    // A brightness 0-255 in percent of full, 0 = aus.
    static void _levelText(uint8_t level, char* out, size_t n) {
        if (!level)
            snprintf(out, n, "aus");
        else
            snprintf(out, n, "%u %%", (unsigned)((level * 100 + 127) / 255));
    }
    // The step of fleet::kBrightnessSteps a brightness stands on: the highest
    // one not above it.
    static uint8_t _brightStep(uint8_t level) {
        uint8_t k = 0;
        for (uint8_t i = 0; i < sizeof(fleet::kBrightnessSteps); i++)
            if (fleet::kBrightnessSteps[i] <= level) k = i;
        return k;
    }
    // A Ladeziel (HubStandards): 80 %, voll, nach Einsatzzeit.
    static const char* _chargeWord(uint8_t c) {
        return c == 1 ? "voll" : c == 2 ? "Einsatzzeit" : "80 %";
    }

    // The list of a standard of Alle Geräte, at y under its fields.
    void _allList(const HubView& v, int16_t y) {
        if (_drop < kAllDrop || _drop > kAllDrop + 3) return;
        // What a charge to each target lasts, from the weakest device.
        char store[80], event[80], t[16];
        int m = snprintf(store, sizeof(store), "Schont die Akkus.");
        if (v.fleetStoreMin && m > 0) {
            _runtime(v.fleetStoreMin, t, sizeof(t));
            snprintf(store + m, sizeof(store) - m, " Hält etwa %s.", t);
        }
        m = snprintf(event, sizeof(event), "Lädt bis 100 %%.");
        if (v.fleetEventMin && m > 0) {
            _runtime(v.fleetEventMin, t, sizeof(t));
            snprintf(event + m, sizeof(event) - m, " Hält etwa %s.", t);
        }
        char need[120];
        if (v.needMin) {
            _runtime(v.needMin, t, sizeof(t));
            snprintf(need, sizeof(need),
                     "Der Hub nimmt je Gerät 80 %%, wo das für %s mit Reserve reicht, sonst voll.",
                     t);
        } else {
            snprintf(need, sizeof(need),
                     "Je Gerät 80 %% oder voll, nach der Einsatzzeit unter Akku. Ohne sie: voll.");
        }
        const SetOpt kCharge[3] = {
            {"80 %", store, false}, {"Voll", event, false}, {"Nach Einsatzzeit", need, false}};
        uint8_t reach = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (v.dev[i].state != HubDev::State::Gone && v.dev[i].state != HubDev::State::Elsewhere)
                reach++;
        const uint8_t k = (uint8_t)(_drop - kAllDrop);
        char foot[200], step[16];
        int n = snprintf(foot, sizeof(foot),
                         "Geht gleich an %u Geräte in Reichweite und bleibt dort gespeichert. "
                         "Wer später dazukommt, bekommt es auch.",
                         reach);
        if (n < 0) n = 0;
        if (k == 0)
            snprintf(foot + n, sizeof(foot) - n, " Einen Summer hat nur Bauart V2.");
        else if (k == 1)
            snprintf(foot + n, sizeof(foot) - n, " Am Buzzer lässt sie sich auch selbst stellen.");
        else if (k == 3)
            snprintf(foot + n, sizeof(foot) - n, " Einen Vibrationsmotor hat nur Bauart V2.");
        else if (v.session)
            snprintf(foot + n, sizeof(foot) - n, " Geräte in der Sitzung laden erst danach so.");
        SetList l = {};
        l.scope = "FÜR ALLE GERÄTE";
        l.scopeFill = _c.text2;
        l.kind = HubCmd::Kind::AllSet;
        l.field = k;
        l.foot = foot;
        if (k == 0) {
            l.title = "Lautstärke";
            l.about = "Wie laut die Buzzer piepen. 0 ist stumm.";
            l.n = sound::kVolumeMax + 1;
            l.sel = v.allVolume;
            l.zero = true;
            snprintf(step, sizeof(step), "%u von %u", v.allVolume, sound::kVolumeMax);
            l.lo = "stumm";
            l.hi = "laut";
        } else if (k == 1) {
            l.title = "Helligkeit";
            l.about = "Wie hell die Buzzer leuchten.";
            l.n = sizeof(fleet::kBrightnessSteps);
            l.sel = v.allBright;
            _brightText(v.allBright, step, sizeof(step));
            l.lo = "dunkel";
            l.hi = "hell";
        } else if (k == 3) {
            l.title = "Vibration";
            l.about = "Wie stark die Buzzer vibrieren. Aus ist still, auch beim Blinken.";
            l.n = vibration::kLevelMax + 1;
            l.sel = v.allVibe;
            l.zero = true;
            strlcpy(step, _vibeName(v.allVibe), sizeof(step));
            l.lo = "aus";
            l.hi = "stark";
        } else {
            l.title = "Ladeziel";
            l.about = "Bis wohin die Akkus am Kabel laden.";
            l.opt = kCharge;
            l.n = 3;
            l.sel = v.allCharge;
        }
        l.stepText = step;
        _setList(y, l);
    }

    // Geräte > Alle Geräte > Funknetz prüfen: the mesh analysis.
    void _drawMesh(const HubView& v) {
        char buf[48];
        int16_t x = _back();
        _textL(kFontHead, x, kBodyY + 34, "Funknetz prüfen", _c.text);
        const int16_t third = (W - 2 * kPad - 16) / 3;
        int16_t y = kBodyY + 72;
        if (!_mesh) return;
        meshnet::TestMode mode = _mesh->testActive() ? _mesh->testMode() : meshnet::TestMode::Off;
        if (_mesh->testActive()) {
            char left[12];
            _mmss(left, sizeof(left), _mesh->testLeftMs(_now));
            snprintf(buf, sizeof(buf), "noch %s", left);
            _textR(kFontSmall, W - kPad, y, buf, _c.accent);
        }
        _label(kPad, y, "ANALYSE");
        static const char* kNames[3] = {"Baum", "Welle", "Stopp"};
        static const meshnet::TestMode kModes[3] = {
            meshnet::TestMode::Tree, meshnet::TestMode::Slow, meshnet::TestMode::Off};
        for (uint8_t i = 0; i < 3; i++) {
            bool active = i < 2 ? mode == kModes[i] : false;
            bool off = i == 2 && mode == meshnet::TestMode::Off;
            Hit* h = _button(kPad + i * (third + 8), y + 6, third, 40, kNames[i],
                             active ? Btn::Primary
                             : off  ? Btn::Off
                                    : Btn::Secondary,
                             Act::Cmd);
            if (h) h->cmd = _cmd(HubCmd::Kind::Mesh, (uint8_t)kModes[i]);
        }
        y += 76;
        if (v.role == game::kHubRoleTutor) {
            _textL(kFontBody, kPad, y, "Den Baum zeigt der Haupt-Hub.", _c.text2);
        } else if (!_mesh->isRoot()) {
            _textL(kFontSmall, kPad, y, "Ohne Sitzung baut die Analyse den Baum.", _c.text2);
        } else {
            uint16_t inMesh = 0, lost = 0;
            uint8_t deepest = 0;
            for (uint8_t i = 0; i < meshnet::kMaxNodes; i++) {
                const meshnet::Router::Node& n = _mesh->nodes()[i];
                if (!n.used) continue;
                if (_mesh->nodeLost(n, _now) || n.hops == meshnet::kNoHops) {
                    lost++;
                } else {
                    inMesh++;
                    if (n.hops > deepest) deepest = n.hops;
                }
            }
            int16_t tx = kPad;
            snprintf(buf, sizeof(buf), "%u im Netz", inMesh);
            tx += _textL(kFontBodyBold, tx, y, buf, _c.text) + 12;
            if (lost) {
                snprintf(buf, sizeof(buf), "%u ohne", lost);
                tx += _textL(kFontBodyBold, tx, y, buf, _c.accent) + 12;
            }
            snprintf(buf, sizeof(buf), "tiefste Stufe %u", deepest);
            _textR(kFontSmall, W - kPad, y, buf, _c.muted);
        }
        _wrap(kFontSmall, kPad, y + 24, W - 2 * kPad, 18,
              "Am Gerät zeigt der Ring die Stufe, die Säule den Empfang. Welle schickt ein "
              "Licht durch das Netz.",
              _c.muted);
    }

    // Geräte > Alle Geräte > Gerät aufnehmen: a device without the network
    // key joins; the person presses the directions shown here on it.
    void _drawJoin(const HubView& v) {
        char buf[48];
        _title("Gerät aufnehmen", true);
        const int16_t by = _tabY - 56, half = (W - 2 * kPad - 8) / 2;
        const char* name = v.joinName[0] ? v.joinName : "Gerät";
        switch (v.joinPhase) {
            case 2: {
                // Showing: Mitte (X), then the four directions. The buzzer
                // beside the words with the first key lit (#591); in
                // Querformat the directions beside it too.
                const bool side = W > HubBoard::kWidth;
                const float k = side ? 1.15f : 1.05f;
                const int16_t px = kPad + 4, py = kBodyY + 50, wx = (int16_t)(px + 66 * k + 18),
                              ty = side ? kBodyY + 64 : kBodyY + 84;
                _buzzerPic(px, py, k, 1u << 4, false);
                snprintf(buf, sizeof(buf), "%s gefunden", name);
                _fitText(kFontHead, buf, W - kPad - wx);
                _textL(kFontHead, wx, ty, buf, _c.text);
                int16_t tx = wx + _textL(kFontBody, wx, ty + 26, "Am Gerät ", _c.text2);
                tx += _mitteText(kFontBody, tx, ty + 26, _c.text2);
                if (side) {
                    _textL(kFontBody, tx, ty + 26, " drücken, dann:", _c.text2);
                } else {
                    _textL(kFontBody, wx, ty + 47, "drücken, dann diese", _c.text2);
                    _textL(kFontBody, wx, ty + 68, "Richtungen:", _c.text2);
                }
                static const game::Key kDir[4] = {game::Key::Up, game::Key::Right, game::Key::Down,
                                                  game::Key::Left};
                const int16_t s = 52, gap = 12, keys = 4 * s + 3 * gap,
                              x0 = side ? wx : (W - keys) / 2, y = kBodyY + (side ? 104 : 192),
                              nx = side ? wx : kPad;
                for (uint8_t i = 0; i < 4; i++)
                    _seqKey(x0 + i * (s + gap), y, s, (uint8_t)kDir[v.joinDirs[i] & 3], 0);
                _wrap(kFontSmall, nx, y + s + 26, (int16_t)(W - kPad - nx), 17,
                      "Danach meldet es sich. Zeit dafür: 90 s.", _c.muted);
                _cmdButton(kPad, by, W - 2 * kPad, 48, "Abbrechen", Btn::Secondary,
                           _cmd(HubCmd::Kind::JoinStop));
                return;
            }
            case 3:
                _disc(kPad + 16, kBodyY + 66, 16, _c.right);
                _check(kPad + 16, kBodyY + 66, 18, _c.text);
                snprintf(buf, sizeof(buf), "%s ist aufgenommen", name);
                _textL(kFontHead, kPad + 42, kBodyY + 74, buf, _c.text);
                _wrap(kFontBody, kPad, kBodyY + 112, W - 2 * kPad, 22,
                      "Es hat jetzt den Netzschlüssel und erscheint gleich in der Liste.",
                      _c.text2);
                _cmdButton(kPad, by, W - 2 * kPad, 48, "Fertig", Btn::Primary,
                           _cmd(HubCmd::Kind::JoinStop));
                return;
            case 4:
                _textL(kFontHead, kPad, kBodyY + 72, "Nicht geklappt", _c.text);
                _wrap(kFontBody, kPad, kBodyY + 100, W - 2 * kPad, 22,
                      "Kein Gerät ohne Netzschlüssel hat sich gemeldet, oder die Richtungen "
                      "kamen nicht rechtzeitig.",
                      _c.text2);
                if (!v.session) _moveButton(v, kPad, by - 56, W - 2 * kPad, 48);
                _cmdButton(kPad, by, half, 48, "Schließen", Btn::Secondary,
                           _cmd(HubCmd::Kind::JoinStop));
                _cmdButton(kPad + half + 8, by, half, 48, "Noch einmal", _moveNext(v),
                           _cmd(HubCmd::Kind::JoinStart));
                return;
            default:
                // Searching (or the start is on its way).
                _disc(kPad + 6, kBodyY + 66, 5, _c.accent);
                _textL(kFontHead, kPad + 18, kBodyY + 72, "Sucht ein neues Gerät", _c.text);
                {
                    // Which key switches it on (#591), beside the words in
                    // Querformat; then the way for a buzzer that still has
                    // another hub's key (#586).
                    const bool side = W > HubBoard::kWidth, move = !v.session;
                    const int16_t tw = side ? 236 : (int16_t)(W - 2 * kPad);
                    const int16_t y =
                        _wrap(kFontBody, kPad, kBodyY + (side ? 98 : 100), tw, side ? 21 : 22,
                              "Schalt das Gerät ein und leg es zum Hub. Der Hub nimmt das erste "
                              "ohne Netzschlüssel, das sich meldet. Die Suche läuft 60 s.",
                              _c.text2);
                    const int16_t x = side ? (int16_t)(kPad + tw + 12) : kPad,
                                  top = side ? kBodyY + 46 : (int16_t)(y - 8),
                                  end = move && !side ? by - 64 : by - 8;
                    _wakePics(v, x, top, (int16_t)(W - kPad - x), (int16_t)(end - top));
                    if (move && side) {
                        _cmdButton(kPad, by, half, 48, "Abbrechen", Btn::Secondary,
                                   _cmd(HubCmd::Kind::JoinStop));
                        _moveButton(v, kPad + half + 8, by, half, 48);
                        return;
                    }
                    if (move) _moveButton(v, kPad, by - 56, W - 2 * kPad, 48);
                }
                _cmdButton(kPad, by, W - 2 * kPad, 48, "Abbrechen", Btn::Secondary,
                           _cmd(HubCmd::Kind::JoinStop));
                return;
        }
    }

    // This hub joins another hub's network (owner, 2026-12-09: the hubs have
    // no direction keys): Mitte and the four directions as buttons, in the
    // order the other hub shows them, over every page until the sequence is
    // in or the pairing ends.
    void _drawKeyIn(const HubView& v) {
        _title("Ins Funknetz", false);
        if (v.keyInDone) {
            _disc(kPad + 16, kBodyY + 66, 16, _c.right);
            _check(kPad + 16, kBodyY + 66, 18, _c.text);
            _textL(kFontHead, kPad + 42, kBodyY + 74, "Eingabe vollständig", _c.text);
            _wrap(kFontBody, kPad, kBodyY + 112, W - 2 * kPad, 22,
                  "Der Netzschlüssel kommt gleich vom anderen Hub.", _c.text2);
            return;
        }
        int16_t tx = kPad + _mitteText(kFontBody, kPad, kBodyY + 66, _c.text2);
        _textL(kFontBody, tx, kBodyY + 66, " tippen, dann die", _c.text2);
        _textL(kFontBody, kPad, kBodyY + 86, "Richtungen vom anderen Hub.", _c.text2);
        // One mark for Mitte, one per direction; filled as they come. In
        // Querformat the marks under the text, the keys at the right.
        const bool side = W > HubBoard::kWidth;
        const uint8_t marks = (uint8_t)(v.keyInLen + 1);
        const int16_t ms = 12, mg = 8, my = kBodyY + 100;
        const int16_t mx = side ? kPad : (W - marks * ms - (marks - 1) * mg) / 2;
        for (uint8_t i = 0; i < marks; i++) {
            int16_t x = mx + i * (ms + mg);
            if (i < v.keyInStep)
                _fill(x, my, ms, ms, _c.text2);
            else
                _rect(x, my, ms, ms, _c.line2);
        }
        // Mitte in the middle, up, right, down and left around it.
        static const int8_t kAt[5][2] = {{0, 0}, {0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        static const game::Key kKey[5] = {game::Key::Buzz, game::Key::Up, game::Key::Right,
                                          game::Key::Down, game::Key::Left};
        const int16_t s = 64, gap = 8, cx = side ? W - kPad - 2 * s - gap : (W - s) / 2,
                      cy = side ? kBodyY + 74 + s + gap : kBodyY + 124 + s + gap;
        for (uint8_t i = 0; i < 5; i++) {
            int16_t x = cx + kAt[i][0] * (s + gap), y = cy + kAt[i][1] * (s + gap);
            _seqKey(x, y, s, (uint8_t)kKey[i], _pressed(x, y, s, s) ? 1 : 0);
            if (Hit* t = _hit(x, y, s, s, Act::Cmd)) t->cmd = _cmd(HubCmd::Kind::KeyIn, i);
        }
    }

    // ── Einstellungen (owner, 2026-12-12, #590) ─────────────────────────────
    // Behind the gear: everything of the hub itself, rarely needed. Page Hub:
    // name, role, radio network, power, the SD card with "An Laptop", the
    // program on the cable, firmware. Page Anzeige: display brightness,
    // figures, room colour, the radio's numbers. Page Mehr: date and time,
    // Diagnose speichern (HubKitSheets.h).
    void _drawSettings(const HubView& v) {
        char buf[48];
        _title("Einstellungen", true);
        // Querformat (owner, 2026-12-20: all on one page): Hub and Anzeige
        // beside the title, the rows in two columns under it.
        const bool side = W > HubBoard::kWidth;
        {
            static const char* const kSeg[3] = {"Hub", "Anzeige", "Mehr"};
            const int16_t third = side ? 72 : (W - 2 * kPad - 16) / 3;
            const int16_t sx = side ? 188 : kPad, sy = side ? kBodyY + 10 : kBodyY + 50;
            for (uint8_t i = 0; i < 3; i++)
                _button(sx + i * (third + 8), sy, third, 32, kSeg[i],
                        _setsPage == i ? Btn::Primary : Btn::Secondary, Act::SetsPage, i);
        }
        const int16_t y0 = side ? kBodyY + 52 : kBodyY + 92;
        int16_t y = y0;
        if (side) _colsBegin(y0);
        if (_setsPage == 1) {
            _drawSettingsLook(v, y);
            return _colsEnd();
        }
        if (_setsPage == 2) {
            _drawSettingsMore(v, y);
            return _colsEnd();
        }
        const bool tutor = v.role == game::kHubRoleTutor;
        {
            // The hub's name; the pencil renames it (owner, 2026-12-08).
            strlcpy(buf, v.selfName[0] ? v.selfName : "Hub", sizeof(buf));
            _choiceRow(y, "NAME", buf, _c.text, RowIcon::Pencil, true, Act::KbOpen,
                       (uint8_t)Kb::HubName);
            y += kRowStep;
        }
        if (tutor || !v.roleLock) {
            // Several hubs (docs/hub.md): a button switches the role after a
            // confirmation, with what the other role does below it (#627).
            if (!tutor && v.tutors)
                snprintf(buf, sizeof(buf),
                         v.tutors == 1 ? "Haupt-Hub, 1 Tutor-Hub" : "Haupt-Hub, %u Tutor-Hubs",
                         v.tutors);
            else if (!tutor && v.ownRoom && v.roomCount)
                strlcpy(buf, "Haupt-Hub, eigener Raum", sizeof(buf));
            else
                strlcpy(buf, tutor ? "Tutor-Hub" : "Haupt-Hub", sizeof(buf));
            const char* other =
                tutor ? "Ein Haupt-Hub startet die Sitzungen. Je Raum gibt es nur einen."
                      : "Ein Tutor-Hub zeigt und steuert die Sitzung des Haupt-Hubs.";
            const int16_t rh =
                (int16_t)(kRowH + 4 + 17 * _wrapN(kFontSmall, W - 2 * kPad - 24, other));
            const int16_t bw = 108, bx = W - kPad - 4 - bw;
            _panel(kPad, y, W - 2 * kPad, rh);
            _label(kPad + 12, y + 17, "ROLLE");
            const int16_t avail = bx - 5 - (kPad + 12);
            // In Querformat's column the role alone.
            if (_w(kFontSmall, buf) > avail)
                strlcpy(buf, tutor ? "Tutor-Hub" : "Haupt-Hub", sizeof(buf));
            const AaFont& f = _typeFor(buf, avail, kFontBodyBold, kFontSmall);
            _fitText(f, buf, avail);
            _textL(f, kPad + 12, y + 34, buf, _c.text);
            _confirmButton(
                bx, y + 5, bw, 30, tutor ? "Zum Haupt-Hub" : "Zum Tutor-Hub", Btn::Secondary,
                _cmd(HubCmd::Kind::Role, tutor ? game::kHubRoleMain : game::kHubRoleTutor));
            _wrap(kFontSmall, kPad + 12, y + 56, W - 2 * kPad - 24, 17, other, _c.muted);
            y += rh + 6;
        } else {
            // A hub that runs its own session stays main hub until it ends.
            _choiceRow(y, "ROLLE", "Haupt-Hub (Sitzung)", _c.text, RowIcon::Pencil, false,
                       Act::Confirm);
            y += kRowStep;
        }
        if (v.joinAvailable) {
            // The network key (owner, 2026-12-08: set up at the hub) and the
            // radio channel, also outside a session (#626).
            size_t l = v.joinKeyed
                           ? snprintf(buf, sizeof(buf), "Netz %02x%02x", v.netId[0], v.netId[1])
                           : strlcpy(buf, "fehlt", sizeof(buf));
            if (l < sizeof(buf)) snprintf(buf + l, sizeof(buf) - l, ", Kanal %u", v.channel);
            _choiceRow(y, "FUNKNETZ", buf, v.joinKeyed ? _c.text : _c.accent,
                       v.joinKeyed ? RowIcon::Pencil : RowIcon::Plus, true, Act::Sheet,
                       (uint8_t)Sheet::Net);
            y += kRowStep;
        }
        if (side) _colRight(), y = y0;
        if (v.wlan) {
            // The WiFi for updates (#585), beside the radio network.
            char wl[72];
            wlanRow(*v.wlan, wl, sizeof(wl));
            _choiceRow(y, "WLAN", wl, _c.text, v.wlan->stored ? RowIcon::Pencil : RowIcon::Plus,
                       true, Act::WlanOpen);
            y += kRowStep;
        }
        y += side ? 4 : 2;
        // The hub's own battery (#597): the header's battery opens this sheet.
        const HubBattery::State bat = _ownBattery();
        _ownPower(bat, buf, sizeof(buf));
        const int16_t col = side ? 68 : 86;  // the value column of this sheet's rows
        _infoRow(y, "Strom", buf, _ownLow(bat) ? _c.accent : _c.text, 0, col);
        // The SD card: "An Laptop" gives it to the computer as a read-only
        // drive (S3 hub, owner 2026-12-12); "Neu einlesen" after a failed
        // row or with none found.
        const bool atLaptop = v.sdState == 2 || v.cardAtLaptop;
        const bool sdAgain = !atLaptop && (!v.sdState || v.logFail);
        const int16_t bw = 96, bh = kInfoStep - 2;
        if (v.cardOffer)
            _laptopButton(v, W - kPad - bw, y - 1, bw, bh);
        else if (sdAgain)
            _cmdButton(W - kPad - bw, y - 1, bw, bh, "Neu einlesen", Btn::Secondary,
                       _cmd(HubCmd::Kind::SdRemount));
        const char* sd = atLaptop     ? "am Laptop"
                         : !v.sdState ? "keine"
                         : v.logFail  ? "Fehler"
                                      : "steckt";
        _infoRow(y, "SD-Karte", sd, v.logFail ? _c.accent : _c.text,
                 v.cardOffer || sdAgain ? bw + 8 : 0, col);
        // The program on the cable: the console by its mode, another program
        // by its name (link hello `mode`, `client`); "Trennen" closes the link.
        const bool laptop = v.console || v.consoleWaits;
        const int16_t lw = side ? 74 : bw;
        if (laptop)
            _cmdButton(W - kPad - lw, y - 1, lw, bh, "Trennen", Btn::Secondary,
                       _cmd(HubCmd::Kind::LaptopOff));
        if (v.linkClosedS)
            snprintf(buf, sizeof(buf), "getrennt, noch %u s", v.linkClosedS);
        else if (v.console && v.mode != (uint8_t)HubMode::Api)
            strlcpy(buf, hubModeName(v.mode), sizeof(buf));  // the console's mode
        else if (v.console)
            strlcpy(buf, _clientName(v.linkClient), sizeof(buf));
        else if (v.consoleWaits)
            snprintf(buf, sizeof(buf), "%s wartet", _clientName(v.linkClient));
        else
            strlcpy(buf, "keiner", sizeof(buf));
        _infoRow(y, "Laptop", buf, _c.text, laptop ? lw + 6 : 0, col);
        if (const char* fit = _fitWords(v))
            _wrap(kFontSmall, kPad, y + 12, W - 2 * kPad, 16, fit, _c.text2);
        // The bottom row: Firmware, on the main hub with the three levels of
        // deleting (owner, 2026-12-12) beside it, in Querformat under it.
        const int16_t by = (int16_t)(_tabY - kRowH - 8);
        const bool pair = !tutor && !side;
        const int16_t fw = pair ? (W - 2 * kPad - 8) / 2 : W - 2 * kPad;
        _firmwareTile(v, kPad, !tutor && side ? (int16_t)(by - kRowStep) : by, fw);
        if (!tutor) {
            const int16_t rx = pair ? (int16_t)(kPad + fw + 8) : kPad;
            if (v.session) {
                _panel(rx, by, fw, kRowH);
                _label(rx + 12, by + 17, "ZURÜCKSETZEN");
                _textL(kFontSmall, rx + 12, by + 34, "nach der Sitzung", _c.muted);
            } else {
                _button(rx, by, fw, kRowH, "Zurücksetzen", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::Reset);
                _tri((int16_t)(rx + fw - 12), by + kRowH / 2, 1, 8, _c.text2);
            }
        }
        _colsEnd();
    }

    // ── Zurücksetzen (owner, 2026-12-12) ─────────────────────────────────────
    // Three levels, each with the ones before it: what goes and what stays in
    // a sentence, with what the hub counted on the card. The job itself:
    // HubWipe, main.cpp.
    static const char* _resetName(HubReset l) {
        return l == HubReset::Results  ? "Ergebnisse löschen"
               : l == HubReset::Groups ? "Gruppen löschen"
                                       : "Werkseinstellung";
    }
    static bool _resetCounted(const HubView& v) {
        return v.sdState == 1 && v.reset == HubReset::None &&
               v.resetState == HubView::ResetState::Done;
    }
    void _resetCount() {
        _resetAskAt = _now;
        _push(_cmd(HubCmd::Kind::Reset, (uint8_t)HubReset::None));
    }
    // A job was sent: its progress covers the screen until it ends.
    void _resetGoes(HubReset l) {
        _resetSent = l;
        _resetBad = false;
    }
    void _resetEnds(const HubView& v) {
        if (_resetSent == HubReset::None || v.reset != _resetSent || v.resetting()) return;
        if (v.resetState == HubView::ResetState::Idle) return;
        _resetBad = v.resetState == HubView::ResetState::Failed;
        _say(_resetBad ? "NICHT GEKLAPPT" : "GELÖSCHT");
        _resetSent = HubReset::None;
        _resetCount();
    }
    // UI task, every pass: Halten on Werkseinstellung is over.
    void _resetHold() {
        if (!_resetHoldAt) return;
        if (_sheet != Sheet::Factory || !_touchDown) _resetHoldAt = 0;
        if (!_resetHoldAt || _now - _resetHoldAt < kResetHoldMs) return;
        _resetHoldAt = 0;
        _push(_cmd(HubCmd::Kind::Reset, (uint8_t)HubReset::Factory));
        _resetGoes(HubReset::Factory);
        _closeSheet();
        _dirty = true;
    }

    // One level: its name, its sentence, the bin; returns the next one's y.
    int16_t _resetRow(int16_t y, HubReset l, const char* what, bool on) {
        const int16_t w = (int16_t)(W - 2 * kPad), tw = (int16_t)(w - 24 - 40),
                      h = (int16_t)(34 + 17 * _wrapN(kFontSmall, tw, what));
        const bool down = on && _pressed(kPad, y, w, h);
        _panel(kPad, y, w, h, down);
        _textL(kFontBodyBold, kPad + 12, y + 21, _resetName(l), on ? _c.text : _c.grey);
        _wrap(kFontSmall, kPad + 12, y + 40, tw, 17, what, on ? _c.text2 : _c.grey);
        if (!on) return (int16_t)(y + h + 8);
        _rowButton(kPad + w - 5, y + h / 2, RowIcon::Trash, down);
        if (l == HubReset::Factory)
            _hit(kPad, y, w, h, Act::Sheet, (uint8_t)Sheet::Factory);
        else if (Hit* t = _hit(kPad, y, w, h, Act::Confirm))
            t->cmd = _cmd(HubCmd::Kind::Reset, (uint8_t)l);
        return (int16_t)(y + h + 8);
    }

    void _drawReset(const HubView& v) {
        char buf[96];
        _title("Zurücksetzen", true);
        const bool counted = _resetCounted(v), free = !v.session;
        // Counted when the sheet opens, and anew after a job or a new card.
        if (free && v.sdState == 1 && !counted && v.resetState != HubView::ResetState::Counting &&
            _now - _resetAskAt >= 1000)
            _resetCount();
        if (!free)
            strlcpy(buf, "Erst nach der Sitzung.", sizeof(buf));
        else if (v.sdState != 1)
            strlcpy(buf, _noCard(v), sizeof(buf));
        else if (!counted)
            strlcpy(buf,
                    v.reset == HubReset::None && v.resetState == HubView::ResetState::Failed
                        ? "Die SD-Karte ist nicht ganz lesbar."
                        : "Wird gezählt …",
                    sizeof(buf));
        else if (_resetBad)
            strlcpy(buf, "Nicht alles gelöscht, prüf die SD-Karte.", sizeof(buf));
        else
            HubResetText::stock(v.stock, buf, sizeof(buf));
        // In Querformat the numbers beside the title, so the three levels fit.
        const bool side = W > HubBoard::kWidth;
        const int16_t bx = side ? 166 : kPad, room = (int16_t)(W - kPad - bx - (side ? 52 : 0));
        if (side && _w(kFontSmall, buf) > room)
            if (char* cut = strrchr(buf, ',')) *cut = 0;
        int16_t y = side ? kBodyY + 32 : kBodyY + 64;
        _textL(_w(kFontBody, buf) <= room ? kFontBody : kFontSmall, bx, y, buf,
               _resetBad ? _c.accent : _c.text);
        y += side ? 22 : 12;
        y = _resetRow(y, HubReset::Results,
                      "Löscht alle Protokolle und die freigegebenen Ergebnisse. Gruppen und "
                      "gespielte Fragen bleiben.",
                      free && counted);
        y = _resetRow(y, HubReset::Groups,
                      "Löscht dazu alle Gruppen mit ihren eigenen Fragen. Die Fragen der SD-Karte "
                      "bleiben und gelten wieder als neu.",
                      free && counted);
        // Without a card the hub's own part goes, a card at the laptop first
        // comes back.
        _resetRow(y, HubReset::Factory,
                  "Löscht dazu WLAN, Funknetz, Name und Einstellungen. Fragen, Bilder und "
                  "Programme der SD-Karte bleiben.",
                  free && (counted || !v.sdState));
    }

    // Werkseinstellung: what goes, then the devices, which keep the old
    // network and would follow no other hub, last the key held for 3 s.
    void _drawFactory(const HubView& v) {
        char buf[256];
        _title("Werkseinstellung", true);
        const bool side = W > HubBoard::kWidth;
        const bool counted = _resetCounted(v), ready = !v.session && (counted || !v.sdState);
        int16_t y = _wrap(
            kFontBody, kPad, kBodyY + 64, W - 2 * kPad, 21,
            "Der Hub vergisst WLAN, Funknetz, Name und Einstellungen und startet neu.", _c.text);
        if (counted)
            HubResetText::ask(HubReset::Factory, v.stock, buf, sizeof(buf));
        else
            strlcpy(buf,
                    v.sdState ? "Wird gezählt …" : "Die SD-Karte fehlt: Was auf ihr liegt, bleibt.",
                    sizeof(buf));
        y = _wrap(kFontSmall, kPad, y + 2, W - 2 * kPad, 17, buf, _c.text2);
        const int16_t bh = side ? 46 : 52, by = (int16_t)(_tabY - 8 - bh);
        if (v.joinKeyed) {
            uint8_t n = 0;
            for (uint8_t i = 0; i < v.devCount; i++) n += v.dev[i].canGiveNet();
            const int16_t bw = 124, tw = (int16_t)(W - 2 * kPad - 24 - (side && n ? bw + 12 : 0));
            if (n)
                snprintf(buf, sizeof(buf),
                         n == 1
                             ? "1 Gerät ist noch in diesem Funknetz. Gib es zuerst ab, sonst "
                               "nimmt es kein anderer Hub auf."
                             : "%u Geräte sind noch in diesem Funknetz. Gib sie zuerst ab, sonst "
                               "nimmt sie kein anderer Hub auf.",
                         n);
            else
                strlcpy(buf,
                        "In Reichweite ist kein Gerät mehr in diesem Funknetz. Geräte, die aus "
                        "sind, behalten es.",
                        sizeof(buf));
            const int16_t th = (int16_t)(17 * _wrapN(kFontSmall, tw, buf)),
                          ph = (int16_t)(16 + (side && th < 34 ? 34 : th) + (n && !side ? 50 : 0));
            _panel(kPad, y, W - 2 * kPad, ph);
            _wrap(kFontSmall, kPad + 12, y + 20, tw, 17, buf, _c.text2);
            if (n)
                _confirmButton(side ? W - kPad - 8 - bw : kPad + 12,
                               side ? y + (ph - 42) / 2 : y + 14 + th,
                               side ? bw : W - 2 * kPad - 24, 42, "Netz verlassen", Btn::Primary,
                               _cmd(HubCmd::Kind::NetGiveAll));
        }
        if (!ready) {
            _button(kPad, by, W - 2 * kPad, bh,
                    v.session ? "Erst nach der Sitzung" : "Wird gezählt", Btn::Off, Act::Hold);
            return;
        }
        // Red, filled from the left while it is held.
        const int16_t w = (int16_t)(W - 2 * kPad);
        uint32_t held = _resetHoldAt ? _now - _resetHoldAt : 0;
        if (held > kResetHoldMs) held = kResetHoldMs;
        _frame->fillRoundRect(kPad, by, w, bh, kRadius, _c.wrong);
        if (held) {
            const int32_t part = (int32_t)w * (int32_t)held / (int32_t)kResetHoldMs;
            _frame->fillRoundRect(kPad, by, part > 8 ? (int16_t)part : 8, bh, kRadius, _c.text2);
            snprintf(buf, sizeof(buf), "Noch %lu s",
                     (unsigned long)((kResetHoldMs - held + 999) / 1000));
        } else {
            strlcpy(buf, "3 Sekunden halten: alles löschen", sizeof(buf));
        }
        const AaFont& f = _w(kFontHead, buf) <= w - 16 ? kFontHead : kFontBodyBold;
        _textC(f, W / 2, by + bh / 2 + AaText::capHeight(f) / 2, buf, held ? _c.ink : _c.text);
        _hit(kPad, by, w, bh, Act::Hold);
    }

    // While the job deletes: over every page and sheet, nothing to tap.
    void _drawResetting(const HubView& v) {
        char buf[48];
        const bool restart = v.resetState == HubView::ResetState::Restart;
        int16_t y = _wrap(kFontTitle, kPad, kBodyY + 60, W - 2 * kPad, 34,
                          restart ? "Der Hub startet neu" : _resetName(v.reset), _c.text);
        const int16_t w = (int16_t)(W - 2 * kPad);
        const bool counting = v.resetState == HubView::ResetState::Counting;
        if (restart)
            strlcpy(buf, "Alles gelöscht.", sizeof(buf));
        else if (counting || !v.resetTotal)
            strlcpy(buf, "Wird gezählt …", sizeof(buf));
        else
            snprintf(buf, sizeof(buf), "%u von %u", v.resetDone, v.resetTotal);
        const int32_t done = restart                     ? w
                             : v.resetTotal && !counting ? (int32_t)w * v.resetDone / v.resetTotal
                                                         : 0;
        y += 8;
        _frame->fillRoundRect(kPad, y, w, 20, 6, _c.line);
        if (done > 12) _frame->fillRoundRect(kPad, y, (int16_t)done, 20, 6, _c.accent);
        _textL(kFontBodyBold, kPad, y + 46, buf, _c.text);
        _wrap(kFontSmall, kPad, y + 72, w, 18,
              restart ? "Danach ist er wie neu: Name, Funknetz und WLAN richtest du unter "
                        "Einstellungen ein."
                      : "Lass den Hub so lange an und die SD-Karte stecken.",
              _c.muted);
    }

    // Einstellungen, page Anzeige.
    void _drawSettingsLook(const HubView& v, int16_t y) {
        char buf[48];
        const int16_t y0 = y;
        _label(kPad, y + 10, "DISPLAY-HELLIGKEIT");
        int16_t third = (W - 2 * kPad - 16) / 3;
        static const char* kB[3] = {"Hell", "Mittel", "Dunkel"};
        for (uint8_t i = 0; i < 3; i++)
            _button(kPad + i * (third + 8), y + 18, third, kRowH, kB[i],
                    i == _brightness ? Btn::Primary : Btn::Secondary, Act::Bright, i);
        y += 74;
        // Ausrichtung (owner, 2026-12-19): the screen upright or on its side.
        _label(kPad, y, "AUSRICHTUNG");
        {
            const int16_t half = (W - 2 * kPad - 8) / 2;
            _button(kPad, y + 8, half, kRowH, "Hochformat", _land ? Btn::Secondary : Btn::Primary,
                    Act::Turn, 0);
            _button(kPad + half + 8, y + 8, half, kRowH, "Querformat",
                    _land ? Btn::Primary : Btn::Secondary, Act::Turn, 1);
        }
        y += 66;
        // The hub's battery in the header (owner, 2026-12-19): the percent or
        // the runtime left; while it charges the percent.
        const int16_t akku =
            _labelNote(y, "AKKU OBEN", "beim Laden Prozent", (int16_t)(y + 8 + kRowH + 16));
        {
            const int16_t half = (W - 2 * kPad - 8) / 2;
            _button(kPad, y + 8, half, kRowH, "Prozent", _batTime ? Btn::Secondary : Btn::Primary,
                    Act::BatShow, 0);
            _button(kPad + half + 8, y + 8, half, kRowH, "Restzeit",
                    _batTime ? Btn::Primary : Btn::Secondary, Act::BatShow, 1);
        }
        y = (int16_t)(y + 66 + akku);
        // Querformat: the rest in the right column (_drawSettings).
        if (_cols) _colRight(), y = (int16_t)(y0 + 10);
        // Avatars: players pick a figure at the start of each session, or
        // each device shows its own.
        const int16_t figures = _labelNote(y, "FIGUREN",
                                           !v.pickReady    ? "keine auf der SD-Karte"
                                           : v.avatarsPick ? "Wahl zu Beginn jeder Sitzung"
                                                           : "jedes Gerät zeigt seine eigene",
                                           (int16_t)(y + 8 + kRowH + 16));
        // The main hub's setting: a tutor hub shows it without buttons.
        if (v.role != game::kHubRoleTutor) {
            int16_t half = (W - 2 * kPad - 8) / 2;
            _cmdButton(kPad, y + 8, half, kRowH, "Fest",
                       v.avatarsPick ? Btn::Secondary : Btn::Primary,
                       _cmd(HubCmd::Kind::Avatars, 0));
            _cmdButton(kPad + half + 8, y + 8, half, kRowH, "Wählen",
                       v.avatarsPick ? Btn::Primary : Btn::Secondary,
                       _cmd(HubCmd::Kind::Avatars, 1));
        }
        y = (int16_t)(y + 66 + figures);
        y = (int16_t)(y + 56 + _roomColorRow(v, y));
        // The radio's numbers, for a look when something hakt; the channel
        // stands at FUNKNETZ on the page Hub when that row is there (#626).
        size_t l = v.joinAvailable ? 0 : snprintf(buf, sizeof(buf), "Kanal %u", v.channel);
        if (_mesh) snprintf(buf + l, sizeof(buf) - l, "%s%+d dBm", l ? ", " : "", _mesh->txDbm());
        if (l || _mesh) _infoRow(y, "Funk", buf, _c.text);
        if (v.session) {
            snprintf(buf, sizeof(buf), "%lu / %lu", (unsigned long)v.rxFrames,
                     (unsigned long)v.txFrames);
            _infoRow(y, "Rahmen rx/tx", buf, _c.text);
        }
        static const char* const kBoot = "BOOT kurz: nächste Zone groß. Lang: Jetzt.";
        if (v.session) return;
        if (_cols)
            _wrap(kFontSmall, kPad, y + 17, W - 2 * kPad, 17, kBoot, _c.muted);
        else
            _textL(kFontSmall, kPad, y + 17 > _tabY - 10 ? y + 17 : _tabY - 10, kBoot, _c.muted);
    }

    // The room colour (owner, 2026-12-10): the devices that join here pulse
    // and light up in it. Picked outside a session; a tutor hub has its main
    // hub's. Returns how much lower the next row starts (_labelNote).
    int16_t _roomColorRow(const HubView& v, int16_t y) {
        const bool tutor = v.role == game::kHubRoleTutor;
        const char* note = tutor       ? "die des Haupt-Hubs"
                           : v.session ? "nach der Sitzung änderbar"
                                       : game::room::name(v.roomColor);
        const int16_t more = _labelNote(y, "RAUMFARBE", note, (int16_t)(y + 12 + kRowH + 18));
        const int16_t gap = 6, n = game::room::kCount, sw = (W - 2 * kPad - gap * (n - 1)) / n,
                      sy = y + 12;
        for (uint8_t i = 0; i < n; i++) {
            const uint8_t c = game::room::kColors[i];
            const int16_t x = kPad + i * (sw + gap);
            const bool on = c == v.roomColor;
            if (on) _frame->fillRoundRect(x - 3, sy - 3, sw + 6, kRowH + 6, 6, _c.text);
            _frame->fillRoundRect(x, sy, sw, kRowH, 4, hex565(game::room::screenRgb(c)));
            if (tutor || v.session || on) continue;
            if (Hit* t = _hit(x, sy, sw, kRowH, Act::Cmd))
                t->cmd = _cmd(HubCmd::Kind::RoomColor, c);
        }
        return more;
    }

    // ── Settings of the console (owner, 2026-12-10) ──────────────────────────
    // The console on the cable names its settings (`hub settings`); the hub
    // shows them without knowing what they mean. A tap sends the new value to
    // the console, which takes it; until it answers, the value shows grey.
    static constexpr uint8_t kSetRows = 6;       // on one page
    static constexpr uint8_t kSetRowsPaged = 5;  // per page, with the pager
    static constexpr uint8_t kSetRowsSide = 4;   // per page in Querformat

    bool _consoleSettings(const HubView& v) const {
        return v.console && v.settings && v.settings->count;
    }

    // "Fragen je Runde" as "FRAGEN JE RUNDE": ASCII and ä, ö, ü.
    static void _upper(const char* in, char* out, size_t len) {
        size_t o = 0;
        for (size_t i = 0; in[i] && o + 1 < len; i++) {
            uint8_t c = (uint8_t)in[i];
            if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
            if (c == 0xC3 && in[i + 1] && o + 2 < len) {
                uint8_t n = (uint8_t)in[i + 1];
                if (n == 0xA4 || n == 0xB6 || n == 0xBC) n = (uint8_t)(n - 0x20);
                out[o++] = (char)c;
                out[o++] = (char)n;
                i++;
                continue;
            }
            out[o++] = (char)c;
        }
        out[o] = 0;
    }

    // The value as the row shows it.
    static void _settingText(const HubSetting& s, int16_t val, char* out, size_t len) {
        switch (s.type) {
            case HubSetting::Type::Switch:
                strlcpy(out, val ? "An" : "Aus", len);
                return;
            case HubSetting::Type::Choice:
                strlcpy(out, val >= 0 && val < s.optCount ? s.options[val] : "", len);
                return;
            default:
                snprintf(out, len, s.unit[0] ? "%d %s" : "%d", val, s.unit);
                return;
        }
    }

    HubCmd _settingCmd(const HubSettings& st, uint8_t i, int16_t val) {
        HubCmd c = _cmd(HubCmd::Kind::Setting, i, (uint16_t)val);
        c.mac[0] = (uint8_t)(st.gen & 0xFF);
        c.mac[1] = (uint8_t)(st.gen >> 8);
        return c;
    }

    // One setting: its name above its value, at the right a switch, or
    // minus and plus (a number), or back and forth (a choice). With a help
    // text, a tap on the name opens it (owner, 2026-12-11); `info`: the row
    // on that sheet, without the tap.
    void _settingRow(const HubSettings& st, uint8_t i, int16_t y, bool info = false) {
        const HubSetting& s = st.item[i];
        char lab[2 * HubSetting::kLabel], buf[48];
        const int16_t val = st.shown(i);
        const bool sw = s.type == HubSetting::Type::Switch;
        const bool help = s.help[0] && !info;
        const int16_t bw = 36, bh = 30, xp = W - kPad - 6 - bw, xm = xp - 6 - bw;
        const int16_t textW = (sw ? W - kPad - 66 : xm - 8) - (kPad + 12) - (help ? 18 : 0);
        const int16_t textEnd = sw ? W - kPad - 66 : xm - 4;
        bool down = (sw && !help && _pressed(kPad, y, W - 2 * kPad, kRowH)) ||
                    (help && _pressed(kPad, y, textEnd - kPad, kRowH));
        _panel(kPad, y, W - 2 * kPad, kRowH, down);
        _upper(s.label, lab, sizeof(lab) - 3);
        if (_w(kFontLabel, lab, 1) > textW) {
            size_t l = strlen(lab);
            while (l > 0) {
                do l--;
                while (l > 0 && ((uint8_t)lab[l] & 0xC0) == 0x80);
                memcpy(lab + l, "…", 4);
                if (_w(kFontLabel, lab, 1) <= textW) break;
            }
        }
        const int16_t lw = _label(kPad + 12, y + 17, lab);
        if (help) {
            // A small "i" after the name: the tap explains.
            const int16_t cx = kPad + 12 + lw + 10, cy = y + 11;
            _ring(cx, cy, 7, 6, _c.muted);
            _fill(cx - 1, cy - 4, 2, 2, _c.muted);
            _fill(cx - 1, cy - 1, 2, 5, _c.muted);
            _hit(kPad, y, textEnd - kPad, kRowH, Act::SetInfo, i);
        }
        _settingText(s, val, buf, sizeof(buf) - 3);
        _fitText(kFontBodyBold, buf, textW);
        _textL(kFontBodyBold, kPad + 12, y + 34, buf, s.waiting ? _c.muted : _c.text);
        if (sw) {
            // A switch: amber with the knob at the right when on.
            const int16_t tw = 46, th = 26, tx = W - kPad - 10 - tw, ty = y + (kRowH - th) / 2;
            _frame->fillRoundRect(tx, ty, tw, th, th / 2, val ? _c.accent : _c.line2);
            _disc(val ? tx + tw - th / 2 : tx + th / 2, ty + th / 2, th / 2 - 4,
                  val ? _c.ink : _c.text2);
            const int16_t hx = help ? textEnd : kPad;
            Hit* t = _hit(hx, y, W - kPad - hx, kRowH, Act::Cmd);
            if (t) t->cmd = _settingCmd(st, i, val ? 0 : 1);
            return;
        }
        const bool number = s.type == HubSetting::Type::Number;
        for (int8_t dir = -1; dir <= 1; dir += 2) {
            const int16_t bx = dir < 0 ? xm : xp, by = y + (kRowH - bh) / 2;
            const int16_t next = st.stepped(i, dir);
            const bool on = next != val;
            const bool bdown = on && _pressed(bx - 3, y, bw + 6, kRowH);
            const uint16_t ink = on ? _c.text : _c.grey;
            if (on)
                _frame->fillRoundRect(bx, by, bw, bh, kRadius, bdown ? _c.line2 : _c.line);
            else
                for (int16_t k = 0; k < kLine; k++)
                    _frame->drawRoundRect(bx + k, by + k, bw - 2 * k, bh - 2 * k, kRadius - k,
                                          _c.line);
            const float cx = bx + bw / 2.0f, cy = by + bh / 2.0f;
            if (!number) {
                _tri(cx, cy, dir < 0 ? 3 : 1, 11, ink);
            } else {
                _stroke(cx - 7, cy, cx + 7, cy, 2.6f, ink);
                if (dir > 0) _stroke(cx, cy - 7, cx, cy + 7, 2.6f, ink);
            }
            if (!on) continue;
            Hit* t = _hit(bx - 3, y, bw + 6, kRowH, Act::Cmd);
            if (t) t->cmd = _settingCmd(st, i, next);
        }
    }

    void _drawConsole(const HubView& v) {
        if (!_consoleSettings(v)) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        const HubSettings& st = *v.settings;
        char buf[HubSettings::kTitle + 4];
        strlcpy(buf, st.title, sizeof(buf) - 3);
        _fitText(kFontTitle, buf, W - 2 * kPad - 52);
        _title(buf, true);
        bool help = false;
        for (uint8_t i = 0; i < st.count; i++) help = help || st.item[i].help[0];
        _textL(kFontSmall, kPad, kSubY,
               help ? "Tippe auf einen Namen für die Erklärung."
                    : "Die Konsole übernimmt jede Änderung.",
               _c.muted);
        // In Querformat four rows a page, closer, the names whole.
        const bool side = W > HubBoard::kWidth;
        const uint8_t rows = side ? kSetRowsSide : kSetRows;
        const bool paged = st.count > rows;
        const uint8_t per = side || !paged ? rows : kSetRowsPaged;
        const int16_t step = side ? kRowH + 4 : kRowStep;
        const uint8_t pages = (uint8_t)((st.count + per - 1) / per);
        if (_setPage >= pages) _setPage = 0;
        for (uint8_t k = 0; k < per; k++) {
            uint8_t i = (uint8_t)(_setPage * per + k);
            if (i >= st.count) break;
            _settingRow(st, i, (int16_t)(kTopY + k * step));
        }
        if (paged) _pager((int16_t)(_tabY - (side ? 40 : 44)), 36, _setPage, pages, Act::SetPage);
    }

    // One console setting with its explanation above the same row (owner,
    // 2026-12-11: say what each setting does).
    void _drawSetInfo(const HubView& v) {
        const int16_t at = _consoleSettings(v) ? v.settings->indexOf(_setInfoKey) : -1;
        if (at < 0) {
            _sheet = Sheet::None;
            _depth = 0;
            return _drawPage(v);
        }
        const HubSettings& st = *v.settings;
        const HubSetting& s = st.item[at];
        char buf[HubSetting::kLabel + 4];
        const int16_t x = _back();
        strlcpy(buf, s.label, sizeof(buf) - 3);
        _fitText(kFontHead, buf, W - kPad - x);
        _textL(kFontHead, x, kBodyY + 34, buf, _c.text);
        int16_t y = _wrap(kFontBody, kPad, kBodyY + 76, W - 2 * kPad, 24, s.help, _c.text2);
        _settingRow(st, (uint8_t)at, y + 8, true);
        _textL(kFontSmall, kPad, _tabY - 16, "Die Konsole übernimmt jede Änderung.", _c.muted);
    }

    // Hub > Funknetz, Live without a key (owner, 2026-12-08): the hub sets up
    // the network itself. It creates the key if it has none and offers it for
    // 10 s; devices without a key in radio reach take it.
    void _drawNet(const HubView& v) {
        char buf[96];
        _title("Funknetz", true);
        const int16_t by = _tabY - 60;
        int16_t y = kBodyY + 64;
        // People mix it up with the WLAN (#585): what each is for, on both.
        y = _wrap(kFontSmall, kPad, y - 2, W - 2 * kPad, 17,
                  "Darüber spielen Hub und Buzzer zusammen. Das WLAN ist nur für Updates da.",
                  _c.muted);
        y += 14;
        const int16_t head = (int16_t)(y + 12);
        if (!v.joinAvailable) {
            _wrap(kFontBody, kPad, y + 10, W - 2 * kPad, 22,
                  "Diese Firmware hat kein verschlüsseltes Funknetz.", _c.text2);
            return;
        }
        if (v.joinKeyed) {
            snprintf(buf, sizeof(buf), "Netz %02x%02x", v.netId[0], v.netId[1]);
            _textL(kFontHead, kPad, y + 12, buf, _c.text);
            y = _wrap(kFontBody, kPad, y + 40, W - 2 * kPad, 22,
                      v.netRekeyS ? "Der neue Schlüssel geht an alle Geräte in Reichweite. Sie "
                                    "wechseln gleich mit dem Hub ins neue Netz."
                                  : "Geräte ohne Netz in Funkreichweite bekommen den Schlüssel, "
                                    "solange er verteilt wird.",
                      _c.text2);
        } else if (v.netOther) {
            _textL(kFontHead, kPad, y + 12, "Kein Netz", _c.accent);
            y = _wrap(kFontBody, kPad, y + 40, W - 2 * kPad, 22,
                      "In der Nähe funkt schon ein Netz. Nimm diesen Hub dort auf: am anderen Hub "
                      "unter Geräte, Gerät aufnehmen.",
                      _c.text2);
        } else {
            _textL(kFontHead, kPad, y + 12, "Kein Netz", _c.accent);
            y = _wrap(kFontBody, kPad, y + 40, W - 2 * kPad, 22,
                      "Der Hub legt den Schlüssel an und verteilt ihn 10 Sekunden lang an Geräte "
                      "ohne Netz in Funkreichweite.",
                      _c.text2);
        }
        if (v.netKeyless) {
            snprintf(buf, sizeof(buf),
                     v.netKeyless == 1 ? "1 Gerät ohne Netz in der Nähe"
                                       : "%u Geräte ohne Netz in der Nähe",
                     v.netKeyless);
            // In Querformat beside the network's name, the button is under it.
            if (W > HubBoard::kWidth)
                _textR(kFontBodyBold, W - kPad, head, buf, _c.accent);
            else
                _textL(kFontBodyBold, kPad, y + 14, buf, _c.accent);
        }
        // A device of another kit keeps its key until that kit gives it up
        // (owner, 2026-12-10, fleet op Forget) or its hub is gone (owner,
        // 2026-12-22).
        const int16_t mh = W > HubBoard::kWidth ? 40 : 44;
        if (!v.session) _moveButton(v, kPad, (int16_t)(by - 8 - mh), W - 2 * kPad, mh);
        const int16_t half = (W - 2 * kPad - 8) / 2;
        if (v.netRekeyS) {
            snprintf(buf, sizeof(buf), "Neues Netz in %u s", v.netRekeyS);
            _button(kPad, by, W - 2 * kPad, 52, buf, Btn::Off, Act::Cmd);
        } else if (v.joinKeyed) {
            if (v.netOffering)
                _button(kPad, by, half, 52, "Wird verteilt …", Btn::Off, Act::Cmd);
            else
                _cmdButton(kPad, by, half, 52, "Schlüssel verteilen", _moveNext(v),
                           _cmd(HubCmd::Kind::NetSetup));
            // A new key for every device (#586), outside a session.
            if (v.session)
                _button(kPad + half + 8, by, half, 52, "Erst nach der Sitzung", Btn::Off, Act::Cmd);
            else
                _confirmButton(kPad + half + 8, by, half, 52, "Neues Netz für alle", Btn::Secondary,
                               _cmd(HubCmd::Kind::NetRekey));
        } else if (v.netOffering)
            _button(kPad, by, W - 2 * kPad, 52, "Wird verteilt …", Btn::Off, Act::Cmd);
        else if (!v.netOther)
            _cmdButton(kPad, by, W - 2 * kPad, 52, "Netz einrichten", _moveNext(v),
                       _cmd(HubCmd::Kind::NetSetup));
    }

    // ── WLAN: the WiFi for updates (#585) ────────────────────────────────────
    static HubCmd _wlanCmd(WlanAct act, uint16_t b = 0) {
        return _cmd(HubCmd::Kind::Wlan, (uint8_t)act, b);
    }

    void _wlanAct(const HubView& v, Act act, uint8_t a) {
        if (!v.wlan) return;
        const HubWlanView& w = *v.wlan;
        switch (act) {
            case Act::WlanOpen:
                if (_sheet == Sheet::Confirm) _sheet = _confirmBack;
                _open(Sheet::Wlan);
                _push(_wlanCmd(WlanAct::Look));
                return;
            case Act::WlanScan:
                _wlanPage = 0;
                _open(Sheet::WlanList);
                _push(_wlanCmd(WlanAct::Scan));
                return;
            case Act::WlanPage:
                _wlanPage = a;
                return;
            case Act::WlanPick: {
                if (a >= w.seenCount || !w.seen[a].usable()) return;
                const WlanSeen& s = w.seen[a];
                const int8_t at = w.indexOf(s.ssid);
                if (at >= 0) return _wlanAct(v, Act::WlanUse, (uint8_t)at);
                strlcpy(_wlanSsid, s.ssid, sizeof(_wlanSsid));
                _wlanHidden = false;
                if (s.lock == WlanSeen::Lock::Open) return _wlanSend("");
                return _wlanKeys(Kb::WlanPass);
            }
            case Act::WlanOther:
                _wlanHidden = true;
                return _wlanKeys(Kb::WlanName);
            case Act::WlanPass:
                strlcpy(_wlanSsid, w.trialName[0] ? w.trialName : w.names[0], sizeof(_wlanSsid));
                _wlanHidden = false;
                return _wlanKeys(Kb::WlanPass);
            case Act::WlanUse:
                _push(_wlanCmd(WlanAct::Use, a));
                return _toWlan();
            default:
                return;
        }
    }

    void _wlanKeys(Kb what) {
        _kbFor = what;
        _kbLayer = KeyLayer::Letters;
        memset(_kb, 0, sizeof(_kb));
        _kbShift = what == Kb::WlanName;
        _kbShowTo = 0;
        _open(Sheet::Keyboard);
    }

    // Back to the sheet WLAN, where the hub says how it went.
    void _toWlan() {
        while (_sheet != Sheet::Wlan && _sheet != Sheet::None) _closeSheet();
        if (_sheet == Sheet::None) _open(Sheet::Wlan);
    }

    // Weiter after the name, Verbinden after the password.
    void _wlanTyped() {
        if (_kbFor == Kb::WlanName) {
            if (!_kb[0]) return;
            strlcpy(_wlanSsid, _kb, sizeof(_wlanSsid));
            return _wlanKeys(Kb::WlanPass);
        }
        if (!wlanPassOk(_kb) || (!_kb[0] && !_wlanHidden)) return;
        _wlanSend(_kb);
        memset(_kb, 0, sizeof(_kb));
    }

    // The network and password for the loop, which tries them (takeWlan).
    void _wlanSend(const char* pass) {
        portENTER_CRITICAL(&_mux);
        strlcpy(_wlanOutSsid, _wlanSsid, sizeof(_wlanOutSsid));
        strlcpy(_wlanOutPass, pass, sizeof(_wlanOutPass));
        _wlanOut = true;
        portEXIT_CRITICAL(&_mux);
        _push(_wlanCmd(WlanAct::Try));
        _toWlan();
    }

    // "Wal, Koi und 3 weitere" of the devices pick(d) names.
    template <typename Pick>
    void _wlanNames(const HubView& v, Pick pick, uint8_t most, char* out, size_t len) const {
        uint8_t n = 0;
        size_t l = 0;
        out[0] = '\0';
        for (uint8_t i = 0; i < v.allCount(); i++) {
            const HubDev& d = v.all(i);
            if (!pick(d) || n++ >= most) continue;
            char who[24];
            _shortName(d, who, sizeof(who));
            if (l < len)
                l += snprintf(out + l, len - l, "%s%s%s", n > 1 ? ", " : "", who,
                              d.state == HubDev::State::Gone ? " (aus)" : "");
        }
        if (n > most && l < len)
            snprintf(out + l, len - l, n - most == 1 ? " und 1 weiteres" : " und %u weitere",
                     n - most);
    }

    // "Alle aktualisieren?": says which devices cannot load the update, and
    // offers the sheet WLAN (_drawConfirm).
    void _wlanBeforeUpdate(const HubView& v) {
        if (!v.wlan) return;
        const HubWlanView& w = *v.wlan;
        const WlanWarn c = wlanWarn(v, w);
        const bool dead = w.link == HubWlanView::Link::On &&
                          (w.net == HubWlanView::Net::None || w.net == HubWlanView::Net::Portal);
        const bool none = !w.stored && v.upd && v.upd->selfOld;  // the hub loads it too
        if (!c.any() && !dead && !none) return;
        _confirmWlan = true;
        char who[96];
        size_t l = strlen(_confirmText);
        auto add = [&](const char* fmt, auto... args) {
            if (l < sizeof(_confirmText))
                l += snprintf(_confirmText + l, sizeof(_confirmText) - l, fmt, args...);
        };
        if (c.none) {
            _wlanNames(
                v,
                [&w](const HubDev& d) {
                    const DevWlan k = devWlan(d, w);
                    return wlanUpdates(d) && d.wlanHeard &&
                           (k == DevWlan::None || k == DevWlan::OldNone);
                },
                3, who, sizeof(who));
            add(" Ohne WLAN geht das nicht bei: %s.", who);
        }
        if (c.other) {
            _wlanNames(
                v,
                [&w](const HubDev& d) {
                    return wlanUpdates(d) && d.wlanHeard && devWlan(d, w) == DevWlan::Other;
                },
                3, who, sizeof(who));
            add(" Ein anderes WLAN als der Hub %s: %s.", c.other == 1 ? "hat" : "haben", who);
        }
        if (dead) add(" Im WLAN %s fehlt gerade das Internet.", w.now);
        if (none) add(" Dieser Hub hat noch kein WLAN.");
    }

    // ── Firmware: the look for updates and the queue (HubUpdate.h) ───────────
    void _updateAllKey(const HubView& v, int16_t x, int16_t y, int16_t w, int16_t h) {
        const fwver::Channel ch = fwver::channelOf(v.newest);
        if (!v.session && (ch == fwver::Channel::Release || ch == fwver::Channel::Pr))
            _confirmButton(x, y, w, h, "Alle aktualisieren", Btn::Primary,
                           _cmd(HubCmd::Kind::UpdateAll));
        else
            _button(x, y, w, h, v.session ? "Erst nach der Sitzung" : "Alle aktualisieren",
                    Btn::Off, Act::Cmd);
    }

    // Einstellungen: the version, or what is new.
    void _firmwareTile(const HubView& v, int16_t x, int16_t y, int16_t w) {
        char buf[40];
        uint16_t ink = _c.text;
        if (v.upd && v.upd->active()) {
            snprintf(buf, sizeof(buf), "%u von %u fertig", v.upd->sum.done, v.upd->sum.all);
        } else if (v.upd && v.upd->look == UpdLook::New && v.upd->selfOld) {
            strlcpy(buf, "Neue Version", sizeof(buf));
            ink = _c.accent;
        } else {
            fwver::format(caps::own().fw, buf, sizeof(buf));
        }
        _tileGround(x, y, w);
        _tileText(x, y, w, x + 12, "FIRMWARE", buf, _c.muted, ink, Act::Sheet,
                  (uint8_t)Sheet::Firmware);
    }

    void _drawFirmware(const HubView& v) {
        _title("Firmware", true);
        if (!v.upd) return;
        const HubUpdView& u = *v.upd;
        if (u.run != HubUpdateQueue::State::Off) return _drawUpdRun(v, u);
        // In Querformat this hub left, all devices right.
        const bool side = W > HubBoard::kWidth, tutor = v.role == game::kHubRoleTutor;
        const int16_t y0 = kBodyY + 56, bh = 44;
        if (side) _colsBegin(kBodyY + 46);
        char buf[96];
        int16_t y = y0, tw = (int16_t)(W - 2 * kPad);
        _panel(kPad, y, tw, kRowH);
        _label(kPad + 12, y + 17, "DIESER HUB");
        _textL(kFontBodyBold, kPad + 12, y + 34, fwver::format(caps::own().fw, buf, sizeof(buf)),
               _c.text);
        y += kRowStep;
        if (tutor) {
            _wrap(kFontBody, kPad, y + 22, tw, 22, "Updates sucht und startet der Haupt-Hub.",
                  _c.text2);
            return _colsEnd();
        }
        UpdLookWords s;
        updLookWords(u, s);
        const int16_t iw = (int16_t)(tw - 24);
        const int16_t ph = (int16_t)(s.text[0] ? 40 + 17 * _wrapN(kFontSmall, iw, s.text) : 38);
        _panel(kPad, y, tw, ph);
        const AaFont& f = _w(kFontBodyBold, s.head) <= iw ? kFontBodyBold : kFontSmall;
        strlcpy(buf, s.head, sizeof(buf));
        _fitText(f, buf, iw);
        _textL(f, kPad + 12, y + 24, buf, s.warn ? _c.accent : _c.text);
        _wrap(kFontSmall, kPad + 12, y + 45, iw, 17, s.text, _c.text2);
        y = (int16_t)(y + ph + 8);
        const UpdState all = _updState(v);
        const bool wifi = u.look == UpdLook::NoWifi || u.look == UpdLook::NoAnswer;
        const int16_t half = (int16_t)((tw - 8) / 2);
        if (v.session)
            _button(kPad, y, tw, bh, "Suchen nach der Sitzung", Btn::Off, Act::Cmd);
        else if (wifi) {
            _cmdButton(kPad, y, half, bh, "Nochmal suchen", Btn::Secondary,
                       _cmd(HubCmd::Kind::UpdLook));
            _button((int16_t)(kPad + half + 8), y, half, bh, "WLAN einrichten",
                    all.outdated ? Btn::Secondary : Btn::Primary, Act::WlanOpen);
        } else if (updLooks(u.look))
            _button(kPad, y, tw, bh, "Nach Updates suchen", Btn::Off, Act::Cmd);
        else
            _cmdButton(kPad, y, tw, bh, "Nach Updates suchen",
                       all.outdated || u.look == UpdLook::Dev || u.look == UpdLook::Gone
                           ? Btn::Secondary
                           : Btn::Primary,
                       _cmd(HubCmd::Kind::UpdLook));
        y = (int16_t)(y + bh + 30);
        if (side) _colRight(), y = y0 + 12, tw = (int16_t)(W - 2 * kPad);
        _label(kPad, y, "ALLE GERÄTE");
        y += 24;
        if (all.outdated == 1)
            snprintf(buf, sizeof(buf), "%s ist veraltet", all.first);
        else if (all.outdated)
            snprintf(buf, sizeof(buf), "%u Geräte sind veraltet", all.outdated);
        else if (all.gone)
            snprintf(buf, sizeof(buf),
                     all.gone == 1 ? "%u Gerät veraltet, nicht erreichbar"
                                   : "%u Geräte veraltet, nicht erreichbar",
                     all.gone);
        else
            strlcpy(buf, "Alle aktuell", sizeof(buf));
        const AaFont& g = _w(kFontBodyBold, buf) <= tw ? kFontBodyBold : kFontSmall;
        _fitText(g, buf, tw);
        _textL(g, kPad, y, buf, all.outdated ? _c.accent : _c.text2);
        if (!all.outdated) return _colsEnd();
        char nv[24];
        snprintf(buf, sizeof(buf), "Neu ist %s. Höchstens drei Geräte laden gleichzeitig%s.",
                 fwver::format(v.newest, nv, sizeof(nv)),
                 all.self && all.outdated > 1 ? ", der Hub zuletzt" : "");
        _wrap(kFontSmall, kPad, y + 22, tw, 17, buf, _c.text2);
        _updateAllKey(v, kPad, (int16_t)(_tabY - bh - 14), tw, bh + 4);
        _colsEnd();
    }

    // The queue: how far it is, each device with its state, the next step.
    void _drawUpdRun(const HubView& v, const HubUpdView& u) {
        using R = HubUpdateQueue::State;
        const bool side = W > HubBoard::kWidth;
        if (side) _colsBegin(kBodyY + 46);
        char buf[112], nv[24];
        const int16_t tw = (int16_t)(W - 2 * kPad), half = (int16_t)((tw - 8) / 2), bh = 44,
                      by = (int16_t)(_tabY - bh - 10), x2 = (int16_t)(kPad + half + 8);
        const bool fail = u.sum.failed != 0;
        updProgress(u.sum, buf, sizeof(buf), false);
        // Lines break after a comma: a number stays with its word.
        int16_t y = kBodyY + 68;
        char line[96] = "";
        for (const char* p = buf; *p;) {
            const char* e = strstr(p, ", ");
            const int n = e ? (int)(e - p) + 1 : (int)strlen(p);
            char more[112];
            snprintf(more, sizeof(more), "%s%s%.*s", line, line[0] ? " " : "", n, p);
            if (line[0] && _w(kFontBodyBold, more) > tw) {
                _textL(kFontBodyBold, kPad, y, line, _c.text);
                y += 21;
                snprintf(line, sizeof(line), "%.*s", n, p);
            } else {
                strlcpy(line, more, sizeof(line));
            }
            for (p += n; *p == ' ';) p++;
        }
        _textL(kFontBodyBold, kPad, y, line, _c.text);
        y += 21;
        if (fail) {
            snprintf(buf, sizeof(buf), "%u nicht geklappt", u.sum.failed);
            _textL(kFontBodyBold, kPad, y, buf, _c.accent);
            y += 21;
        }
        fwver::format(u.target, nv, sizeof(nv));
        const char* note = u.run == R::Held     ? "Geht nach der Sitzung weiter."
                           : u.run == R::Broken ? "Unterbrochen, weil der Hub neu gestartet ist."
                           : u.run == R::Run    ? "Läuft weiter, auch wenn du das Blatt schließt."
                                                : "";
        snprintf(buf, sizeof(buf), "Neue Version: %s.%s%s", nv, note[0] ? " " : "", note);
        y = _wrap(kFontSmall, kPad, y, tw, 17, buf, _c.muted);
        const HubCmd again = _cmd(HubCmd::Kind::UpdAgain), stop = _cmd(HubCmd::Kind::UpdStop);
        if (u.run == R::Broken) {
            _cmdButton(kPad, by, half, bh, "Verwerfen", Btn::Secondary, stop);
            _cmdButton(x2, by, half, bh, "Fortsetzen", v.session ? Btn::Off : Btn::Primary, again);
        } else if (u.run == R::Over && !fail) {
            _cmdButton(kPad, by, tw, bh, "Fertig", Btn::Primary, stop);
        } else {
            _cmdButton(kPad, by, fail ? half : tw, bh, u.run == R::Over ? "Fertig" : "Anhalten",
                       Btn::Secondary, stop);
            if (fail)
                _cmdButton(x2, by, half, bh, "Noch einmal",
                           v.session          ? Btn::Off
                           : u.run == R::Over ? Btn::Primary
                                              : Btn::Secondary,
                           again);
        }
        int16_t bottom = (int16_t)(by - 8);
        y -= 8;
        if (side) _colRight(), y = kBodyY + 52, bottom = (int16_t)(_tabY - 6);
        _drawUpdList(v, u, y, bottom);
        _colsEnd();
    }

    // What happens now first, then what failed, then who waits.
    void _drawUpdList(const HubView& v, const HubUpdView& u, int16_t y, int16_t bottom) {
        static const uint8_t kRank[] = {4, 0, 0, 1, 0, 2, 5, 3};  // by UpdStep
        uint8_t at[HubUpdateQueue::kMax], n = 0;
        for (uint8_t r = 0; r <= 5; r++)
            for (uint8_t i = 0; i < u.count; i++)
                if (kRank[(uint8_t)u.item[i].step] == r) at[n++] = i;
        // In Querformat the state under the name.
        const bool two = W < HubBoard::kWidth;
        const int16_t step = two ? 38 : 27;
        uint8_t per = (uint8_t)((bottom - y) / step);
        const bool more = n > per;
        if (more) per = (uint8_t)((bottom - 46 - y) / step);
        const uint8_t pages = more ? (uint8_t)((n + per - 1) / per) : 1;
        if (_updPage >= pages) _updPage = 0;
        for (uint8_t k = 0; k < per; k++) {
            const uint16_t j = (uint16_t)(_updPage * per + k);
            if (j >= n) break;
            const UpdItem& e = u.item[at[j]];
            char who[24], st[48];
            const HubDev* d = v.byMac(e.mac);
            for (uint8_t i = 0; !d && i < v.hubCount; i++)
                if (memcmp(v.hubs[i].mac, e.mac, 6) == 0) d = &v.hubs[i];
            if (e.self)
                snprintf(who, sizeof(who), "%s", v.selfName[0] ? v.selfName : "Hub");
            else if (d)
                _shortName(*d, who, sizeof(who));
            else
                snprintf(who, sizeof(who), "Gerät %02X%02X", e.mac[4], e.mac[5]);
            updItemText(e, st, sizeof(st));
            const uint16_t ink = e.step == UpdStep::Failed ? _c.accent
                                 : e.step == UpdStep::Wait ? _c.muted
                                                           : _c.text2;
            const int16_t ry = (int16_t)(y + k * step), tw = (int16_t)(W - 2 * kPad);
            if (two) {
                _fitText(kFontSmall, st, tw);
                _textL(kFontBodyBold, kPad, ry + 17, who, _c.text);
                _textL(kFontSmall, kPad, ry + 32, st, ink);
            } else {
                _textR(kFontSmall, W - kPad, ry + 18, st, ink);
                _fitText(kFontBodyBold, who, (int16_t)(tw - _w(kFontSmall, st) - 10));
                _textL(kFontBodyBold, kPad, ry + 18, who, _c.text);
            }
            if (k + 1 < per && j + 1 < n) _hline(kPad, (int16_t)(ry + step - 2), tw, _c.line);
        }
        if (more) _pager((int16_t)(bottom - 42), 40, _updPage, pages, Act::UpdPage);
    }

    // Four bars, the first n lit.
    void _wlanBars(int16_t x, int16_t base, uint8_t n, uint16_t on) {
        for (uint8_t i = 0; i < 4; i++) {
            const int16_t h = (int16_t)(5 + 4 * i);
            _fill((int16_t)(x + i * 6), (int16_t)(base - h), 4, h, i < n ? on : _c.line2);
        }
    }
    void _wlanLock(int16_t x, int16_t base, uint16_t c) {
        _ring((int16_t)(x + 6), (int16_t)(base - 9), 5, 3, c);
        _frame->fillRoundRect(x, (int16_t)(base - 9), 12, 9, 2, c);
    }

    void _drawWlan(const HubView& v) {
        _title("WLAN", true);
        if (!v.wlan) return;
        const HubWlanView& w = *v.wlan;
        using T = HubWlanView::Trial;
        // In Querformat the network left, the devices right.
        const bool side = W > HubBoard::kWidth;
        if (side) _colsBegin(kBodyY + 46);
        int16_t y = _wrap(kFontSmall, kPad, kBodyY + 62, W - 2 * kPad, 17,
                          "Darüber laden Hub und Buzzer ihre Updates. Gespielt wird im Funknetz, "
                          "ohne WLAN.",
                          _c.muted);
        y -= 6;
        WlanWords s;
        wlanWords(w, s);
        const int16_t tw = (int16_t)(W - 2 * kPad - 24);
        const int16_t ph = (int16_t)(s.text[0] ? 40 + 17 * _wrapN(kFontSmall, tw, s.text) : 38);
        _panel(kPad, y, W - 2 * kPad, ph);
        const AaFont& f = _w(kFontBodyBold, s.head) <= tw ? kFontBodyBold
                          : _w(kFontLabel, s.head) <= tw  ? kFontLabel
                                                          : kFontSmall;
        _fitText(f, s.head, tw);
        _textL(f, kPad + 12, y + 24, s.head, s.warn ? _c.accent : _c.text);
        _wrap(kFontSmall, kPad + 12, y + 45, tw, 17, s.text, _c.text2);
        y = (int16_t)(y + ph + 8);
        // What leads on: a network, the right password, else the devices.
        const int16_t half = (W - 2 * kPad - 8) / 2, bh = 44, x2 = kPad + half + 8;
        const bool again = !w.trialName[0] && w.stored && w.link != HubWlanView::Link::On &&
                           w.last == (uint8_t)fleet::WifiState::Refused;
        const bool miss = w.trial == T::NotFound || w.trial == T::NoAnswer;
        const bool blind = w.link == HubWlanView::Link::On && w.trial != T::Running &&
                           (w.net == HubWlanView::Net::Portal || w.net == HubWlanView::Net::None);
        const bool search = !w.stored || miss || blind || w.trial == T::Stopped;
        if (v.session) {
            _button(kPad, y, W - 2 * kPad, bh, "Erst nach der Sitzung", Btn::Off, Act::Cmd);
        } else if (w.trial == T::Running) {
            _button(kPad, y, W - 2 * kPad, bh, "Netz suchen", Btn::Off, Act::Cmd);
        } else if (w.trial == T::Refused || again) {
            _button(kPad, y, half, bh, "Passwort neu", Btn::Primary, Act::WlanPass);
            _button(x2, y, half, bh, "Netz suchen", Btn::Secondary, Act::WlanScan);
        } else {
            const bool one = !w.stored && !miss;
            _button(kPad, y, one ? W - 2 * kPad : half, bh, "Netz suchen",
                    search ? Btn::Primary : Btn::Secondary, Act::WlanScan);
            if (miss && w.indexOf(w.trialName) < 0)
                // For a kit that goes to the place of that network.
                _cmdButton(x2, y, half, bh, "Trotzdem merken", Btn::Secondary,
                           _wlanCmd(WlanAct::Keep));
            else if (w.stored)
                _button(x2, y, half, bh, "Gemerkte Netze", Btn::Secondary, Act::Sheet,
                        (uint8_t)Sheet::WlanNets);
        }
        y = (int16_t)(y + bh + 24);
        if (side) _colRight(), y = kBodyY + 62;
        _drawWlanDevices(v, w, y, !search && w.trial != T::Refused && !again);
        _colsEnd();
    }

    // The lower half of the sheet WLAN: who has the hub's list, and the key
    // that gives it to all. lead: that key is the next step.
    void _drawWlanDevices(const HubView& v, const HubWlanView& w, int16_t y, bool lead) {
        char buf[160], who[112];
        const int16_t tw = W - 2 * kPad, bh = 48, by = (int16_t)(_tabY - bh - 10);
        const WlanCount c = wlanCount(v, w);
        const bool giving = w.giving && c.has < c.all;  // done when the last one has it
        _label(kPad, y, "FÜR ALLE GERÄTE");
        y += 24;
        const char* note = nullptr;
        const char* wait = v.session      ? "Erst nach der Sitzung"
                           : !v.joinKeyed ? "Zuerst das Funknetz einrichten"
                           : !w.stored    ? "Zuerst ein WLAN für den Hub"
                                          : nullptr;
        if (wait) {
            _textL(_w(kFontBody, wait) <= tw ? kFontBody : kFontSmall, kPad, y, wait, _c.muted);
        } else if (giving) {
            snprintf(buf, sizeof(buf), "Wird verteilt … %u von %u", c.has, c.all);
            _textL(kFontBodyBold, kPad, y, buf, _c.text);
        } else if (!w.shared) {
            _textL(kFontBodyBold, kPad, y, "Noch nicht verteilt", _c.accent);
            note =
                "Alle Buzzer und Hubs merken sich dann die Netze dieses Hubs statt ihrer "
                "eigenen.";
        } else if (!c.all) {
            _textL(kFontBody, kPad, y, "Kein Gerät in der Nähe", _c.muted);
        } else if (c.has == c.all) {
            snprintf(buf, sizeof(buf), c.all == 1 ? "Das Gerät hat es" : "Alle %u haben es", c.all);
            _textL(kFontBodyBold, kPad, y, buf, _c.text);
        } else {
            snprintf(buf, sizeof(buf), c.has == 1 ? "%u von %u hat es" : "%u von %u haben es",
                     c.has, c.all);
            _textL(kFontBodyBold, kPad, y, buf, _c.accent);
        }
        y += 22;
        if (note) y = _wrap(kFontSmall, kPad, y, tw, 17, note, _c.muted);
        // Two lines each; the last ones only where they still fit.
        auto line = [&](const char* fmt, auto pick, uint16_t ink) {
            _wlanNames(v, pick, 5, who, sizeof(who));
            if (!who[0]) return;
            snprintf(buf, sizeof(buf), fmt, who);
            if (y + 17 * (_wrapN(kFontSmall, tw, buf) - 1) > by - 10) return;
            y = (int16_t)(_wrap(kFontSmall, kPad, y, tw, 17, buf, ink) + 4);
        };
        if (!v.session && w.shared && v.joinKeyed) {
            line(
                "Es fehlen: %s",
                [&w](const HubDev& d) {
                    const DevWlan k = devWlan(d, w);
                    return d.wlanHeard && (k == DevWlan::Other || k == DevWlan::None);
                },
                _c.text2);
            line(
                "Können es erst nach dem nächsten Update: %s",
                [&w](const HubDev& d) {
                    const DevWlan k = devWlan(d, w);
                    return d.wlanHeard && (k == DevWlan::Old || k == DevWlan::OldNone);
                },
                _c.text2);
            line(
                "Kamen zuletzt nicht ins WLAN: %s",
                [&w](const HubDev& d) {
                    return d.wlanHeard && devWlan(d, w) == DevWlan::Has && wlanFailed(d);
                },
                _c.accent);
            if (c.has < c.all && !giving)
                line(
                    "Wer aus ist, bekommt es beim nächsten Einschalten.%s",
                    [](const HubDev& d) { return false; }, _c.muted);
        }
        const bool can = !v.session && v.joinKeyed && w.stored && !giving &&
                         w.trial != HubWlanView::Trial::Running;
        const bool open = !w.shared || c.has + c.old < c.all;
        if (Hit* t = _button(kPad, by, tw, bh, giving ? "Wird verteilt …" : "An alle Geräte geben",
                             !can           ? Btn::Off
                             : lead && open ? Btn::Primary
                                            : Btn::Secondary,
                             Act::Cmd))
            t->cmd = _wlanCmd(WlanAct::Give);
    }

    // The networks in reach, the strongest first.
    void _drawWlanList(const HubView& v) {
        _title("WLAN wählen", true);
        if (!v.wlan) return;
        const HubWlanView& w = *v.wlan;
        const bool side = W > HubBoard::kWidth, run = w.scan == HubWlanView::Scan::Running;
        const int16_t top = kBodyY + 52, bh = 44, by = (int16_t)(_tabY - bh - 8);
        const int16_t half = (W - 2 * kPad - 8) / 2, step = side ? 43 : 46;
        const uint8_t cols = side ? 2 : 1;
        const int16_t cw = side ? half : (int16_t)(W - 2 * kPad);
        // The pager takes its place only when one page is not enough.
        uint8_t rows = (uint8_t)((by - 8 - top) / step);
        const bool more = w.seenCount > rows * cols;
        if (more) rows = (uint8_t)((by - 52 - top + step - kRowH) / step);
        const uint8_t per = (uint8_t)(rows * cols);
        const uint8_t pages = more ? (uint8_t)((w.seenCount + per - 1) / per) : 1;
        if (_wlanPage >= pages) _wlanPage = 0;
        if (run) {
            _textL(kFontBody, kPad, top + 24, "Suche läuft …", _c.text2);
        } else if (w.scan == HubWlanView::Scan::Failed) {
            _wrap(kFontBody, kPad, top + 24, W - 2 * kPad, 22,
                  "Die Suche ging nicht. Versuch es noch einmal.", _c.accent);
        } else if (!w.seenCount) {
            _wrap(kFontBody, kPad, top + 24, W - 2 * kPad, 22,
                  "Kein WLAN gefunden. Es muss auf 2,4 GHz senden, 5 GHz allein reicht nicht.",
                  _c.text2);
        }
        for (uint8_t k = 0; k < per && !run; k++) {
            const uint8_t at = (uint8_t)(_wlanPage * per + k);
            if (at >= w.seenCount) break;
            const WlanSeen& s = w.seen[at];
            const int16_t x = (int16_t)(kPad + (k / rows) * (cw + 8)),
                          y = (int16_t)(top + (k % rows) * step);
            const bool can = s.usable(), known = w.indexOf(s.ssid) >= 0;
            _panel(x, y, cw, kRowH, can && _pressed(x, y, cw, kRowH));
            const int16_t bx = (int16_t)(x + cw - 34);
            _wlanBars(bx, y + 28, s.bars(), can ? _c.text : _c.grey);
            int16_t right = (int16_t)(bx - 10);
            const char* tag = known                             ? "gemerkt"
                              : s.lock == WlanSeen::Lock::Old   ? "zu alt"
                              : s.lock == WlanSeen::Lock::Login ? "Firmennetz"
                              : s.lock == WlanSeen::Lock::Open  ? "offen"
                                                                : nullptr;
            if (tag) {
                _textR(kFontSmall, right, y + 25, tag, _c.muted);
                right = (int16_t)(right - _w(kFontSmall, tag) - 8);
            } else {
                _wlanLock((int16_t)(right - 12), y + 27, _c.muted);
                right = (int16_t)(right - 20);
            }
            char name[40];
            strlcpy(name, s.ssid, sizeof(name) - 4);
            const int16_t nw = (int16_t)(right - x - 12);
            const AaFont& f = _w(kFontBodyBold, name) <= nw ? kFontBodyBold : kFontSmall;
            _fitText(f, name, nw);
            _textL(f, x + 12, y + 26, name, can ? _c.text : _c.grey);
            if (can) _hit(x, y - 3, cw, step, Act::WlanPick, at);
        }
        if (pages > 1 && !run) _pager((int16_t)(by - 48), 40, _wlanPage, pages, Act::WlanPage);
        _button(kPad, by, half, bh, "Nochmal suchen", run ? Btn::Off : Btn::Secondary,
                Act::WlanScan);
        _button(kPad + half + 8, by, half, bh, "Anderes Netz", run ? Btn::Off : Btn::Secondary,
                Act::WlanOther);
    }

    // The networks this hub stores: a tap connects, Vergessen deletes.
    void _drawWlanNets(const HubView& v) {
        _title("Gemerkte Netze", true);
        if (!v.wlan) return;
        const HubWlanView& w = *v.wlan;
        const bool side = W > HubBoard::kWidth;
        const int16_t top = kBodyY + 52, step = side ? 43 : 46, bw = 92, x = kPad,
                      nw = (int16_t)(W - 2 * kPad - bw - 6);
        for (uint8_t i = 0; i < w.stored; i++) {
            const int16_t y = (int16_t)(top + i * step);
            const bool on = w.link == HubWlanView::Link::On && strcmp(w.now, w.names[i]) == 0;
            _panel(x, y, nw, kRowH, !on && !v.session && _pressed(x, y, nw, kRowH));
            char name[40];
            strlcpy(name, w.names[i], sizeof(name) - 4);
            const int16_t tw = (int16_t)(nw - 24 - (on ? 22 : 0));
            const AaFont& f = _w(kFontBodyBold, name) <= tw ? kFontBodyBold : kFontSmall;
            _fitText(f, name, tw);
            _textL(f, x + 12, y + 26, name, _c.text);
            if (on) _check((int16_t)(x + nw - 18), (int16_t)(y + kRowH / 2), 14, _c.text);
            if (v.session) continue;
            if (!on) _hit(x, y - 3, nw, step, Act::WlanUse, i);
            _confirmButton((int16_t)(x + nw + 6), y, bw, kRowH, "Vergessen", Btn::Secondary,
                           _wlanCmd(WlanAct::Forget, i));
        }
        // In Querformat beside the title, so five rows have their place.
        const char* note = !w.stored ? "Der Hub hat sich noch kein WLAN gemerkt."
                           : side
                               ? "Antippen verbindet den Hub mit dem Netz. Platz ist für 5 Netze."
                               : "Antippen verbindet den Hub mit dem Netz. Ist es nicht da, "
                                 "nimmt er das nächste. Platz ist für 5 Netze.";
        if (side)
            _wrap(kFontSmall, kPad + 188, kBodyY + 21, W - 2 * kPad - 188 - 52, 17, note, _c.muted);
        else
            _wrap(kFontSmall, kPad, (int16_t)(top + HubWlanView::kNets * step + 14), W - 2 * kPad,
                  17, note, _c.muted);
    }

    // The Akku sheet (owner, 2026-12-08, Akku concept): how long the event
    // still runs and who falls short, the weakest devices blinking to bring
    // them for charging, the charge target of all devices.
    static constexpr uint16_t kNeedMin[6] = {60, 120, 240, 480, 1440, 0};
    static constexpr uint8_t kWeakMax = 10;
    static constexpr uint16_t kWeakS = 60;

    void _drawPower(const HubView& v) {
        char buf[96], t[16];
        _title("Akku", true);
        // In Querformat two columns: the event's length left, Nachladen and
        // the Ladeziel right.
        const bool side = W > HubBoard::kWidth;
        if (side) _colsBegin(kBodyY + 40);
        const HubDev* d = v.weakest >= 0 && v.weakest < v.devCount ? &v.dev[v.weakest] : nullptr;
        int16_t y = kBodyY + 60;
        if (d && v.weakestMin) {
            char who[20];
            _shortName(*d, who, sizeof(who));
            _runtime(v.weakestMin, t, sizeof(t));
            snprintf(buf, sizeof(buf), "%s hält noch %s", who, t);
            _textL(kFontBodyBold, kPad, y, buf, _c.text);
        } else {
            _textL(kFontBodyBold, kPad, y, "Noch keine Werte", _c.muted);
        }

        // How long the event still runs (HubCmd Need).
        _label(kPad, y + 24, "WIE LANGE LÄUFT ES NOCH?");
        static const char* const kNames[6] = {"1 h", "2 h", "4 h", "8 h", "1 Tag", "Offen"};
        HubCmd cmds[6];
        int8_t at = -1;
        for (uint8_t i = 0; i < 6; i++) {
            cmds[i] = _cmd(HubCmd::Kind::Need, 0, kNeedMin[i]);
            if (v.needMin == kNeedMin[i]) at = (int8_t)i;
        }
        int16_t sw = W - 2 * kPad;
        _segments(kPad, y + 32, sw, 34, kNames, 3, at < 3 ? at : -1, cmds);
        _segments(kPad, y + 72, sw, 34, kNames + 3, 3, at >= 3 ? at - 3 : -1, cmds + 3);
        y += 126;
        if (!v.needMin) {
            _wrap(kFontSmall, kPad, y, sw, 17, "Dann zeigt der Hub, wer nicht reicht.", _c.muted);
        } else if (!v.shortCount) {
            _textL(kFontBodyBold, kPad, y, "Reicht für alle", _c.text);
        } else {
            size_t l =
                snprintf(buf, sizeof(buf),
                         v.shortCount == 1 ? "1 reicht nicht:" : "%u reichen nicht:", v.shortCount);
            for (uint8_t i = 0; i < v.devCount && l + 4 < sizeof(buf); i++) {
                if (!(v.dev[i].warn & HubDev::kWarnNeed)) continue;
                char who[20];
                _shortName(v.dev[i], who, sizeof(who));
                l += snprintf(buf + l, sizeof(buf) - l, " %s,", who);
            }
            if (buf[l - 1] == ',') buf[--l] = 0;
            _fitText(kFontSmall, buf, sw);
            _textL(kFontSmall, kPad, y, buf, _c.accent);
        }

        // The weakest devices blink to bring them for charging (ShowWeakest).
        y += 24;
        if (side) {
            _colRight();
            sw = W - 2 * kPad;
            y = kBodyY + 54;
        }
        _label(kPad, y, "NACHLADEN");
        int16_t cy = y + 8;
        bool blinking = _weakUntil && (int32_t)(_weakUntil - _now) > 0;
        // Fewer and more, as signs drawn on the buttons.
        for (uint8_t k = 0; k < 2; k++) {
            int16_t kx = kPad + k * 88;
            bool can = !blinking && (k ? _weakN < kWeakMax : _weakN > 1);
            _button(kx, cy, 40, 34, "", can ? Btn::Secondary : Btn::Off, Act::WeakCount,
                    (uint8_t)(k ? _weakN + 1 : _weakN - 1));
            uint16_t ink = can ? _c.text : _c.grey;
            _stroke(kx + 13, cy + 17, kx + 27, cy + 17, 2.6f, ink);
            if (k) _stroke(kx + 20, cy + 10, kx + 20, cy + 24, 2.6f, ink);
        }
        snprintf(buf, sizeof(buf), "%u", _weakN);
        _textC(kFontHead, kPad + 64, cy + 26, buf, _c.text);
        // In a column Leuchten lassen goes under the count.
        const int16_t bx = side ? kPad : kPad + 136, bw = (int16_t)(W - kPad - bx),
                      lby = side ? (int16_t)(cy + 42) : cy, bh = side ? 36 : 34;
        if (blinking) {
            snprintf(buf, sizeof(buf), "Leuchten (%lu s)",
                     (unsigned long)((_weakUntil - _now + 999) / 1000));
            _button(bx, lby, bw, bh, buf, Btn::Off, Act::Cmd);
        } else {
            _cmdButton(bx, lby, bw, bh, "Leuchten lassen", Btn::Primary,
                       _cmd(HubCmd::Kind::ShowWeakest, _weakN, kWeakS));
        }
        if (side) cy = (int16_t)(cy + 42);
        uint8_t pick[kWeakMax];
        uint8_t n = weakestDevs(v, _weakN, pick);
        if (n) {
            size_t l = 0;
            for (uint8_t j = 0; j < n && l + 4 < sizeof(buf); j++) {
                char who[20];
                _shortName(v.dev[pick[j]], who, sizeof(who));
                l += snprintf(buf + l, sizeof(buf) - l, j ? ", %s" : "%s", who);
            }
            _fitText(kFontSmall, buf, sw);
            _textL(kFontSmall, kPad, cy + 52, buf, blinking ? _c.text2 : _c.muted);
        } else {
            _textL(kFontSmall, kPad, cy + 52, "Kein Gerät auf Akku", _c.muted);
        }

        // Charge target of every device outside a session (ChargeAll).
        y = (int16_t)(cy + (side ? 76 : 74));
        _label(kPad, y, "LADEZIEL FÜR ALLE");
        uint16_t full = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& h = v.dev[i];
            if (h.state != HubDev::State::Gone && h.battery != game::kNoBattery &&
                h.chargeTarget == 1)
                full++;
        }
        if (v.storeTarget || full) {
            snprintf(buf, sizeof(buf), "%u auf 80 %%, %u voll", v.storeTarget, full);
            _textR(kFontSmall, W - kPad, y, buf, _c.muted);
        }
        const int16_t half = (sw - 8) / 2;
        bool needFull = v.needMin && v.fleetStoreMin && v.needMin > v.fleetStoreMin;
        char a[24], b[24];
        if (v.fleetStoreMin) {
            _runtime(v.fleetStoreMin, t, sizeof(t));
            snprintf(a, sizeof(a), "80 %%, %s", t);
        } else {
            snprintf(a, sizeof(a), "Alle auf 80 %%");
        }
        if (v.fleetEventMin) {
            _runtime(v.fleetEventMin, t, sizeof(t));
            snprintf(b, sizeof(b), "Voll, %s", t);
        } else {
            snprintf(b, sizeof(b), "Alle voll");
        }
        // In a column one under the other.
        const int16_t cw = side ? sw : half, cx = side ? kPad : (int16_t)(kPad + half + 8),
                      cy2 = side ? (int16_t)(y + 50) : (int16_t)(y + 8), ch = side ? 36 : 40;
        _cmdButton(kPad, y + 8, cw, ch, a, Btn::Secondary, _cmd(HubCmd::Kind::ChargeAll, 0));
        _cmdButton(cx, cy2, cw, ch, b, needFull ? Btn::Primary : Btn::Secondary,
                   _cmd(HubCmd::Kind::ChargeAll, 1));
        _colsEnd();
    }

    // The program at the other end of the cable, as its link hello names it.
    static const char* _clientName(const char* c) {
        if (!c || !c[0]) return "Programm ohne Namen";
        if (strcmp(c, "game-console") == 0) return "Konsole";
        if (strcmp(c, "buzzer-bridge") == 0) return "Brücke";
        return c;
    }

    // ── Output ───────────────────────────────────────────────────────────────
    // One frame of bench() into s (nullptr: drawn, not counted).
    void _benchFrame(const HubView& v, BenchStat* s) {
        _now = millis();
        uint32_t t0 = micros();
        _draw(v);
        uint32_t t1 = micros();
        _flush();
        uint32_t t2 = micros();
        _flushWait();
        uint32_t t3 = micros();
        if (!s) return;
        s->n++;
        s->drawSum += t1 - t0;
        s->sendSum += t2 - t1;
        s->screenSum += t3 - t0;
        s->rowsSum += _sentRows;
        if (t1 - t0 > s->drawMax) s->drawMax = t1 - t0;
        if (t2 - t1 > s->sendMax) s->sendMax = t2 - t1;
        if (t3 - t0 > s->screenMax) s->screenMax = t3 - t0;
    }

    static void _benchLog(const char* name, const BenchStat& s) {
        if (!s.n) return;
        Logger::i(
            "[disp] bench %s: %u frames, draw avg %lu max %lu us, send avg %lu max %lu us, "
            "screen avg %lu max %lu us, %lu rows per frame",
            name, s.n, (unsigned long)(s.drawSum / s.n), (unsigned long)s.drawMax,
            (unsigned long)(s.sendSum / s.n), (unsigned long)s.sendMax,
            (unsigned long)(s.screenSum / s.n), (unsigned long)s.screenMax,
            (unsigned long)(s.rowsSum / s.n));
    }

    // Until the last frame's pixels are out; _flush() sends them before it
    // returns.
    void _flushWait() {}

    // Each band of rows whose hash changed goes out on its own; bands closer
    // than kBandGap rows go out as one. The whole frame after a transfer
    // that failed.
    void _flush() {
        const bool resend = _board.takeDamage();
        if (resend) _statResent = (uint16_t)(_statResent + 1);
        const bool all = _pushAll || resend;
        int32_t first = -1, last = -1;
        _sentRows = 0;
        for (uint16_t y = 0; y <= H; y++) {
            bool diff = false;
            if (y < H) {
                uint64_t h = _hashRow(y);
                diff = all || h != _rowHash[y];
                _rowHash[y] = h;
            }
            if (diff) {
                if (first < 0) first = y;
                last = y;
                continue;
            }
            if (first < 0 || (y < H && y - last <= kBandGap)) continue;
            _board.queueRows(_px, (uint16_t)first, (uint16_t)last);
            _sentRows = (uint16_t)(_sentRows + (last - first + 1));
            first = last = -1;
        }
        _board.finish();
        _pushAll = false;
    }

    // Row y of the frame as a hash (_flush): FNV-1a over its 32-bit words,
    // 64 bit. A single changed word always changes it.
    uint64_t _hashRow(uint16_t y) const {
        typedef uint32_t __attribute__((__may_alias__)) Word;
        const Word* p = (const Word*)(_px + (size_t)y * W);
        uint64_t h = 0xcbf29ce484222325ull;
        for (uint16_t i = 0; i < W / 2; i++) h = (h ^ p[i]) * 0x100000001b3ull;
        return h;
    }

    // Every kRefreshMs the next kRefreshRows rows of the frame on the screen go
    // out again as they are, top to bottom and over again: the panel gets
    // every row once a second, rows that never change too (owner,
    // 2026-12-10). The rows are not drawn or hashed for it. Under
    // _frameLock, with the frame the screen shows.
    void _refreshRows(uint32_t now) {
        if (now - _refreshAt < kRefreshMs) return;
        _refreshAt = now;
        const uint32_t t0 = micros();
        const uint16_t end =
            (uint16_t)(_refreshY + kRefreshRows < H ? _refreshY + kRefreshRows : H);
        _board.queueRows(_px, _refreshY, (uint16_t)(end - 1));
        _board.finish();
        const uint32_t us = micros() - t0;
        _refreshY = (uint16_t)(end % H);
        _statRefreshes = (uint16_t)(_statRefreshes + 1);
        _statRefreshSum = _statRefreshSum + us;
        if (us > _statRefreshMax) _statRefreshMax = us;
    }

    // The tap's answer before its frame: a frame in the text colour around
    // the hit it acted on, drawn over the frame on the screen; only its rows
    // go out. The next frame draws the result.
    void _ackTap() {
        _ackPending = false;
        if (_pushAll) return;
        int16_t x0 = _ackX < 0 ? 0 : _ackX, y0 = _ackY < 0 ? 0 : _ackY;
        int16_t x1 = _ackX + _ackW > W ? W : _ackX + _ackW;
        int16_t y1 = _ackY + _ackH > H ? H : _ackY + _ackH;
        if (x1 - x0 < 4 * kLine || y1 - y0 < 4 * kLine) return;
        _frameRect(x0, y0, x1 - x0, y1 - y0, _c.text);
        _board.queueRows(_px, (uint16_t)y0, (uint16_t)(y1 - 1));
        _board.finish();
        for (int16_t y = y0; y < y1; y++) _rowHash[y] = _hashRow((uint16_t)y);
        uint32_t lag = millis() - _ackTapAt;
        if (lag > _statAckMax) _statAckMax = (uint16_t)(lag > 0xFFFF ? 0xFFFF : lag);
    }
};

}  // namespace display

#include "HubAsideSheet.h"
#include "HubCardsSheet.h"
#include "HubEndSheet.h"
#include "HubKitSheets.h"
#include "HubMeetSheet.h"
#include "HubMoveSheet.h"
#include "HubPauseSheet.h"
#include "HubStartSheet.h"

#pragma GCC pop_options
