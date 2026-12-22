#pragma once
// The WiFi list of this device beside Config: which list it is (the tag and
// rev of core/WifiShare.h), how the last try to join ended, taking a list a
// hub hands out and, on a hub, handing its own out (LightWitch #585,
// docs/protocol.md, "WiFi list for every device"). Runs in the loop. Never
// logs a password or shows one.
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include <new>

#include "../config/Config.h"
#include "../core/WifiShare.h"
#include "../logging/Logger.h"
#include "FleetTypes.h"

namespace fleet {

static_assert(core::wifishare::kNetsMax == MAX_WIFI_NETWORKS, "one list, one length");

// Handing out: the whole list every kWifiGiveMs, for 10 s after a tap and
// four times for a device that was off before.
static constexpr uint32_t kWifiGiveMs = 500;
static constexpr uint8_t kWifiGiveCount = 20;
static constexpr uint8_t kWifiAgainCount = 4;
// Devices store the list spread over this time: the flash and the FleetStatus
// that follows do not come from all at once.
static constexpr uint32_t kWifiTakeMaxMs = 800;
static constexpr uint32_t kWifiCheckMs = 1000;
static constexpr uint32_t kWifiAnswerMs = 3000;  // at most one answer in this time

class WifiStore {
   public:
    struct Io {
        // Sends a sealed frame of core kind 11 (core::Manager::sendWifi).
        bool (*send)(uint8_t flags, const uint8_t* body, size_t len) = nullptr;
        // In a game session: frames are left alone, nothing goes out.
        bool (*session)() = nullptr;
        // WiFi is being tried or an update runs: a list waits, on both ends.
        bool (*busy)() = nullptr;
        // This device is a hub: a network entered here stays until someone
        // taps "An alle Geräte geben" at a hub.
        bool hub = false;
        // A device in reach reports this tag: no new list gets it.
        bool (*tagUsed)(uint8_t tag) = nullptr;
    };

    void begin(const Io& io) {
        _io = io;
        _prefs.begin("wifishare", false);
        _rev = _prefs.getUInt("rev", 0);
        _givenTag = _prefs.getUChar("tag", 0);
        _givenPrint = _prefs.getUInt("print", 0);
        _statePrint = _prefs.getUInt("sprint", 0);
        _state = _prefs.getUChar("state", 0);
        if (_state >= kWifiStateCount) _state = 0;
        check();
    }

    // For the FleetStatus (FleetFrames.h).
    uint8_t tag() const { return _tag; }
    uint8_t state() const { return _state; }
    // The list came from a hub or was handed out here, and is unchanged.
    bool shared() const { return core::wifishare::shared(_tag); }

    // Reads the stored list again: after a change here, and every
    // kWifiCheckMs for one over USB or the web UI.
    void check() {
        core::wifishare::List l;
        _read(l);
        _print = core::wifishare::fingerprint(l);
        _tag = l.count == 0 ? 0
               : core::wifishare::shared(_givenTag) && _print == _givenPrint
                   ? _givenTag
                   : core::wifishare::nameTag(l);
        // How the last try ended belongs to the list it was made with.
        if (_state && _statePrint != _print) _state = (uint8_t)WifiState::Unknown;
    }

    // How a round over the stored networks ended; stored on a change.
    void noteTry(WifiState s) {
        check();
        if (_state == (uint8_t)s && _statePrint == _print) return;
        _state = (uint8_t)s;
        _statePrint = _print;
        _prefs.putUChar("state", _state);
        _prefs.putUInt("sprint", _statePrint);
    }

    // ── Hub ──────────────────────────────────────────────────────────────────
    // Hands this device's list to every device of the network in reach: a new
    // rev and tag, then the frames for 10 s. False without a list or in a
    // session.
    bool give(uint32_t now) {
        if (_inSession() || Config::wifiCount() == 0) return false;
        uint8_t tag;
        uint8_t tries = 0;
        do tag = (uint8_t)(core::wifishare::kSharedBit | (esp_random() & 0x7F));
        while ((tag == _givenTag || (_io.tagUsed && _io.tagUsed(tag))) && ++tries < 100);
        core::wifishare::List l;
        _read(l);
        _storeGiven(_rev + 1, tag, core::wifishare::fingerprint(l));
        _left = kWifiGiveCount;
        _part = 0;
        _asked = true;
        _sendAt = now;
        Logger::i("[wifi] list of %u handed out, rev %lu", l.count, (unsigned long)_rev);
        return true;
    }
    // The handed out list once more, for a device that was off (HubWlan.h).
    void again(uint32_t now) {
        if (_left || !shared() || _inSession()) return;
        _left = kWifiAgainCount;
        _part = 0;
        _asked = false;
        _sendAt = now;
    }
    bool giving() const { return _left > 0 && _asked; }

    // The device leaves its network (fleet op Forget): the list the kit's hub
    // handed out goes with it, one typed in here stays. The number starts
    // again, so the next kit's list counts as new.
    void leave() {
        if (shared() && !Config::replaceWifiNetworks(nullptr, 0))
            Logger::e("[wifi] the list from the hub could not be deleted");
        _left = 0;
        _storeGiven(0, 0, 0);
    }

    // ── Radio ────────────────────────────────────────────────────────────────
    void onFrame(uint32_t origin, bool up, const uint8_t* body, size_t len, uint32_t now) {
        namespace ws = core::wifishare;
        ws::Head h;
        if (_inSession() || len < sizeof(h)) return;
        memcpy(&h, body, sizeof(h));
        if (!ws::shared(h.tag)) return;
        if (up) {
            // A device holds a newer list than the one handed out here just
            // now, from a hub this one never heard: this one counts, someone
            // tapped it.
            if (!giving() || h.parts != 0 || !ws::newer(h.rev, h.tag, _rev, _givenTag)) return;
            _storeGiven(h.rev + 1, _givenTag, _givenPrint);
            _left = kWifiGiveCount;
            _part = 0;
            Logger::i("[wifi] a newer list was around, now rev %lu", (unsigned long)_rev);
            return;
        }
        const ws::Heard what = ws::heard(h, _rev, _tag, _io.hub);
        if (what == ws::Heard::Answer && !_answerAt && now - _answeredAt >= kWifiAnswerMs)
            _answerAt = _later(now, 100, 600);
        if (what != ws::Heard::Take) return;
        if (_take || !_buffer()) return;
        if (!_rx->add(origin, body, len)) return;
        if (_rx->list(_rx->got)) {
            _takeRev = h.rev;
            _takeTag = h.tag;
            _take = true;
            _takeAt = _later(now, 1, kWifiTakeMaxMs);
        }
        _rx->reset();
    }

    void tick(uint32_t now) {
        if (now - _checkAt >= kWifiCheckMs) {
            _checkAt = now;
            check();
        }
        if (_inSession()) {
            // A session began: no frame more, and a list waits for the next.
            _left = 0;
            _answerAt = 0;
            if (_rx) _drop();
            return;
        }
        if (_take) {
            if ((int32_t)(now - _takeAt) >= 0 && !(_io.busy && _io.busy())) _store();
        } else if (_rx && now - _rxAt >= kRxHoldMs) {
            _drop();
        }
        if (_answerAt && (int32_t)(now - _answerAt) >= 0) {
            _answerAt = 0;
            _answeredAt = now;
            core::wifishare::Head h{_rev, _givenTag, 0, 0, 0};
            if (_io.send) _io.send(core::kUp, (const uint8_t*)&h, sizeof(h));
        }
        if (_left && (int32_t)(now - _sendAt) >= 0 && !(_io.busy && _io.busy())) _send(now);
    }

   private:
    // Only while a list comes in: about 1.2 KB, in PSRAM where there is some.
    struct Rx : core::wifishare::Assembler {
        core::wifishare::List got;
    };
    static constexpr uint32_t kRxHoldMs = 15000;

    Io _io;
    Preferences _prefs;
    uint32_t _rev = 0;         // of the last list handed out or taken
    uint8_t _givenTag = 0;     // its tag
    uint32_t _givenPrint = 0;  // its fingerprint: the stored list is still that one
    uint32_t _print = 0;       // of the stored list
    uint8_t _tag = 0;
    uint8_t _state = 0;        // WifiState
    uint32_t _statePrint = 0;  // the list _state belongs to
    uint32_t _checkAt = 0;

    uint8_t _left = 0;  // times the list still goes out
    uint8_t _part = 0;
    bool _asked = false;
    uint32_t _sendAt = 0;

    Rx* _rx = nullptr;
    uint32_t _rxAt = 0;
    bool _take = false;
    uint32_t _takeAt = 0, _takeRev = 0;
    uint8_t _takeTag = 0;
    uint32_t _answerAt = 0, _answeredAt = 0;

    bool _inSession() const { return _io.session && _io.session(); }

    static uint32_t _later(uint32_t now, uint32_t lo, uint32_t hi) {
        uint32_t at = now + lo + esp_random() % (hi - lo + 1);
        return at ? at : 1;
    }

    static void _read(core::wifishare::List& l) {
        l = core::wifishare::List{};
        for (uint8_t i = 0; i < Config::wifiCount() && l.count < core::wifishare::kNetsMax; i++) {
            const WifiNetwork& w = Config::wifiNetworks()[i];
            if (!w.ssid[0]) continue;
            strlcpy(l.nets[l.count].ssid, w.ssid, sizeof(l.nets[0].ssid));
            strlcpy(l.nets[l.count].pass, w.password, sizeof(l.nets[0].pass));
            l.count++;
        }
    }

    void _storeGiven(uint32_t rev, uint8_t tag, uint32_t print) {
        _rev = rev;
        _givenTag = tag;
        _givenPrint = print;
        bool ok = _prefs.putUInt("rev", rev) == 4 && _prefs.putUChar("tag", tag) == 1 &&
                  _prefs.putUInt("print", print) == 4;
        if (!ok) Logger::e("[wifi] the list's number could not be stored");
        check();
    }

    bool _buffer() {
        _rxAt = millis();
        if (_rx) return true;
        void* p = heap_caps_malloc_prefer(sizeof(Rx), 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_8BIT);
        if (!p) return false;
        _rx = new (p) Rx();
        return true;
    }
    void _drop() {
        memset((void*)_rx, 0, sizeof(Rx));
        heap_caps_free(_rx);
        _rx = nullptr;
        _take = false;
    }

    // The list from a hub takes the place of this device's.
    void _store() {
        const uint32_t print = core::wifishare::fingerprint(_rx->got);
        bool ok = true;
        if (print != _print) {
            WifiNetwork nets[MAX_WIFI_NETWORKS] = {};
            for (uint8_t i = 0; i < _rx->got.count; i++) {
                strlcpy(nets[i].ssid, _rx->got.nets[i].ssid, sizeof(nets[i].ssid));
                strlcpy(nets[i].password, _rx->got.nets[i].pass, sizeof(nets[i].password));
            }
            ok = Config::replaceWifiNetworks(nets, _rx->got.count);
            memset(nets, 0, sizeof(nets));
        }
        if (ok) {
            Logger::i("[wifi] list of %u from the hub stored, rev %lu", _rx->got.count,
                      (unsigned long)_takeRev);
            _storeGiven(_takeRev, _takeTag, print);
        } else {
            Logger::e("[wifi] the list from the hub could not be stored");
        }
        _drop();
    }

    void _send(uint32_t now) {
        namespace ws = core::wifishare;
        ws::List l;
        _read(l);
        // Changed since: the new list waits for its own tap.
        if (ws::fingerprint(l) != _givenPrint || !_io.send) {
            _left = 0;
            return;
        }
        uint8_t enc[ws::kListMax], body[core::kBodyMaxSealed];
        size_t n = ws::encode(l, enc);
        size_t len = ws::buildPart(enc, n, _rev, _givenTag, _asked ? ws::kAsked : 0, _part, body);
        if (len) _io.send(core::kDown, body, len);
        memset(enc, 0, sizeof(enc));
        if (n && ++_part < ws::partsFor(n)) {
            _sendAt = now + 40;
            return;
        }
        _part = 0;
        _left--;
        _sendAt = now + kWifiGiveMs;
    }
};

}  // namespace fleet
