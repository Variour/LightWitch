#pragma once
// The work behind the hub's sheet WLAN (LightWitch #585, HubWlan.h): scans for
// networks, tries the one typed, looks whether the internet answers, hands
// the list to the devices and again to those that were off. All of it
// outside a session. Runs in the loop; only the look at the internet has a
// task of its own for a few seconds, since a name lookup blocks. Passwords
// stay in this object until the trial ended and go to no log.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "../config/Config.h"
#include "../fleet/FleetManager.h"
#include "../fleet/WifiStore.h"
#include "../logging/Logger.h"
#include "../mesh/ChannelManager.h"
#include "../mesh/WifiElection.h"
#include "../update/Updater.h"
#include "HubWlan.h"

namespace display {

static_assert(HubWlanView::kNets == MAX_WIFI_NETWORKS, "every stored network has its row");

class HubWlanJob {
   public:
    void begin(WifiElection* wifi, ChannelManager* channels, FleetManager* fleet,
               fleet::WifiStore* store, const uint8_t ownMac[6]) {
        _wifi = wifi;
        _channels = channels;
        _fleet = fleet;
        _store = store;
        memcpy(_own, ownMac, 6);
    }

    const HubWlanView& view() const { return _v; }

    // The radio is away from the hub's channel for a scan.
    bool scanning() const { return _v.scan == HubWlanView::Scan::Running; }
    // A scan, a trial or the look at the internet has the connection.
    bool busy() const { return scanning() || _probing || _v.trial == HubWlanView::Trial::Running; }

    // HubCmd Wlan. ssid, pass: with WlanAct::Try; pass is wiped here.
    void command(WlanAct act, uint16_t b, const char* ssid, char* pass, uint32_t now) {
        if (_session && act != WlanAct::Discard) return;
        switch (act) {
            case WlanAct::Look:
                if (_v.net == HubWlanView::Net::Unknown || now - _probedAt >= kProbeAgainMs)
                    _wantProbe = true;
                return;
            case WlanAct::Scan:
                if (scanning()) return;
                _v.scan = HubWlanView::Scan::Running;
                _v.seenCount = 0;
                _scanFrom = now;
                _scanOut = false;
                return;
            case WlanAct::Try:
                strlcpy(_ssid, ssid, sizeof(_ssid));
                strlcpy(_pass, pass, sizeof(_pass));
                memset(pass, 0, strlen(pass));
                _keep = true;
                return _try(now);
            case WlanAct::Use:
                if (b >= Config::wifiCount()) return;
                strlcpy(_ssid, Config::wifiNetworks()[b].ssid, sizeof(_ssid));
                strlcpy(_pass, Config::wifiNetworks()[b].password, sizeof(_pass));
                _keep = false;
                return _try(now);
            case WlanAct::Keep:
                if (_v.trial == HubWlanView::Trial::NotFound ||
                    _v.trial == HubWlanView::Trial::NoAnswer) {
                    if (_keep) _storeTried();
                    _discard();
                }
                return;
            case WlanAct::Forget: {
                if (b >= Config::wifiCount()) return;
                char name[sizeof(WifiNetwork::ssid)];
                strlcpy(name, Config::wifiNetworks()[b].ssid, sizeof(name));
                if (_wifi->isAttempting()) _wifi->stopTrying();
                Config::deleteWifiNetwork(name);
                if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == name) WiFi.disconnect(false);
                _store->check();
                _fillAt = 0;
                Logger::i("[wifi] a network deleted at the hub");
                return;
            }
            case WlanAct::Give:
                _store->give(now);
                return;
            case WlanAct::Discard:
                if (_v.trial != HubWlanView::Trial::Running) _discard();
                return;
        }
    }

    void tick(bool session, uint32_t now) {
        _session = _v.session = session;
        _tickScan(now);
        _tickTrial(now);
        _tickProbe(now);
        _tickAgain(now);
        if (_fillAt == 0 || now - _fillAt >= kFillMs) _fill(now);
    }

    // Whether a device in reach reports this tag (WifiStore::Io).
    bool tagUsed(uint8_t tag) const {
        for (uint16_t i = 0; i < fleet::kMaxFleetDevices; i++)
            if (const fleet::FleetTable::Entry* e = _fleet->table().at(i))
                if (e->st.wifiTag == tag) return true;
        return false;
    }

   private:
    static constexpr uint32_t kFillMs = 250;
    static constexpr uint32_t kScanRetryMs = 250;   // while a broken off connect settles
    static constexpr uint32_t kScanStartMs = 3000;  // no start within this time: failed
    static constexpr uint32_t kScanMaxMs = 12000;
    static constexpr uint32_t kDwellMs = 120;  // per channel
    static constexpr uint32_t kTrialHoldMs = 300000;
    static constexpr uint32_t kMovedMs = 60000;  // until the devices found the hub again
    static constexpr uint32_t kProbeAgainMs = 60000;
    static constexpr uint32_t kAgainMs = 2000;
    static constexpr uint32_t kHeardMs = 45000;  // one FleetStatus and a half
    static constexpr uint32_t kProbeStack = 5120;
    static constexpr uint32_t kProbeWaitMs = 4000;
    static constexpr const char* kProbeHost = "api.github.com";  // as Updater

    WifiElection* _wifi = nullptr;
    ChannelManager* _channels = nullptr;
    FleetManager* _fleet = nullptr;
    fleet::WifiStore* _store = nullptr;
    uint8_t _own[6] = {};
    HubWlanView _v;
    bool _session = false;
    uint32_t _fillAt = 0;

    uint32_t _scanFrom = 0, _scanTryAt = 0;
    bool _scanOut = false;  // the driver scans

    char _ssid[33] = {};
    char _pass[64] = {};
    bool _keep = false;     // a typed network: stored when it works
    bool _hadLink = false;  // connected before the trial
    uint8_t _fromCh = 0;    // the hub's channel before it
    uint32_t _movedAt = 0;
    volatile uint8_t _end = 0;  // the trial's end: 1 connected, 2 not
    uint32_t _endAt = 0;

    bool _wantProbe = false;
    uint32_t _probedAt = 0;
    volatile bool _probing = false;
    volatile uint8_t _probeEnd = 0;  // HubWlanView::Net, 0 = none yet
    char _head[512] = {};            // the answer, for the task

    WlanAgain _again;
    uint8_t _againTag = 0;
    uint32_t _againAt = 0;

    // The radio back on the hub's channel at once; a connection holds its own.
    void _home() {
        if (WiFi.status() == WL_CONNECTED) return;
        if (const uint8_t ch = _channels->lockedChannel())
            esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    }

    // ── Scan ─────────────────────────────────────────────────────────────────
    void _tickScan(uint32_t now) {
        if (!scanning()) return;
        if (_session) return _scanEnd(HubWlanView::Scan::Idle);
        if (!_scanOut) {
            if (now - _scanTryAt < kScanRetryMs) return;
            _scanTryAt = now;
            // Free the radio of a round over the stored networks; an
            // update's connection stays.
            if (!_wifi->stopTrying()) return _scanEnd(HubWlanView::Scan::Failed);
            WiFi.scanDelete();
            if (WiFi.scanNetworks(true, false, false, kDwellMs) != WIFI_SCAN_FAILED) {
                _scanOut = true;
                _scanFrom = now;
            } else if (now - _scanFrom >= kScanStartMs) {
                _scanEnd(HubWlanView::Scan::Failed);
            }
            return;
        }
        const int16_t n = WiFi.scanComplete();
        if (n == WIFI_SCAN_RUNNING && now - _scanFrom < kScanMaxMs) return;
        _home();
        if (n < 0) return _scanEnd(HubWlanView::Scan::Failed);
        for (int16_t i = 0; i < n && i < 256; i++)
            wlanAdd(_v, WiFi.SSID((uint8_t)i).c_str(), (int8_t)WiFi.RSSI((uint8_t)i),
                    _lock((wifi_auth_mode_t)WiFi.encryptionType((uint8_t)i)));
        Logger::i("[wifi] scan: %d access points, %u networks", n, _v.seenCount);
        _scanEnd(HubWlanView::Scan::Done);
    }

    void _scanEnd(HubWlanView::Scan how) {
        if (_scanOut) {
            if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) esp_wifi_scan_stop();
            WiFi.scanDelete();
            _home();
        }
        _scanOut = false;
        _v.scan = how;
    }

    static WlanSeen::Lock _lock(wifi_auth_mode_t m) {
        switch (m) {
            case WIFI_AUTH_OPEN:
            case WIFI_AUTH_OWE:
                return WlanSeen::Lock::Open;
            case WIFI_AUTH_WEP:
            case WIFI_AUTH_WPA_PSK:
                return WlanSeen::Lock::Old;
            case WIFI_AUTH_WPA2_ENTERPRISE:
            case WIFI_AUTH_WPA3_ENTERPRISE:
            case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
            case WIFI_AUTH_WPA_ENTERPRISE:
            case WIFI_AUTH_WPA3_ENT_192:
                return WlanSeen::Lock::Login;
            default:
                return WlanSeen::Lock::Locked;
        }
    }

    // ── Trial ────────────────────────────────────────────────────────────────
    void _try(uint32_t now) {
        if (scanning()) _scanEnd(HubWlanView::Scan::Idle);
        strlcpy(_v.trialName, _ssid, sizeof(_v.trialName));
        // A second try keeps the first one's answer: the trial that runs now
        // broke the connection off already.
        if (_v.trial != HubWlanView::Trial::Running) {
            _hadLink = WiFi.status() == WL_CONNECTED;
            _fromCh = _channels->lockedChannel();
        }
        _v.moved = false;
        _end = 0;
        _v.net = HubWlanView::Net::Unknown;
        const bool on = _wifi->tryNetwork(_ssid, _pass, [this](bool ok) { _end = ok ? 1 : 2; });
        _v.trial = on ? HubWlanView::Trial::Running : HubWlanView::Trial::Stopped;
        _endAt = now;
        if (!on) _wipe();
    }

    void _tickTrial(uint32_t now) {
        using T = HubWlanView::Trial;
        if (_v.trial != T::Running) {
            // A result nobody looked at: its password goes.
            if (_v.trial != T::None && now - _endAt >= kTrialHoldMs) _discard();
            return;
        }
        if (!_end && _wifi->trialRunning()) return;
        _endAt = now;
        if (_end == 1) {
            if (_keep) _storeTried();
            _noteLast();
            _store->noteTry(fleet::WifiState::Connected);
            _wipe();
            _v.trial = T::Works;
            // The devices follow the hub to another channel (HubSeek.h).
            _v.moved = _fromCh && (uint8_t)WiFi.channel() != _fromCh;
            _movedAt = now;
            _wantProbe = true;
            _fillAt = 0;
            return;
        }
        if (_end == 0) {  // a session or an update took the radio
            _wipe();
            _v.trial = T::Stopped;
            return;
        }
        using End = WifiConnectAttempt::End;
        const End e = _wifi->lastEnd();
        _v.trial = e == End::Refused ? T::Refused : e == End::NotFound ? T::NotFound : T::NoAnswer;
        // Only a network that may be elsewhere can still be stored (Keep).
        if (_v.trial == T::Refused || !_keep) _wipe();
        _home();
        if (_hadLink) _wifi->tryConnect();
    }

    // The network tried into the hub's list: in its place when it is stored,
    // else first; of five stored ones the last goes.
    void _storeTried() {
        WifiNetwork nets[MAX_WIFI_NETWORKS];
        uint8_t n = Config::wifiCount();
        int8_t at = -1;
        for (uint8_t i = 0; i < n; i++) {
            nets[i] = Config::wifiNetworks()[i];
            if (strcmp(nets[i].ssid, _ssid) == 0) at = (int8_t)i;
        }
        if (at < 0) {
            if (n < MAX_WIFI_NETWORKS) n++;
            for (uint8_t i = (uint8_t)(n - 1); i > 0; i--) nets[i] = nets[i - 1];
            at = 0;
        }
        nets[at] = WifiNetwork{};
        strlcpy(nets[at].ssid, _ssid, sizeof(nets[at].ssid));
        strlcpy(nets[at].password, _pass, sizeof(nets[at].password));
        if (!Config::replaceWifiNetworks(nets, n))
            Logger::e("[wifi] the network could not be stored");
        else
            Logger::i("[wifi] a network stored at the hub");
        memset((void*)nets, 0, sizeof(nets));
        _store->check();
        _fillAt = 0;
    }

    // The network in use, as a round over the stored ones notes it.
    void _noteLast() {
        for (uint8_t i = 0; i < Config::wifiCount(); i++) {
            if (strcmp(Config::wifiNetworks()[i].ssid, _ssid) != 0) continue;
            if (i == Config::wifiLast()) return;
            Config::setWifiLast(i);
            Config::saveWifi();
            return;
        }
    }

    void _wipe() {
        memset(_pass, 0, sizeof(_pass));
        _keep = false;
    }
    void _discard() {
        _wipe();
        _v.trial = HubWlanView::Trial::None;
        _v.trialName[0] = '\0';
    }

    // ── Internet ─────────────────────────────────────────────────────────────
    void _tickProbe(uint32_t now) {
        if (_probing) return;
        if (_probeEnd) {
            // The answer of a connection that is gone says nothing.
            if (_v.net == HubWlanView::Net::Checking) _v.net = (HubWlanView::Net)_probeEnd;
            _probeEnd = 0;
            _probedAt = now;
        }
        if (!_wantProbe || _session || WiFi.status() != WL_CONNECTED || _channels->wifiParked())
            return;
        // An update has the memory and the connection to itself.
        const Updater::State u = Updater::status().state;
        if ((u != Updater::State::Idle && u != Updater::State::Error) || Updater::lookBusy())
            return;
        _wantProbe = false;
        _probing = true;
        _v.net = HubWlanView::Net::Checking;
        if (xTaskCreate(_probeTask, "wlan_look", kProbeStack, this, 1, nullptr) != pdPASS) {
            _probing = false;
            _v.net = HubWlanView::Net::Unknown;
            _probedAt = now;
        }
    }

    static void _probeTask(void* p) {
        HubWlanJob* self = (HubWlanJob*)p;
        self->_probeEnd = (uint8_t)self->_probe();
        self->_probing = false;
        vTaskDelete(nullptr);
    }

    // Asks the server the updates come from, without TLS (wlanNet()).
    HubWlanView::Net _probe() {
        int status = 0;
        char where[96] = "";
        {
            WiFiClient c;
            if (c.connect(kProbeHost, 80, kProbeWaitMs)) {
                c.printf(
                    "HEAD / HTTP/1.1\r\nHost: %s\r\nUser-Agent: LightWitch\r\n"
                    "Connection: close\r\n\r\n",
                    kProbeHost);
                size_t n = 0;
                const uint32_t from = millis();
                while (millis() - from < kProbeWaitMs && n + 1 < sizeof(_head)) {
                    const int got =
                        c.available() ? c.read((uint8_t*)_head + n, sizeof(_head) - 1 - n) : 0;
                    if (got > 0) {
                        n += (size_t)got;
                        _head[n] = '\0';
                        if (strstr(_head, "\r\n\r\n")) break;
                    } else if (!c.connected()) {
                        break;
                    } else {
                        delay(20);
                    }
                }
                _head[n] = '\0';
                status = wlanHttpHead(_head, where, sizeof(where));
            }
            c.stop();
        }
        bool https = false;
        if (status == 0) {
            WiFiClient c;
            https = c.connect(kProbeHost, 443, kProbeWaitMs);
            c.stop();
        }
        const HubWlanView::Net net = wlanNet(status, where, https);
        Logger::i("[wifi] internet: %s (HTTP %d)",
                  net == HubWlanView::Net::Yes      ? "yes"
                  : net == HubWlanView::Net::Portal ? "login page"
                                                    : "no",
                  status);
        return net;
    }

    // ── Devices that were off ────────────────────────────────────────────────
    void _tickAgain(uint32_t now) {
        if ((int32_t)(now - _againAt) < 0) return;
        _againAt = now + kAgainMs;
        if (_store->tag() != _againTag) {
            _againTag = _store->tag();
            _again.reset();
        }
        if (_session || !_store->shared() || scanning() || _wifi->isAttempting()) return;
        if (_store->giving()) {
            _againAt = now + 5000;  // those that store it now still report it
            return;
        }
        bool out = false;
        for (uint8_t pass = 0; pass < 2; pass++) {
            for (uint16_t i = 0; i < fleet::kMaxFleetDevices; i++) {
                const fleet::FleetTable::Entry* e = _fleet->table().at(i);
                if (!e || memcmp(e->mac, _own, 6) == 0 || !e->wifiReported()) continue;
                if (e->st.wifiTag == _againTag || now - e->heardMs >= kHeardMs) continue;
                if (pass == 0)
                    out = out || _again.due(e->mac, e->heardMs, now);
                else
                    _again.sent(e->mac, now);  // the frames reach every one of them
            }
            if (!out) return;
        }
        _store->again(now);
    }

    void _fill(uint32_t now) {
        _fillAt = now ? now : 1;
        _v.stored = Config::wifiCount();
        for (uint8_t i = 0; i < HubWlanView::kNets; i++)
            strlcpy(_v.names[i], i < _v.stored ? Config::wifiNetworks()[i].ssid : "",
                    sizeof(_v.names[i]));
        const bool on = WiFi.status() == WL_CONNECTED;
        _v.link = on                      ? HubWlanView::Link::On
                  : _wifi->isAttempting() ? HubWlanView::Link::Trying
                                          : HubWlanView::Link::Off;
        strlcpy(_v.now, on ? WiFi.SSID().c_str() : "", sizeof(_v.now));
        _v.channel = on ? (uint8_t)WiFi.channel() : 0;
        if (!on) _v.net = HubWlanView::Net::Unknown;
        _v.last = _store->state();
        _v.tag = _store->tag();
        _v.shared = _store->shared();
        _v.giving = _store->giving();
        _v.follows = _channels->followsHub();
        if (!on || now - _movedAt >= kMovedMs) _v.moved = false;
    }
};

}  // namespace display
