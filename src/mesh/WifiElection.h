#pragma once
#include <Arduino.h>
#include <WiFi.h>

#include <functional>

#include "../config/Config.h"
#include "../logging/Logger.h"
#include "PeerRegistry.h"
#include "SoftAp.h"

// Non-blocking, tick-based replacement for the STA connect loop in
// main.cpp's setupWifi(), so a (possibly long) connection attempt never
// stalls loop() — needed because, unlike at boot, WifiElection drives this
// while the mesh, patterns and web UI are all live.
//
// Mirrors the original retry shape: try each configured network in list
// order (first to last, no "last known good" stickiness — see #323), 3
// attempts of up to 10s each, with a short settle delay between attempts.
// A network the scan does not find gets kNotFoundMax attempts, each over as
// soon as the scan ends.
class WifiConnectAttempt {
   public:
    using DoneCb = std::function<void(bool success)>;

    static constexpr uint8_t kNotFoundMax = 2;
#if FEATURE_GAME
    // A network that refuses the device (wrong password) gets this many
    // attempts, each over as soon as the access point said so.
    static constexpr uint8_t kRefusedMax = 2;

    // How a round over the networks ended (LightWitch #585): of several
    // networks without a connection the one that came closest counts.
    enum class End : uint8_t {
        None,
        Connected,
        NotFound,
        NoAnswer,  // found, but no connection within 10 s
        Refused,
    };
#endif

    bool active() const { return _active; }

    // True once connected while holding the AP open for the user to
    // acknowledge (see the holdApForConfirm parameter to start()) — the
    // radio is already up, just waiting on confirmDisableAp() or the hold
    // timeout, not still trying to connect.
    bool awaitingApConfirm() const { return _active && _phase == Phase::AwaitingConfirm; }

    // No-op if an attempt is already in flight — callers race to "claim" one.
    //
    // holdApForConfirm: on success, don't disable the AP immediately — hold
    // it up (see Phase::AwaitingConfirm) so a client still connected to it
    // can be shown the newly-acquired IP before losing that connection, and
    // require confirmDisableAp() (or kApConfirmHoldMs elapsing) to actually
    // disable it. Used only by WifiElection::connectForConfirm(); every
    // other caller keeps today's immediate-disable behavior.
    void start(DoneCb onDone, bool holdApForConfirm = false) {
        if (_active) return;
        _listen();
        _onDone = onDone;
        _holdApForConfirm = holdApForConfirm;
        _count = Config::wifiCount();
        if (_count == 0) {
            _active = false;
            if (_onDone) _onDone(false);
            return;
        }
        _pinned = _pinNet >= 0 && _pinNet < _count && millis() - _pinAt < kPinMs;
        _netIdx = _pinned ? _pinNet : 0;
        _pinNet = -1;
        _attemptNum = 0;
        _notFound = 0;
#if FEATURE_GAME
        _trialSsid = _trialPass = nullptr;
        _refused = 0;
        _end = End::None;
#endif
        _active = true;
        WiFi.disconnect(false);
        _beginPreDelay(100);
    }

#if FEATURE_GAME
    // Tries this one network, which need not be stored; ssid and pass stay
    // valid until onDone or abort().
    void startWith(const char* ssid, const char* pass, DoneCb onDone) {
        if (_active) return;
        _listen();
        _onDone = onDone;
        _holdApForConfirm = false;
        _count = 1;
        _netIdx = 0;
        _pinned = false;
        _pinNet = -1;
        _attemptNum = 0;
        _notFound = 0;
        _trialSsid = ssid;
        _trialPass = pass;
        _refused = 0;
        _end = End::None;
        _active = true;
        WiFi.disconnect(false);
        _beginPreDelay(100);
    }

    End end() const { return _end; }
    // Called when a round over the stored networks ends.
    void setOnEnd(void (*cb)(End)) { _onEnd = cb; }
#endif

    // A start() within kPinMs first tries network `ssid` at this access
    // point and channel, once, and then runs the usual round.
    void pinNext(const char* ssid, const uint8_t* bssid, uint8_t channel) {
        _pinNet = -1;
        for (uint8_t i = 0; i < Config::wifiCount(); i++) {
            if (strcmp(Config::wifiNetworks()[i].ssid, ssid) == 0) {
                _pinNet = i;
                break;
            }
        }
        memcpy(_pinBssid, bssid, sizeof(_pinBssid));
        _pinChannel = channel;
        _pinAt = millis();
    }

    // Ends an AwaitingConfirm hold early — disables the AP right now instead
    // of waiting for kApConfirmHoldMs. No-op if not currently holding.
    void confirmDisableAp() {
        if (!awaitingApConfirm()) return;
        SoftAp::stopFallback();
        _active = false;
        _onDone = nullptr;
    }

    // Cancels an in-flight attempt without invoking the DoneCb — used when
    // the caller already knows why (e.g. a lower-MAC peer beat us to it) and
    // doesn't want the normal completion handling to also run.
    void abort() {
        if (!_active) return;
        _active = false;
        _onDone = nullptr;
#if FEATURE_GAME
        _trialSsid = _trialPass = nullptr;
#endif
        WiFi.disconnect(false);
        SoftAp::startFallback();
    }

    void tick() {
        if (!_active) return;

        if (_phase == Phase::AwaitingConfirm) {
            if (millis() - _confirmStart >= kApConfirmHoldMs) {
                SoftAp::stopFallback();
                _active = false;
                _onDone = nullptr;
            }
            return;
        }

        if (_phase == Phase::PreDelay) {
            if (millis() - _phaseStart < _preDelayMs) return;
            if (_pinned) {
                Logger::i("[wifi] connecting to %s at %02x:%02x:%02x:%02x:%02x:%02x, channel %u",
                          _ssid(), _pinBssid[0], _pinBssid[1], _pinBssid[2], _pinBssid[3],
                          _pinBssid[4], _pinBssid[5], _pinChannel);
                WiFi.begin(_ssid(), _pass(), _pinChannel, _pinBssid);
            } else {
                WiFi.begin(_ssid(), _pass());
            }
            WiFi.setTxPower(WIFI_TX_POWER);
            _notFoundSeen = _notFoundEvents;
#if FEATURE_GAME
            _refusedSeen = _refusedEvents;
#endif
            _phase = Phase::Connecting;
            _phaseStart = millis();
            return;
        }

        // Phase::Connecting
        if (WiFi.status() == WL_CONNECTED) {
#if FEATURE_GAME
            _end = End::Connected;
            const bool stored = !_trialSsid;
            if (stored && _onEnd) _onEnd(_end);
#else
            const bool stored = true;
#endif
            if (stored && _netIdx != Config::wifiLast()) {
                Config::setWifiLast(_netIdx);
                Config::saveWifi();
            }
            if (_holdApForConfirm) {
                // Deliberately leave _active true and _onDone untouched (no
                // _finish()) — still "active" so a stray second start() is a
                // safe no-op while the user has yet to confirm.
                _phase = Phase::AwaitingConfirm;
                _confirmStart = millis();
                DoneCb cb = _onDone;
                if (cb) cb(true);
                return;
            }
            SoftAp::stopFallback();
            _finish(true);
            return;
        }
        // The scan did not find the network: this attempt is over.
        const bool notFound = _notFoundEvents != _notFoundSeen;
#if FEATURE_GAME
        const bool refused = !notFound && _refusedEvents != _refusedSeen;
#else
        const bool refused = false;
#endif
        if (!notFound && !refused && millis() - _phaseStart < 10000) return;

        if (_pinned) {
            _pinned = false;
            _netIdx = 0;
            _attemptNum = 0;
            WiFi.disconnect(false);
            _beginPreDelay(100);
            return;
        }

        _attemptNum++;
        if (notFound) {
            _notFound++;
            Logger::i("[wifi] %s not found", _ssid());
        }
#if FEATURE_GAME
        if (refused) {
            _refused++;
            Logger::i("[wifi] %s refused this device", _ssid());
        }
        const End how = refused ? End::Refused : notFound ? End::NotFound : End::NoAnswer;
        if (how > _end) _end = how;
        const bool more = _notFound < kNotFoundMax && _refused < kRefusedMax;
#else
        const bool more = _notFound < kNotFoundMax;
#endif
        if (_attemptNum < 3 && more) {
            WiFi.disconnect(false);
            _beginPreDelay(2000);
            return;
        }

        _attemptNum = 0;
        _notFound = 0;
#if FEATURE_GAME
        _refused = 0;
#endif
        _netIdx++;
        if (_netIdx >= _count) {
            _finish(false);
            return;
        }
        WiFi.disconnect(false);
        _beginPreDelay(100);
    }

   private:
    enum class Phase { PreDelay, Connecting, AwaitingConfirm };

    // Battery-safety fallback: disable the AP on its own if the user never
    // confirms (e.g. they closed the tab or walked away).
    static constexpr uint32_t kApConfirmHoldMs = 300000;  // 5 minutes
    static constexpr uint32_t kPinMs = 5000;              // pinNext() holds this long

    bool _active = false;
    Phase _phase = Phase::PreDelay;
    uint32_t _phaseStart = 0;
    uint32_t _preDelayMs = 0;
    bool _holdApForConfirm = false;
    uint32_t _confirmStart = 0;
    uint8_t _count = 0;
    uint8_t _netIdx = 0;
    uint8_t _attemptNum = 0;
    uint8_t _notFound = 0;  // attempts at this network the scan did not find it
    uint32_t _notFoundSeen = 0;
    // Station disconnects for "no access point found", counted by the WiFi
    // event task.
    static inline volatile uint32_t _notFoundEvents = 0;
#if FEATURE_GAME
    uint8_t _refused = 0;  // attempts at this network it refused
    uint32_t _refusedSeen = 0;
    // The same for "wrong password": the access point broke off the
    // handshake.
    static inline volatile uint32_t _refusedEvents = 0;
    End _end = End::None;
    void (*_onEnd)(End) = nullptr;
    // startWith(): the network tried in place of the stored ones
    const char* _trialSsid = nullptr;
    const char* _trialPass = nullptr;
#endif
    DoneCb _onDone;
    // pinNext(): network index (-1 none), access point, channel, time set
    int8_t _pinNet = -1;
    uint8_t _pinBssid[6] = {};
    uint8_t _pinChannel = 0;
    uint32_t _pinAt = 0;
    bool _pinned = false;  // this attempt starts at the pinned access point

#if FEATURE_GAME
    const char* _ssid() const {
        return _trialSsid ? _trialSsid : Config::wifiNetworks()[_netIdx].ssid;
    }
    const char* _pass() const {
        return _trialPass ? _trialPass : Config::wifiNetworks()[_netIdx].password;
    }
#else
    const char* _ssid() const { return Config::wifiNetworks()[_netIdx].ssid; }
    const char* _pass() const { return Config::wifiNetworks()[_netIdx].password; }
#endif

    static void _listen() {
        static bool on = false;
        if (on) return;
        on = true;
        WiFi.onEvent(
            [](arduino_event_id_t, arduino_event_info_t info) {
#if FEATURE_GAME
                switch (info.wifi_sta_disconnected.reason) {
                    // 210: only access points with an older security than
                    // WPA2 have the name.
                    case WIFI_REASON_NO_AP_FOUND:
                    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
                    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
                        _notFoundEvents = _notFoundEvents + 1;
                        return;
                    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
                    case WIFI_REASON_HANDSHAKE_TIMEOUT:
                    case WIFI_REASON_AUTH_FAIL:
                        _refusedEvents = _refusedEvents + 1;
                        return;
                    default:
                        return;
                }
#else
                if (info.wifi_sta_disconnected.reason == WIFI_REASON_NO_AP_FOUND)
                    _notFoundEvents = _notFoundEvents + 1;
#endif
            },
            ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    }

    void _beginPreDelay(uint32_t ms) {
        _preDelayMs = ms;
        _phase = Phase::PreDelay;
        _phaseStart = millis();
    }

    void _finish(bool ok) {
        _active = false;
#if FEATURE_GAME
        if (!ok && !_trialSsid && _onEnd) _onEnd(_end);
        _trialSsid = _trialPass = nullptr;
#endif
        if (!ok) SoftAp::startFallback();
        DoneCb cb = _onDone;
        _onDone = nullptr;
        if (cb) cb(ok);
    }
};

// Elects a single mesh peer to hold the actual WiFi STA connection when
// Config::get().wifiSingleClientMode is enabled, so battery-powered peers can
// skip joining the router entirely (see CLAUDE task: mesh single-client WiFi).
//
// Rule, deliberately simple: every candidate (a device with ≥1 WiFi network
// configured) tries to connect whenever it doesn't know of anyone else being
// connected. Whoever gets there first keeps it — stability wins, not MAC
// order: if another candidate connects while this device is still mid-
// attempt, it just aborts and stands by, regardless of either MAC (see the
// Connecting case in tick()). MAC only comes into play as a last-resort
// tiebreaker for the one case that's genuinely symmetric and would
// otherwise livelock: two candidates who both end up connected at once
// (e.g. both succeeded independently before finding each other in the
// mesh) — there the higher-MAC one yields (see the Connected case), since
// without some deterministic rule both sides would see "someone else is
// also connected" and both disconnect. There's no coordination beyond
// that: no staggered turns, no rank-based waiting. The trade-off is that
// every election event (fresh mesh boot with several candidates, or a
// failover once the current client drops) makes all remaining candidates'
// radios fire up at once instead of one at a time — acceptable for the
// handful of devices a mesh like this has, in exchange for a much
// simpler, easier-to-reason-about state machine.
//
// Once any candidate is confirmed connected (observed via PresenceMsg /
// local WiFi.status()), everyone else stands down to standby (AP-only, no
// STA attempts) until that peer drops off the mesh or loses its connection,
// at which point the same race runs again automatically.
//
// A failed attempt (every configured network exhausted, same one round as
// the original blocking setupWifi() always did) is terminal, not retried —
// this device just goes quiet (State::GaveUp) until something actually
// changes: the mode gets toggled, an OTA request needs the radio, or a peer
// is observed to connect (worth then watching in case *that* connection
// later drops). This mirrors the pre-single-client-mode behavior, where a
// device that couldn't reach any configured network simply stayed on AP
// until manually rebooted, rather than hammering it forever.
class WifiElection {
   public:
    void begin(PeerRegistry* peers) {
        _peers = peers;
        _enterWaiting();
    }

    // Buzzers and hubs (owner, 2026-12-16): WiFi connects only for a
    // temporary connection (update, requestTemporary()), on tryConnect(), and
    // again after a suspend() that ended a connection. A temporary
    // connection ends once released. No single-client election.
    void setTemporaryOnly(bool on) { _temporaryOnly = on; }

    // One round over the stored networks now, unless connected or trying.
    // Returns whether a round started.
    bool tryConnect() {
        if (_otaHold || WiFi.status() == WL_CONNECTED || _attempt.active()) return false;
        if (Config::wifiCount() == 0) return false;
        Logger::i("[wifi] connecting to a stored network");
        _attempt.start([](bool) {});
        return true;
    }

#if FEATURE_GAME
    // The hub's sheet WLAN (LightWitch #585): tries this one network, which
    // need not be stored, in place of a round that runs. ssid and pass stay
    // valid until onDone; a session's suspend() ends the trial without it.
    // False while an update holds the connection.
    bool tryNetwork(const char* ssid, const char* pass, WifiConnectAttempt::DoneCb onDone) {
        if (!stopTrying()) return false;
        _trial = true;
        _attempt.startWith(ssid, pass, [this, onDone](bool ok) {
            _trial = false;
            onDone(ok);
        });
        return true;
    }
    bool trialRunning() const { return _trial && _attempt.active(); }

    // Ends a running round, so the radio is free for a scan. False while an
    // update holds the connection.
    bool stopTrying() {
        if (_otaHold) return false;
        if (_attempt.active()) _attempt.abort();
        _trial = false;
        return true;
    }

    WifiConnectAttempt::End lastEnd() const { return _attempt.end(); }
    void setOnEnd(void (*cb)(WifiConnectAttempt::End)) { _attempt.setOnEnd(cb); }
#endif

    // Fires whenever isAttempting() flips, so the caller can push an
    // immediate update (e.g. over the websocket) instead of waiting for the
    // next presence-driven refresh, which only covers peers, not self.
    void setOnAttemptingChanged(std::function<void()> cb) { _onAttemptingChanged = cb; }

    // Call whenever Config::get().wifiSingleClientMode transitions, so a
    // peer that had the mode turned off remotely (no reboot for it) resumes
    // "everyone connects" immediately instead of being stuck on standby.
    void onPolicyChanged(bool nowEnabled) {
        if (_temporaryOnly) return;
        if (!nowEnabled) {
            if (WiFi.status() != WL_CONNECTED && !_attempt.active()) _attempt.start([](bool) {});
            return;
        }

        // If the mode is re-enabled while a non-OTA background connect from
        // the old "everyone connects" path is still in flight, abort it so we
        // don't finish connecting under the wrong policy and only notice later.
        if (_attempt.active() && !_otaHold) _attempt.abort();
        if (!_otaHold) _enterWaiting();
    }

    // Non-blocking: connects if needed, then invokes onReady once WL_CONNECTED
    // (or once all configured networks were tried and failed — the caller,
    // e.g. Updater, already handles "not connected to WiFi" gracefully).
    // Used for on-demand OTA checks/installs on a peer that is on standby.
    //
    // Important: this only guarantees the connection is up when onReady()
    // runs — it does NOT tear it down right after. Updater's checks/applies
    // run asynchronously and need the radio for their whole duration, so the
    // caller must call releaseTemporary() once it knows the real operation
    // has actually finished (see main.cpp's loop()).
    void requestTemporary(std::function<void()> onReady) {
        if (WiFi.status() == WL_CONNECTED) {
            onReady();
            return;
        }
        if (!_otaHold) _stateBeforeOta = _state;
        // The new callback waits for the next connection, also when the
        // hold already fired for an earlier one.
        _otaConnectedFired = false;
        _otaHold = true;
        // Chain rather than overwrite — a second caller (e.g. a mesh-triggered
        // check arriving alongside a local web request) must still get its
        // callback invoked once the connection settles.
        if (_otaCallback) {
            auto prev = _otaCallback;
            _otaCallback = [prev, onReady]() {
                prev();
                onReady();
            };
        } else {
            _otaCallback = onReady;
        }
        if (!_attempt.active()) _attempt.start([](bool) {});
    }

    // Call once the operation that needed the temporary connection has
    // actually finished (e.g. Updater::status() left Checking/Downloading) —
    // hands the radio back if this device isn't the elected leader. A no-op
    // before onReady() has actually fired (nothing connected yet to release),
    // so it's safe to call speculatively/repeatedly from a status poll.
    void releaseTemporary() {
        if (!_otaHold || !_otaConnectedFired) return;
        bool wasLeader = _stateBeforeOta == State::Connected || _state == State::Connected;
        _otaHold = false;
        _otaConnectedFired = false;
        if (wasLeader) {
            _state = State::Connected;
        } else if (_stateBeforeOta != State::Connecting) {
            if ((Config::get().wifiSingleClientMode || _temporaryOnly) &&
                WiFi.status() == WL_CONNECTED) {
                WiFi.disconnect(false);
                SoftAp::startFallback();
            }
            _state = _stateBeforeOta;
        }
        // else: _stateBeforeOta was Connecting and we didn't end up the
        // leader — the piggybacked attempt's own completion already left
        // _state exactly where it should be (GaveUp or Standby); leave it.
    }

    void tick() {
        // Runs on every exit path (including early returns below) so a
        // start/stop of the connect attempt is always reported exactly once.
        struct AttemptingGuard {
            WifiElection* self;
            bool was;
            ~AttemptingGuard() {
                if (self->_attempt.active() != was && self->_onAttemptingChanged)
                    self->_onAttemptingChanged();
            }
        } guard{this, _attempt.active()};

        _attempt.tick();

        if (_otaHold) {
            if (WiFi.status() == WL_CONNECTED) {
                // Connected — notify the caller(s) exactly once and then
                // just keep holding; releaseTemporary() does the teardown
                // once the real operation is done, not right after this.
                if (!_otaConnectedFired) {
                    _otaConnectedFired = true;
                    std::function<void()> cb = _otaCallback;
                    _otaCallback = nullptr;
                    if (cb) cb();
                }
                return;
            }
            if (!_attempt.active()) {
                // Exhausted every configured network without connecting —
                // nothing to hold onto, so release immediately. Still fire
                // the callback so the caller's own guard (e.g. Updater)
                // reports its normal "not connected to WiFi" failure.
                std::function<void()> cb = _otaCallback;
                _otaCallback = nullptr;
                _otaHold = false;
                _otaConnectedFired = false;
                if (_stateBeforeOta != State::Connecting) _state = _stateBeforeOta;
                if (cb) cb();
                return;
            }
            return;  // let the in-flight attempt finish before anything else runs
        }

        // Default path and buzzers/hubs (setTemporaryOnly): no election.
        if (!Config::get().wifiSingleClientMode || _temporaryOnly) return;
        if (Config::wifiCount() == 0) return;  // not a candidate — nothing to elect

        uint8_t ownMac[6];
        WiFi.macAddress(ownMac);
        bool selfConnected = WiFi.status() == WL_CONNECTED;
        bool anyConnected = selfConnected || _anyPeerConnected();

        switch (_state) {
            case State::Waiting: {
                if (selfConnected) {
                    // Already connected — e.g. the mode was just turned on
                    // while this device had a live connection from before, or
                    // it independently connected before discovering a peer.
                    // Adopt it; the Connected case below yields it to a
                    // lower-MAC peer if one turns out to also be connected.
                    Logger::i(
                        "[wifi-elect] already connected — adopting as this mesh's WiFi client");
                    _state = State::Connected;
                    return;
                }
                if (anyConnected) {
                    Logger::i("[wifi-elect] another candidate connected — standing by");
                    _state = State::Standby;
                    return;
                }
                Logger::i("[wifi-elect] nobody connected — attempting to connect");
                _state = State::Connecting;
                _attempt.start([this](bool ok) { _onAttemptDone(ok); });
                break;
            }
            case State::Connecting:
                if (_anyPeerConnected()) {
                    // Somebody else already made it while we were still
                    // mid-attempt — stability wins here regardless of MAC
                    // (no point finishing just to immediately have to yield):
                    // whoever got there first keeps it, we stand down. This
                    // is still race-safe for a genuine simultaneous start —
                    // neither side sees the other as connected until one of
                    // them actually succeeds, so there's no symmetric case
                    // to break a tie on here (see the Connected case for the
                    // one spot that still needs a MAC-based tiebreaker: both
                    // ending up connected at once).
                    Logger::i(
                        "[wifi-elect] another candidate connected while I was still trying — "
                        "aborting");
                    _attempt.abort();
                    _state = State::Standby;
                }
                break;  // otherwise handled by the DoneCb passed to _attempt.start()
            case State::Connected:
                if (!selfConnected) {
                    Logger::w("[wifi-elect] lost connection — re-electing");
                    _enterWaiting();
                } else if (_lowerMacPeerConnected(ownMac)) {
                    // Two candidates ended up connected at once (e.g. both
                    // connected independently before finding each other in
                    // the mesh) — yield to the lower MAC so the mesh settles
                    // back to exactly one WiFi client.
                    Logger::w("[wifi-elect] a lower-MAC peer is also connected — yielding");
                    WiFi.disconnect(false);
                    SoftAp::startFallback();
                    _state = State::Standby;
                }
                break;
            case State::Standby:
                if (!anyConnected) {
                    Logger::i("[wifi-elect] elected peer went offline — re-electing");
                    _enterWaiting();
                }
                break;
            case State::GaveUp:
                // Passive from here — only reacts to a peer actually
                // succeeding (worth then watching in case it drops again).
                // No self-triggered retry; see class comment for why.
                if (anyConnected) _state = State::Standby;
                break;
        }
    }

    bool isConnected() const { return WiFi.status() == WL_CONNECTED; }

    // A temporary connection (requestTemporary()) is pending or in use, or a
    // trial from the sheet WLAN runs.
#if FEATURE_GAME
    bool holding() const { return _otaHold || trialRunning(); }
#else
    bool holding() const { return _otaHold; }
#endif

    // True while a WifiConnectAttempt is actually in flight (WiFi.begin()
    // issued, waiting on the result) — either this device's own election
    // turn or a temporary OTA connect. Broadcast in PresenceMsg so the
    // device list can show a distinct "connecting…" state. Excludes the
    // AwaitingConfirm hold (see connectForConfirm()) — the radio is already
    // connected by then, just waiting on the user, not still trying.
    bool isAttempting() const { return _attempt.active() && !_attempt.awaitingApConfirm(); }

    // On-demand connect for the web UI's "add network while disconnected"
    // flow (see WebServer.h's POST /api/wifi/add) — holds the AP up on
    // success instead of disabling it immediately, so a client still on the
    // AP can be shown the newly-acquired IP before confirming it's safe to
    // lose that connection (see WifiConnectAttempt's AwaitingConfirm phase).
    //
    // If already connected, onDone(true) fires immediately. No-ops (onDone
    // never called) when a peer already holds the connection under
    // single-client mode — adding a network here shouldn't fight that
    // election — or when _attempt is already claimed by the election itself
    // or an OTA temporary hold; accepted limitation, not resolved here.
    void connectForConfirm(std::function<void(bool)> onDone) {
        if (WiFi.status() == WL_CONNECTED) {
            if (onDone) onDone(true);
            return;
        }
        if (Config::get().wifiSingleClientMode && _state == State::Standby) return;
        if (_attempt.active()) return;
        // In single-client mode, claiming _attempt here bypasses tick()'s own
        // State::Waiting handling (which would otherwise do this same
        // start()+state update) — advance _state ourselves so it doesn't get
        // left stuck at Waiting/GaveUp while a connection this device itself
        // kicked off is actually in flight or succeeds.
        if (Config::get().wifiSingleClientMode) _state = State::Connecting;
        _attempt.start(
            [this, onDone](bool ok) {
                if (Config::get().wifiSingleClientMode) _onAttemptDone(ok);
                if (onDone) onDone(ok);
            },
            /*holdApForConfirm=*/true);
    }

    bool awaitingApConfirm() const { return _attempt.awaitingApConfirm(); }

    void confirmApDisable() { _attempt.confirmDisableAp(); }

    // What this device should advertise as PresenceMsg.wifiConnected — true
    // only when the connection is (or just became, via a piggybacked
    // election attempt) this device's actual standing as the mesh's WiFi
    // client, never for a plain OTA-only hold that's going back to standby
    // once the request is done. Without this, a peer briefly connected only
    // to run an OTA check could make the real leader think a legitimate
    // lower-MAC candidate had shown up and wrongly yield to it (see
    // _lowerMacPeerConnected in tick()). Deliberately not used for this
    // device's own local WiFi.status() display (see WebServer.h) — the user
    // looking at this exact device's own page still wants to see "yes, I'm
    // online right now", even if the rest of the mesh shouldn't treat that
    // connection as anything more than a passing OTA errand.
    bool isAdvertisableConnected() const {
        if (WiFi.status() != WL_CONNECTED) return false;
        if (!_otaHold) return true;
        return _stateBeforeOta == State::Connected || _state == State::Connected;
    }

    // The radio goes to a game-free inactive mode (charging mode, standby,
    // src/fleet/): drop the station connection and any attempt, except a
    // temporary one an update still needs.
    void suspend() {
        if (_otaHold) return;
        _hadWifi = WiFi.status() == WL_CONNECTED || _attempt.active();
        if (_attempt.active()) _attempt.abort();
#if FEATURE_GAME
        _trial = false;
#endif
        if (Config::get().wifiSingleClientMode) _enterWaiting();
        WiFi.disconnect(false);
    }

    // resume(), with the first try at the access point and channel of
    // network `ssid` from before suspend().
    void resumeAt(const char* ssid, const uint8_t* bssid, uint8_t channel) {
        _attempt.pinNext(ssid, bssid, channel);
        if (_temporaryOnly) {
            // The caller knows the connection was there before.
            if (_otaHold) return;
            _hadWifi = false;
            tryConnect();
            return;
        }
        resume();
    }

    // The radio is back from suspend(): connect again the way boot does,
    // without blocking. Single-client mode: the election runs again.
    void resume() {
        if (_otaHold) return;
        const bool had = _hadWifi;
        _hadWifi = false;
        if (_temporaryOnly) {
            if (had) tryConnect();
            return;
        }
        if (Config::get().wifiSingleClientMode) {
            _enterWaiting();
            return;
        }
        if (Config::wifiCount() > 0 && WiFi.status() != WL_CONNECTED && !_attempt.active())
            _attempt.start([](bool) {});
    }

    // Manual nudge — e.g. a "retry WiFi" UI button — for a device stuck in
    // GaveUp (or just idling in Standby/Waiting) to take a fresh, single-
    // round shot right now instead of waiting for the mode to be toggled.
    // No-op while already Connecting or Connected: nothing to retry, and
    // resetting mid-attempt would desync _state from the still-running
    // WifiConnectAttempt.
    void retryNow() {
        if (_state == State::Connecting || _state == State::Connected) return;
        Logger::i("[wifi-elect] manual retry requested");
        _enterWaiting();
    }

   private:
    enum class State { Waiting, Connecting, Connected, Standby, GaveUp };

    PeerRegistry* _peers = nullptr;
    State _state = State::Waiting;
    WifiConnectAttempt _attempt;

    bool _temporaryOnly = false;
    bool _hadWifi = false;  // the last suspend() ended a connection or an attempt
    bool _otaHold = false;
#if FEATURE_GAME
    bool _trial = false;
#endif
    bool _otaConnectedFired = false;
    State _stateBeforeOta = State::Waiting;
    std::function<void()> _otaCallback;
    std::function<void()> _onAttemptingChanged;

    void _enterWaiting() { _state = State::Waiting; }

    void _onAttemptDone(bool ok) {
        if (ok) {
            Logger::i("[wifi-elect] connected — acting as the mesh's WiFi client");
            _state = State::Connected;
            return;
        }
        Logger::w(
            "[wifi-elect] failed to connect (all configured networks exhausted) — giving up until "
            "something changes");
        _state = State::GaveUp;
    }

    // Excludes self on purpose — callers combine this with their own
    // WiFi.status() check so they can tell "I'm the one connected" apart
    // from "a peer is", which need different reactions (adopt vs. stand by).
    bool _anyPeerConnected() const {
        if (!_peers) return false;
        for (auto& p : *_peers)
            if (p.active && p.online() && p.wifiConnected) return true;
        return false;
    }

    bool _lowerMacPeerConnected(const uint8_t* ownMac) const {
        if (!_peers) return false;
        for (auto& p : *_peers)
            if (p.active && p.online() && p.wifiConnected && memcmp(p.mac, ownMac, 6) < 0)
                return true;
        return false;
    }
};
