#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include <new>

#include "../fleet/FleetManager.h"
#include "../game/GameManager.h"
#include "HubEnergy.h"
#include "HubPlan.h"
#include "HubStandards.h"
#include "HubTrace.h"
#include "HubView.h"

namespace display {

// The hub's list of devices (owner, 2026-12-07: status of every device always
// visible): the session's members from the bridge, the other devices from
// their FleetStatus (FleetManager's table) and name, role and settings from
// their FleetInfo, which the hub asks for. Sends the device menu's ops and
// runs "Am Buzzer selbst" (pairing a teacher device by keys, #620).
class HubDevices {
   public:
    static constexpr uint8_t kMax = 64;
    // Not heard for this long: shown as gone (three missed FleetStatus).
    static constexpr uint32_t kGoneMs = 3 * fleet::kStatusPeriodMs + fleet::kStatusJitterMs;
    static constexpr uint32_t kAskGapMs = 5000;     // between two `info` requests
    static constexpr uint32_t kRefreshMs = 120000;  // a device's FleetInfo is asked again
    // Owner, 2026-12-07: the centre key plus three directions.
    static constexpr uint8_t kPairDirections = 3;
    // The devices end pairing after fleet::kPairTimeoutMs; the hub sends it
    // again before that while its pairing screen is open.
    static constexpr uint32_t kPairResendMs = fleet::kPairTimeoutMs - 20000;

    void begin(FleetManager* fleet, GameManager* game, const uint8_t* ownMac) {
        _fleet = fleet;
        _game = game;
        memcpy(_own, ownMac, 6);
        _known = new (std::nothrow) Known[kMax]();
        if (!_known) Logger::e("[hub] out of memory for the device list");
        if (!_energy.allocate()) Logger::e("[hub] out of memory for the battery list");
        if (!fleet->allocateTable()) Logger::e("[hub] out of memory for the fleet table");
        _beginStandards();
        fleet->setInfoListener([this](const uint8_t* mac, const fleet::FleetInfoMsg& m, int8_t rssi,
                                      uint32_t now) { _onInfo(mac, m, rssi, now); });
    }

    // Where the answers to HubDevOp::Trace arrive; null: none.
    void setTrace(HubTrace* t) { _trace = t; }

    // v: the view fill() filled last.
    void tick(const HubView& v, uint32_t now) {
        _askInfos(now);
        if (_pairing && !_pairDone && now - _pairSentAt >= kPairResendMs) _sendPair(now);
        _serveStandards(v, now);
    }

    // A member's volume, brightness, vibration level and radio counters from
    // its session status (game::Bridge::setSettingsFn).
    void noteSettings(const uint8_t* mac, const fleet::SettingsReport& r,
                      const fleet::DiagReport& diag) {
        if (!_seen) return;
        SetSeen* e = nullptr;
        for (uint8_t i = 0; i < _seenCount && !e; i++)
            if (memcmp(_seen[i].mac, mac, 6) == 0) e = &_seen[i];
        if (!e) {
            // Full: the first one goes, the newest comes last.
            if (_seenCount == HubStandards::kMaxDevs) {
                memmove(&_seen[0], &_seen[1], sizeof(SetSeen) * (HubStandards::kMaxDevs - 1));
                _seenCount--;
            }
            e = &_seen[_seenCount++];
            memcpy(e->mac, mac, 6);
        }
        e->r = r;
        e->diag = diag;
    }

    // ── Standards (Alle Geräte, HubStandards) ────────────────────────────────
    // A standard for all (HubCmd AllSet): at once to every device in reach,
    // stored on the hub, later to the devices that come. Ladeziel nach
    // Einsatzzeit sends nothing at once: each device gets its target.
    void setStandard(const HubView& v, uint8_t kind, uint8_t value, uint32_t now) {
        const uint8_t n = _stdDevs(v, _stdScratch);
        if (!_std.setAll(kind, value, _stdScratch, n)) return;
        Logger::i("[hub] standard %u: %u", kind, value);
        if (!(kind == HubStandards::kCharge && value == HubStandards::kChargeAuto))
            _fleet->command(_stdOp(kind), HubStandards::arg(kind, value), 0, nullptr, 0, now);
        _storeStandards(now, true);
    }

    // The same for one device (HubCmd DevSet, Gerät > Mehr): it keeps it
    // until the next standard of its kind.
    void setOne(const uint8_t* mac, uint8_t kind, uint8_t value, uint32_t now) {
        if (!_std.setOne(mac, kind, value)) return;
        const uint8_t targets[1][6] = {{mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]}};
        _fleet->command(_stdOp(kind), HubStandards::arg(kind, value), 0, targets, 1, now);
        _storeStandards(now, false);
    }

    // ── Ops ──────────────────────────────────────────────────────────────────
    // A newer version the hub found by itself (HubUpdateJob.h), nullptr =
    // none: v.newest counts it from the next fill() on.
    void setFound(const fwver::Version* found) {
        _hasFound = found != nullptr;
        if (found) _found = *found;
    }

    // What is known of a device on its way to version `target`.
    void updSeen(const uint8_t mac[6], const fwver::Version& target, UpdSeen& s) const {
        const Known* k = _findConst(mac);
        for (uint16_t i = 0; _fleet->table().allocated() && i < fleet::kMaxFleetDevices; i++) {
            const fleet::FleetTable::Entry* e = _fleet->table().at(i);
            if (!e || memcmp(e->mac, mac, 6) != 0) continue;
            s.known = true;
            s.heardMs = e->heardMs;
            s.update = e->st.update;
            s.pct = e->st.updatePct;
            s.error = e->st.updateError;
            s.lowBattery = e->st.errors & fleet::kErrLowBattery;
            // Another firmware than the one it told about: asked again.
            s.version = k && k->infoKnown && k->info.fw == e->st.fw && caps::known(k->info.ident);
            s.newest = s.version && fwver::compare(k->info.ident.fw, target) >= 0;
            return;
        }
    }

    // Netz abgeben for every device in reach (owner, 2026-12-12: the kit goes
    // to another hub): the devices by name, never "all" (fleet op Forget).
    // The hubs keep theirs.
    bool giveAll(const HubView& v, uint32_t now) {
        uint8_t macs[fleet::kMaxTargets][6];
        uint8_t count = 0;
        bool sent = false;
        for (uint8_t i = 0; i <= v.devCount; i++) {
            if (count && (i == v.devCount || count == fleet::kMaxTargets)) {
                sent |= _fleet->command(fleet::Op::Forget, 0, 0, macs, count, now);
                count = 0;
            }
            if (i < v.devCount && v.dev[i].canGiveNet()) memcpy(macs[count++], v.dev[i].mac, 6);
        }
        return sent;
    }

    // Equipment of one device (caps::kEquip*), stored on the device.
    bool equip(const uint8_t* mac, uint8_t entry, uint16_t value, uint32_t now) {
        const uint8_t targets[1][6] = {{mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]}};
        return _fleet->command(fleet::Op::Equip, entry, value, targets, 1, now);
    }

    bool op(const uint8_t* mac, HubDevOp o, uint16_t arg, uint32_t now) {
        const uint8_t targets[1][6] = {{mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]}};
        uint8_t a = arg > 255 ? 255 : (uint8_t)arg;
        if (o == HubDevOp::Info) {
            if (Known* k = _find(mac)) k->askedAt = now;
        }
        if (o == HubDevOp::Trace && _trace) _trace->ask(mac, now);
        // A charge target for this device alone (HubStandards::setOne).
        if (o == HubDevOp::Charge && _std.setOne(mac, HubStandards::kCharge, a))
            _storeStandards(now, false);
        // A teacher device follows this hub's sessions (its room tag).
        uint16_t pr = o == HubDevOp::Role ? _game->roomTag() : 0;
        return _fleet->command((fleet::Op)o, a, pr, targets, 1, now);
    }

    // To every device (count 0).
    bool all(fleet::Op o, uint8_t arg, uint32_t now) {
        return _fleet->command(o, arg, 0, nullptr, 0, now);
    }

    // Asks a device to join the session; its join line carries "hub":true.
    // move: it plays in another main hub's session and leaves that first
    // (fleet op Move, owner 2026-12-10).
    bool join(const uint8_t* mac, uint16_t session, uint8_t channel, uint32_t now,
              bool move = false) {
        const uint8_t targets[1][6] = {{mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]}};
        fleet::Op o = move ? fleet::Op::Move : fleet::Op::Join;
        if (!_fleet->command(o, channel, session, targets, 1, now)) return false;
        memcpy(_joinMac, mac, 6);
        _joinAt = now;
        _joinPending = true;
        return true;
    }

    // The hub asked this device to join within the last kJoinHoldMs.
    bool hubJoin(const uint8_t* mac, uint32_t now) const {
        return _joinPending && now - _joinAt < kJoinHoldMs && memcmp(mac, _joinMac, 6) == 0;
    }

    // ── Am Buzzer selbst ─────────────────────────────────────────────────────
    void pairStart(uint32_t now) {
        _pairing = true;
        _pairDone = false;
        _pairBest = 0;
        memset(_pairMac, 0, 6);
        _pairBits = 0;
        for (uint8_t i = 0; i < kPairDirections; i++) {
            // No direction twice in a row, so the sequence reads clearly.
            uint8_t d;
            do {
                d = (uint8_t)(esp_random() % 4);
            } while (i > 0 && d == (uint8_t)(_pairBits >> (2 * (i - 1)) & 3));
            _pairBits |= (uint16_t)(d << (2 * i));
        }
        _sendPair(now);
    }

    void pairStop(uint32_t now) {
        if (!_pairing) return;
        _pairing = false;
        all(fleet::Op::Pair, 0, now);
    }

    // The devices' battery reports (the bridge's members feed it through
    // game::Bridge::setTechFns, the others through their FleetStatus).
    HubEnergy& energy() { return _energy; }
    const HubEnergy& energy() const { return _energy; }

    // How long the event still runs (HubCmd Need), 0 = not set; stored
    // with the standards: Ladeziel nach Einsatzzeit charges by it.
    void setNeed(uint16_t minutes, uint32_t now) {
        _std.setNeed(minutes);
        _storeStandards(now, true);
    }

    // The `count` devices on battery that run out first blink for `seconds`
    // (op identify, also in a session), to bring them for charging. Devices
    // without a runtime yet rank by their battery percent. Returns how many.
    uint8_t showWeakest(const HubView& v, uint8_t count, uint8_t seconds, uint32_t now) {
        uint8_t pick[fleet::kMaxTargets];
        uint8_t n = weakestDevs(v, count < fleet::kMaxTargets ? count : fleet::kMaxTargets, pick);
        if (!n) return 0;
        uint8_t targets[fleet::kMaxTargets][6];
        for (uint8_t j = 0; j < n; j++) memcpy(targets[j], v.dev[pick[j]].mac, 6);
        return _fleet->command(fleet::Op::Identify, seconds, 0, targets, n, now) ? n : 0;
    }

    // ── View ─────────────────────────────────────────────────────────────────
    // Fills the device list of v; call after HubView::fillSession().
    void fill(HubView& v, const game::Bridge& b, uint32_t now) {
        v.devCount = v.playCount = 0;
        v.members = v.present = v.lowBattery = v.nearby = 0;
        v.weakestMin = 0;
        v.weakest = -1;
        v.lowRuntime = 0;
        v.storeTarget = 0;
        v.fleetStoreMin = v.fleetEventMin = 0;
        v.needMin = _std.needMin();
        v.allVolume = _std.value(HubStandards::kVolume);
        v.allBright = _std.value(HubStandards::kBright);
        v.allCharge = _std.value(HubStandards::kCharge);
        v.allVibe = _std.value(HubStandards::kVibe);
        v.shortCount = 0;
        uint16_t fleetMa = _energy.fleetSessionMa();
        const game::Bridge::RoundModel& r = b.roundModel();
        bool resolved = v.session && r.type == game::RoundType::Choice &&
                        r.phase == game::Phase::Closed && r.correct != 0;
        if (v.session) {
            for (uint16_t n = 1; n <= b.maxNumber() && v.devCount < HubView::kMaxDevs; n++) {
                const game::Bridge::Device* d = b.device(n);
                if (!d || !d->macKnown) continue;
                HubDev& h = _add(v, d->mac);
                h.n = n;
                h.inSession = true;
                bool here = !d->off && now - d->seenAt < HubView::kPresentMs;
                h.state = here ? HubDev::State::Playing : HubDev::State::Away;
                h.teacher = d->hasStatus && d->teacher;
                h.anonymous = !h.teacher && b.selfAnonymous(n);
                h.operates = d->operates;
                h.kid = d->kid;
                // Its figure like its name: not for a device that plays anonymously.
                h.avatar = h.anonymous ? 0 : d->avatar;
                if (r.pick) {
                    h.pickAt = d->at;
                    h.mark = d->mark;
                }
                h.battery = d->hasStatus ? d->battery : fleet::kNoBattery;
                h.charging = d->hasStatus && d->charging;
                h.usb = h.charging;
                h.rssi = d->rssi;
                h.lage = d->lage;
                h.fw = d->fw;
                h.help = d->help;
                h.people = d->people;
                if (const SetSeen* r = _setSeen(d->mac)) {
                    _settings(h, r->r);
                    h.diag = r->diag;
                }
                if (d->hasStatus) {
                    h.ident = d->ident;
                    h.reported = true;
                }
                // Per device only for devices that play visibly, and never in
                // an anonymous round: the hub's screen is seen by the room.
                bool value = d->hasValue && d->value != game::kNoValue;
                bool open = !h.anonymous && !r.anonymous;
                h.answered = open && value;
                h.value = open && value ? d->value : 0;
                if (open && resolved && here)
                    h.outcome = !value                                            ? 3
                                : game::rightAnswer(r.correct, r.multi, d->value) ? 1
                                                                                  : 2;
                if (!h.teacher) {
                    v.members++;
                    if (here) v.present++;
                }
            }
        }
        if (_fleet->table().allocated()) {
            for (uint16_t i = 0; i < fleet::kMaxFleetDevices && v.devCount < HubView::kMaxDevs;
                 i++) {
                const fleet::FleetTable::Entry* e = _fleet->table().at(i);
                if (!e || memcmp(e->mac, _own, 6) == 0 || v.byMac(e->mac)) continue;
                HubDev& h = _add(v, e->mac);
                const fleet::FleetStatusMsg& s = e->st;
                h.n = s.number;
                h.battery = s.battery;
                h.usb = s.flags & fleet::kFlagUsb;
                h.usbData = s.flags & fleet::kFlagUsbData;
                // Its charger's own state, until a report covers cable time
                // (HubEnergy::cableCharging below).
                h.charging = s.charge == (uint8_t)fleet::Charge::Charging;
                h.rssi = e->rssi;
                h.fw = s.fw;
                h.errors = s.errors;
                h.updErr = s.updateError;
                h.uiMissing = s.update == (uint8_t)fleet::Update::Idle &&
                              s.updateError == (uint8_t)fleet::UpdateError::Download;
                h.wlanHeard = true;
                h.wlanStored = s.flags & fleet::kFlagWifi;
                h.wlanReported = e->wifiReported();
                h.wlanTag = s.wifiTag;
                h.wlanState = s.wifiState;
                h.help = s.help;
                h.diag = s.diag;
                _settings(h, s.settings);
                h.chargeTarget = s.target <= (uint8_t)fleet::Target::Event ? s.target : 0xFF;
                _energy.feed(e->mac, s.power, s.battery, e->heardMs);
                bool updating = s.update == (uint8_t)fleet::Update::Checking ||
                                s.update == (uint8_t)fleet::Update::Downloading ||
                                s.update == (uint8_t)fleet::Update::Installing;
                if (now - e->heardMs >= kGoneMs)
                    h.state = HubDev::State::Gone;
                else if (updating)
                    h.state = HubDev::State::Updating;
                else if (s.flags & fleet::kFlagParked)
                    h.state = HubDev::State::Parked;
                else if (s.state == (uint8_t)fleet::State::Charging)
                    h.state = HubDev::State::Charging;
                else if (s.state == (uint8_t)fleet::State::Standby)
                    h.state = HubDev::State::Standby;
                else
                    h.state = HubDev::State::Nearby;
            }
        }
        // Devices known only from their FleetInfo.
        if (_known) {
            for (uint8_t i = 0; i < kMax && v.devCount < HubView::kMaxDevs; i++) {
                const Known& k = _known[i];
                if (!k.used || !k.infoKnown || now - k.infoAt >= kGoneMs || v.byMac(k.mac))
                    continue;
                if (memcmp(k.mac, _own, 6) == 0) continue;
                HubDev& h = _add(v, k.mac);
                h.n = k.info.number;
                h.battery = k.info.battery;
                h.rssi = k.rssi;
                h.fw = k.info.fw;
                h.state = (k.info.flags & fleet::kInfoParked) ? HubDev::State::Parked
                                                              : HubDev::State::Nearby;
            }
        }
        // Name, role and settings from the FleetInfo.
        for (uint8_t i = 0; i < v.devCount; i++) {
            HubDev& h = v.dev[i];
            const Known* k = _findConst(h.mac);
            if (k && k->infoKnown) {
                const fleet::FleetInfoMsg& m = k->info;
                _displayName(m.name, h.name, sizeof(h.name));
                h.nameNo = _nameNumber(m.name);
                if (!h.inSession) h.teacher = m.flags & fleet::kInfoTeacher;
                h.dark = m.flags & fleet::kInfoDark;
                if ((m.flags & fleet::kInfoParked) && h.state == HubDev::State::Nearby)
                    h.state = HubDev::State::Parked;
                h.lageSet = (uint8_t)(m.lage >> 4);
                if (!h.lage) h.lage = (uint8_t)(m.lage & 0x0F);
                if (!h.inSession) h.usb = m.flags & fleet::kInfoUsb;
                h.detailsKnown = true;
                h.detailsAgeS = (now - k->infoAt) / 1000;
                h.uptimeS = m.uptimeS + (now - k->infoAt) / 1000;
                h.resetReason = m.resetReason;
                h.heapKb = m.heapKb;
                h.hops = m.hops;
                h.txDbm = m.txDbm;
                h.channel = m.channel;
                h.autoUpdate = m.flags & fleet::kInfoAutoUpdate;
                if (!caps::known(h.ident)) h.ident = m.ident;
                h.reported = true;
            }
            if (h.anonymous) {
                // A number per device and round in place of the name (owner,
                // 2026-12-15: new with every round, as the bridge's pseudonyms).
                uint32_t x = 2166136261u ^ v.sessionId;
                x = (x ^ (uint8_t)v.round) * 16777619u;
                x = (x ^ (uint8_t)(v.round >> 8)) * 16777619u;
                for (uint8_t j = 0; j < 6; j++) x = (x ^ h.mac[j]) * 16777619u;
                h.pseudo = (uint16_t)(1000 + x % 9000);
            }
            // A hub (_takeHubs) has no part in the devices' counts and battery.
            if (h.isHub()) continue;
            // On the cable and charging (owner, 2026-12-15: one rule): its
            // last report says USB power and how much current flows into
            // the battery (HubEnergy::cableCharging); in a session its
            // status says whether it charges.
            const HubEnergy::Entry* en = _energy.find(h.mac);
            bool reported = en && en->last.seq;
            if (reported && (en->last.mode & energy::kModeUsb)) h.usb = true;
            if (!h.inSession)
                h.charging = h.onUsb() &&
                             (reported ? HubEnergy::cableCharging(*en, h.charging) : h.charging);
            if (HubView::batteryLow(h)) v.lowBattery++;
            if (!h.onUsb() && h.battery != fleet::kNoBattery)
                h.runtimeMin = _energy.runtimeMin(h.mac, h.battery);
            h.drainMa = _energy.drainMa(h.mac);
            if (en) {
                h.capMah = en->capMah;
                h.save = en->last.save <= fleet::kSaveMax ? en->last.save : 0;
                for (uint8_t l = 1; l <= 2; l++)
                    h.saveMin[l - 1] = savedRuntimeMin(h.runtimeMin, h.drainMa, h.save, l);
                if (h.chargeTarget == 0xFF && en->last.seq)
                    h.chargeTarget = (en->last.mode & energy::kModeEvent)
                                         ? (uint8_t)fleet::Target::Event
                                         : (uint8_t)fleet::Target::Store;
            }
            if (h.chargeTarget == (uint8_t)fleet::Target::Store && h.state != HubDev::State::Gone)
                v.storeTarget++;
            if (h.battery != fleet::kNoBattery) {
                h.fullStoreMin = _energy.fullRuntimeMin(h.mac, 0, fleetMa);
                h.fullEventMin = _energy.fullRuntimeMin(h.mac, 1, fleetMa);
                if (h.state != HubDev::State::Gone && !h.teacher) {
                    if (!v.fleetStoreMin || h.fullStoreMin < v.fleetStoreMin)
                        v.fleetStoreMin = h.fullStoreMin;
                    if (!v.fleetEventMin || h.fullEventMin < v.fleetEventMin)
                        v.fleetEventMin = h.fullEventMin;
                }
            }
            if (!h.inSession && h.state == HubDev::State::Nearby) v.nearby++;
        }
        _markOutdated(v);
        _takeHubs(v);
        _sort(v);
        // The weakest device after sorting, so the index holds.
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& h = v.dev[i];
            if (!h.runtimeMin || !plannedDev(v, h)) continue;
            if (h.runtimeMin < HubView::kWarnMin) v.lowRuntime++;
            if (v.weakest < 0 || h.runtimeMin < v.weakestMin) {
                v.weakest = (int16_t)i;
                v.weakestMin = h.runtimeMin;
            }
        }
        _addPersons(v, b);
        markWarnings(v, _std.needMin());
        _helpCalls(v, now);

        v.pairing = _pairing;
        v.pairLen = (uint8_t)(1 + kPairDirections);
        v.pairSeq[0] = (uint8_t)game::Key::Enter;
        static const game::Key kDir[4] = {game::Key::Up, game::Key::Right, game::Key::Down,
                                          game::Key::Left};
        for (uint8_t i = 0; i < kPairDirections; i++)
            v.pairSeq[1 + i] = (uint8_t)kDir[_pairBits >> (2 * i) & 3];
        v.pairDone = _pairDone;
        v.pairBest = _pairDone ? v.pairLen : _pairBest;
        v.pairBestDev = -1;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (_pairBest && memcmp(v.dev[i].mac, _pairMac, 6) == 0) v.pairBestDev = i;
    }

    // The help call of this device was seen at the hub (HubCmd HelpOk).
    void helpOk(const uint8_t* mac) {
        for (uint8_t i = 0; i < _callCount; i++) {
            if (memcmp(_calls[i].mac, mac, 6) != 0) continue;
            for (uint8_t k = i; k + 1 < _callCount; k++) _calls[k] = _calls[k + 1];
            _callCount--;
            return;
        }
    }

   private:
    static constexpr uint32_t kJoinHoldMs = 10000;
    // Help calls kept open at once; a further one replaces the oldest.
    static constexpr uint8_t kCalls = 4;

    struct HelpSeen {
        uint8_t mac[6];
        uint8_t seq;
    };
    struct HelpCall {
        uint8_t mac[6];
        uint32_t at;
    };

    struct Known {
        bool used;
        uint8_t mac[6];
        bool infoKnown;
        fleet::FleetInfoMsg info;
        int8_t rssi;
        uint32_t infoAt;
        uint32_t askedAt;
        uint8_t asks;  // requests without an answer
    };

    FleetManager* _fleet = nullptr;
    GameManager* _game = nullptr;
    uint8_t _own[6] = {};
    Known* _known = nullptr;
    HubTrace* _trace = nullptr;
    uint32_t _lastAsk = 0;
    HubEnergy _energy;
    HubStandards _std;
    HubStandards::Dev* _stdScratch = nullptr;  // HubView::kMaxDevs, PSRAM
    HubStandards::Send* _stdSend = nullptr;    // kSends, PSRAM
    // The members' volume, brightness and vibration level (noteSettings),
    // PSRAM.
    struct SetSeen {
        uint8_t mac[6];
        fleet::SettingsReport r;
        fleet::DiagReport diag;
    };
    SetSeen* _seen = nullptr;
    uint8_t _seenCount = 0;
    uint32_t _stdCheckAt = 0;
    uint32_t _recsDirtyAt = 0;  // records changed and not stored yet, 0 = none

    HelpSeen _helpSeen[kMax] = {};
    uint8_t _helpSeenCount = 0;
    HelpCall _calls[kCalls] = {};
    uint8_t _callCount = 0;

    bool _joinPending = false;
    uint8_t _joinMac[6] = {};
    uint32_t _joinAt = 0;

    bool _hasFound = false;  // setFound()
    fwver::Version _found = {};
    bool _pairing = false;
    bool _pairDone = false;
    uint16_t _pairBits = 0;
    uint8_t _pairBest = 0;
    uint8_t _pairMac[6] = {};
    uint32_t _pairSentAt = 0;

    void _sendPair(uint32_t now) {
        _pairSentAt = now;
        _fleet->command(fleet::Op::Pair, kPairDirections, _pairBits, nullptr, 0, now);
    }

    Known* _find(const uint8_t* mac) {
        if (!_known) return nullptr;
        for (uint8_t i = 0; i < kMax; i++)
            if (_known[i].used && memcmp(_known[i].mac, mac, 6) == 0) return &_known[i];
        return nullptr;
    }
    const Known* _findConst(const uint8_t* mac) const {
        return const_cast<HubDevices*>(this)->_find(mac);
    }

    Known* _slot(const uint8_t* mac, uint32_t now) {
        if (Known* k = _find(mac)) return k;
        if (!_known) return nullptr;
        Known* pick = nullptr;
        for (uint8_t i = 0; i < kMax && !pick; i++)
            if (!_known[i].used) pick = &_known[i];
        if (!pick) {
            pick = &_known[0];
            for (uint8_t i = 1; i < kMax; i++)
                if ((int32_t)(_known[i].infoAt - pick->infoAt) < 0) pick = &_known[i];
        }
        memset(pick, 0, sizeof(Known));
        pick->used = true;
        memcpy(pick->mac, mac, 6);
        pick->infoAt = now;
        return pick;
    }

    // v.newest: this hub's version, a newer one a device reports or the one
    // the hub found in its release. A device is outdated when it reported and
    // is older.
    void _markOutdated(HubView& v) const {
        v.newest = caps::own().fw;
        if (_hasFound && fwver::compare(_found, v.newest) > 0) v.newest = _found;
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& h = v.dev[i];
            if (caps::known(h.ident) && fwver::compare(h.ident.fw, v.newest) > 0)
                v.newest = h.ident.fw;
        }
        v.outdated = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            HubDev& h = v.dev[i];
            h.outdated = h.reported && fwver::compare(h.ident.fw, v.newest) < 0;
            if (h.outdated && h.state != HubDev::State::Gone) v.outdated++;
        }
    }

    void _onInfo(const uint8_t* mac, const fleet::FleetInfoMsg& m, int8_t rssi, uint32_t now) {
        Known* k = _slot(mac, now);
        if (!k) return;
        k->infoKnown = true;
        k->info = m;
        k->rssi = rssi;
        k->infoAt = now;
        k->asks = 0;
        if (!_pairing || _pairDone || !m.pair) return;
        if (m.pair == fleet::kPairDone) {
            // The sequence is complete: this device becomes a teacher device.
            _pairDone = true;
            memcpy(_pairMac, mac, 6);
            _pairBest = (uint8_t)(1 + kPairDirections);
            const uint8_t t[1][6] = {{mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]}};
            _fleet->command(fleet::Op::Role, 1, 0, t, 1, now);
            all(fleet::Op::Pair, 0, now);
            Logger::i("[hub] teacher device paired by keys");
            return;
        }
        if (m.pair >= _pairBest) {
            _pairBest = m.pair;
            memcpy(_pairMac, mac, 6);
        }
    }

    // FleetInfo for every device without one (or an old one), in batches
    // of up to kMaxTargets, every kAskGapMs; never while a round is open.
    void _askInfos(uint32_t now) {
        if (now - _lastAsk < kAskGapMs) return;
        const game::Bridge& b = _game->bridge();
        const game::Bridge::RoundModel& r = b.roundModel();
        if (_game->isBridge() && b.active() && r.type != game::RoundType::Idle &&
            r.phase != game::Phase::Closed)
            return;
        uint8_t targets[fleet::kMaxTargets][6];
        uint8_t count = 0;
        // fw: the firmware its FleetStatus names, 0 = unknown.
        auto consider = [&](const uint8_t* mac, uint32_t fw) {
            if (count >= fleet::kMaxTargets || memcmp(mac, _own, 6) == 0) return;
            Known* k = _slot(mac, now);
            if (!k) return;
            bool due = !k->infoKnown || now - k->infoAt >= kRefreshMs || (fw && k->info.fw != fw);
            // Unanswered requests: every kAskGapMs three times, then once a
            // refresh period.
            uint32_t gap = k->asks < 3 ? kAskGapMs : kRefreshMs;
            if (!due || (k->askedAt && now - k->askedAt < gap)) return;
            for (uint8_t i = 0; i < count; i++)
                if (memcmp(targets[i], mac, 6) == 0) return;
            memcpy(targets[count++], mac, 6);
            k->askedAt = now;
            if (k->asks < 255) k->asks++;
        };
        if (_game->isBridge() && b.active())
            for (uint16_t n = 1; n <= b.maxNumber(); n++) {
                const game::Bridge::Device* d = b.device(n);
                if (d && d->macKnown) consider(d->mac, 0);
            }
        if (_fleet->table().allocated())
            for (uint16_t i = 0; i < fleet::kMaxFleetDevices; i++) {
                const fleet::FleetTable::Entry* e = _fleet->table().at(i);
                if (e && now - e->heardMs < kGoneMs) consider(e->mac, e->st.fw);
            }
        if (!count) return;
        _lastAsk = now;
        _fleet->command(fleet::Op::Info, 0, 0, targets, count, now);
    }

    // Buzzer teilen: the persons 2-4 behind the devices (HubView::playCount),
    // each a copy of its buzzer with its own answer.
    static void _addPersons(HubView& v, const game::Bridge& b) {
        v.playCount = v.devCount;
        if (!v.session) return;
        const game::Bridge::RoundModel& r = b.roundModel();
        const bool resolved =
            r.type == game::RoundType::Choice && r.phase == game::Phase::Closed && r.correct != 0;
        for (uint16_t n = b.nextNumber(b.maxNumber()); n; n = b.nextNumber(n)) {
            const game::Bridge::Device* d = b.device(n);
            const HubDev* at = v.byNumber(game::share::deviceOf(n));
            if (!at || at->teacher) continue;
            const bool here = at->state == HubDev::State::Playing;
            v.members++;
            if (here) v.present++;
            if (v.playCount >= HubView::kMaxDevs) continue;
            HubDev& h = v.dev[v.playCount];
            h = *at;
            h.n = n;
            h.person = d->person;
            h.score = 0;
            const bool value = d->hasValue && d->value != game::kNoValue;
            const bool open = !h.anonymous && !r.anonymous;
            h.answered = open && value;
            h.value = open && value ? d->value : 0;
            h.outcome = !(open && resolved && here)                       ? 0
                        : !value                                          ? 3
                        : game::rightAnswer(r.correct, r.multi, d->value) ? 1
                                                                          : 2;
            v.playCount++;
        }
    }

    // A new help mark (its running number not seen before) opens a call; a
    // device calling again while its call is open keeps its place.
    void _helpCalls(HubView& v, uint32_t now) {
        for (uint8_t i = 0; i < v.devCount; i++) {
            const HubDev& h = v.dev[i];
            if (!h.help) continue;
            HelpSeen* seen = nullptr;
            for (uint8_t k = 0; k < _helpSeenCount && !seen; k++)
                if (memcmp(_helpSeen[k].mac, h.mac, 6) == 0) seen = &_helpSeen[k];
            if (seen && seen->seq == h.help) continue;
            if (!seen) {
                seen = &_helpSeen[_helpSeenCount < kMax ? _helpSeenCount++ : now % kMax];
                memcpy(seen->mac, h.mac, 6);
            }
            seen->seq = h.help;
            Logger::w("[hub] help call from %02x:%02x:%02x:%02x:%02x:%02x (%u)", h.mac[0], h.mac[1],
                      h.mac[2], h.mac[3], h.mac[4], h.mac[5], h.help);
            bool open = false;
            for (uint8_t k = 0; k < _callCount; k++)
                if (memcmp(_calls[k].mac, h.mac, 6) == 0) open = true;
            if (open) continue;
            if (_callCount == kCalls) helpOk(_calls[0].mac);
            memcpy(_calls[_callCount].mac, h.mac, 6);
            _calls[_callCount++].at = now;
        }
        v.helpCount = _callCount;
        if (!_callCount) return;
        memcpy(v.helpMac, _calls[0].mac, 6);
        v.helpAgeS = (uint16_t)((now - _calls[0].at) / 1000);
        const HubDev* d = v.byMac(_calls[0].mac);
        if (d && d->name[0])
            snprintf(v.helpName, sizeof(v.helpName), "%s", d->name);
        else if (d && d->n)
            snprintf(v.helpName, sizeof(v.helpName), "Gerät %u", d->n);
        else
            snprintf(v.helpName, sizeof(v.helpName), "Gerät %02X%02X", _calls[0].mac[4],
                     _calls[0].mac[5]);
    }

    // The hubs leave the device list for v.hubs (owner, 2026-12-15: the
    // Geräte page shows them first, in a look of their own); the counts of
    // _markOutdated keep them.
    static void _takeHubs(HubView& v) {
        v.hubCount = 0;
        uint8_t keep = 0;
        for (uint8_t i = 0; i < v.devCount; i++) {
            if (v.dev[i].isHub()) {
                if (v.hubCount < HubView::kHubs) v.hubs[v.hubCount++] = v.dev[i];
                continue;
            }
            if (keep != i) v.dev[keep] = v.dev[i];
            keep++;
        }
        v.devCount = keep;
    }

    // ── Standards ────────────────────────────────────────────────────────────
    using Dev = HubStandards::Dev;
    // Keys "std2" and "devs2" since Vibration; "std" and "devs" (three
    // kinds) are read once and left for an older firmware.
    static constexpr const char* kStdNs = "hubstd";
    static constexpr uint32_t kStdCheckMs = 1000;    // latecomers looked for
    static constexpr uint32_t kRecsStoreMs = 10000;  // records stored after a change
    static constexpr uint8_t kSends = 4;

    const SetSeen* _setSeen(const uint8_t* mac) const {
        for (uint8_t i = 0; _seen && i < _seenCount; i++)
            if (memcmp(_seen[i].mac, mac, 6) == 0) return &_seen[i];
        return nullptr;
    }

    static fleet::Op _stdOp(uint8_t kind) {
        return kind == HubStandards::kVolume   ? fleet::Op::Volume
               : kind == HubStandards::kBright ? fleet::Op::Brightness
               : kind == HubStandards::kVibe   ? fleet::Op::Vibration
                                               : fleet::Op::Charge;
    }

    static void _settings(HubDev& h, const fleet::SettingsReport& r) {
        h.setFlags = r.flags;
        h.volume = r.volume;
        h.bright = r.bright;
    }

    // The records in PSRAM where there is some (the C5 hub's internal RAM is
    // short), then what the hub stored.
    void _beginStandards() {
        const size_t recs = sizeof(HubStandards::Rec) * HubStandards::kMaxDevs;
        const size_t run = sizeof(uint32_t) * HubStandards::kMaxDevs * HubStandards::kRun;
        void* r = heap_caps_calloc(1, recs, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!r) r = calloc(1, recs);
        void* t = heap_caps_calloc(1, run, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!t) t = calloc(1, run);
        // Room to work in: the devices as HubStandards sees them, the sends,
        // and the members' reports (noteSettings).
        const size_t work = sizeof(Dev) * HubView::kMaxDevs + sizeof(HubStandards::Send) * kSends +
                            sizeof(SetSeen) * HubStandards::kMaxDevs;
        void* w = heap_caps_calloc(1, work, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!w) w = calloc(1, work);
        if (!r || !t || !w) {
            Logger::e("[hub] out of memory for the standards");
            free(r);
            free(t);
            free(w);
            r = t = w = nullptr;
        }
        _stdScratch = (Dev*)w;
        _stdSend =
            w ? (HubStandards::Send*)((uint8_t*)w + sizeof(Dev) * HubView::kMaxDevs) : nullptr;
        _seen = w ? (SetSeen*)((uint8_t*)_stdSend + sizeof(HubStandards::Send) * kSends) : nullptr;
        _std.begin((HubStandards::Rec*)r, (uint32_t*)t);
        Preferences p;
        if (!p.begin(kStdNs, true)) return;
        // Since Vibration std2/devs2; a hub with only std/devs takes those
        // over (HubStandards::loadV1) and stores them anew.
        const bool v2 = p.isKey("std2") || p.isKey("devs2");
        const char* stdKey = v2 ? "std2" : "std";
        const char* devsKey = v2 ? "devs2" : "devs";
        const size_t recSize = v2 ? sizeof(HubStandards::Rec) : sizeof(HubStandards::RecV1);
        HubStandards::Saved saved{};
        const size_t stdLen = p.getBytesLength(stdKey);
        const bool hasStd =
            stdLen && stdLen <= sizeof(saved) && p.getBytes(stdKey, &saved, stdLen) == stdLen;
        size_t len = p.getBytesLength(devsKey);
        uint8_t n = 0;
        uint8_t* buf = nullptr;
        if (r && len && len % recSize == 0 && len <= recSize * HubStandards::kMaxDevs) {
            buf = (uint8_t*)heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!buf) buf = (uint8_t*)malloc(len);
            if (buf && p.getBytes(devsKey, buf, len) == len) n = (uint8_t)(len / recSize);
        }
        p.end();
        const bool takeOver = !v2 && (hasStd || n);
        if (v2)
            _std.load(hasStd && stdLen == sizeof(saved) ? &saved : nullptr,
                      (const HubStandards::Rec*)buf, n);
        else
            _std.loadV1(hasStd ? &saved : nullptr, hasStd ? stdLen : 0, n ? buf : nullptr,
                        n ? len : 0);
        free(buf);
        // Taken over: both in the new layout at once, so a restart finds
        // them together.
        if (takeOver) _storeStandards(0, true);
        Logger::i(
            "[hub] standards%s: volume %u, brightness step %u, charge %u, vibration %u, "
            "%u devices",
            takeOver ? " (taken over)" : "", _std.value(HubStandards::kVolume),
            _std.value(HubStandards::kBright), _std.value(HubStandards::kCharge),
            _std.value(HubStandards::kVibe), n);
    }

    // The standards at once; the records kRecsStoreMs after their last
    // change (now: right away).
    void _storeStandards(uint32_t now, bool recsNow) {
        const bool std = _std.takeStdDirty();
        if (_std.takeRecsDirty() && !_recsDirtyAt) _recsDirtyAt = now ? now : 1;
        const bool recs = _recsDirtyAt && (recsNow || now - _recsDirtyAt >= kRecsStoreMs);
        if (!std && !recs) return;
        Preferences p;
        if (!p.begin(kStdNs, false)) {
            Logger::e("[hub] standards could not be stored");
            return;
        }
        bool ok = true;
        if (std) {
            const HubStandards::Saved& s = _std.saved();
            ok = p.putBytes("std2", &s, sizeof(s)) == sizeof(s);
        }
        if (recs && _std.recs()) {
            const size_t len = sizeof(HubStandards::Rec) * _std.recCount();
            ok = (len ? p.putBytes("devs2", _std.recs(), len) == len
                      : !p.isKey("devs2") || p.remove("devs2")) &&
                 ok;
            _recsDirtyAt = 0;
        }
        p.end();
        if (!ok) Logger::e("[hub] standards could not be stored");
    }

    // The devices of v as HubStandards sees them (the hubs are not in v.dev).
    static uint8_t _stdDevs(const HubView& v, Dev* out) {
        uint8_t n = 0;
        if (!out) return 0;
        for (uint8_t i = 0; i < v.devCount && n < HubView::kMaxDevs; i++) {
            const HubDev& h = v.dev[i];
            Dev& d = out[n++];
            d = Dev{};
            d.mac = h.mac;
            d.reach = h.state != HubDev::State::Gone && h.state != HubDev::State::Elsewhere &&
                      h.state != HubDev::State::Updating && h.state != HubDev::State::Away;
            d.session = h.inSession;
            d.parked = h.state == HubDev::State::Parked;
            d.reported = h.setFlags & fleet::kSetKnown;
            d.piezo = h.setFlags & fleet::kSetPiezo;
            d.vibe = h.setFlags & fleet::kSetVibe;
            d.volume = h.volume;
            d.bright = h.bright;
            d.vibeLevel = fleet::vibeLevel(h.setFlags);
            d.battery = h.battery != fleet::kNoBattery;
            d.chargeTarget = h.chargeTarget;
            d.fullStoreMin = h.fullStoreMin;
        }
        return n;
    }

    // Latecomers and Ladeziel nach Einsatzzeit, every kStdCheckMs.
    void _serveStandards(const HubView& v, uint32_t now) {
        if (now - _stdCheckAt < kStdCheckMs || !_stdSend) return;
        _stdCheckAt = now;
        const uint8_t n = _stdDevs(v, _stdScratch);
        HubStandards::Send* out = _stdSend;
        const uint8_t k = _std.due(_stdScratch, n, now, out, kSends);
        for (uint8_t i = 0; i < k; i++) {
            _fleet->command(_stdOp(out[i].kind), out[i].arg, 0, out[i].macs, out[i].count, now);
            Logger::i("[hub] standard %u: %u to %u devices", out[i].kind, out[i].arg, out[i].count);
        }
        _storeStandards(now, false);
    }

    static HubDev& _add(HubView& v, const uint8_t* mac) {
        HubDev& h = v.dev[v.devCount++];
        memset(&h, 0, sizeof(h));
        memcpy(h.mac, mac, 6);
        h.battery = fleet::kNoBattery;
        h.hops = 0xFF;
        h.chargeTarget = 0xFF;
        return h;
    }

   public:
    // The name shown for the device name raw (16 bytes) into out; its number.
    static uint16_t readName(const char* raw, char* out, size_t size) {
        _displayName(raw, out, size);
        return _nameNumber(raw);
    }

   private:
    // "buzzer-12-koi" -> "Koi"; another name as it is.
    static void _displayName(const char* raw, char* out, size_t size) {
        char name[17];
        memcpy(name, raw, 16);
        name[16] = 0;
        const char* last = strrchr(name, '-');
        const char* part = last && last[1] ? last + 1 : name;
        strlcpy(out, part, size);
        if (part != name && out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
    }

    // "buzzer-12-koi" -> 12: the part of the name made of digits only, 0 = none.
    static uint16_t _nameNumber(const char* raw) {
        uint32_t n = 0;
        uint8_t digits = 0;
        for (uint8_t i = 0; i <= 16; i++) {
            char c = i < 16 ? raw[i] : 0;
            if (c >= '0' && c <= '9') {
                n = n * 10 + (uint32_t)(c - '0');
                digits++;
                continue;
            }
            bool end = c == 0 || c == '-';
            if (end && digits && digits <= 4) return (uint16_t)n;
            if (c == 0) break;
            n = 0;
            digits = c == '-' ? 0 : 5;  // digits inside a word do not count
        }
        return 0;
    }

    // Session numbers first, then the others by number, gone ones last.
    static void _sort(HubView& v) {
        auto rank = [](const HubDev& d) -> uint32_t {
            uint32_t group = d.inSession ? 0 : d.state == HubDev::State::Gone ? 2 : 1;
            return group << 16 | (d.n ? d.n : 0xFFFF);
        };
        for (uint8_t i = 1; i < v.devCount; i++) {
            HubDev x = v.dev[i];
            uint32_t rx = rank(x);
            int j = i - 1;
            while (j >= 0 && rank(v.dev[j]) > rx) {
                v.dev[j + 1] = v.dev[j];
                j--;
            }
            v.dev[j + 1] = x;
        }
    }
};

}  // namespace display
