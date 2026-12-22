#pragma once
// The core on a device (docs/protocol.md): the network key in NVS, the
// sequence epoch, the device info, the key offer, pairing at the hub, the
// `unsupported` answer and namespace `core` on the USB link
// (docs/usb-link.md). The frames themselves go through core::Link
// (CoreLink.h) inside MeshManager.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_random.h>

#include "../config/CapWords.h"
#include "../config/Identity.h"
#include "../game/Link.h"
#include "../logging/Logger.h"
#include "../mesh/HubSeek.h"
#include "../mesh/MeshManager.h"
#include "../update/Version.h"
#include "CoreLink.h"
#include "CoreMove.h"
#include "CorePair.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#endif

namespace core {

static constexpr uint8_t kLinkVersion = 0;
static constexpr uint32_t kInfoKeylessMs = 30000;  // info period without a key
static constexpr uint32_t kOfferRepeatMs = 500;
static constexpr uint8_t kOfferCount = 20;          // 10 s of key offers
static constexpr uint32_t kOtherNetHoldMs = 60000;  // another network heard: no new key
static constexpr uint32_t kKeylessListMs = 120000;  // keyless devices listed this long
static constexpr uint8_t kKeylessMax = 16;
static_assert(kKeylessMax < game::kEventQueueLines,
              "core status: keyless lines and reply fit the queue");
static constexpr uint32_t kConfirmRepeatMs = 1000;
static constexpr uint8_t kInfoMore = 3;  // a moved buzzer's info, sent this often more
static constexpr uint32_t kInfoMoreMs = 350;
// A new key for the whole network (#586): sent every 500 ms for 10 s, every
// device switches 11 s after the first frame, the hub with them.
static constexpr uint32_t kRekeyRepeatMs = 500;
static constexpr uint8_t kRekeyCount = 20;
static constexpr uint32_t kRekeySwitchMs = 11000;

// Device info (docs/protocol.md, "Device info"): this head, then
// moduleCount × (id, major, minor), then entries type, len, value.
struct __attribute__((packed)) InfoHead {
    caps::Ident ident;  // firmware version, board, capabilities
    uint32_t build;     // first 4 bytes of the app's SHA-256
    uint16_t number;    // game number, 0 = none
    uint8_t battery;    // percent, 255 = unknown
    uint8_t flags;      // kInfo*
    uint8_t moduleCount;
};
static_assert(sizeof(InfoHead) == 24, "core::InfoHead layout");
static constexpr uint8_t kInfoUsb = 1u << 0;
static constexpr uint8_t kInfoTeacher = 1u << 1;
static constexpr uint8_t kInfoParked = 1u << 2;
static constexpr uint8_t kInfoSession = 1u << 3;
static constexpr uint8_t kInfoAutoUpdate = 1u << 4;
static constexpr uint8_t kInfoKeyed = 1u << 5;
static constexpr uint8_t kEntryName = 1;
static constexpr uint8_t kReasonModule = 1, kReasonMajor = 2, kReasonKind = 3;

// The hub's beacon (docs/protocol.md, "Core messages", kind 9 `hub`).
struct __attribute__((packed)) HubBody {
    uint8_t channel;  // the hub's own channel
    uint8_t flags;    // hubseek::kFlag*
};
static_assert(sizeof(HubBody) == 2, "core::HubBody layout");

// A new network key (docs/protocol.md, "Core messages", kind 10 `rekey`),
// sealed under the current key with `down`.
struct __attribute__((packed)) RekeyBody {
    uint8_t key[kKeyLen];  // the new network key
    uint16_t inMs;         // ms from this frame to the switch
};
static_assert(sizeof(RekeyBody) == 18, "core::RekeyBody layout");

class Manager : public game::Link::Extension {
   public:
    using Link_ = game::Link;
    using ReqId = game::ReqId;

    // Plain function pointers: every caller passes captureless lambdas.
    struct Io {
        uint32_t (*build)() = nullptr;
        uint16_t (*number)() = nullptr;
        uint8_t (*battery)() = nullptr;  // percent, 255 = unknown
        uint8_t (*flags)() = nullptr;    // kInfo* bits other than kInfoKeyed
        const char* (*name)() = nullptr;
        // Device keys: the person enters len directions (2 bits each from
        // bit 0: up, right, down, left) after the centre key; len 0 stops.
        void (*pairInput)(uint16_t bits, uint8_t len) = nullptr;
        // True once after the person entered the whole sequence.
        bool (*pairEntered)() = nullptr;
        // A hub's beacon: its origin, the body and whether it came sealed.
        void (*hub)(uint32_t origin, const HubBody& body, bool sealed) = nullptr;
        // A sealed frame of kind 11 `wifi` (WifiShare.h), up: a device's
        // answer to the hub.
        void (*wifi)(uint32_t origin, bool up, const uint8_t* body, size_t len) = nullptr;
#if FEATURE_DISPLAY
        // A device of this network asks whether a hub is there (CoreMove.h):
        // send the beacon now.
        void (*asked)() = nullptr;
#else
        // A buzzer moves to another hub (CoreMove.h): what it may do now, its
        // radio's channel, what belonged to the old network goes, the restart
        // at the end. channel: the new hub's, 0 = not known.
        move::Device::Env (*moveEnv)() = nullptr;
        void (*tune)(uint8_t channel) = nullptr;
        void (*moved)(uint8_t channel) = nullptr;
        void (*restart)() = nullptr;
#endif
    };

    // A device without a key, from its unsealed info.
    struct Keyless {
        bool used;
        uint32_t origin;
        uint8_t mac[6];
        InfoHead info;
        char name[17];
        uint32_t heardMs;
        int8_t rssi;
    };

    void begin(MeshManager* mesh, const Io& io, const uint8_t mac[6], uint32_t now) {
        _mesh = mesh;
        _io = io;
        _prefs.begin("core", false);
        uint32_t origin = (uint32_t)mac[2] | (uint32_t)mac[3] << 8 | (uint32_t)mac[4] << 16 |
                          (uint32_t)mac[5] << 24;
        uint16_t epoch = _prefs.getUShort("epoch", 0);
        _link.begin(origin, epoch,
                    [this](uint16_t e) { return _prefs.putUShort("epoch", e) == 2; });
        _pairDev.setOrigin(origin);
        if (_prefs.getBytesLength("key") == kKeyLen &&
            _prefs.getBytes("key", _key, kKeyLen) == kKeyLen) {
            _link.setKey(_key);
            _keyed = true;
        }
        mesh->setCore(&_link);
#if !FEATURE_DISPLAY
        // A move the power cut off (move::resume) ends at the first tick.
        _moveMark = _prefs.getUShort(kMark, 0);
#endif
        _infoAt = now + 1000 + esp_random() % 2000;
        uint8_t id[2];
        _link.netId(id);
        Logger::i("[core] origin %08lx epoch %u, %s", (unsigned long)origin, _link.epoch(),
                  _keyed ? "network key" : "no network key");
    }

    core::Link& link() { return _link; }
    bool keyed() const { return _keyed; }

    // ── Receive task ─────────────────────────────────────────────────────────
    // Core messages and unknown frames from MeshManager. Copy only.
    void push(const uint8_t* mac, bool toMe, const Received& r, int8_t rssi) {
        bool pass = r.what == Received::What::Pass;
        if (pass && !(toMe && (r.h.flags & kReply))) return;
        if (!pass && r.what != Received::What::Core) return;
        if (!pass && r.h.kind == (uint8_t)Kind::Wifi) return _pushWifi(r);
        if (r.len > kRxBody) return;
        _lock();
        if (_rxCount < kRxSlots) {
            Rx& x = _rx[(_rxHead + _rxCount) % kRxSlots];
            memcpy(x.mac, mac, 6);
            x.pass = pass;
            x.sealed = r.sealed;
            x.rssi = rssi;
            x.h = r.h;
            x.len = pass ? 0 : (uint8_t)r.len;
            if (x.len) memcpy(x.body, r.body, x.len);
            _rxCount++;
        }
        _unlock();
    }

    // ── Loop ─────────────────────────────────────────────────────────────────
    void tick(uint32_t now) {
        Rx x;
        while (_pop(x)) _onRx(x, now);
        _tickWifi();
        if (_infoAt && (int32_t)(now - _infoAt) >= 0) {
            _sendInfo();
            _infoAt = _keyed ? 0 : now + kInfoKeylessMs;
            if (_infoMore) {
                // To the new hub before the restart, more than once.
                _infoMore--;
                _infoAt = now + kInfoMoreMs;
            }
        }
        if (_offersLeft && (int32_t)(now - _offerAt) >= 0) {
            _mesh->sendOpen(Kind::KeyOffer, _key, kKeyLen);
            _offersLeft--;
            _offerAt = now + kOfferRepeatMs;
        }
        _tickRekey(now);
        _tickPairDevice(now);
        _tickPairHub(now);
        _tickMove(now);
    }

#if FEATURE_DISPLAY
    // ── Buzzers of another hub (CoreMove.h) ──────────────────────────────────
    // on: the presenter has the sheet for it open, outside a session.
    void moveListen(bool on) { _moves.listen(on); }
    bool moveListening() const { return _moves.listening(); }
    const move::Hub& moves() const { return _moves; }
    // Takes the buzzer with this MAC, or every one that asks (null). The
    // presenter asked for it, so a hub without a key makes one, also with
    // another network in reach: the one these buzzers come from.
    bool moveTake(const uint8_t* mac, uint32_t now) {
        if (_switchAt || (!_keyed && !_newNet())) return false;
        _moves.take(mac, now);
        return true;
    }
#else
    // ── To another hub (CoreMove.h) ──────────────────────────────────────────
    void moveStart(uint32_t now) { _move.start(now); }
    const move::Device& moving() const { return _move; }
    // A frame came that only a hub or a gateway of this network sends.
    void ownHubHeard() { _move.ownHub(); }
#endif

    // ── Gateway and hub ──────────────────────────────────────────────────────
    // The hub's beacon, naming its own channel: sealed for its network when
    // it has a key (with `down`, so a mesh tree carries it to devices out of
    // the hub's reach), and unsealed for devices without one.
    void sendHub(uint8_t channel, uint8_t flags) {
        HubBody b{channel, flags};
        if (_keyed) _mesh->sendCore(Kind::Hub, kDown, (const uint8_t*)&b, sizeof(b));
        _mesh->sendOpen(Kind::Hub, (const uint8_t*)&b, sizeof(b));
    }

    enum class OfferErr : uint8_t { None, OtherNet, Store };

    // Sends the network key to every device without one for 10 s; creates
    // the key first on a device without one, unless another network was
    // heard in the last minute.
    OfferErr offer(uint32_t now, bool& created) {
        created = false;
        if (!_keyed) {
            uint32_t other = _link.otherNetAt();
            if (other && now - other < kOtherNetHoldMs) return OfferErr::OtherNet;
            if (!_newNet()) return OfferErr::Store;
            created = true;
        }
        _offersLeft = kOfferCount;
        _offerAt = now;
        return OfferErr::None;
    }

    // For the hub's screen: the offer runs, another network was heard in the
    // last minute, devices without a key heard lately.
    bool offering() const { return _offersLeft > 0; }
    bool otherNet(uint32_t now) const {
        uint32_t other = _link.otherNetAt();
        return other != 0 && now - other < kOtherNetHoldMs;
    }
    uint8_t keylessCount(uint32_t now) const {
        uint8_t n = 0;
        for (const Keyless& k : _keyless)
            if (keylessFresh(k, now)) n++;
        return n;
    }

    // Deletes the network key: the device takes the next offer or pairing.
    bool forget(uint32_t now) {
        bool ok = !_prefs.isKey("key") || _prefs.remove("key");
        if (!ok) return false;
        memset(_key, 0, sizeof(_key));
        _link.clearKey();
        _keyed = false;
        _offersLeft = 0;
        _switchAt = 0;
        _rekeyLeft = 0;
        memset(_newKey, 0, sizeof(_newKey));
        _pairHub.reset();
        _infoAt = now + 500;
        Logger::i("[core] network key deleted");
        return true;
    }

    // A new key for every device of the network in reach (#586): the hub
    // sends it sealed under the current key for 10 s and switches with the
    // devices 11 s after the first frame. Devices that hear none keep the
    // old key. False without a key or while a change runs.
    bool rekey(uint32_t now) {
        if (!_keyed || _switchAt) return false;
        esp_fill_random(_newKey, sizeof(_newKey));
        _switchAt = now + kRekeySwitchMs;
        _rekeyLeft = kRekeyCount;
        _rekeyAt = now;
        _stopForRekey();
        Logger::i("[core] new network key for every device in %lu ms",
                  (unsigned long)kRekeySwitchMs);
        return true;
    }
    // Ms until this device switches to a new key, 0 = no change runs.
    uint32_t rekeyIn(uint32_t now) const {
        if (!_switchAt) return 0;
        int32_t left = (int32_t)(_switchAt - now);
        return left > 0 ? (uint32_t)left : 1;
    }

    // A frame of kind 11 `wifi`: only ever sealed, it carries passwords.
    bool sendWifi(uint8_t flags, const uint8_t* body, size_t len) {
        return _keyed && _mesh->sendCore(Kind::Wifi, flags, body, len);
    }

    // Pairing from this device (hub, or a gateway whose console shows the
    // directions): false without a key of its own.
    bool pairStart(uint32_t now) {
        if (!_keyed) return false;
        bool ok = _pairHub.start(esp_random(), now, _rng, nullptr);
        _pairNextAt = now;
        _pairDirty = true;
        return ok;
    }
    void pairStop() {
        _pairHub.reset();
        _pairDirty = true;
    }
    const pair::Hub& pairing() const { return _pairHub; }
    // The keyless device being paired, or null.
    const Keyless* pairTarget() const { return _findKeyless(_pairHub.target()); }

    // Devices without a key heard in the last kKeylessListMs.
    const Keyless* keyless() const { return _keyless; }
    bool keylessFresh(const Keyless& k, uint32_t now) const {
        return k.used && now - k.heardMs < kKeylessListMs;
    }

    // ── USB link, namespace `core` ───────────────────────────────────────────
    Scope scope(const char* ns) const override {
        return strcmp(ns, "core") == 0 ? Scope::Device : Scope::None;
    }
    const char* names() const override { return "core"; }
    void addSpaces(JsonObject spaces) override { spaces["core"] = kLinkVersion; }
    void onHello() override {}

    void flushTable(Link_& link, uint32_t now) override {
        if (!_pairDirty) return;
        JsonDocument d;
        ReqId none;
        Link_::head(d, "core", "pair", none);
        _pairFields(d, now);
        char line[256];
        size_t n = serializeJson(d, line, sizeof(line) - 1);
        if (n == 0 || n >= sizeof(line) - 1) {
            _pairDirty = false;
            return;
        }
        line[n++] = '\n';
        if (link.writeNow(line, n)) _pairDirty = false;
    }

    void command(Link_& link, const char* ns, const char* cmd, JsonObjectConst o, const ReqId& id,
                 uint32_t now) override {
        (void)ns;
        if (strcmp(cmd, "status") == 0) return _status(link, id, now);
        if (strcmp(cmd, "offer") == 0) {
            bool created = false;
            OfferErr e = offer(now, created);
            if (e == OfferErr::OtherNet)
                return link.error(id, "other_net", "core", "offer", nullptr,
                                  "another network is near: pair this device at the hub");
            if (e == OfferErr::Store)
                return link.error(id, "store_failed", "core", "offer", nullptr,
                                  "the key could not be stored");
            JsonDocument d;
            Link_::head(d, "core", "offer", id);
            d["created"] = created;
            _netField(d);
            d["s"] = kOfferCount * kOfferRepeatMs / 1000;
            link.emit(d);
            return;
        }
        if (strcmp(cmd, "forget") == 0) {
            if (!forget(now))
                return link.error(id, "store_failed", "core", "forget", nullptr,
                                  "the key could not be deleted");
            JsonDocument d;
            Link_::head(d, "core", "forget", id);
            link.emit(d);
            return;
        }
        if (strcmp(cmd, "pair") == 0) {
            JsonVariantConst on = o["on"];
            if (!on.is<bool>())
                return link.error(id, "bad_field", "core", "pair", "on",
                                  "on must be true or false");
            if (on.as<bool>()) {
                if (!pairStart(now))
                    return link.error(id, "no_key", "core", "pair", nullptr,
                                      "this device has no network key");
            } else {
                pairStop();
            }
            JsonDocument d;
            Link_::head(d, "core", "pair", id);
            _pairFields(d, now);
            _pairDirty = false;
            link.emit(d);
            return;
        }
        link.error(id, "unknown_cmd", "core", cmd, nullptr, "status, offer, forget or pair");
    }

   private:
    static constexpr uint8_t kRxSlots = 8;
    static constexpr size_t kRxBody = 72;
    struct Rx {
        uint8_t mac[6];
        bool pass;
        bool sealed;
        int8_t rssi;
        Header h;
        uint8_t len;
        uint8_t body[kRxBody];
    };

    MeshManager* _mesh = nullptr;
    Io _io;
    Preferences _prefs;
    core::Link _link;
    bool _keyed = false;
    uint8_t _key[kKeyLen] = {};
    uint32_t _infoAt = 0;
    uint8_t _offersLeft = 0;
    uint32_t _offerAt = 0;
    Keyless _keyless[kKeylessMax] = {};
    pair::Device _pairDev;
    uint32_t _confirmAt = 0;
    pair::Hub _pairHub;
    uint32_t _pairNextAt = 0;
    bool _pairDirty = false;
    pair::Hub::Phase _pairSeen = pair::Hub::Phase::Idle;
    // A new network key (#586): the key, when this device switches (0 = no
    // change runs); on the hub that sends it, the frames left.
    uint8_t _newKey[kKeyLen] = {};
    uint32_t _switchAt = 0;
    uint8_t _rekeyLeft = 0;
    uint32_t _rekeyAt = 0;
    uint8_t _infoMore = 0;  // info frames to come, kInfoMoreMs apart
#if FEATURE_DISPLAY
    move::Hub _moves;
    bool _askAnswered = false;
    uint32_t _askAnsweredAt = 0;
#else
    static constexpr const char* kMark = "moved";
    move::Device _move;
    uint16_t _moveMark = 0;
#endif

    Rx _rx[kRxSlots];
    uint8_t _rxHead = 0, _rxCount = 0;
    // One place for a `wifi` frame, too long for the ring: the hub repeats
    // its list, so a frame that finds it taken comes again.
    uint8_t _wifiRx[kBodyMaxSealed];
    uint8_t _wifiRxLen = 0;
    bool _wifiRxUp = false;
    uint32_t _wifiRxOrigin = 0;
#if defined(ESP_PLATFORM)
    portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    void _lock() { portENTER_CRITICAL(&_mux); }
    void _unlock() { portEXIT_CRITICAL(&_mux); }
#else
    void _lock() {}
    void _unlock() {}
#endif

    static int _rng(void*, unsigned char* out, size_t len) {
        esp_fill_random(out, len);
        return 0;
    }

    bool _pop(Rx& out) {
        _lock();
        if (_rxCount == 0) {
            _unlock();
            return false;
        }
        out = _rx[_rxHead];
        _rxHead = (uint8_t)((_rxHead + 1) % kRxSlots);
        _rxCount--;
        _unlock();
        return true;
    }

    void _pushWifi(const Received& r) {
        if (!r.sealed || r.len == 0 || r.len > sizeof(_wifiRx)) return;
        _lock();
        if (_wifiRxLen == 0) {
            memcpy(_wifiRx, r.body, r.len);
            _wifiRxLen = (uint8_t)r.len;
            _wifiRxUp = (r.h.flags & kUp) != 0;
            _wifiRxOrigin = r.h.origin;
        }
        _unlock();
    }
    void _tickWifi() {
        if (_wifiRxLen == 0) return;
        // push() leaves a taken place alone, so the frame is read in place.
        if (_io.wifi) _io.wifi(_wifiRxOrigin, _wifiRxUp, _wifiRx, _wifiRxLen);
        _lock();
        memset(_wifiRx, 0, sizeof(_wifiRx));
        _wifiRxLen = 0;
        _unlock();
    }

    bool _storeKey(const uint8_t k[kKeyLen]) {
        if (_prefs.putBytes("key", k, kKeyLen) != kKeyLen) return false;
        memcpy(_key, k, kKeyLen);
        _link.setKey(_key);
        _keyed = true;
        _infoAt = millis() + 200 + esp_random() % 800;
#if FEATURE_DISPLAY
        _moves.rekeyed();
#endif
        return true;
    }

    bool _newNet() {
        uint8_t k[kKeyLen];
        esp_fill_random(k, sizeof(k));
        const bool ok = _storeKey(k);
        memset(k, 0, sizeof(k));
        if (ok) Logger::i("[core] new network key");
        return ok;
    }

    // While the key changes, no offer or pairing hands out the old one.
    void _stopForRekey() {
        _offersLeft = 0;
        if (_pairHub.phase() != pair::Hub::Phase::Idle) {
            _pairHub.reset();
            _pairDirty = true;
        }
    }

    void _tickRekey(uint32_t now) {
        if (_rekeyLeft && (int32_t)(now - _rekeyAt) >= 0) {
            RekeyBody b{};
            memcpy(b.key, _newKey, kKeyLen);
            b.inMs = (uint16_t)rekeyIn(now);
            _mesh->sendCore(Kind::Rekey, kDown, (const uint8_t*)&b, sizeof(b));
            _rekeyLeft--;
            _rekeyAt = now + kRekeyRepeatMs;
        }
        if (!_switchAt || (int32_t)(now - _switchAt) < 0) return;
        _switchAt = 0;
        _rekeyLeft = 0;
        if (_storeKey(_newKey)) {
            uint8_t id[2];
            _link.netId(id);
            Logger::i("[core] new network key in use, network %02x%02x", id[0], id[1]);
        } else {
            Logger::e("[core] the new network key could not be stored");
        }
        memset(_newKey, 0, sizeof(_newKey));
    }

    // A new key from a device of this network: only sealed, once per change.
    void _onRekey(const Rx& x, uint32_t now) {
        if (!_keyed || !x.sealed || x.len < sizeof(RekeyBody) || _switchAt) return;
        RekeyBody b;
        memcpy(&b, x.body, sizeof(b));
        if (b.inMs > kRekeySwitchMs) return;
        memcpy(_newKey, b.key, kKeyLen);
        _switchAt = now + b.inMs;
        if (!_switchAt) _switchAt = 1;
        _stopForRekey();
        Logger::i("[core] new network key from %08lx in %u ms", (unsigned long)x.h.origin, b.inMs);
    }

    void _onRx(const Rx& x, uint32_t now) {
        if (x.pass) return _answerUnsupported(x);
        switch ((Kind)x.h.kind) {
            case Kind::Info:
                return _onInfo(x, now);
            case Kind::InfoRequest:
                return _onInfoRequest(x, now);
            case Kind::KeyOffer:
                if (!_keyed && !x.sealed && x.len >= kKeyLen && _storeKey(x.body)) {
                    Logger::i("[core] network key taken from an offer");
#if !FEATURE_DISPLAY
                    _move.reset();
#endif
                }
                return;
            case Kind::PairHello:
                return _onPairHello(x, now);
            case Kind::PairReply:
                return _onPairReply(x, now);
            case Kind::PairOpen:
                return _onPairOpen(x, now);
            case Kind::PairConfirm:
                return _onPairConfirm(x, now);
            case Kind::PairKey:
                return _onPairKey(x, now);
            case Kind::Rekey:
                return _onRekey(x, now);
            case Kind::Hub:
                if (_io.hub && x.len >= sizeof(HubBody)) {
                    HubBody b;
                    memcpy(&b, x.body, sizeof(b));
                    _io.hub(x.h.origin, b, x.sealed);
#if !FEATURE_DISPLAY
                    if (x.sealed)
                        _move.ownHub();
                    else if (_pairDev.phase() < pair::Device::Phase::Entering)
                        _move.hub(x.h.origin, b.channel, b.flags & hubseek::kFlagTakes, now);
#endif
                }
                return;
            case Kind::Move:
                return _onMove(x, now);
            default:
                return;
        }
    }

    // ── Device info ──────────────────────────────────────────────────────────
    void _sendInfo() {
        uint8_t b[kRxBody];
        InfoHead h{};
        h.ident = caps::own();
        h.build = _io.build ? _io.build() : 0;
        h.number = _io.number ? _io.number() : 0;
        h.battery = _io.battery ? _io.battery() : 255;
        h.flags = (uint8_t)((_io.flags ? _io.flags() : 0) | (_keyed ? kInfoKeyed : 0));
        static const uint8_t mods[][3] = {
            {(uint8_t)Module::Core, 1, 0},  {(uint8_t)Module::Fleet, 1, 0},
            {(uint8_t)Module::Quiz, 1, 0},  {(uint8_t)Module::Direct, 1, 0},
            {(uint8_t)Module::Scene, 1, 0}, {(uint8_t)Module::Sound, 1, 0},
        };
        h.moduleCount = sizeof(mods) / sizeof(mods[0]);
        size_t n = 0;
        memcpy(b, &h, sizeof(h));
        n += sizeof(h);
        memcpy(b + n, mods, sizeof(mods));
        n += sizeof(mods);
        const char* name = _io.name ? _io.name() : "";
        size_t nl = strnlen(name, 16);
        b[n++] = kEntryName;
        b[n++] = (uint8_t)nl;
        memcpy(b + n, name, nl);
        n += nl;
        // Without a key the info reaches only direct neighbours.
        _mesh->sendCore(Kind::Info, _keyed ? kUp : 0, b, n);
    }

    void _onInfo(const Rx& x, uint32_t now) {
        if (x.len < sizeof(InfoHead)) return;
        InfoHead h;
        memcpy(&h, x.body, sizeof(h));
#if FEATURE_DISPLAY
        if (x.sealed) _moves.arrived(x.h.origin);
#endif
        if (h.flags & kInfoKeyed) {
            if (Keyless* k = _findKeyless(x.h.origin)) k->used = false;
            return;
        }
        Keyless* k = _findKeyless(x.h.origin);
        if (!k) k = _allocKeyless(now);
        k->used = true;
        k->origin = x.h.origin;
        memcpy(k->mac, x.mac, 6);
        k->info = h;
        k->heardMs = now;
        k->rssi = x.rssi;
        k->name[0] = 0;
        // Skip the modules, then read the entries.
        size_t p = sizeof(InfoHead) + (size_t)h.moduleCount * 3;
        while (p + 2 <= x.len) {
            uint8_t type = x.body[p], len = x.body[p + 1];
            if (p + 2 + len > x.len) break;
            if (type == kEntryName) {
                size_t nl = len < 16 ? len : 16;
                memcpy(k->name, x.body + p + 2, nl);
                k->name[nl] = 0;
            }
            p += 2 + len;
        }
    }

    void _onInfoRequest(const Rx& x, uint32_t now) {
        if (x.len < 1) return;
        uint8_t count = x.body[0];
        bool me = count == 0;
        for (uint8_t i = 0; i < count && 1 + 4 * (size_t)(i + 1) <= x.len; i++) {
            uint32_t o;
            memcpy(&o, x.body + 1 + 4 * i, 4);
            if (o == _link.origin()) me = true;
        }
        if (me) _infoAt = now + 50 + esp_random() % 450;
    }

    void _answerUnsupported(const Rx& x) {
        uint8_t reason = x.h.module > (uint8_t)Module::Sound ? kReasonModule
                         : x.h.major != kModuleMajor         ? kReasonMajor
                                                             : kReasonKind;
        const uint8_t b[4] = {x.h.module, x.h.major, x.h.kind, reason};
        _mesh->sendCore(Kind::Unsupported, kUp, b, sizeof(b));
    }

    Keyless* _findKeyless(uint32_t origin) {
        for (Keyless& k : _keyless)
            if (k.used && k.origin == origin) return &k;
        return nullptr;
    }
    const Keyless* _findKeyless(uint32_t origin) const {
        for (const Keyless& k : _keyless)
            if (k.used && k.origin == origin) return &k;
        return nullptr;
    }
    Keyless* _allocKeyless(uint32_t now) {
        Keyless* oldest = &_keyless[0];
        for (Keyless& k : _keyless) {
            if (!k.used) return &k;
            if (now - k.heardMs > now - oldest->heardMs) oldest = &k;
        }
        return oldest;
    }

    // ── Pairing, device side ─────────────────────────────────────────────────
    // Without a key, or open for a new hub: a hub that takes no buzzer by a
    // tap, or a gateway, pairs it like a new one.
    bool _pairs() const { return !_keyed || _openToHubs(); }

    void _onPairHello(const Rx& x, uint32_t now) {
        if (!_pairs() || x.len < sizeof(pair::Hello)) return;
#if !FEATURE_DISPLAY
        if (_openToHubs() && !_move.hello(x.h.origin, now)) return;
#endif
        pair::Hello h;
        memcpy(&h, x.body, sizeof(h));
        pair::Reply r;
        if (_pairDev.onHello(h, now, _rng, nullptr, r))
            _mesh->sendOpen(Kind::PairReply, (const uint8_t*)&r, sizeof(r));
    }

    void _onPairOpen(const Rx& x, uint32_t now) {
        if (!_pairs() || x.len < sizeof(pair::Open)) return;
        pair::Open o;
        memcpy(&o, x.body, sizeof(o));
#if !FEATURE_DISPLAY
        if (o.target == _link.origin()) _move.hello(x.h.origin, now);  // it stays with this hub
#endif
        if (!_pairDev.onOpen(o, now, _rng, nullptr)) return;
        Logger::i("[core] pairing: enter the directions");
        if (_io.pairInput) _io.pairInput(pair::dirBits(_pairDev.derived()), pair::kDirections);
    }

    void _onPairKey(const Rx& x, uint32_t now) {
        if (!_pairs() || x.len < sizeof(pair::KeyMsg)) return;
        pair::KeyMsg m;
        memcpy(&m, x.body, sizeof(m));
        uint8_t k[kKeyLen];
        if (!_pairDev.onKey(m, k)) return;
        if (_openToHubs())
            _moveTo(k, now);
        else if (_storeKey(k))
            Logger::i("[core] network key taken from pairing");
        memset(k, 0, sizeof(k));
    }

    // ── Moving to another hub ────────────────────────────────────────────────
#if FEATURE_DISPLAY
    bool _openToHubs() const { return false; }
    void _moveTo(const uint8_t*, uint32_t) {}

    void _onMove(const Rx& x, uint32_t now) {
        if (x.len < 1) return;
        if (x.body[0] == (uint8_t)move::Msg::Ask) {
            if (!x.sealed || !_io.asked) return;
            if (_askAnswered && now - _askAnsweredAt < move::kAnswerGapMs) return;
            _askAnswered = true;
            _askAnsweredAt = now;
            _io.asked();
        } else if (x.body[0] == (uint8_t)move::Msg::Seek && !x.sealed &&
                   x.len >= sizeof(move::SeekBody)) {
            move::SeekBody s;
            memcpy(&s, x.body, sizeof(s));
            _moves.onSeek(x.h.origin, x.mac, s, x.rssi, now);
        }
    }

    void _tickMove(uint32_t now) {
        // No key goes out while the network changes to a new one.
        if (!_keyed || _switchAt) return;
        if (const move::TakeBody* t = _moves.tick(_key, now, _rng, nullptr))
            _mesh->sendOpen(Kind::Move, (const uint8_t*)t, sizeof(*t));
    }
#else
    bool _openToHubs() const { return _move.phase() == move::Device::Phase::Open; }

    void _onMove(const Rx& x, uint32_t now) {
        if (x.len < sizeof(move::TakeBody) || x.body[0] != (uint8_t)move::Msg::Take || x.sealed)
            return;
        move::TakeBody t;
        memcpy(&t, x.body, sizeof(t));
        uint8_t k[kKeyLen];
        if (_move.take(t, _link.origin(), now, _rng, nullptr, k)) _moveTo(k, now);
        memset(k, 0, sizeof(k));
    }

    // What move::commit() and move::resume() write.
    struct MoveStore {
        Manager& m;
        uint8_t channel;
        bool mark(uint16_t v) { return m._prefs.putUShort(kMark, v) == sizeof(v); }
        bool key(const uint8_t* k) { return m._storeKey(k); }
        void forget() {
            if (m._io.moved) m._io.moved(channel);
        }
        bool unmark() { return !m._prefs.isKey(kMark) || m._prefs.remove(kMark); }
    };

    void _moveTo(const uint8_t k[kKeyLen], uint32_t now) {
        uint8_t ch = 0;
        wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
        if (esp_wifi_get_channel(&ch, &second) != ESP_OK) ch = 0;
        MoveStore s{*this, ch};
        if (!move::commit(s, k)) {
            Logger::e("[core] the new hub's key could not be stored, nothing changed");
            return;
        }
        _pairDev.reset();
        _move.done();
        _infoAt = now;
        _infoMore = kInfoMore;
        uint8_t id[2];
        _link.netId(id);
        Logger::i("[core] moved to another hub, network %02x%02x", id[0], id[1]);
        if (_io.restart) _io.restart();
    }

    void _tickMove(uint32_t now) {
        if (_moveMark) {
            Net own;
            if (_keyed) makeNet(_key, own);
            MoveStore s{*this, 0};
            const uint16_t mark = _moveMark;
            _moveMark = 0;
            if (move::resume(s, mark, own)) {
                Logger::i("[core] the move to another hub is complete now");
                if (_io.restart) _io.restart();
            }
        }
        if (!_move.active() || !_io.moveEnv) return;
        const move::Device::Phase was = _move.phase();
        move::Device::Step st = _move.tick(_io.moveEnv(), now, _rng, nullptr);
        if (_move.phase() != was) _moveNews(was);
        if (st.tune && _io.tune) _io.tune(st.tune);
        if (st.ask) {
            const uint8_t b = (uint8_t)move::Msg::Ask;
            _mesh->sendCore(Kind::Move, kUp, &b, 1);
        }
        if (st.seek) {
            move::SeekBody b;
            _move.seek(caps::own().board, _io.name ? _io.name() : "", b);
            _mesh->sendOpen(Kind::Move, (const uint8_t*)&b, sizeof(b));
        }
    }

    void _moveNews(move::Device::Phase was) {
        using Phase = move::Device::Phase;
        const Phase ph = _move.phase();
        if (ph == Phase::Open)
            Logger::i("[core] no hub of this network answers: open for a new hub for %lu s",
                      (unsigned long)(move::kOpenMs / 1000));
        else if (ph == Phase::No)
            Logger::i("[core] stays in its network");
        // A pairing begun while open ends with it: the old key stays.
        if (was != Phase::Open || !_keyed || _pairDev.phase() == pair::Device::Phase::Idle) return;
        _pairDev.reset();
        if (_io.pairInput) _io.pairInput(0, 0);
    }
#endif

    void _tickPairDevice(uint32_t now) {
        if (_pairDev.expired(now)) {
            if (_io.pairInput) _io.pairInput(0, 0);
            Logger::i("[core] pairing ran out");
            return;
        }
        pair::Device::Phase ph = _pairDev.phase();
        bool entered = ph == pair::Device::Phase::Entering && _io.pairEntered && _io.pairEntered();
        bool repeat = ph == pair::Device::Phase::Confirmed && (int32_t)(now - _confirmAt) >= 0;
        if (!entered && !repeat) return;
        pair::Confirm c;
        if (!_pairDev.confirm(c)) return;
        _mesh->sendOpen(Kind::PairConfirm, (const uint8_t*)&c, sizeof(c));
        _confirmAt = now + kConfirmRepeatMs;
    }

    // ── Pairing, hub side ────────────────────────────────────────────────────
    void _onPairReply(const Rx& x, uint32_t now) {
        if (x.len < sizeof(pair::Reply)) return;
        pair::Reply r;
        memcpy(&r, x.body, sizeof(r));
        if (!_pairHub.onReply(x.h.origin, r, now, _rng, nullptr)) return;
        _pairNextAt = now;
        _pairDirty = true;
    }

    void _onPairConfirm(const Rx& x, uint32_t now) {
        if (!_keyed || x.len < sizeof(pair::Confirm)) return;
        pair::Confirm c;
        memcpy(&c, x.body, sizeof(c));
        bool first = _pairHub.phase() == pair::Hub::Phase::Showing;
        if (!_pairHub.onConfirm(x.h.origin, c, now)) return;
        pair::KeyMsg m;
        if (_pairHub.keyFor(_key, m)) _mesh->sendOpen(Kind::PairKey, (const uint8_t*)&m, sizeof(m));
        if (first) {
            Logger::i("[core] pairing: key sent to %08lx", (unsigned long)x.h.origin);
            _pairDirty = true;
        }
    }

    void _tickPairHub(uint32_t now) {
        if (_pairHub.expired(now)) _pairDirty = true;
        pair::Hub::Phase ph = _pairHub.phase();
        if (ph != _pairSeen) {
            _pairSeen = ph;
            _pairDirty = true;
        }
        if ((int32_t)(now - _pairNextAt) < 0) return;
        if (ph == pair::Hub::Phase::Searching) {
            pair::Hello h;
            _pairHub.hello(h);
            _mesh->sendOpen(Kind::PairHello, (const uint8_t*)&h, sizeof(h));
        } else if (ph == pair::Hub::Phase::Showing) {
            pair::Open o;
            _pairHub.open(o);
            _mesh->sendOpen(Kind::PairOpen, (const uint8_t*)&o, sizeof(o));
        } else {
            return;
        }
        _pairNextAt = now + pair::kHelloMs;
    }

    static const char* _phaseName(pair::Hub::Phase p) {
        switch (p) {
            case pair::Hub::Phase::Searching:
                return "searching";
            case pair::Hub::Phase::Showing:
                return "showing";
            case pair::Hub::Phase::Done:
                return "done";
            case pair::Hub::Phase::Failed:
                return "failed";
            default:
                return "off";
        }
    }

    void _pairFields(JsonDocument& d, uint32_t now) {
        (void)now;
        pair::Hub::Phase ph = _pairHub.phase();
        d["phase"] = _phaseName(ph);
        if (ph != pair::Hub::Phase::Showing && ph != pair::Hub::Phase::Done) return;
        if (const Keyless* k = pairTarget()) {
            char mac[18];
            game::formatMac(k->mac, mac);
            d["mac"] = mac;
            d["name"] = (const char*)k->name;
        }
        if (ph == pair::Hub::Phase::Showing) {
            static const char* const names[4] = {"up", "right", "down", "left"};
            JsonArray a = d["dirs"].to<JsonArray>();
            for (uint8_t i = 0; i < pair::kDirections; i++)
                a.add(names[_pairHub.derived().dirs[i] & 3]);
        }
    }

    void _netField(JsonDocument& d) {
        if (!_keyed) {
            d["net"] = nullptr;
            return;
        }
        uint8_t id[2];
        _link.netId(id);
        char s[5];
        snprintf(s, sizeof(s), "%02x%02x", id[0], id[1]);
        d["net"] = s;
    }

    void _status(Link_& link, const ReqId& id, uint32_t now) {
        JsonDocument d;
        Link_::head(d, "core", "status", id);
        d["keyed"] = _keyed;
        _netField(d);
        d["epoch"] = _link.epoch();
        uint32_t other = _link.otherNetAt();
        d["otherNet"] = other != 0 && now - other < kOtherNetHoldMs;
        d["offering"] = _offersLeft > 0;
        const core::Link::Stats& st = _link.stats();
        JsonObject s = d["stats"].to<JsonObject>();
        s["sent"] = st.sent;
        s["taken"] = st.taken;
        s["otherNet"] = st.otherNet;
        s["check"] = st.check;
        s["replay"] = st.replay;
        s["refused"] = st.refused;
        // One `keyless` line per device ahead of the reply: a list in the
        // reply outgrows an event line (game::kEventLineMax).
        uint8_t count = 0;
        for (const Keyless& k : _keyless) {
            if (!keylessFresh(k, now)) continue;
            JsonDocument e;
            e["ns"] = "core";
            e["ev"] = "keyless";
            char mac[18], ver[24];
            game::formatMac(k.mac, mac);
            e["mac"] = mac;
            e["name"] = (const char*)k.name;
            e["board"] = caps::boardName(k.info.ident.board);
            e["version"] = fwver::format(k.info.ident.fw, ver, sizeof(ver));
            e["rssi"] = k.rssi;
            e["age"] = (now - k.heardMs) / 1000;
            link.emit(e);
            count++;
        }
        d["keyless"] = count;
        link.emit(d);
    }
};

}  // namespace core
