#pragma once
#include <stdint.h>
#include <string.h>

#include <functional>

#include "../fleet/FleetFrames.h"
#include "HubAsideDeal.h"
#include "HubView.h"

// Buzzers without a session at the hub (docs/room-games.md): sets up and
// reads the Feedback-Buzzers, runs Finde deine Gruppe and Farben-Crash.
// Plain C++: main.cpp carries the frames, the storage and the log's file.
namespace display {

static constexpr uint32_t kFbPickGapMs = 1000;         // Pick while Feedback is set up
static constexpr uint32_t kFbPickEndMs = 5 * 60000UL;  // set up and left alone
static constexpr uint32_t kFbStartMs = 10000;          // the start until every buzzer reported
static constexpr uint32_t kFbAskMs = 60000;            // reading, outside a session
static constexpr uint32_t kFbBootAskMs = 5000;         // a hub that just started asks who is there
static constexpr uint32_t kFbEndMs = 4000;             // the last counts
static constexpr uint32_t kFbStoreMs = 60000;          // counts to the hub's flash
static constexpr uint32_t kAsideCallMs = 2500;         // who plays
// Not in step with the second a resting radio listens half of
// (fleet::kStandbyWakeIntervalMs).
static constexpr uint32_t kAsideCallGapMs = 350;
static constexpr uint32_t kFbStartGapMs = 650;
static constexpr uint32_t kFbEndGapMs = 700;
static constexpr uint32_t kAsideTableMs = 5000;  // every group or colour once more
static constexpr uint32_t kAsideTableFastMs = 2500;
static constexpr uint32_t kCrashGraceMs = 400;  // a bump in the last moment

class HubAside {
   public:
    // What stays on the hub over a restart.
    struct Store {
        static constexpr uint8_t kVersion = 1;
        static constexpr uint8_t kEnded = 4;
        struct One {
            uint8_t mac[6];
            uint8_t value;  // fleet::AsideFb
            uint8_t seen;   // reported at least once
            uint16_t counts[fleet::kAsideFbColors];
            uint32_t readAt;  // UTC, 0 = the hub had no clock
        };
        uint8_t version = kVersion;
        uint8_t count = 0;  // Feedback-Buzzers, 0 = no Feedback runs
        uint16_t id = 0;
        uint32_t start = 0;  // UTC, 0 = unknown
        One one[HubAsideView::kBuzzers] = {};
        uint16_t ended[kEnded] = {};  // the last ones: a buzzer that missed the end
    };
    struct Io {
        std::function<void(const uint8_t* d, size_t n)> send;
        // Writes the counts to the log of the picked group; colors: as in
        // HubAsideView::colors.
        std::function<bool(uint32_t start, const uint16_t counts[fleet::kAsideFbColors],
                           uint8_t colors)>
            save;
        std::function<void(const Store& s)> store;
        std::function<uint32_t()> clock;  // UTC, 0 = unknown
        DealRandomFn rnd = nullptr;
    };

    void begin(const Io& io, const Store* s, uint32_t now) {
        _io = io;
        if (s && s->version == Store::kVersion && s->count <= HubAsideView::kBuzzers) _s = *s;
        if (_s.count) _fb = Fb::Run;
        _askAt = now + kFbBootAskMs;
    }

    // ── From the hub's screen ────────────────────────────────────────────────
    void handle(const HubCmd& c, bool session, uint32_t now) {
        switch (c.kind) {
            case HubCmd::Kind::AsidePick:
                if (!c.a) return _pickStop();
                if (session || _s.count || c.a > HubAsideView::kBuzzers) return;
                _gameEnd(now);
                _pickStop();
                _fb = Fb::Pick;
                _want = c.a;
                _have = 0;
                _pickId = _newId();
                _pickFrom = _sendAt = now;
                return;
            case HubCmd::Kind::AsideStart:
                if (_fb == Fb::Pick && _have == _want) _fbStart(now);
                return;
            case HubCmd::Kind::AsideAsk:
                if (!session) _askAt = now;
                return;
            case HubCmd::Kind::AsideEnd:
                if (_fb == Fb::Done) {
                    // Saving once more, or away with it.
                    if (c.a)
                        _save();
                    else
                        _fbClear();
                    return;
                }
                if (_fb != Fb::Run) return;
                _fb = Fb::Ending;
                _keep = c.a != 0;
                _endFrom = _sendAt = now;
                memmove(&_s.ended[1], &_s.ended[0], sizeof(uint16_t) * (Store::kEnded - 1));
                _s.ended[0] = _s.id;
                _storeNow = true;
                return;
            case HubCmd::Kind::AsideSeen:
                if (_fb == Fb::Done) _fbClear();
                if (_game == Game::Over || _game == Game::Few) _game = Game::None;
                return;
            case HubCmd::Kind::AsideGroups:
                if (session || c.a < kDealGroupsMin || c.a > kDealGroupsMax) return;
                _groups = c.a;
                _call(Game::Groups, now);
                return;
            case HubCmd::Kind::AsideCrash:
                if (session || c.a < 1 || c.a > 3) return;
                _minutes = c.a;
                _call(Game::Crash, now);
                return;
            case HubCmd::Kind::AsideStop:
                _gameEnd(now);
                return;
            default:
                return;
        }
    }
    static bool takes(HubCmd::Kind k) {
        return k >= HubCmd::Kind::AsidePick && k <= HubCmd::Kind::AsideStop;
    }

    // ── From the buzzers ─────────────────────────────────────────────────────
    void onFrame(const fleet::FleetAsideUpMsg& m, uint32_t now) {
        using fleet::AsideKind;
        using fleet::AsideMode;
        if (m.kind == (uint8_t)AsideKind::Picked) return _picked(m, now);
        if (m.kind == (uint8_t)AsideKind::Bump) return _bump(m, now);
        if (m.kind != (uint8_t)AsideKind::Report || !m.id) return;
        if (m.mode == (uint8_t)AsideMode::Call) {
            if (_game == Game::Call && m.id == _gameId) _joins(m.mac);
            return;
        }
        if (m.mode == (uint8_t)AsideMode::Feedback) _report(m, now);
    }

    // ── Every loop pass ──────────────────────────────────────────────────────
    // main: this hub leads its room, it is no Tutor-Hub.
    void tick(bool session, bool main, uint32_t now) {
        if (session || !main) {
            // The session takes the buzzers; Feedback goes on beside it.
            _gameEnd(now);
            _pickStop();
        }
        _main = main;
        _tickFeedback(session, now);
        _tickGame(now);
        _tickQueue(now);
        if (_storeNow || (_storeAt && _due(_storeAt, now))) {
            _storeNow = false;
            _storeAt = 0;
            if (_io.store) _io.store(_s);
        }
    }

    // Into the hub's view, after its devices are in.
    void fill(HubView& v, uint32_t now) const {
        HubAsideView& a = v.aside;
        a = HubAsideView{};
        a.fb = _fb;
        a.want = _want;
        a.saved = _saved;
        a.start = _s.start;
        const bool pick = _fb == Fb::Pick;
        a.count = pick ? _have : _s.count;
        for (uint8_t k = 0; k < v.devCount; k++) v.dev[k].aside = 0;
        const uint32_t clock = _io.clock ? _io.clock() : 0;
        for (uint8_t i = 0; i < a.count; i++) {
            HubAsideView::One& o = a.one[i];
            const Store::One& s = pick ? _pick[i] : _s.one[i];
            memcpy(o.mac, s.mac, 6);
            o.value = s.value;
            a.colors |= fleet::asideFbColors(s.value);
            o.read = s.seen;
            HubDev* d = nullptr;
            for (uint8_t k = 0; k < v.devCount && !d; k++)
                if (memcmp(v.dev[k].mac, s.mac, 6) == 0) d = &v.dev[k];
            if (d) d->aside = (uint8_t)(HubDev::kAsideFb + s.value);
            o.near = d && d->state != HubDev::State::Gone;
            o.agoMin = HubAsideView::kAgoUnknown;
            if (!pick && s.readAt && clock >= s.readAt) {
                const uint32_t min = (clock - s.readAt) / 60;
                o.agoMin = min > 0xFFFE ? 0xFFFE : (uint16_t)min;
            }
            for (uint8_t k = 0; k < fleet::kAsideFbColors; k++) a.counts[k] += s.counts[k];
        }
        a.game = _game;
        a.next = _next;
        a.groups = _game == Game::Groups ? _dealt : _groups;
        a.minutes = _minutes;
        a.players = _n;
        a.total = _total;
        if (_game == Game::Crash)
            a.leftS = (int32_t)(_endsAt - now) > 0 ? (uint16_t)((_endsAt - now + 999) / 1000) : 0;
        if (_game != Game::Groups && _game != Game::Crash) return;
        for (uint8_t i = 0; i < _n; i++)
            for (uint8_t k = 0; k < v.devCount; k++)
                if (memcmp(v.dev[k].mac, _mac[i], 6) == 0)
                    v.dev[k].aside = _game == Game::Groups
                                         ? (uint8_t)(HubDev::kAsideGroup + _group[i])
                                         : (uint8_t)(HubDev::kAsideCrash + _deal.color(i));
    }

    bool feedbackRuns() const { return _s.count != 0; }

   private:
    using Fb = HubAsideView::Fb;
    using Game = HubAsideView::Game;
    static constexpr uint8_t kPlayers = HubView::kMaxDevs;
    static_assert(kPlayers <= CrashDeal::kMax, "everyone gets a colour");
    static_assert(sizeof(HubAsideView::counts) == fleet::kAsideFbColors * sizeof(uint16_t),
                  "one count per colour");

    Io _io;
    Store _s;
    bool _main = true;
    bool _storeNow = false;
    uint32_t _storeAt = 0;
    // Feedback
    Fb _fb = Fb::None;
    uint8_t _want = 0, _have = 0;
    Store::One _pick[HubAsideView::kBuzzers] = {};
    uint16_t _pickId = 0;
    uint32_t _pickFrom = 0;
    uint32_t _sendAt = 0;
    uint32_t _startFrom = 0;  // the start goes out until every buzzer reported
    bool _starting = false;
    uint32_t _askAt = 0;  // 0 = none due
    uint32_t _endFrom = 0;
    uint8_t _endedBits = 0;
    bool _keep = false;
    HubAsideView::Saved _saved = HubAsideView::Saved::No;
    uint32_t _toldAt = 0;
    // Games
    Game _game = Game::None, _next = Game::None;
    uint16_t _gameId = 0, _oldId = 0;
    uint8_t _groups = 4, _dealt = 0, _minutes = 2;
    uint32_t _callFrom = 0;
    uint8_t _calls = 0;
    uint8_t _mac[kPlayers][6] = {};
    uint8_t _group[kPlayers] = {};
    uint8_t _n = 0;
    uint8_t _rev = 0;
    uint16_t _total = 0;
    uint32_t _endsAt = 0;
    uint32_t _tableAt = 0;
    CrashDeal _deal;
    BumpMatcher _bumps;
    // Frames that go out more than once.
    struct Out {
        fleet::FleetAsideMsg m;
        uint8_t left = 0;
        uint8_t sent = 0;
        bool rests = false;
        uint32_t at = 0;
    };
    Out _out[4];

    static bool _due(uint32_t at, uint32_t now) { return (int32_t)(now - at) >= 0; }
    uint16_t _newId() const { return (uint16_t)_io.rnd(1, 0xFFFF); }

    static fleet::FleetAsideMsg _msg(fleet::AsideKind kind, uint8_t mode, uint16_t id) {
        fleet::FleetAsideMsg m;
        memset(&m, 0, sizeof(m));
        m.type = fleet::kMsgFleetAside;
        m.proto = fleet::kProto;
        m.kind = (uint8_t)kind;
        m.mode = mode;
        m.id = id;
        return m;
    }
    static void _entry(fleet::FleetAsideMsg& m, const uint8_t* mac, uint8_t value) {
        if (m.count == fleet::kAsideEntries) return;
        memcpy(m.e[m.count].mac, mac, 6);
        m.e[m.count++].value = value;
    }
    void _send(const fleet::FleetAsideMsg& m) const {
        if (_io.send) _io.send((const uint8_t*)&m, fleet::asideFrameLen(m));
    }
    // Three times, close together. rests: to Feedback-Buzzers, whose radio
    // listens half of the time.
    void _queue(const fleet::FleetAsideMsg& m, uint32_t now, bool rests = false) {
        Out* o = &_out[0];
        for (Out& x : _out)
            if (x.left < o->left) o = &x;
        o->m = m;
        o->left = 3;
        o->sent = 0;
        o->rests = rests;
        o->at = now;
    }
    void _tickQueue(uint32_t now) {
        static constexpr uint16_t kGap[2][2] = {{60, 140}, {350, 350}};
        for (Out& o : _out) {
            if (!o.left || !_due(o.at, now)) continue;
            _send(o.m);
            o.left--;
            if (o.left) o.at = now + kGap[o.rests][o.sent++];
        }
    }

    // ── Feedback ─────────────────────────────────────────────────────────────
    // The colour the k-th of `want` buzzers takes.
    static uint8_t _fbValue(uint8_t want, uint8_t k) {
        using fleet::AsideFb;
        if (want == 1) return (uint8_t)AsideFb::Keys;
        if (want == 2) return (uint8_t)(k ? AsideFb::Green : AsideFb::Red);
        return k;
    }

    void _sendPick() const {
        fleet::FleetAsideMsg m =
            _msg(fleet::AsideKind::Pick, _have < _want ? _fbValue(_want, _have) : 0xFF, _pickId);
        for (uint8_t i = 0; i < _have; i++) _entry(m, _pick[i].mac, _pick[i].value);
        _send(m);
    }
    void _pickStop() {
        if (_fb != Fb::Pick) return;
        _fb = Fb::None;
        _send(_msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::End, _pickId));
        _have = 0;
    }
    void _picked(const fleet::FleetAsideUpMsg& m, uint32_t now) {
        if (_fb != Fb::Pick || m.id != _pickId || _have >= _want) return;
        // Pressed for the colour that is asked for now, not for the last one.
        if (m.value != _fbValue(_want, _have)) return;
        for (uint8_t i = 0; i < _have; i++)
            if (memcmp(_pick[i].mac, m.mac, 6) == 0) return;
        _pick[_have] = Store::One{};
        memcpy(_pick[_have].mac, m.mac, 6);
        _pick[_have].value = m.value;
        _have++;
        _pickFrom = _sendAt = now;
    }

    void _sendStart() const {
        fleet::FleetAsideMsg m =
            _msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::Feedback, _s.id);
        m.start = _s.start;
        for (uint8_t i = 0; i < _s.count; i++) _entry(m, _s.one[i].mac, _s.one[i].value);
        _send(m);
    }
    void _fbStart(uint32_t now) {
        _s.id = _pickId;
        _s.count = _have;
        _s.start = _io.clock ? _io.clock() : 0;
        memcpy(_s.one, _pick, sizeof(_s.one));
        _fb = Fb::Run;
        _saved = HubAsideView::Saved::No;
        _starting = true;
        _startFrom = _sendAt = now;
        _storeNow = true;
    }
    void _fbClear() {
        _fb = Fb::None;
        _s.count = 0;
        _s.id = 0;
        _have = 0;
        _starting = false;
        _storeNow = true;
    }

    bool _allSeen() const {
        for (uint8_t i = 0; i < _s.count; i++)
            if (!_s.one[i].seen) return false;
        return true;
    }

    void _report(const fleet::FleetAsideUpMsg& m, uint32_t now) {
        const bool ended = m.flags & fleet::kAsideEnded;
        if (m.value > (uint8_t)fleet::AsideFb::Keys) return;
        if (!_s.count || m.id != _s.id) {
            if (ended || !_main) return;
            for (const uint16_t id : _s.ended)
                if (id == m.id) {
                    // It missed the end.
                    if (!_toldAt || now - _toldAt >= 2000) {
                        _toldAt = now ? now : 1;
                        _queue(_msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::End, m.id),
                               now, true);
                    }
                    return;
                }
            // Set up at a hub that is gone, or before this one was reset.
            if (_s.count || _fb != Fb::None) return;
            _s.id = m.id;
            _s.start = m.start;
            _fb = Fb::Run;
            _starting = false;
            _askAt = now + 300;  // the others of it
        }
        Store::One* o = nullptr;
        for (uint8_t i = 0; i < _s.count && !o; i++)
            if (memcmp(_s.one[i].mac, m.mac, 6) == 0) o = &_s.one[i];
        if (!o) {
            if (_s.count == HubAsideView::kBuzzers || _fb == Fb::Done) return;
            // By colour: red, yellow, green.
            uint8_t at = _s.count++;
            for (; at > 0 && _s.one[at - 1].value > m.value; at--) _s.one[at] = _s.one[at - 1];
            o = &_s.one[at];
            *o = Store::One{};
            memcpy(o->mac, m.mac, 6);
            o->value = m.value;
            _storeNow = true;
        }
        bool more = !o->seen;
        for (uint8_t k = 0; k < fleet::kAsideFbColors; k++) {
            // A buzzer that lost its last presses with its battery counts on
            // from before: the higher count stays.
            if (m.counts[k] <= o->counts[k]) continue;
            o->counts[k] = m.counts[k];
            more = true;
        }
        o->seen = 1;
        o->readAt = _io.clock ? _io.clock() : 0;
        if (more && !_storeAt) _storeAt = (now + kFbStoreMs) | 1;
        if (!ended) return;
        const uint8_t bit = (uint8_t)(1u << (o - _s.one));
        if (_fb == Fb::Ending) {
            _endedBits |= bit;
        } else if (_fb == Fb::Run) {
            // Another hub ended it and has its counts.
            _s.count--;
            for (uint8_t i = (uint8_t)(o - _s.one); i < _s.count; i++) _s.one[i] = _s.one[i + 1];
            _storeNow = true;
            if (!_s.count) _fbClear();
        }
    }

    void _save() {
        uint16_t sum[fleet::kAsideFbColors] = {};
        uint8_t colors = 0;
        for (uint8_t i = 0; i < _s.count; i++) {
            colors |= fleet::asideFbColors(_s.one[i].value);
            for (uint8_t k = 0; k < fleet::kAsideFbColors; k++) sum[k] += _s.one[i].counts[k];
        }
        _saved = _io.save && _io.save(_s.start, sum, colors) ? HubAsideView::Saved::Yes
                                                             : HubAsideView::Saved::Failed;
    }

    void _tickFeedback(bool session, uint32_t now) {
        switch (_fb) {
            case Fb::Pick:
                if (now - _pickFrom >= kFbPickEndMs) return _pickStop();
                if (!_due(_sendAt, now)) return;
                _sendAt = now + kFbPickGapMs;
                _sendPick();
                return;
            case Fb::Ending: {
                const uint8_t all = (uint8_t)((1u << _s.count) - 1);
                if ((_endedBits & all) == all || now - _endFrom >= kFbEndMs) {
                    _endedBits = 0;
                    if (!_keep) return _fbClear();
                    _fb = Fb::Done;
                    _save();
                    _storeNow = true;
                    return;
                }
                if (!_due(_sendAt, now)) return;
                _sendAt = now + kFbEndGapMs;
                _send(_msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::End, _s.id));
                return;
            }
            default:
                break;
        }
        if (_starting) {
            if (session || _allSeen() || now - _startFrom >= kFbStartMs) {
                _starting = false;
                _askAt = now + kFbAskMs;
            } else if (_due(_sendAt, now)) {
                _sendAt = now + kFbStartGapMs;
                _sendStart();
            }
            return;
        }
        if (!_askAt || !_due(_askAt, now) || session || !_main) return;
        _askAt = _fb == Fb::Run ? (now + kFbAskMs) | 1 : 0;
        // One that never answered to the start gets it again.
        if (_fb == Fb::Run && !_allSeen()) {
            _starting = true;
            _startFrom = _sendAt = now;
            return;
        }
        _queue(_msg(fleet::AsideKind::Ask, 0, _s.id), now, true);
    }

    // ── Games ────────────────────────────────────────────────────────────────
    void _call(Game next, uint32_t now) {
        _pickStop();
        // Mixed anew the buzzers keep their light until the call reaches
        // them; the ones it did not reach go out with the new deal.
        _oldId = _game == Game::Groups || _game == Game::Crash ? _gameId : 0;
        _game = Game::Call;
        _next = next;
        _gameId = _newId();
        _rev = 0;
        _n = 0;
        _total = 0;
        _callFrom = now;
        _calls = 0;
        _bumps.clear();
    }

    void _joins(const uint8_t* mac) {
        if (_n == kPlayers || _who(mac) >= 0) return;
        memcpy(_mac[_n++], mac, 6);
    }
    int16_t _who(const uint8_t* mac) const {
        for (uint8_t i = 0; i < _n; i++)
            if (memcmp(_mac[i], mac, 6) == 0) return i;
        return -1;
    }

    void _gameEnd(uint32_t now) {
        if (_game == Game::Call || _game == Game::Groups || _game == Game::Crash)
            _queue(_msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::End, _gameId), now);
        _game = Game::None;
    }

    fleet::FleetAsideMsg _table(uint32_t now) const {
        const bool crash = _game == Game::Crash;
        fleet::FleetAsideMsg m =
            _msg(fleet::AsideKind::Set,
                 (uint8_t)(crash ? fleet::AsideMode::Crash : fleet::AsideMode::Groups), _gameId);
        m.rev = _rev;
        m.total = _total;
        if (crash && (int32_t)(_endsAt - now) > 0)
            m.leftS = (uint16_t)((_endsAt - now + 999) / 1000);
        return m;
    }
    uint8_t _valueOf(uint8_t i) const { return _game == Game::Crash ? _deal.color(i) : _group[i]; }
    // Everyone's group or colour. thrice: the deal, else once.
    void _sendTable(bool thrice, uint32_t now) {
        for (uint8_t i = 0; i < _n;) {
            fleet::FleetAsideMsg m = _table(now);
            for (; i < _n && m.count < fleet::kAsideEntries; i++) _entry(m, _mac[i], _valueOf(i));
            if (thrice)
                _queue(m, now);
            else
                _send(m);
        }
        _tableAt = now + (_game == Game::Crash ? kAsideTableFastMs : kAsideTableMs);
    }

    void _bump(const fleet::FleetAsideUpMsg& m, uint32_t now) {
        if (_game != Game::Crash || m.id != _gameId) return;
        const int16_t who = _who(m.mac);
        if (who < 0 || m.value != _deal.color((uint8_t)who)) return;
        static const uint8_t kNobody[6] = {};
        const int16_t peer = memcmp(m.peer, kNobody, 6) == 0 ? -1 : _who(m.peer);
        _bumps.add((uint8_t)who, m.seq, m.value, now - m.ageMs, peer, m.rssi);
    }

    void _tickCrash(uint32_t now) {
        uint8_t a, b;
        while (_bumps.next(now, a, b)) {
            // Between the shock and now one of them may have got another.
            if (_deal.color(a) != _deal.color(b)) continue;
            uint8_t changed[CrashDeal::kMax];
            const uint8_t n = _deal.scored(a, b, _io.rnd, changed);
            _total++;
            _rev++;
            fleet::FleetAsideMsg m = _table(now);
            for (uint8_t i = 0; i < n; i++)
                _entry(m, _mac[changed[i]],
                       (uint8_t)(_deal.color(changed[i]) | (i < 2 ? fleet::kAsideHit : 0)));
            _queue(m, now);
        }
        if (!_due(_endsAt + kCrashGraceMs, now)) {
            if (_due(_tableAt, now)) _sendTable(false, now);
            return;
        }
        fleet::FleetAsideMsg m =
            _msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::Over, _gameId);
        m.total = _total;
        _queue(m, now);
        _game = Game::Over;
    }

    void _tickGame(uint32_t now) {
        switch (_game) {
            case Game::Call:
                if (_calls * kAsideCallGapMs < kAsideCallMs - kAsideCallGapMs &&
                    now - _callFrom >= _calls * kAsideCallGapMs) {
                    _calls++;
                    _send(_msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::Call, _gameId));
                }
                if (now - _callFrom < kAsideCallMs) return;
                if (_n < 2) {
                    _gameEnd(now);
                    _game = Game::Few;
                    return;
                }
                _game = _next;
                _rev = 1;
                if (_game == Game::Crash) {
                    _deal.deal(_n, _io.rnd);
                    _endsAt = now + _minutes * 60000UL;
                } else {
                    _dealt = dealGroups(_n, _groups, _io.rnd, _group);
                }
                _sendTable(true, now);
                if (_oldId)
                    _queue(_msg(fleet::AsideKind::Set, (uint8_t)fleet::AsideMode::End, _oldId),
                           now);
                _oldId = 0;
                return;
            case Game::Groups:
                if (_due(_tableAt, now)) _sendTable(false, now);
                return;
            case Game::Crash:
                _tickCrash(now);
                return;
            default:
                return;
        }
    }
};

}  // namespace display
