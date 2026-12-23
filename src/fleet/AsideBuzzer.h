#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../game/GameTypes.h"
#include "FleetFrames.h"

// A buzzer without a session (docs/room-games.md): Feedback, Finde deine
// Gruppe and Farben-Crash. What it shows, which presses and shocks it counts
// and which FleetAside frames it sends. Plain C++: FleetManager feeds frames,
// keys and shocks and carries the frames, the light and the storage.
namespace fleet {

// ── Feedback ─────────────────────────────────────────────────────────────────
static constexpr uint32_t kAsidePickMs = 4000;    // the setup's light without a new Pick
static constexpr uint32_t kAsideLockMs = 1500;    // after a press that counted
static constexpr uint32_t kAsideThanksMs = 1400;  // its light, ends just before the lock
static constexpr uint32_t kAsideNearMs = 60000;   // nobody pressed: the glow goes down
static constexpr uint32_t kAsideReportMs = 2000;  // presses that go out in one report
static constexpr uint32_t kAsideAgainMs = 20000;  // the last report once more, if one got lost
static constexpr uint8_t kAsideSavePresses = 5;   // presses until the counts go to flash,
static constexpr uint32_t kAsideSaveMs = 60000;   // or this long after the first one
static constexpr uint32_t kAsideLeaveMs = 5000;   // Großer Knopf + Mitte: back to normal
static constexpr uint32_t kAsideEndGapMs = 150;   // the last report goes out three times
static constexpr uint8_t kAsideEndSends = 3;
// ── Games ────────────────────────────────────────────────────────────────────
static constexpr uint32_t kAsideSaidMs = 700;               // answered this call already
static constexpr uint32_t kAsideCallShowMs = 6000;          // called, no deal came
static constexpr uint32_t kAsideGroupsMs = 10UL * 60000UL;  // without a frame of the hub
static constexpr uint32_t kAsideCrashLostMs = 30000;        // the same in Farben-Crash
static constexpr uint32_t kAsideOverMs = 5000;
static constexpr uint32_t kAsideHitMs = 1500;    // the celebration, then the new colour
static constexpr uint32_t kAsideLastMs = 10000;  // the last seconds pulse
// ── A bump on the buzzer (PROVISIONAL: to be measured on real buzzers) ───────
static constexpr uint32_t kBumpLockMs = 1000;  // shocks after one that was sent
static constexpr uint32_t kBumpPeerMs = 400;   // around the own shock: the other's frame counts
// The three sends of one shock, each up to kBumpJitterMs later: the first
// tells the others, the next ones carry whom this buzzer heard.
static constexpr uint16_t kBumpSendMs[3] = {0, 60, 140};
static constexpr uint8_t kBumpJitterMs = 20;

// The Feedback-Buzzer's state in flash and in RTC memory; id 0 = none.
struct AsideStore {
    static constexpr uint32_t kMagic = 0x41534431;  // "ASD1"
    uint32_t magic = 0;
    uint16_t id = 0;
    uint8_t value = 0;
    uint8_t spare = 0;
    uint32_t start = 0;
    uint16_t counts[kAsideFbColors] = {};
    uint16_t check = 0;

    uint16_t sum() const {
        uint32_t s = 0x5A5A + id * 3u + value * 7u + start + (start >> 16);
        for (uint8_t i = 0; i < kAsideFbColors; i++) s = s * 31u + counts[i];
        return (uint16_t)(s ^ (s >> 16));
    }
    void seal() {
        magic = kMagic;
        check = sum();
    }
    bool valid() const { return magic == kMagic && id && value <= 3 && check == sum(); }
    uint32_t total() const { return (uint32_t)counts[0] + counts[1] + counts[2]; }
};

// What the light shows (AsideRender.h).
struct AsideLook {
    enum class What : uint8_t {
        None,
        Pick,    // value: AsideFb of the colour a press takes
        Glow,    // Feedback: value: AsideFb
        Thanks,  // value: the colour counted
        Call,
        Group,  // value: from 1
        Crash,  // value: index in game::kMarkColors
        Hit,
        Over,
    };
    What what = What::None;
    uint8_t value = 0;
    uint32_t ms = 0;    // since it began
    bool calm = false;  // Glow: nobody near for a while
    bool last = false;  // Crash: the last seconds
};

class AsideBuzzer {
   public:
    using RandomFn = uint32_t (*)(uint32_t lo, uint32_t hi);

    void begin(const uint8_t mac[6], RandomFn rnd) {
        memcpy(_mac, mac, 6);
        _rnd = rnd;
    }

    // After a start: the stored state, and the counts RTC memory kept past
    // the last write.
    void restore(const AsideStore& flash, const AsideStore& rtc, uint32_t now) {
        if (!flash.valid()) return;
        const bool newer = rtc.valid() && rtc.id == flash.id && rtc.total() > flash.total();
        _startFeedback(newer ? rtc.id : flash.id, flash.value, flash.start, now);
        memcpy(_counts, newer ? rtc.counts : flash.counts, sizeof(_counts));
        _saveNow = newer;
    }

    AsideMode mode() const { return _mode; }
    uint8_t value() const { return _value; }
    uint16_t id() const { return _id; }
    uint16_t count(AsideFb c) const { return _counts[(uint8_t)c]; }
    // Stands as a Feedback-Buzzer: no session, little radio.
    bool feedback() const { return _mode == AsideMode::Feedback; }
    // It shows something of its own.
    bool on(uint32_t now) const { return _mode != AsideMode::End || _picking(now); }
    // The accelerometer watches for shocks.
    bool wantsShocks() const { return _mode == AsideMode::Crash; }

    // ── Frames ───────────────────────────────────────────────────────────────
    // free: the device can take part (no session, no update, not parked, no
    // Presenter-Buzzer).
    void onHub(const FleetAsideMsg& m, bool free, uint32_t now) {
        const AsideEntry* mine = _find(m);
        switch ((AsideKind)m.kind) {
            case AsideKind::Ask:
                if (feedback()) _reportSoon(now + _rnd(20, 300));
                return;
            case AsideKind::Pick:
                if (!free || _mode != AsideMode::End || !m.id || m.id == _endId) return;
                if (!_picking(now) || _pickId != m.id) _pickFrom = now;
                // Another buzzer was first: this press was for its colour.
                if (_pickNext != m.mode) _pickSends = 0;
                _pickId = m.id;
                _pickNext = m.mode;
                _pickMine = mine ? mine->value : kNone;
                _pickAt = now;
                if (mine) _pickSends = 0;
                return;
            case AsideKind::Set:
                break;
            default:
                return;
        }
        switch ((AsideMode)m.mode) {
            case AsideMode::End:
                if (m.count ? mine == nullptr : m.id != _id && m.id != _pickId && m.id != _endId)
                    return;
                _pickId = 0;
                // Asked again: the last counts once more.
                if (_mode == AsideMode::End) {
                    if (_endId && m.id == _endId) _endSends = 1, _endAt = now + _rnd(20, 200);
                    return;
                }
                _end(now);
                return;
            case AsideMode::Feedback:
                if (m.id == _pickId) _pickId = 0;
                if (!mine || !m.id || m.id == _endId || mine->value > (uint8_t)AsideFb::Keys)
                    return;
                if (feedback() && m.id == _id) {
                    _reportSoon(now + _rnd(20, 300));
                    return;
                }
                if (!free || feedback()) return;
                _startFeedback(m.id, mine->value, m.start, now);
                _saveNow = true;
                _reportSoon(now + _rnd(20, 200));
                return;
            case AsideMode::Call:
                if (!free || feedback() || !m.id) return;
                if (_mode != AsideMode::Call || _id != m.id)
                    _from = now;
                else if (now - _saidAt < kAsideSaidMs)
                    return;
                _enter(AsideMode::Call, m.id, now);
                _reportSoon(now + _rnd(20, 300));
                return;
            case AsideMode::Groups:
            case AsideMode::Crash:
                _deal(m, mine, free, now);
                return;
            case AsideMode::Over:
                if (_mode != AsideMode::Crash || m.id != _id) return;
                _enter(AsideMode::Over, m.id, now);
                _from = now;
                return;
        }
    }

    // A frame of another buzzer; direct: heard from itself, not over a relay.
    void onBuzzer(const FleetAsideUpMsg& m, int8_t rssi, bool direct, uint32_t now) {
        if (_mode != AsideMode::Crash || m.kind != (uint8_t)AsideKind::Bump || !direct) return;
        if (m.id != _id || m.value != _value) return;
        const bool fresh = _peerAt && now - _peerAt < kBumpPeerMs;
        if (fresh && rssi <= _peerRssi && memcmp(_peer, m.mac, 6) != 0) return;
        memcpy(_peer, m.mac, 6);
        _peerRssi = rssi;
        _peerAt = now ? now : 1;
    }

    // ── Keys and shocks ──────────────────────────────────────────────────────
    // True: the press goes nowhere else.
    bool onKey(game::Key k, bool pressed, uint32_t now) {
        if (!on(now)) {
            _buzz = _enterKey = false;
            return false;
        }
        if (_mode == AsideMode::End) {
            // Set up: only the Großer Knopf takes the colour.
            if (k != game::Key::Buzz) return false;
            if (pressed && _pickMine == kNone && _pickNext != kNone) {
                _pickSends = 3;
                _pickSendAt = now;
            }
            return true;
        }
        if (k == game::Key::Buzz) _buzz = pressed;
        if (k == game::Key::Enter) _enterKey = pressed;
        if (_buzz && _enterKey) {
            if (!_heldAt) _heldAt = now ? now : 1;
        } else {
            _heldAt = 0;
        }
        if (pressed && feedback()) _press(k, now);
        return true;
    }

    // Toward leaving by hand; false: the keys are not both down.
    bool held(uint32_t now, uint32_t& ms) const {
        if (!_heldAt) return false;
        ms = now - _heldAt;
        return true;
    }

    // The accelerometer felt a shock.
    void shock(uint32_t now) {
        if (_mode != AsideMode::Crash || _hitShows(now) || _leftMs(now) == 0) return;
        if (_shockAt && now - _shockAt < kBumpLockMs) return;
        _shockAt = now ? now : 1;
        _seq++;
        _bumpSent = 0;
        _bumpAt = now + _rnd(0, kBumpJitterMs);
    }

    // ── Every loop pass ──────────────────────────────────────────────────────
    void tick(uint32_t now) {
        if (_pickId && !_picking(now)) _pickId = 0;
        if (_heldAt && now - _heldAt >= kAsideLeaveMs) {
            leave(now);
            return;
        }
        const uint32_t since = now - _heardAt;
        switch (_mode) {
            case AsideMode::Call:
                if (since >= kAsideCallShowMs) leave(now);
                return;
            case AsideMode::Groups:
                if (since >= kAsideGroupsMs) leave(now);
                return;
            case AsideMode::Crash:
                if (since >= kAsideCrashLostMs && _leftMs(now) == 0) leave(now);
                return;
            case AsideMode::Over:
                if (now - _from >= kAsideOverMs) leave(now);
                return;
            default:
                return;
        }
    }

    // Back to normal without the hub: by hand, or a session takes the
    // device. A Feedback-Buzzer's counts go.
    void leave(uint32_t) {
        if (feedback()) _saveNow = true;
        _clear();
    }

    // The frame due now, true once per send.
    bool next(FleetAsideUpMsg& m, uint32_t now) {
        if (_mode == AsideMode::Crash && _shockAt && _bumpSent < 3 && _due(_bumpAt, now)) {
            _fill(m, AsideKind::Bump);
            m.seq = _seq;
            m.ageMs = (uint16_t)(now - _shockAt);
            const int32_t apart = _peerAt ? (int32_t)(_peerAt - _shockAt) : 0;
            if (_peerAt && apart < (int32_t)kBumpPeerMs && apart > -(int32_t)kBumpPeerMs) {
                memcpy(m.peer, _peer, 6);
                m.rssi = _peerRssi;
            }
            if (++_bumpSent < 3)
                _bumpAt = _shockAt + kBumpSendMs[_bumpSent] + _rnd(0, kBumpJitterMs);
            return true;
        }
        if (_pickSends && _picking(now) && _due(_pickSendAt, now)) {
            _pickSends--;
            _pickSendAt = now + _rnd(80, 140);
            _fill(m, AsideKind::Picked);
            m.id = _pickId;
            m.value = _pickNext;
            return true;
        }
        if (_endSends && _due(_endAt, now)) {
            _endSends--;
            _endAt = now + kAsideEndGapMs + _rnd(0, 60);
            _fill(m, AsideKind::Report);
            m.mode = (uint8_t)AsideMode::Feedback;
            m.id = _endId;
            m.value = _endValue;
            m.flags = kAsideEnded;
            m.start = _start;
            memcpy(m.counts, _endCounts, sizeof(_endCounts));
            return true;
        }
        if (_reportAt && _due(_reportAt, now)) {
            _reportAt = 0;
            if (_mode != AsideMode::Feedback && _mode != AsideMode::Call) return false;
            _saidAt = now;
            _fill(m, AsideKind::Report);
            m.start = _start;
            memcpy(m.counts, _counts, sizeof(_counts));
            if (_again) {
                _again = false;
                _reportSoon(now + kAsideAgainMs + _rnd(0, 3000));
            }
            return true;
        }
        return false;
    }

    // ── Storage ──────────────────────────────────────────────────────────────
    // The state goes to flash now (id 0: it is removed there); once per time.
    bool takeSave(AsideStore& s, uint32_t now) {
        const bool due = _saveNow || _unsaved >= kAsideSavePresses ||
                         (_unsaved && now - _unsavedAt >= kAsideSaveMs);
        if (!due) return false;
        store(s);
        _saveNow = false;
        _unsaved = 0;
        return true;
    }
    // Presses not in flash yet.
    bool unsaved() const { return _saveNow || _unsaved; }
    // The state as it is, for RTC memory after each press.
    void store(AsideStore& s) const {
        s = AsideStore{};
        if (!feedback()) return;
        s.id = _id;
        s.value = _value;
        s.start = _start;
        memcpy(s.counts, _counts, sizeof(_counts));
        s.seal();
    }

    // ── Light ────────────────────────────────────────────────────────────────
    AsideLook look(uint32_t now) const {
        using W = AsideLook::What;
        AsideLook l;
        switch (_mode) {
            case AsideMode::End:
                if (!_picking(now)) return l;
                if (_pickMine != kNone) return {W::Glow, _pickMine, now - _pickFrom, false, false};
                if (_pickNext == kNone) return l;
                return {W::Pick, _pickNext, now - _pickFrom, false, false};
            case AsideMode::Feedback:
                if (_pressAt && now - _pressAt < kAsideThanksMs)
                    return {W::Thanks, _pressed, now - _pressAt, false, false};
                return {W::Glow, _value, now - _from, now - _nearAt >= kAsideNearMs, false};
            case AsideMode::Call:
                return {W::Call, 0, now - _from, false, false};
            case AsideMode::Groups:
                return {W::Group, _value, now - _from, false, false};
            case AsideMode::Crash:
                if (_hitShows(now)) return {W::Hit, _value, now - _hitAt, false, false};
                return {W::Crash, _value, now - _from, false, _leftMs(now) < kAsideLastMs};
            case AsideMode::Over:
                return {W::Over, 0, now - _from, false, false};
        }
        return l;
    }

   private:
    static constexpr uint8_t kNone = 0xFF;

    uint8_t _mac[6] = {};
    RandomFn _rnd = nullptr;
    AsideMode _mode = AsideMode::End;
    uint16_t _id = 0;
    uint8_t _value = 0;
    uint8_t _rev = 0;
    uint32_t _from = 0;     // what it shows began
    uint32_t _heardAt = 0;  // the hub's last frame for this run
    // Set up
    uint16_t _pickId = 0;
    uint8_t _pickNext = kNone, _pickMine = kNone;
    uint8_t _pickSends = 0;
    uint32_t _pickAt = 0, _pickFrom = 0, _pickSendAt = 0;
    // Feedback
    uint32_t _start = 0;
    uint16_t _counts[kAsideFbColors] = {};
    uint8_t _pressed = 0;
    uint32_t _pressAt = 0;  // the last press that counted, 0 = none
    uint32_t _nearAt = 0;   // somebody was here
    uint32_t _reportAt = 0;
    uint32_t _saidAt = 0;  // the last report went out
    bool _again = false;
    bool _saveNow = false;
    uint8_t _unsaved = 0;
    uint32_t _unsavedAt = 0;
    // The last counts after the end
    uint16_t _endId = 0;
    uint8_t _endValue = 0;
    uint16_t _endCounts[kAsideFbColors] = {};
    uint8_t _endSends = 0;
    uint32_t _endAt = 0;
    // Leaving by hand
    bool _buzz = false, _enterKey = false;
    uint32_t _heldAt = 0;
    // Farben-Crash
    uint32_t _endsAt = 0;
    uint32_t _hitAt = 0;
    uint8_t _hitRev = 0;
    bool _hit = false;
    uint8_t _seq = 0;
    uint32_t _shockAt = 0, _bumpAt = 0;
    uint8_t _bumpSent = 3;
    uint8_t _peer[6] = {};
    int8_t _peerRssi = 0;
    uint32_t _peerAt = 0;

    static bool _due(uint32_t at, uint32_t now) { return (int32_t)(now - at) >= 0; }
    bool _picking(uint32_t now) const { return _pickId && now - _pickAt < kAsidePickMs; }
    bool _hitShows(uint32_t now) const { return _hit && now - _hitAt < kAsideHitMs; }
    uint32_t _leftMs(uint32_t now) const {
        return (int32_t)(_endsAt - now) > 0 ? _endsAt - now : 0;
    }

    const AsideEntry* _find(const FleetAsideMsg& m) const {
        for (uint8_t i = 0; i < m.count && i < kAsideEntries; i++)
            if (memcmp(m.e[i].mac, _mac, 6) == 0) return &m.e[i];
        return nullptr;
    }

    void _fill(FleetAsideUpMsg& m, AsideKind kind) const {
        memset(&m, 0, sizeof(m));
        m.type = kMsgFleetAside;
        m.proto = kProto;
        m.kind = (uint8_t)kind;
        m.mode = (uint8_t)_mode;
        memcpy(m.mac, _mac, 6);
        m.id = _id;
        m.value = _value;
    }

    void _reportSoon(uint32_t at) {
        if (!at) at = 1;
        if (!_reportAt || (int32_t)(at - _reportAt) < 0) _reportAt = at;
    }

    void _enter(AsideMode mode, uint16_t id, uint32_t now) {
        if (_mode != mode || _id != id) _rev = 0, _hit = false;
        _mode = mode;
        _id = id;
        _pickId = 0;
        _heardAt = now;
    }

    void _startFeedback(uint16_t id, uint8_t value, uint32_t start, uint32_t now) {
        _enter(AsideMode::Feedback, id, now);
        _value = value;
        _start = start;
        memset(_counts, 0, sizeof(_counts));
        _pressAt = 0;
        _from = _nearAt = now;
        _unsaved = 0;
        _again = false;
    }

    void _press(game::Key k, uint32_t now) {
        _nearAt = now;
        if (_pressAt && now - _pressAt < kAsideLockMs) return;
        uint8_t c = _value;
        if (c == (uint8_t)AsideFb::Keys) {
            // One buzzer for all three: the keys in the colour they have.
            if (k == game::Key::Down)
                c = (uint8_t)AsideFb::Red;
            else if (k == game::Key::Left)
                c = (uint8_t)AsideFb::Yellow;
            else if (k == game::Key::Up)
                c = (uint8_t)AsideFb::Green;
            else
                return;
        }
        if (_counts[c] < 0xFFFF) _counts[c]++;
        _pressed = c;
        _pressAt = now ? now : 1;
        if (!_unsaved) _unsavedAt = now;
        if (_unsaved < 0xFF) _unsaved++;
        // A repeat of the last report may wait: this press goes out sooner.
        _again = true;
        _reportSoon(now + kAsideReportMs);
    }

    void _deal(const FleetAsideMsg& m, const AsideEntry* mine, bool free, uint32_t now) {
        const AsideMode mode = (AsideMode)m.mode;
        const bool same = _mode == mode && _id == m.id;
        if (!mine || !m.id || feedback()) {
            // Another buzzer's bump tells that the hub is there.
            if (same) _heardAt = now;
            return;
        }
        if (_mode == AsideMode::End && !free) return;
        if (same && (int8_t)(m.rev - _rev) < 0) return;
        _enter(mode, m.id, now);
        const uint8_t value = (uint8_t)(mine->value & ~kAsideHit);
        if (!same || value != _value) _from = now;
        if (mode == AsideMode::Crash) {
            _endsAt = now + (uint32_t)m.leftS * 1000;
            if ((mine->value & kAsideHit) && !(_hit && _hitRev == m.rev)) {
                _hit = true;
                _hitRev = m.rev;
                _hitAt = now;
                _bumpSent = 3;
            }
        }
        _value = value;
        _rev = m.rev;
    }

    void _end(uint32_t now) {
        if (feedback()) {
            _endId = _id;
            _endValue = _value;
            memcpy(_endCounts, _counts, sizeof(_counts));
            _endSends = kAsideEndSends;
            _endAt = now + _rnd(10, 120);
            _saveNow = true;
        }
        _clear();
    }

    void _clear() {
        _mode = AsideMode::End;
        _id = 0;
        _pickId = 0;
        _reportAt = 0;
        _unsaved = 0;
        _heldAt = 0;
        _shockAt = 0;
        _bumpSent = 3;
        _hit = false;
        _peerAt = 0;
    }
};

}  // namespace fleet
