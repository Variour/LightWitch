#pragma once
// The hub's updates for the whole kit (docs/hub.md, "Update over the
// internet"): when it looks for a new version, the queue that sends `update`
// to at most three devices at a time and repeats what broke off, and the
// words for both. The work with the radio and WiFi is HubUpdateJob.h. No
// Arduino dependencies: the host tests in test/host run it.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../fleet/FleetTypes.h"
#include "../update/Version.h"

namespace display {

// ── Looking for a new version ────────────────────────────────────────────────
// What a look at the release found. Dev: a local build, there is no release
// to compare it with. Gone: the PR build this hub runs has no release anymore.
enum class UpdLook : uint8_t { None, Wifi, Asking, New, Current, NoWifi, NoAnswer, Dev, Gone };

inline bool updLooks(UpdLook l) { return l == UpdLook::Wifi || l == UpdLook::Asking; }

// Where a build gets its updates: "" the latest release, "pr-<n>" for a PR
// build, nullptr for a build without a release (local, legacy).
inline const char* updSource(const fwver::Version& own, char* tag, size_t len) {
    const fwver::Channel c = fwver::channelOf(own);
    if (c == fwver::Channel::Release) {
        tag[0] = '\0';
        return tag;
    }
    if (c != fwver::Channel::Pr) return nullptr;
    snprintf(tag, len, "pr-%u", own.pr);
    return tag;
}

// What the version in the release (text) means for a hub that runs `own`:
// New only for a newer build of the same source, so a PR build never leaves
// its PR and nothing goes back to an older version.
inline UpdLook updFound(const fwver::Version& own, const char* text, fwver::Version& found) {
    const fwver::Channel c = fwver::channelOf(own);
    if (!fwver::parse(text, found) || fwver::channelOf(found) != c) return UpdLook::NoAnswer;
    if (c == fwver::Channel::Pr && found.pr != own.pr) return UpdLook::NoAnswer;
    return fwver::compare(found, own) > 0 ? UpdLook::New : UpdLook::Current;
}

// When the hub looks by itself: once WiFi has been connected for kSettleMs,
// then once a day; after a failed look again after kAgainMs. `free` is false
// in a session, while a laptop leads and while something else has the radio
// or the memory.
class UpdLookTimer {
   public:
    static constexpr uint32_t kSettleMs = 15000;
    static constexpr uint32_t kDayMs = 24UL * 60 * 60 * 1000;
    static constexpr uint32_t kAgainMs = 2UL * 60 * 60 * 1000;

    bool due(bool connected, bool free, uint32_t now) {
        if (!connected) {
            _up = false;
            return false;
        }
        if (!_up) {
            _up = true;
            _upAt = now;
        }
        if (!free || now - _upAt < kSettleMs) return false;
        return !_looked || now - _at >= (_ok ? kDayMs : kAgainMs);
    }
    // A look ended, also one from the button.
    void done(bool ok, uint32_t now) {
        _looked = true;
        _ok = ok;
        _at = now;
    }

   private:
    bool _up = false, _looked = false, _ok = false;
    uint32_t _upAt = 0, _at = 0;
};

// ── The queue ────────────────────────────────────────────────────────────────
// What the hub knows of a device at a tick.
struct UpdSeen {
    bool known = false;       // it sent a FleetStatus since the hub started
    uint32_t heardMs = 0;     // the last one
    uint8_t update = 0;       // fleet::Update
    uint8_t pct = 0;          // of the download
    uint8_t error = 0;        // fleet::UpdateError
    bool lowBattery = false;  // it reports a battery too low for an update
    // Its version is known: after it started with another firmware only once
    // it answered the hub's request (FleetInfo).
    bool version = false;
    bool newest = false;  // runs the target version or a newer one
};

enum class UpdStep : uint8_t {
    Wait,   // for its turn
    Sent,   // `update` is out, no sign of it yet
    Load,   // looks up, downloads, writes
    Trial,  // runs the new version, on trial (main.cpp)
    Ui,     // runs the new version, loads its filesystem again
    Pause,  // broke off, comes again
    Done,
    Failed,
};

// Why a device failed. Below 64 as fleet::UpdateError.
static constexpr uint8_t kUpdAway = 64;    // not heard
static constexpr uint8_t kUpdSilent = 65;  // heard, but it did not start
static constexpr uint8_t kUpdStuck = 66;   // no progress for kStuckMs

struct UpdItem {
    uint8_t mac[6];
    UpdStep step;
    uint8_t why;     // of the last try, 0 = none
    uint8_t tries;   // that broke off
    uint8_t pct;     // while it loads
    bool self;       // this hub, always the last item
    bool uiMissing;  // Done, but its filesystem is still the old one or gone
};

class HubUpdateQueue {
   public:
    static constexpr uint8_t kMax = 41;    // HubView::kMaxDevs and this hub
    static constexpr uint8_t kSlots = 3;   // that download at the same time
    static constexpr uint8_t kRepeat = 2;  // more tries after one that broke off
    static constexpr uint8_t kSends = 3;   // of `update` per try, when it gets lost
    static constexpr uint32_t kPauseMs[kRepeat] = {60000, 180000};
    // A FleetStatus this long after `update` went out answers it (the
    // command goes out three times within 2 s).
    static constexpr uint32_t kAnswerMs = 4000;
    static constexpr uint32_t kSilentMs = 45000;  // one FleetStatus and a half
    static constexpr uint32_t kStuckMs = 300000;
    static constexpr uint32_t kTrialMs = 35000;  // UPDATE_TRIAL_MS and a FleetStatus
    static constexpr uint32_t kUiMs = 120000;
    static constexpr uint32_t kAwayMs = 93000;     // as HubDevices::kGoneMs
    static constexpr uint32_t kGiveUpMs = 300000;  // one that is not heard at its turn

    // Off: nothing planned. Run: works. Held: a session has the radio.
    // Broken: the hub was switched off meanwhile, it goes on with resume().
    // Over: every item is Done or Failed.
    enum class State : uint8_t { Off, Run, Held, Broken, Over };

    State state() const { return _state; }
    bool active() const { return _state == State::Run || _state == State::Held; }
    const fwver::Version& target() const { return _target; }
    uint8_t count() const { return _count; }
    const UpdItem& item(uint8_t i) const { return _item[i].d; }
    // Counts every change worth storing.
    uint16_t storeGen() const { return _gen; }

    // A new run to `target`; add() each device then.
    void start(const fwver::Version& target, uint32_t now) {
        _target = target;
        _count = 0;
        _state = State::Run;
        _at = now;
        _gen++;
    }
    // A device that runs an older version. One that is in the queue stays as
    // it is; ui: it runs the new version and only its filesystem is missing.
    bool add(const uint8_t mac[6], bool self, bool ui, uint32_t now) {
        if (find(mac) || _count >= kMax) return false;
        // The hub stays last.
        uint8_t at = _count;
        if (at && _item[at - 1].d.self) _item[at] = _item[at - 1], at--;
        Item& e = _item[at];
        e = Item{};
        memcpy(e.d.mac, mac, 6);
        e.d.self = self;
        e.uiOnly = ui;
        e.at = now;
        _count++;
        if (_state == State::Over) _state = State::Run;
        _gen++;
        return true;
    }
    const UpdItem* find(const uint8_t mac[6]) const {
        for (uint8_t i = 0; i < _count; i++)
            if (memcmp(_item[i].d.mac, mac, 6) == 0) return &_item[i].d;
        return nullptr;
    }
    // "Noch einmal": the failed ones start over.
    bool again(uint32_t now) {
        bool any = false;
        for (uint8_t i = 0; i < _count; i++) {
            Item& e = _item[i];
            if (e.d.step != UpdStep::Failed) continue;
            e.d.tries = 0;
            _to(e, UpdStep::Wait, now);
            any = true;
        }
        if (any) _state = State::Run;
        return any;
    }
    // "Anhalten": nothing more goes out. What downloads already ends by
    // itself on the device.
    void stop() {
        _count = 0;
        _state = State::Off;
        _gen++;
    }
    void resume(uint32_t now) {
        if (_state != State::Broken) return;
        _state = State::Run;
        for (uint8_t i = 0; i < _count; i++) _item[i].at = now;
        _gen++;
    }

    // Every loop. held: a session has the radio, nothing goes out and no
    // clock runs. see(mac, UpdSeen&) tells what is known of a device;
    // send(const uint8_t (*macs)[6], count) sends `update` to them and
    // sendSelf() starts this hub's own, each false when it has to wait.
    template <typename See, typename Send, typename SendSelf>
    void tick(bool held, See see, Send send, SendSelf sendSelf, uint32_t now) {
        if (!active()) return;
        if (held) {
            _state = State::Held;
            for (uint8_t i = 0; i < _count; i++) _item[i].at += now - _at;
            _heldAt = _at = now;
            return;
        }
        if (_state == State::Held) {
            // The devices come back from the session first.
            if (now - _heldAt < kAfterSessionMs) {
                for (uint8_t i = 0; i < _count; i++) _item[i].at += now - _at;
                _at = now;
                return;
            }
            _state = State::Run;
        }
        _at = now;
        uint8_t busy = 0;
        bool open = false;  // a device before the hub is not over yet
        for (uint8_t i = 0; i < _count; i++) {
            Item& e = _item[i];
            UpdSeen s;
            see(e.d.mac, s);
            _look(e, s, now);
            e.can = e.d.step == UpdStep::Wait && _ready(e, s, now);
            if (_slot(e.d.step)) busy++;
            if (!e.d.self && !_over(e.d.step)) open = true;
        }
        uint8_t macs[kSlots][6];
        uint8_t n = 0;
        for (uint8_t i = 0; i < _count && busy + n < kSlots; i++) {
            Item& e = _item[i];
            if (!e.can || e.d.self) continue;
            memcpy(macs[n++], e.d.mac, 6);
        }
        if (n && send(macs, n))
            for (uint8_t k = 0; k < n; k++)
                for (uint8_t i = 0; i < _count; i++)
                    if (memcmp(_item[i].d.mac, macs[k], 6) == 0) _sent(_item[i], now);
        if (_count && _item[_count - 1].d.self && !open && _item[_count - 1].can) {
            // Stored before it goes: sendSelf() restarts the hub.
            _sent(_item[_count - 1], now);
            if (!sendSelf()) _to(_item[_count - 1], UpdStep::Wait, now);
        }
        bool over = true;
        for (uint8_t i = 0; i < _count; i++)
            if (!_over(_item[i].d.step)) over = false;
        if (over) {
            _state = State::Over;
            _gen++;
        }
    }

    struct Sum {
        uint8_t all = 0, done = 0, load = 0, trial = 0, wait = 0, failed = 0;
    };
    Sum sum() const {
        Sum s;
        for (uint8_t i = 0; i < _count; i++) {
            const UpdStep k = _item[i].d.step;
            s.all++;
            if (k == UpdStep::Done)
                s.done++;
            else if (k == UpdStep::Failed)
                s.failed++;
            else if (k == UpdStep::Trial)
                s.trial++;
            else if (_slot(k))
                s.load++;
            else
                s.wait++;
        }
        return s;
    }

    // ── Kept across a restart of the hub ─────────────────────────────────────
    static constexpr uint8_t kStoreVersion = 1;
    static constexpr size_t kStoreHead = 13, kStoreItem = 9;
    static constexpr size_t kStoreMax = kStoreHead + kMax * kStoreItem;

    size_t store(uint8_t* out) const {
        out[0] = kStoreVersion;
        out[1] = (uint8_t)_state;
        out[2] = _count;
        memcpy(out + 3, &_target, sizeof(_target));
        uint8_t* p = out + kStoreHead;
        for (uint8_t i = 0; i < _count; i++, p += kStoreItem) {
            const Item& e = _item[i];
            memcpy(p, e.d.mac, 6);
            p[6] = (uint8_t)e.d.step;
            p[7] = e.d.why;
            p[8] = (uint8_t)((e.d.tries & 0x0F) | (e.d.self ? 0x10 : 0) | (e.uiOnly ? 0x20 : 0) |
                             (e.d.uiMissing ? 0x40 : 0));
        }
        return (size_t)(p - out);
    }
    // off: the hub was switched off, not restarted. A run that was over is
    // gone then, and one that was not waits for resume().
    bool load(const uint8_t* d, size_t len, bool off, uint32_t now) {
        if (len < kStoreHead || d[0] != kStoreVersion || d[2] == 0 || d[2] > kMax ||
            len != kStoreHead + (size_t)d[2] * kStoreItem)
            return false;
        const State was = (State)d[1];
        if (was == State::Off || was > State::Over || (off && was == State::Over)) return false;
        memcpy(&_target, d + 3, sizeof(_target));
        _count = d[2];
        const uint8_t* p = d + kStoreHead;
        for (uint8_t i = 0; i < _count; i++, p += kStoreItem) {
            Item& e = _item[i];
            e = Item{};
            memcpy(e.d.mac, p, 6);
            e.d.step = p[6] <= (uint8_t)UpdStep::Failed ? (UpdStep)p[6] : UpdStep::Wait;
            e.d.why = p[7];
            e.d.tries = p[8] & 0x0F;
            e.d.self = p[8] & 0x10;
            e.uiOnly = p[8] & 0x20;
            e.d.uiMissing = p[8] & 0x40;
            e.at = now;
            if (_over(e.d.step) || e.d.step == UpdStep::Pause) continue;
            // Where a device stood shows its next FleetStatus. This hub
            // restarted for its own update: that says how it ended.
            const bool sent = e.d.step == UpdStep::Sent || e.d.step == UpdStep::Load;
            e.d.step = e.d.self && sent && !off ? UpdStep::Sent : UpdStep::Wait;
        }
        _state = was == State::Over ? State::Over : off ? State::Broken : State::Run;
        _at = now;
        return true;
    }

   private:
    static constexpr uint32_t kAfterSessionMs = 60000;
    static constexpr uint32_t kProvenMs = 20000;  // UPDATE_TRIAL_MS (main.cpp)
    static constexpr uint8_t kRolled = (uint8_t)fleet::UpdateError::RolledBack;
    // It stopped without saying why.
    static constexpr uint8_t kEnded = (uint8_t)fleet::UpdateError::Failed;

    struct Item {
        UpdItem d = {};
        uint32_t at = 0;     // since when it is in its step, or its last progress
        uint32_t heard = 0;  // the FleetStatus read last
        uint8_t sends = 0;   // of `update` in this try
        uint8_t before = 0;  // the error it reported before `update` went out
        uint8_t was = 0;     // fleet::Update it reported last while it loads
        bool uiOnly = false;
        bool can = false;
    };

    State _state = State::Off;
    fwver::Version _target = {};
    uint8_t _count = 0;
    Item _item[kMax];
    uint16_t _gen = 0;
    uint32_t _at = 0, _heldAt = 0;

    static bool _over(UpdStep s) { return s == UpdStep::Done || s == UpdStep::Failed; }
    static bool _slot(UpdStep s) {
        return s == UpdStep::Sent || s == UpdStep::Load || s == UpdStep::Ui;
    }
    static bool _loads(const UpdSeen& s) {
        return s.update == (uint8_t)fleet::Update::Checking ||
               s.update == (uint8_t)fleet::Update::Downloading ||
               s.update == (uint8_t)fleet::Update::Installing;
    }
    // The firmware is in, the filesystem is not (docs/usb-link.md, `updErr`).
    static bool _uiMissing(const UpdSeen& s) {
        return s.update == (uint8_t)fleet::Update::Idle &&
               s.error == (uint8_t)fleet::UpdateError::Download;
    }
    // Worth another try: what a bad connection or a restart broke off.
    static bool _repeats(uint8_t why) {
        switch (why) {
            case (uint8_t)fleet::UpdateError::NoWifi:
            case (uint8_t)fleet::UpdateError::LowBattery:
            case (uint8_t)fleet::UpdateError::NoFile:
            case (uint8_t)fleet::UpdateError::RolledBack:
                return false;
            default:
                return true;
        }
    }

    void _to(Item& e, UpdStep s, uint32_t now) {
        e.d.step = s;
        e.at = now;
        if (s == UpdStep::Wait) e.sends = 0;
        // A pause and a turn are no news after a restart.
        if (s != UpdStep::Load) _gen++;
    }
    void _sent(Item& e, uint32_t now) {
        _to(e, UpdStep::Sent, now);
        e.sends++;
        e.d.pct = 0;
        e.was = 0;
    }
    void _broke(Item& e, uint8_t why, uint32_t now) {
        e.d.why = why;
        if (e.d.tries < kRepeat && _repeats(why))
            _to(e, UpdStep::Pause, now), e.d.tries++;
        else
            _to(e, UpdStep::Failed, now);
    }
    // Whether a waiting device can start now.
    bool _ready(Item& e, const UpdSeen& s, uint32_t now) {
        if (!s.known || now - s.heardMs >= kAwayMs) {
            if (now - e.at >= kGiveUpMs) {
                e.d.why = kUpdAway;
                _to(e, UpdStep::Failed, now);
            }
            return false;
        }
        if (!s.version) return false;
        if (s.lowBattery) {
            e.d.why = (uint8_t)fleet::UpdateError::LowBattery;
            _to(e, UpdStep::Failed, now);
            return false;
        }
        e.before = s.error;
        return true;
    }

    // One device's step, from what it last reported.
    void _look(Item& e, const UpdSeen& s, uint32_t now) {
        const bool fresh = s.known && s.heardMs != e.heard;
        // A status of the time after `update` went out (or the step began).
        const bool after = s.known && (int32_t)(s.heardMs - e.at) >= (int32_t)kAnswerMs;
        e.heard = s.known ? s.heardMs : e.heard;
        const UpdStep k = e.d.step;
        if (k == UpdStep::Done) return;
        if (k == UpdStep::Failed) {
            // It got the update all the same, or it is back or on power now.
            if (s.newest && !_loads(s) && (fresh || e.d.why != kUpdAway))
                return _to(e, UpdStep::Trial, now);
            if (e.d.why == (uint8_t)fleet::UpdateError::LowBattery && fresh && !s.lowBattery &&
                (int32_t)(s.heardMs - e.at) > 0)
                return _to(e, UpdStep::Wait, now);
            if (e.d.why == kUpdAway && fresh && (int32_t)(s.heardMs - e.at) > 0) {
                e.d.tries = kRepeat;
                return _to(e, UpdStep::Wait, now);
            }
            return;
        }
        if (k == UpdStep::Trial) {
            if (fresh && s.version && !s.newest) return _broke(e, kRolled, now);
            if (now - e.at < kTrialMs) return;
            if ((int32_t)(s.heardMs - e.at) < (int32_t)kProvenMs) {
                if (now - e.at >= kStuckMs) e.d.why = kUpdAway, _to(e, UpdStep::Failed, now);
                return;
            }
            e.d.why = 0;
            e.d.uiMissing = _uiMissing(s);
            if (e.d.uiMissing && !e.uiOnly) {
                // Once in this run; later the device gets it by itself.
                e.uiOnly = true;
                return _to(e, UpdStep::Wait, now);
            }
            return _to(e, UpdStep::Done, now);
        }
        if (e.uiOnly && s.newest) {
            if (k == UpdStep::Sent) return _to(e, UpdStep::Ui, now);
            if (k == UpdStep::Wait && _uiMissing(s)) return;
            if (k == UpdStep::Ui && now - e.at < kUiMs) {
                if (_loads(s)) e.was = s.update;
                if (!after || _loads(s) || (_uiMissing(s) && !e.was)) return;
            }
            e.d.uiMissing = _uiMissing(s);
            return _to(e, UpdStep::Done, now);
        }
        if (s.newest && !_loads(s)) return _to(e, UpdStep::Trial, now);
        if (k == UpdStep::Pause) {
            if (_loads(s) && fresh) return _to(e, UpdStep::Load, now);
            if (now - e.at >= kPauseMs[e.d.tries ? e.d.tries - 1 : 0]) _to(e, UpdStep::Wait, now);
            return;
        }
        if (_loads(s) && fresh && (k != UpdStep::Load || s.pct != e.d.pct || s.update != e.was)) {
            // Its own start counts too: the button on the device's sheet.
            if (k != UpdStep::Load) _to(e, UpdStep::Load, now);
            e.d.pct = s.pct;
            e.was = s.update;
            e.at = now;
            return;
        }
        if (k == UpdStep::Load) {
            const bool ended = fresh && s.version && !_loads(s);
            if (ended) return _broke(e, s.error ? s.error : kEnded, now);
            if (now - e.at >= kStuckMs)
                _broke(e, now - s.heardMs >= kAwayMs ? kUpdAway : kUpdStuck, now);
            return;
        }
        if (k != UpdStep::Sent) return;
        if (after && s.update == (uint8_t)fleet::Update::Failed) {
            // An error it had before says nothing about this try, unless it
            // is one it finds at once.
            if (s.error != e.before || !_repeats(s.error)) return _broke(e, s.error, now);
        }
        if (now - e.at < (after && s.version ? kAnswerMs : kSilentMs)) return;
        // `update` got lost: again.
        if (e.sends < kSends && !e.d.self) {
            const uint8_t sends = e.sends;
            _to(e, UpdStep::Wait, now);
            e.sends = sends;
            return;
        }
        _broke(e, !after ? kUpdAway : s.error ? s.error : kUpdSilent, now);
    }
};

// ── What the hub shows ───────────────────────────────────────────────────────
struct HubUpdView {
    UpdLook look = UpdLook::None;
    fwver::Version found = {};  // with New or Current

    HubUpdateQueue::State run = HubUpdateQueue::State::Off;
    fwver::Version target = {};
    HubUpdateQueue::Sum sum;
    uint8_t count = 0;
    UpdItem item[HubUpdateQueue::kMax] = {};
    bool selfOld = false;    // this hub runs an older version than HubView::newest
    bool uiMissing = false;  // this hub's own filesystem is still to come

    bool active() const {
        return run == HubUpdateQueue::State::Run || run == HubUpdateQueue::State::Held;
    }
    const UpdItem* find(const uint8_t mac[6]) const {
        for (uint8_t i = 0; i < count; i++)
            if (memcmp(item[i].mac, mac, 6) == 0) return &item[i];
        return nullptr;
    }
};

// Why a device failed, in a few words.
inline const char* updWhy(uint8_t why) {
    using E = fleet::UpdateError;
    switch (why) {
        case (uint8_t)E::NoWifi:
            return "hat kein WLAN gespeichert";
        case (uint8_t)E::WifiFailed:
            return "kam nicht ins WLAN";
        case (uint8_t)E::LowBattery:
            return "Akku zu schwach, erst laden";
        case (uint8_t)E::Lookup:
            return "Internet antwortet nicht";
        case (uint8_t)E::NoFile:
            return "keine Datei für dieses Gerät";
        case (uint8_t)E::Download:
            return "Download abgebrochen";
        case (uint8_t)E::RolledBack:
            return "alte Version läuft wieder";
        case (uint8_t)E::Restarted:
            return "beim Laden neu gestartet";
        case kUpdAway:
            return "nicht erreichbar";
        case kUpdSilent:
            return "hat nicht reagiert";
        case kUpdStuck:
            return "kam nicht weiter";
        default:
            return "abgebrochen";
    }
}

// One device's state in the list.
inline void updItemText(const UpdItem& d, char* out, size_t len) {
    switch (d.step) {
        case UpdStep::Wait:
            snprintf(out, len, "wartet");
            break;
        case UpdStep::Sent:
            snprintf(out, len, "beginnt");
            break;
        case UpdStep::Load:
            if (d.pct)
                snprintf(out, len, "lädt, %u %%", d.pct);
            else
                snprintf(out, len, "lädt");
            break;
        case UpdStep::Trial:
            snprintf(out, len, "startet neu");
            break;
        case UpdStep::Ui:
            snprintf(out, len, "lädt die Weboberfläche");
            break;
        case UpdStep::Pause:
            snprintf(out, len, "gleich noch einmal");
            break;
        case UpdStep::Done:
            snprintf(out, len, d.uiMissing ? "fertig, Weboberfläche fehlt" : "fertig");
            break;
        case UpdStep::Failed:
            snprintf(out, len, "%s", updWhy(d.why));
            break;
    }
}

// "3 von 11 fertig, 3 laden, 1 startet neu, 4 warten"; the parts that are 0
// stay out.
inline void updProgress(const HubUpdateQueue::Sum& s, char* out, size_t len, bool failed = true) {
    size_t l = (size_t)snprintf(out, len, "%u von %u fertig", s.done, s.all);
    auto part = [&](uint8_t n, const char* one, const char* more) {
        if (n && l < len)
            l += (size_t)snprintf(out + l, len - l, ", %u %s", n, n == 1 ? one : more);
    };
    part(s.load, "lädt", "laden");
    part(s.trial, "startet neu", "starten neu");
    part(s.wait, "wartet", "warten");
    if (failed) part(s.failed, "nicht geklappt", "nicht geklappt");
}

// The line under "Nach Updates suchen", and what it means.
struct UpdLookWords {
    char head[36];
    char text[128];
    bool warn;
};
inline void updLookWords(const HubUpdView& u, UpdLookWords& out) {
    // The next look loads it (Updater::lookAsync).
    static const char kUi[] =
        "Die Weboberfläche dieses Hubs fehlt noch. Sie kommt mit der nächsten Suche.";
    out.head[0] = out.text[0] = '\0';
    out.warn = false;
    auto put = [&out](bool warn, const char* head, const char* text) {
        snprintf(out.head, sizeof(out.head), "%s", head);
        snprintf(out.text, sizeof(out.text), "%s", text);
        out.warn = warn;
    };
    switch (u.look) {
        case UpdLook::None:
            return put(
                false, "Noch nicht gesucht",
                u.uiMissing ? kUi : "Der Hub sucht einmal am Tag selbst, sobald er im WLAN ist.");
        case UpdLook::Wifi:
            return put(false, "Verbindet sich mit dem WLAN …", "");
        case UpdLook::Asking:
            return put(false, "Sucht nach Updates …", "");
        case UpdLook::New:
            put(true, "Neue Version", "");
            fwver::format(u.found, out.text, sizeof(out.text));
            return;
        case UpdLook::Current:
            return put(false, "Alles aktuell", "Es gibt keine neuere Version.");
        case UpdLook::NoWifi:
            return put(true, "Kein WLAN", "Zum Suchen braucht der Hub ein WLAN mit Internet.");
        case UpdLook::NoAnswer:
            return put(true, "Nicht erreichbar",
                       "Der Update-Server antwortet nicht. Prüf das WLAN oder such später noch "
                       "einmal.");
        case UpdLook::Dev:
            return put(false, "Eigener Build",
                       "Für diese Firmware gibt es keine Updates zum Laden.");
        case UpdLook::Gone:
            return put(false, "Keine Updates mehr",
                       "Der Test-Build dieser Firmware ist beendet. Neue Versionen kommen über "
                       "USB oder die SD-Karte.");
    }
}

}  // namespace display
