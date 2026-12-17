#pragma once
#include <stdint.h>
#include <string.h>

#include "../fleet/FleetConfig.h"
#include "../sound/Loudness.h"

namespace display {

// The standards of Alle Geräte (owner, 2026-12-16): Lautstärke, Helligkeit
// and Ladeziel for every device. Set at the hub, they go to every device in
// reach at once and stay stored there; a device the hub hears later gets
// them once ("Wer später dazukommt, bekommt es auch"). A value set for one
// device (Gerät > Mehr) holds for it until the next standard of its kind
// ("An alle muss ja überschreiben"). Ladeziel nach Einsatzzeit (owner,
// 2026-12-16, option A): the hub picks 80 % or voll for each device, from
// how long the event runs (Akku: "Wie lange läuft es noch?") and how long
// a charge to 80 % lasts on that device, with a reserve.
//
// A hub serves only the standards set on it (gen 0 = never set). Each
// device's record says which standard it got; the records and the standards
// outlast a restart (HubDevices stores them). Host-testable: no Arduino.
class HubStandards {
   public:
    static constexpr uint8_t kVolume = 0, kBright = 1, kCharge = 2, kKinds = 3;
    // Ladeziel: 0 80 % (fleet::Target::Store), 1 voll (Event), 2 nach Einsatzzeit.
    static constexpr uint8_t kChargeStore = 0, kChargeFull = 1, kChargeAuto = 2;
    static constexpr uint8_t kMaxDevs = 64;
    // A latecomer that reports another value gets the standard again after
    // kRetryMs, kTries times in all.
    static constexpr uint8_t kTries = 3;
    static constexpr uint32_t kRetryMs = 15000;
    // Nach Einsatzzeit: at most one new target per device in this time.
    static constexpr uint32_t kAutoGapMs = 30000;
    // The reserve a charge to 80 % must keep over the Einsatzzeit.
    static constexpr uint16_t kReservePct = 20;

    // The standards as stored.
    struct __attribute__((packed)) Saved {
        uint8_t magic;
        uint8_t value[kKinds];
        uint16_t gen[kKinds];
        uint16_t needMin;  // Einsatzzeit, 0 = not set
    };
    static constexpr uint8_t kMagic = 0x51;

    // One device's record as stored: the standard of each kind it got (gen,
    // 0 = none) and the kinds set for it alone (bit per kind).
    struct __attribute__((packed)) Rec {
        uint8_t mac[6];
        uint16_t got[kKinds];
        uint8_t own;
    };

    // What the hub knows of a device now (HubDev).
    struct Dev {
        const uint8_t* mac;
        bool reach;    // heard, not in another hub's session
        bool session;  // in a game session
        bool parked;
        bool reported;  // reports volume and brightness (fleet::kSetKnown)
        bool piezo;     // with reported: it has a piezo
        uint8_t volume;
        uint8_t bright;  // level 0-255
        bool battery;
        uint8_t chargeTarget;   // 0 80 %, 1 voll, 0xFF unknown
        uint16_t fullStoreMin;  // a charge to 80 % lasts this long, 0 = unknown
    };

    // Commands to send: kind and value to the devices listed (count 0 = to
    // every device). Bright: the step's level; Charge: the target.
    struct Send {
        uint8_t kind;
        uint8_t arg;
        uint8_t count;
        uint8_t macs[fleet::kMaxTargets][6];
    };

    // Before a standard is set: what the devices have from the factory
    // (sound::kVolumeDefault, fleet::kDefaultBrightness, 80 %).
    static constexpr uint8_t kDefaultBright = 2;
    static_assert(fleet::kBrightnessSteps[kDefaultBright] == fleet::kDefaultBrightness,
                  "the factory brightness is a step");
    HubStandards() {
        _std.magic = kMagic;
        _std.value[kVolume] = sound::kVolumeDefault;
        _std.value[kBright] = kDefaultBright;
        _std.value[kCharge] = kChargeStore;
    }

    // Per record: when the hub last sent each kind to it as a latecomer
    // (low 2 bits: how often), and its last target nach Einsatzzeit.
    static constexpr uint8_t kRun = kKinds + 1;

    // The storage HubDevices allocates (PSRAM on the hub): kMaxDevs records
    // and kMaxDevs * kRun times.
    void begin(Rec* recs, uint32_t* run) {
        _recs = recs;
        _run = run;
        if (_recs) memset(_recs, 0, sizeof(Rec) * kMaxDevs);
        if (_run) memset(_run, 0, sizeof(uint32_t) * kMaxDevs * kRun);
    }

    // Loads what was stored; a record of another layout is skipped.
    void load(const Saved* s, const Rec* recs, uint8_t n) {
        if (s && s->magic == kMagic) {
            _std = *s;
            if (_std.value[kVolume] > sound::kVolumeMax)
                _std.value[kVolume] = sound::kVolumeDefault;
            if (_std.value[kBright] >= sizeof(fleet::kBrightnessSteps))
                _std.value[kBright] = kDefaultBright;
            if (_std.value[kCharge] > kChargeAuto) _std.value[kCharge] = kChargeStore;
        }
        if (!_recs || !recs) return;
        if (n > kMaxDevs) n = kMaxDevs;
        memcpy(_recs, recs, sizeof(Rec) * n);
    }

    const Saved& saved() const { return _std; }
    const Rec* recs() const { return _recs; }
    // Records in use, for storing them (the used ones come first).
    uint8_t recCount() const {
        uint8_t n = 0;
        if (_recs)
            while (n < kMaxDevs && _used(_recs[n])) n++;
        return n;
    }
    // Standards or records changed since the last call (to store them).
    bool takeStdDirty() {
        bool d = _stdDirty;
        _stdDirty = false;
        return d;
    }
    bool takeRecsDirty() {
        bool d = _recsDirty;
        _recsDirty = false;
        return d;
    }

    uint8_t value(uint8_t kind) const { return kind < kKinds ? _std.value[kind] : 0; }
    bool isSet(uint8_t kind) const { return kind < kKinds && _std.gen[kind] != 0; }
    uint16_t needMin() const { return _std.needMin; }
    void setNeed(uint16_t minutes) {
        if (minutes == _std.needMin) return;
        _std.needMin = minutes;
        _stdDirty = true;
    }

    // A standard for all: the new value counts as got by every device in
    // reach that the command reaches now (the hub sends it to all at once,
    // unless it is Ladeziel nach Einsatzzeit), and a value set for one device
    // gives way. False for a value out of range.
    bool setAll(uint8_t kind, uint8_t value, const Dev* devs, uint8_t n) {
        if (!valid(kind, value)) return false;
        _std.value[kind] = value;
        if (++_std.gen[kind] == 0) _std.gen[kind] = 1;
        _stdDirty = true;
        const uint8_t bit = (uint8_t)(1u << kind);
        if (_recs)
            for (uint8_t i = 0; i < kMaxDevs; i++) _recs[i].own &= (uint8_t)~bit;
        const bool broadcast = !(kind == kCharge && value == kChargeAuto);
        for (uint8_t i = 0; i < n && broadcast; i++) {
            if (!reaches(kind, devs[i])) continue;
            if (Rec* r = _rec(devs[i].mac)) r->got[kind] = _std.gen[kind];
        }
        _recsDirty = true;
        return true;
    }

    // A value for one device: it keeps it until the next standard of kind.
    bool setOne(const uint8_t* mac, uint8_t kind, uint8_t value) {
        if (!valid(kind, value) || (kind == kCharge && value == kChargeAuto)) return false;
        Rec* r = _rec(mac);
        if (!r) return true;
        r->got[kind] = _std.gen[kind];
        r->own |= (uint8_t)(1u << kind);
        _recsDirty = true;
        return true;
    }

    // Whether device d keeps a value of its own for kind.
    bool own(const uint8_t* mac, uint8_t kind) const {
        const Rec* r = _findConst(mac);
        return r && (r->own & (1u << kind));
    }

    static bool valid(uint8_t kind, uint8_t value) {
        switch (kind) {
            case kVolume:
                return value <= sound::kVolumeMax;
            case kBright:
                return value < sizeof(fleet::kBrightnessSteps);
            case kCharge:
                return value <= kChargeAuto;
            default:
                return false;
        }
    }

    // The command's argument for a value of kind.
    static uint8_t arg(uint8_t kind, uint8_t value) {
        return kind == kBright ? fleet::kBrightnessSteps[value] : value;
    }

    // Whether a command of kind reaches d now (fleet::opReaches): volume
    // everywhere, brightness also in a session but not parked, the charge
    // target neither in a session nor parked.
    static bool reaches(uint8_t kind, const Dev& d) {
        if (!d.reach) return false;
        if (kind == kVolume) return !d.reported || d.piezo;
        if (kind == kBright) return !d.parked;
        return !d.session && !d.parked && d.battery;
    }

    // Nach Einsatzzeit: the target for a device whose charge to 80 % lasts
    // fullStoreMin, voll without an Einsatzzeit or a runtime.
    static uint8_t autoTarget(uint16_t needMin, uint16_t fullStoreMin) {
        if (!needMin || !fullStoreMin) return kChargeFull;
        return (uint32_t)fullStoreMin * 100 >= (uint32_t)needMin * (100 + kReservePct)
                   ? kChargeStore
                   : kChargeFull;
    }

    // What to send now: the standards to latecomers, and the targets of
    // Ladeziel nach Einsatzzeit. Returns how many of out were filled.
    uint8_t due(const Dev* devs, uint8_t n, uint32_t now, Send* out, uint8_t maxOut) {
        uint8_t used = 0;
        auto add = [&](uint8_t kind, uint8_t a, const uint8_t* mac) {
            Send* s = nullptr;
            for (uint8_t i = 0; i < used && !s; i++)
                if (out[i].kind == kind && out[i].arg == a && out[i].count < fleet::kMaxTargets)
                    s = &out[i];
            if (!s && used < maxOut) {
                s = &out[used++];
                s->kind = kind;
                s->arg = a;
                s->count = 0;
            }
            if (!s) return false;
            memcpy(s->macs[s->count++], mac, 6);
            return true;
        };
        for (uint8_t i = 0; i < n; i++) {
            const Dev& d = devs[i];
            if (!d.reach) continue;
            Rec* r = nullptr;
            for (uint8_t k = 0; k < kKinds; k++) {
                if (!_std.gen[k] || !reaches(k, d)) continue;
                if (k == kCharge && _std.value[k] == kChargeAuto) continue;
                if (!r) r = _rec(d.mac);
                if (!r || r->got[k] == _std.gen[k]) continue;
                const uint8_t want = _std.value[k];
                const uint8_t a = arg(k, want);
                bool has = k == kVolume   ? d.reported && d.volume == want
                           : k == kBright ? d.reported && d.bright == a
                                          : d.chargeTarget == want;
                uint32_t& at = _run[_idx(r) * kRun + k];
                uint8_t tries = (uint8_t)(at & 0x3);
                if (has || (tries && tries >= kTries && now - (at & ~3u) >= kRetryMs) ||
                    (tries && !d.reported && k != kCharge)) {
                    // There, or as often as it goes: got.
                    r->got[k] = _std.gen[k];
                    at = 0;
                    _recsDirty = true;
                    continue;
                }
                if (tries && now - (at & ~3u) < kRetryMs) continue;
                if (!add(k, a, d.mac)) continue;
                at = (now & ~3u) | (uint32_t)(tries + 1);
            }
            // Nach Einsatzzeit: a device without a target of its own.
            if (_std.gen[kCharge] && _std.value[kCharge] == kChargeAuto && reaches(kCharge, d)) {
                if (!r) r = _rec(d.mac);
                if (!r || (r->own & (1u << kCharge))) continue;
                const uint8_t t = autoTarget(_std.needMin, d.fullStoreMin);
                if (d.chargeTarget == t) continue;
                uint32_t& at = _run[_idx(r) * kRun + kKinds];
                if (at && now - at < kAutoGapMs) continue;
                if (add(kCharge, t, d.mac)) at = now ? now : 1;
            }
        }
        return used;
    }

   private:
    Saved _std{};
    Rec* _recs = nullptr;
    uint32_t* _run = nullptr;  // kRun per record
    bool _stdDirty = false;
    bool _recsDirty = false;

    static bool _used(const Rec& r) {
        static const uint8_t kZero[6] = {};
        return memcmp(r.mac, kZero, 6) != 0;
    }
    uint8_t _idx(const Rec* r) const { return (uint8_t)(r - _recs); }

    const Rec* _findConst(const uint8_t* mac) const {
        if (!_recs) return nullptr;
        for (uint8_t i = 0; i < kMaxDevs && _used(_recs[i]); i++)
            if (memcmp(_recs[i].mac, mac, 6) == 0) return &_recs[i];
        return nullptr;
    }

    // The record of mac, a new one when there is none: the used ones stay
    // first; when all are used the oldest one (the first) goes.
    Rec* _rec(const uint8_t* mac) {
        if (!_recs || !_run) return nullptr;
        if (const Rec* r = _findConst(mac)) return const_cast<Rec*>(r);
        uint8_t n = recCount();
        if (n == kMaxDevs) {
            memmove(&_recs[0], &_recs[1], sizeof(Rec) * (kMaxDevs - 1));
            memmove(&_run[0], &_run[kRun], sizeof(uint32_t) * kRun * (kMaxDevs - 1));
            n = kMaxDevs - 1;
        }
        Rec& r = _recs[n];
        memset(&r, 0, sizeof(r));
        memcpy(r.mac, mac, 6);
        memset(&_run[n * kRun], 0, sizeof(uint32_t) * kRun);
        _recsDirty = true;
        return &r;
    }
};

}  // namespace display
