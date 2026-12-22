#pragma once
// The work behind the hub's updates (HubUpdate.h, docs/hub.md, "Update over
// the internet"): looks for a new version once a day while the hub is in a
// WiFi anyway, and runs the queue that sends `update` to the devices, three
// at a time, and to itself last. Runs in the loop; the look has a task of its
// own in the Updater. The queue lives in NVS too: the hub restarts for its
// own update.
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>

#include "../config/Identity.h"
#include "../fleet/FleetManager.h"
#include "../logging/Logger.h"
#include "../mesh/WifiElection.h"
#include "../update/Updater.h"
#include "HubDevices.h"
#include "HubUpdate.h"
#include "HubView.h"

namespace display {

static_assert(HubUpdateQueue::kMax >= HubView::kMaxDevs + 1, "every device has its place");

class HubUpdateJob {
   public:
    void begin(WifiElection* wifi, FleetManager* fleet, HubDevices* devices, const uint8_t own[6],
               uint32_t now) {
        _wifi = wifi;
        _fleet = fleet;
        _devices = devices;
        memcpy(_own, own, 6);
        _hasSource = updSource(caps::own().fw, _tag, sizeof(_tag)) != nullptr;
        _load(now);
    }

    const HubUpdView& view() const { return _v; }

    // The commands of the sheet Firmware and Alle aktualisieren; outside a
    // session, on the main hub.
    void command(HubCmd::Kind k, const HubView& v, uint32_t now) {
        switch (k) {
            case HubCmd::Kind::UpdateAll:
                if (!v.session) _start(v, now);
                return;
            case HubCmd::Kind::UpdLook:
                if (!v.session) _search(v, now);
                return;
            case HubCmd::Kind::UpdAgain:
                if (v.session) return;
                if (_q.state() == HubUpdateQueue::State::Broken) {
                    _q.resume(now);
                    _connect(v, now);
                } else if (_q.again(now)) {
                    _connect(v, now);
                }
                return;
            case HubCmd::Kind::UpdStop:
                Logger::i("[hub] updates stopped");
                _q.stop();
                return;
            default:
                return;
        }
    }

    // held: a session has the radio. busy: something else needs it or the
    // memory (a WiFi scan, a reset of the hub).
    void tick(const HubView& v, bool held, bool busy, uint32_t now) {
        // The start for the hub's own update only shows where it stands.
        if (!_fleet->updateBoot()) {
            _tickLook(v, held, busy || _q.active(), now);
            _tickQueue(v, held, now);
            if (_q.storeGen() != _storedGen) _store();
        }
        _devices->setFound(_v.look == UpdLook::New ? &_v.found : nullptr);
        _v.selfOld = _selfOld(v);
        _v.uiMissing = Updater::webUiMissing();
        _v.run = _q.state();
        _v.target = _q.target();
        _v.sum = _q.sum();
        _v.count = _q.count();
        for (uint8_t i = 0; i < _v.count; i++) _v.item[i] = _q.item(i);
        for (uint8_t i = _v.count; i < HubUpdateQueue::kMax; i++) _v.item[i] = UpdItem{};
    }

   private:
    using Mac = uint8_t[6];
    static constexpr const char* kNs = "hubupd";
    static constexpr const char* kKey = "q";
    static constexpr uint32_t kWifiMs = 40000;     // one round over the stored networks
    static constexpr uint32_t kJoinMs = 2000;      // latecomers looked for
    static constexpr uint32_t kUpSettleMs = 3000;  // after a connect, before the look

    WifiElection* _wifi = nullptr;
    FleetManager* _fleet = nullptr;
    HubDevices* _devices = nullptr;
    uint8_t _own[6] = {};
    char _tag[16] = {};
    bool _hasSource = false;
    HubUpdView _v;

    UpdLookTimer _timer;
    bool _asked = false;    // the look that runs came from the button
    bool _running = false;  // a look of ours is out
    uint32_t _wifiFrom = 0, _upAt = 0;

    HubUpdateQueue _q;
    uint16_t _storedGen = 0;
    uint32_t _joinAt = 0;
    bool _wait = false;  // the queue waits for the hub's WiFi
    uint32_t _waitFrom = 0;

    static bool _up() { return WiFi.status() == WL_CONNECTED; }

    // This hub is behind the newest version, from its own source only: a PR
    // build stays with its PR.
    static bool _selfOld(const HubView& v) {
        const fwver::Version& own = caps::own().fw;
        char a[16], b[16];
        const char* mine = updSource(own, a, sizeof(a));
        const char* its = updSource(v.newest, b, sizeof(b));
        return mine && its && strcmp(mine, its) == 0 && fwver::compare(own, v.newest) < 0;
    }

    // ── The look ─────────────────────────────────────────────────────────────
    void _search(const HubView& v, uint32_t now) {
        if (updLooks(_v.look)) return;
        if (!_hasSource) {
            _v.look = UpdLook::Dev;
            return;
        }
        _asked = true;
        if (_up()) return _ask(now);
        // One round over the stored networks first.
        if (v.wlan && v.wlan->stored && !v.wlan->follows &&
            (_wifi->isAttempting() || _wifi->tryConnect())) {
            _v.look = UpdLook::Wifi;
            _wifiFrom = now;
            _upAt = 0;
            return;
        }
        _v.look = UpdLook::NoWifi;
    }
    void _ask(uint32_t now) {
        if (_asked) _v.look = UpdLook::Asking;
        _running = Updater::lookAsync(_tag);
        if (!_running) _end(UpdLook::NoAnswer, now);
    }
    // A look that failed by itself changes nothing on the screen.
    void _end(UpdLook l, uint32_t now) {
        _timer.done(l == UpdLook::New || l == UpdLook::Current, now);
        if (_asked || l == UpdLook::New || l == UpdLook::Current) _v.look = l;
        _asked = _running = false;
    }
    void _tickLook(const HubView& v, bool held, bool busy, uint32_t now) {
        if (_running) {
            const Updater::Look l = Updater::look();
            if (l == Updater::Look::Running) return;
            fwver::Version found = {};
            const UpdLook r = l == Updater::Look::Found
                                  ? updFound(caps::own().fw, Updater::lookVersion(), found)
                              : l == Updater::Look::Gone ? UpdLook::Gone
                                                         : UpdLook::NoAnswer;
            if (r == UpdLook::New || r == UpdLook::Current) _v.found = found;
            return _end(r, now);
        }
        if (_v.look == UpdLook::Wifi) {
            if (held) return _end(UpdLook::NoWifi, now);
            if (_up()) {
                if (!_upAt) _upAt = now ? now : 1;
                if (now - _upAt >= kUpSettleMs) _ask(now);
            } else if (now - _wifiFrom >= kWifiMs ||
                       (now - _wifiFrom >= kUpSettleMs && !_wifi->isAttempting())) {
                _end(UpdLook::NoWifi, now);
            }
            return;
        }
        const Updater::State u = Updater::status().state;
        const bool free = !held && !busy && v.role != game::kHubRoleTutor &&
                          !_fleet->updateRunning() && !_fleet->channelSweep() &&
                          !_wifi->holding() && !Updater::lookBusy() &&
                          (u == Updater::State::Idle || u == Updater::State::Error);
        if (_hasSource && _timer.due(_up(), free, now)) _ask(now);
    }

    // ── The queue ────────────────────────────────────────────────────────────
    static bool _canFetch(const fwver::Version& v) {
        const fwver::Channel c = fwver::channelOf(v);
        return c == fwver::Channel::Release || c == fwver::Channel::Pr;
    }

    void _start(const HubView& v, uint32_t now) {
        if (!_canFetch(v.newest)) return;
        if (!_q.active()) {
            _q.start(v.newest, now);
            _connect(v, now);
        }
        _join(v, true, now);
        if (!_q.count()) return _q.stop();
        char t[24];
        Logger::i("[hub] update to %s: %u in the queue", fwver::format(_q.target(), t, sizeof(t)),
                  _q.count());
    }

    // The devices load over the WiFi of this place: on its channel the hub
    // hears how far they are.
    void _connect(const HubView& v, uint32_t now) {
        _wait = !_up() && v.wlan && v.wlan->stored && !v.wlan->follows;
        if (_wait) _wifi->tryConnect();
        _waitFrom = now;
    }

    // Every outdated device in reach; all: also those that lack only their
    // web interface, and this hub.
    void _join(const HubView& v, bool all, uint32_t now) {
        for (uint8_t i = 0; i < v.devCount + v.hubCount; i++) {
            const HubDev& d = i < v.devCount ? v.dev[i] : v.hubs[i - v.devCount];
            if (d.state == HubDev::State::Gone || d.state == HubDev::State::Elsewhere) continue;
            if (d.reported && fwver::compare(d.ident.fw, _q.target()) < 0)
                _q.add(d.mac, false, false, now);
            else if (all && d.reported && d.uiMissing)
                _q.add(d.mac, false, true, now);
        }
        if (all && _v.selfOld) _q.add(_own, true, false, now);
    }

    void _tickQueue(const HubView& v, bool held, uint32_t now) {
        if (!_q.active()) return;
        if (_wait && !held) {
            if (!_up() && now - _waitFrom < kWifiMs &&
                (now - _waitFrom < kUpSettleMs || _wifi->isAttempting()))
                return;
            _wait = false;
        }
        if (!held && now - _joinAt >= kJoinMs) {
            _joinAt = now;
            _join(v, false, now);
        }
        const fwver::Version& to = _q.target();
        const bool pr = fwver::channelOf(to) == fwver::Channel::Pr;
        const fleet::Source src = pr ? fleet::Source::Pr : fleet::Source::Release;
        const uint16_t number = pr ? to.pr : 0;
        const HubUpdateQueue::State was = _q.state();
        _q.tick(
            held,
            [&](const uint8_t* mac, UpdSeen& s) {
                if (memcmp(mac, _own, 6) != 0) return _devices->updSeen(mac, to, s);
                s.known = true;
                // A look that runs ends first.
                s.version = !Updater::lookBusy();
                s.heardMs = now;
                s.update = (uint8_t)_fleet->updateState();
                s.error = (uint8_t)_fleet->updateError();
                s.lowBattery = Updater::startBlockReason() != nullptr;
                s.newest = fwver::compare(caps::own().fw, to) >= 0;
            },
            [&](const Mac* macs, uint8_t count) {
                return _fleet->command(fleet::Op::Update, (uint8_t)src, number, macs, count, now);
            },
            [&]() {
                _store();  // the hub restarts for it
                return _fleet->updateSelf(src, number);
            },
            now);
        if (_q.state() == HubUpdateQueue::State::Over && was != _q.state()) {
            char t[96];
            updProgress(_q.sum(), t, sizeof(t));
            Logger::i("[hub] updates over: %s", t);
        }
    }

    void _store() {
        _storedGen = _q.storeGen();
        Preferences p;
        if (!p.begin(kNs, false)) return;
        if (_q.state() == HubUpdateQueue::State::Off) {
            if (p.isKey(kKey)) p.remove(kKey);
        } else {
            uint8_t b[HubUpdateQueue::kStoreMax];
            const size_t n = _q.store(b);
            if (p.putBytes(kKey, b, n) != n) Logger::e("[hub] update queue not stored");
        }
        p.end();
    }
    void _load(uint32_t now) {
        Preferences p;
        if (!p.begin(kNs, true)) return;
        uint8_t b[HubUpdateQueue::kStoreMax];
        const size_t n = p.isKey(kKey) ? p.getBytes(kKey, b, sizeof(b)) : 0;
        p.end();
        if (!n) return;
        // Goes on by itself after a restart the hub made, as for its own
        // update; after a crash or switched off the button does it.
        const bool on = esp_reset_reason() == ESP_RST_SW ||
                        _fleet->updateError() == fleet::UpdateError::RolledBack;
        if (_q.load(b, n, !on, now)) {
            Logger::i("[hub] update queue: %u devices, %s", _q.count(),
                      on ? "goes on" : "broken off, waits for the button");
            _storedGen = _q.storeGen();
        }
    }
};

}  // namespace display
