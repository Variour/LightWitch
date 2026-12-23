#pragma once
#include <stdint.h>
#include <stdio.h>

#include "HubView.h"

// What runs without a session (docs/room-games.md) in the words of the hub's
// screen. Pure; German, as on the screen.
namespace display {

// "11 grün, 1 gelb, 2 rot", the colours in use; "noch nichts" without a
// press. Returns the sum.
inline uint32_t asideCounts(const HubAsideView& a, char* out, size_t len) {
    static const char* const kNames[3] = {"rot", "gelb", "grün"};
    uint32_t sum = 0;
    size_t at = 0;
    if (len) out[0] = 0;
    for (int8_t i = 2; i >= 0; i--) {
        if (!(a.colors & (1u << i))) continue;
        sum += a.counts[i];
        if (at < len)
            at += (size_t)snprintf(out + at, len - at, "%s%u %s", at ? ", " : "", a.counts[i],
                                   kNames[i]);
    }
    if (!sum) snprintf(out, len, "noch nichts");
    return sum;
}

// The key on Bereit, on two lines: "Ohne Sitzung", "Feedback 14" while the
// Feedback-Buzzers count, "Spiel noch 1:23".
inline void asideKey(const HubAsideView& a, char* out, size_t len) {
    using Fb = HubAsideView::Fb;
    using Game = HubAsideView::Game;
    if (a.game == Game::Crash)
        snprintf(out, len, "Spiel noch %u:%02u", a.leftS / 60, a.leftS % 60);
    else if (a.game == Game::Groups)
        snprintf(out, len, "%u Gruppen", a.groups);
    else if (a.fb == Fb::Run || a.fb == Fb::Ending)
        snprintf(out, len, "Feedback %u", (unsigned)(a.counts[0] + a.counts[1] + a.counts[2]));
    else
        snprintf(out, len, "Ohne Sitzung");
}

// The row on Bereit without a free buzzer: what runs, else what there is.
inline void asideTile(const HubAsideView& a, const char*& label, char* out, size_t len) {
    using Fb = HubAsideView::Fb;
    using Game = HubAsideView::Game;
    label = "OHNE SITZUNG";
    if (a.game != Game::None && a.game != Game::Few) {
        const bool crash = a.game == Game::Crash || a.game == Game::Over ||
                           (a.game == Game::Call && a.next == Game::Crash);
        if (a.game == Game::Crash)
            snprintf(out, len, "Farben-Crash, noch %u:%02u", a.leftS / 60, a.leftS % 60);
        else
            snprintf(out, len, "%s", crash ? "Farben-Crash" : "Finde deine Gruppe");
        return;
    }
    switch (a.fb) {
        case Fb::Run:
        case Fb::Ending:
            label = "FEEDBACK LÄUFT";
            asideCounts(a, out, len);
            return;
        case Fb::Pick:
            snprintf(out, len, "Feedback einrichten");
            return;
        case Fb::Done:
            snprintf(out, len,
                     a.saved == HubAsideView::Saved::Yes ? "Feedback gespeichert"
                                                         : "Feedback nicht gespeichert");
            return;
        default:
            snprintf(out, len, "Feedback und Spiele");
            return;
    }
}

// How a Feedback-Buzzer stands: "aktuell", "vor 12 min gelesen", "nicht
// erreichbar, vor 2 h".
inline void asideRead(const HubAsideView::One& o, char* out, size_t len) {
    char ago[24] = "";
    const bool known = o.read && o.agoMin != HubAsideView::kAgoUnknown;
    if (known && o.agoMin >= 48 * 60)
        snprintf(ago, sizeof(ago), "vor %u Tagen", o.agoMin / (24 * 60));
    else if (known && o.agoMin >= 120)
        snprintf(ago, sizeof(ago), "vor %u h", o.agoMin / 60);
    else if (known && o.agoMin >= 2)
        snprintf(ago, sizeof(ago), "vor %u min", o.agoMin);
    if (!o.near)
        snprintf(out, len, "nicht erreichbar%s%s", ago[0] ? ", " : "", ago);
    else if (ago[0])
        snprintf(out, len, "%s gelesen", ago);
    else
        snprintf(out, len, "%s", o.read ? "aktuell" : "noch nicht gelesen");
}

}  // namespace display
