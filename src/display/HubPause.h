#pragma once
// The Pausenblatt's facts (owner, 2026-12-21, docs/hub.md "Pause"), pure: how
// the buzzers are held now and who holds them how, what each key does in the
// round that stands, the side keys per build, and whether everyone is there.
// HubPauseSheet.h draws them; the hub shows numbers and the names of the
// devices someone has to look after, never the standings.

#include <stdint.h>

#include "../game/Lage.h"
#include "HubView.h"

namespace display {

// The ways to hold a buzzer the sheet tells apart: quer and quer-links look
// the same from the front of the room.
enum class PausePose : uint8_t { Upright, Across, Flat };
static constexpr uint8_t kPausePoses = 3;

inline uint8_t pausePoseMask(PausePose p) {
    using game::Lage;
    using game::lageBit;
    switch (p) {
        case PausePose::Upright:
            return lageBit(Lage::Hochkant);
        case PausePose::Across:
            return (uint8_t)(lageBit(Lage::Quer) | lageBit(Lage::QuerLinks));
        default:
            return lageBit(Lage::Liegend);
    }
}

struct PauseHold {
    bool must = false;                // the round asks for one way, the keys wait for it
    bool ok[kPausePoses] = {};        // the ways that are fine now
    uint16_t held[kPausePoses] = {};  // devices in reach held that way
    uint16_t known = 0;               // devices in reach that say how they are held
    uint16_t right = 0;               // of them held in one of the fine ways
    // The way to show large: the one asked for, else the first fine one.
    PausePose first() const {
        for (uint8_t i = 0; i < kPausePoses; i++)
            if (ok[i]) return (PausePose)i;
        return PausePose::Upright;
    }
    // Upright and across are both fine: two pictures side by side.
    bool choice() const { return ok[0] && ok[1]; }
};

// A device that plays along and is heard: it counts.
inline bool pauseCounts(const HubView& v, const HubDev& d) {
    if (d.teacher) return false;
    return v.session ? d.inSession && d.state == HubDev::State::Playing
                     : d.state == HubDev::State::Nearby;
}

inline PauseHold pauseHold(const HubView& v) {
    using game::Hold;
    PauseHold h;
    const uint8_t fit = game::fitMask(v.hold, v.allow);
    uint8_t mask = fit;
    h.must = fit != 0;
    if (!mask) mask = v.allow;
    if (!mask) {
        // The keys follow the device only in auto and waehlen; else they
        // stand as held hochkant, which a buzzer flat on the table keeps.
        mask = v.hold == Hold::Auto || v.hold == Hold::Waehlen
                   ? game::kLageAll
                   : (uint8_t)(game::lageBit(game::Lage::Hochkant) |
                               game::lageBit(game::Lage::Liegend));
    }
    for (uint8_t i = 0; i < kPausePoses; i++) h.ok[i] = (mask & pausePoseMask((PausePose)i)) != 0;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const HubDev& d = v.dev[i];
        const uint8_t bit = game::lageBit((game::Lage)d.lage);
        if (!bit || !pauseCounts(v, d)) continue;
        h.known++;
        if (mask & bit) h.right++;
        for (uint8_t p = 0; p < kPausePoses; p++)
            if (pausePoseMask((PausePose)p) & bit) h.held[p]++;
    }
    return h;
}

// The device is held in a way the round does not take.
inline bool pauseTurns(const HubView& v, const HubDev& d) {
    const uint8_t fit = game::fitMask(v.hold, v.allow);
    const uint8_t bit = game::lageBit((game::Lage)d.lage);
    return fit && bit && !(fit & bit) && pauseCounts(v, d);
}

// One line of the key guide: the key's mark (HubUi::KeyMark order below), its
// name and what it does.
enum class PauseKey : uint8_t { Buzz, Mitte, Cross, UpDown };
struct PauseRow {
    PauseKey key;
    uint16_t keys;  // the answer keys that are lit (game::Key bits), 0 = all
    const char* name;
    const char* does;
};
static constexpr uint8_t kPauseRows = 3;

// Buzzer teilen: how many parts the picture's ring shows, the most people at
// one buzzer, 0 where the round takes the buzzer as one.
inline uint8_t pausePeople(const HubView& v) {
    if (v.sharing == game::share::Mode::Off || v.pick || v.direct) return 0;
    if (v.type != game::RoundType::Idle && !game::share::perPerson(v.type, v.tilt)) return 0;
    uint8_t most = 2;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const HubDev& d = v.dev[i];
        if (d.inSession && !d.teacher && d.people > most) most = d.people;
    }
    return most;
}

// What the keys do in the round that stands; without one what they do in
// every round. Returns the number of rows.
inline uint8_t pauseRows(const HubView& v, PauseRow* out) {
    using game::RoundType;
    static const PauseRow kBuzzFirst = {PauseKey::Buzz, 0, "Großer Knopf", "Der erste Druck zählt"};
    static const PauseRow kBack = {PauseKey::Mitte, 0, "Mitte 1 s halten",
                                   "Nimmt die Antwort zurück"};
    // Buzzer teilen: answer, pass on (game/Share.h).
    static const PauseRow kPass = {PauseKey::Buzz, 0, "Großer Knopf", "Zur nächsten Person"};
    static const PauseRow kBackLast = {PauseKey::Mitte, 0, "Mitte 1 s halten",
                                       "Letzte Antwort zurück"};
    if (v.sharing == game::share::Mode::Ask && v.type == RoundType::Idle && !v.pick) {
        out[0] = {PauseKey::UpDown, 0, "Hoch und Runter", "Wie viele ihr seid"};
        return 1;
    }
    if (pausePeople(v)) {
        if (v.type == RoundType::Scale)
            out[0] = {PauseKey::UpDown, 0, "Hoch und Runter", "Ändern deinen Wert"};
        else
            out[0] = {PauseKey::Cross, v.type == RoundType::Idle ? (uint16_t)0 : v.keyMask,
                      "Richtungen",
                      v.type == RoundType::Votes ? "Abstimmen, weiterreichen"
                                                 : "Antworten, weiterreichen"};
        out[1] = kPass;
        if (v.firstOnly) return 2;
        out[2] = kBackLast;
        return 3;
    }
    if (v.pick) {
        out[0] = {PauseKey::Cross, 0, "Richtungen", "Zu deiner Figur"};
        out[1] = {PauseKey::Mitte, 0, "Mitte", "Nimmt die Figur"};
        return 2;
    }
    switch (v.type) {
        case RoundType::Choice:
            if (v.firstOnly) {
                out[0] = {PauseKey::Cross, v.keyMask, "Richtungen", "Der erste Druck zählt"};
                return 1;
            }
            out[0] = {PauseKey::Cross, v.keyMask, "Richtungen", "Antwort geben"};
            out[1] = kBack;
            return 2;
        case RoundType::Votes:
            out[0] = {PauseKey::Cross, v.keyMask, "Richtungen", "Jeder Druck eine Stimme"};
            out[1] = {PauseKey::Mitte, 0, "Mitte 1 s halten", "Nimmt alle Stimmen zurück"};
            return 2;
        case RoundType::Scale:
            if (v.firstOnly) {
                out[0] = {PauseKey::UpDown, 0, "Hoch und Runter", "Der erste Wert zählt"};
                return 1;
            }
            out[0] = {PauseKey::UpDown, 0, "Hoch und Runter", "Ändern deinen Wert"};
            // Without the Mitte as its key (link `confirm`) every step counts
            // and nothing is taken back (game/InputRule.h).
            if (!(v.keyMask & (1u << (uint8_t)game::Key::Enter))) return 1;
            out[1] = {PauseKey::Mitte, 0, "Mitte", "Gibt den Wert ab"};
            out[2] = kBack;
            return 3;
        case RoundType::Race:
            if (v.raise) {
                out[0] = {PauseKey::Buzz, 0, "Großer Knopf", "Meldet dich"};
                out[1] = {PauseKey::Mitte, 0, "Mitte 1 s halten", "Nimmt die Hand runter"};
                return 2;
            }
            out[0] = kBuzzFirst;
            return 1;
        default:
            out[0] = {PauseKey::Buzz, 0, "Großer Knopf", "Dabei sein, Schnellrunde"};
            out[1] = {PauseKey::Cross, 0, "Richtungen", "Antwort geben"};
            out[2] = kBack;
            return 3;
    }
}

// Which builds play along: they have the Hilfe-Taste and Helligkeit on
// different keys (docs/glossary.md).
struct PauseBuilds {
    bool v1 = false, v2 = false;
};
inline PauseBuilds pauseBuilds(const HubView& v) {
    PauseBuilds b;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const HubDev& d = v.dev[i];
        if (v.session ? !d.inSession : d.state == HubDev::State::Gone) continue;
        if (d.ident.board == caps::kBoardBuzzerRev1) b.v1 = true;
        if (d.ident.board == caps::kBoardBuzzerRev2) b.v2 = true;
    }
    if (!b.v1 && !b.v2) b.v1 = b.v2 = true;
    return b;
}

// Is everyone there: numbers, and why a device needs a look.
enum class PauseCare : uint8_t { Fine, Away, Battery, Weak };
inline PauseCare pauseCare(const HubView& v, const HubDev& d) {
    if (d.teacher ? !d.inSession : v.session && !d.inSession) return PauseCare::Fine;
    if (d.inSession && d.state == HubDev::State::Away) return PauseCare::Away;
    if (!d.teacher && !pauseCounts(v, d)) return PauseCare::Fine;
    if (HubView::batteryLow(d)) return PauseCare::Battery;
    return d.rssi && d.rssi < HubView::kWeakRssi ? PauseCare::Weak : PauseCare::Fine;
}
struct PauseCrowd {
    uint16_t here = 0, all = 0;  // players in reach, all
    uint16_t weak = 0, low = 0;  // of the devices: weak reception, low battery
    uint16_t away = 0;
};
inline PauseCrowd pauseCrowd(const HubView& v) {
    PauseCrowd c;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const HubDev& d = v.dev[i];
        const bool here =
            pauseCounts(v, d) || (d.teacher && d.inSession && d.state != HubDev::State::Away);
        if (pauseCounts(v, d)) c.here++;
        if (here && HubView::batteryLow(d)) c.low++;
        if (here && d.rssi && d.rssi < HubView::kWeakRssi) c.weak++;
        if (pauseCare(v, d) == PauseCare::Away) c.away++;
    }
    c.all = v.session ? (v.members > v.present ? v.members : v.present) : c.here;
    if (v.session) c.here = v.present;
    return c;
}

}  // namespace display
