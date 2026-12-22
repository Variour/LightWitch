#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "HubRounds.h"
#include "HubSessionText.h"
#include "HubView.h"

namespace display {

// "Sitzung beendet" (owner, 2026-12-21, docs/glossary.md): what the hub knows
// of the session it just led, for the page after its end. In RAM only, until
// the next session starts: the Endstand names people, the log on the SD card
// holds sums. Pure: no card, no screen.

// One of the Teilnehmende in the Endstand.
struct EndPlayer {
    uint16_t n;
    uint16_t nameNo;
    uint8_t avatar;
    uint8_t score;
    uint8_t place;   // 1 = first; the same score shares the place
    bool anonymous;  // shown without name and figure
    uint8_t person;  // Buzzer teilen: 1-4 at a shared buzzer, 0 = it is not shared
    char name[sizeof(HubDev::name)];
};

// What HubLog knows of the session that ended.
struct LogEnd {
    uint32_t seconds = 0;
    uint16_t members = 0;
    uint16_t rounds = 0;   // written on the card
    bool failed = false;   // the last row could not be written
    bool resumed = false;  // the hub restarted in the session
    char level[64] = "";   // its group (HubGroups), "" = none
    char name[128] = "";   // its folder, "" = none
};

struct SessionEnd {
    enum class Store : uint8_t {
        Card,  // its rounds are in protokoll.csv
        Part,  // the card failed on the way: not all of them
        None,  // no SD card
        Full,  // there was one, but it took nothing (full, at the laptop)
    };
    uint32_t seconds;
    uint16_t members;
    uint16_t rounds;
    Store store;
    bool laptop;  // a program on the cable led the session at its end
    bool points;  // a Quizfrage was resolved in a visible round
    // The hub restarted in the session: its points count from there.
    bool partial;
    uint16_t anonymous;  // Teilnehmende without points, since they play anonymously
    uint8_t count;       // players, the best first
    EndPlayer player[HubView::kMaxDevs];
    char level[sizeof(LogEnd::level)];
    char name[sizeof(LogEnd::name)];
};

// The players that share a place.
struct EndPlace {
    uint8_t place, first, count, score;  // first: index in SessionEnd::player
};

namespace endtext {

// "8 Teilnehmende", "1 Person" (as in the folder's name).
inline void people(uint16_t n, char* out, size_t len) {
    if (n == 1)
        snprintf(out, len, "1 Person");
    else
        snprintf(out, len, "%u Teilnehmende", n);
}

// "29 min, 8 Teilnehmende, 12 Runden"
inline void summary(const SessionEnd& e, char* out, size_t len) {
    char t[24], p[24];
    HubSessionText::duration(e.seconds, t, sizeof(t));
    people(e.members, p, sizeof(p));
    snprintf(out, len, "%s, %s, %u %s", t, p, e.rounds, e.rounds == 1 ? "Runde" : "Runden");
}

// What the card has of it.
inline const char* stored(const SessionEnd& e) {
    switch (e.store) {
        case SessionEnd::Store::Card:
            return e.points ? "Runden gespeichert, Endstand nur hier." : "Runden gespeichert.";
        case SessionEnd::Store::Part:
            return "Nicht alle Runden sind gespeichert, die SD-Karte fehlte oder war voll.";
        case SessionEnd::Store::Full:
            return "Nichts ist gespeichert, die SD-Karte nahm nichts an. Das hier weiß der Hub "
                   "noch.";
        default:
            return "Ohne SD-Karte ist nichts gespeichert. Das hier weiß der Hub noch.";
    }
}

}  // namespace endtext

// Puts the players in order, the best first, and gives them their places:
// the same score shares one, the next place counts them all (1, 1, 3).
inline void endPlaces(EndPlayer* p, uint8_t count) {
    for (uint8_t i = 1; i < count; i++) {
        const EndPlayer x = p[i];
        uint8_t k = i;
        for (;
             k > 0 && (p[k - 1].score < x.score || (p[k - 1].score == x.score && p[k - 1].n > x.n));
             k--)
            p[k] = p[k - 1];
        p[k] = x;
    }
    for (uint8_t i = 0; i < count; i++)
        p[i].place = i && p[i].score == p[i - 1].score ? p[i - 1].place : (uint8_t)(i + 1);
}

// The places 1 to 3 of the Endstand, each with everybody on it; returns how
// many there are. Without a right answer there is no place.
inline uint8_t endTop(const SessionEnd& e, EndPlace out[3]) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < e.count && e.player[i].score; i++) {
        const EndPlayer& p = e.player[i];
        if (n && out[n - 1].place == p.place) {
            out[n - 1].count++;
            continue;
        }
        if (p.place > 3 || n == 3) break;
        out[n++] = {p.place, i, 1, p.score};
    }
    return n;
}

class HubEnd {
   public:
    // Main hub, every loop after HubLog and HubRounds saw the view (its own
    // session; a Tutor-Hub has none).
    void track(const HubView& v, const HubRounds& rounds, const LogEnd& log) {
        if (v.session) {
            if (!_on || v.sessionId != _session) {
                _on = true;
                _session = v.sessionId;
                if (_shown) _gen++;
                _shown = false;
            }
            _console = v.console;
            _players(v);
            return;
        }
        if (!_on) return;
        _on = false;
        _finish(v, rounds, log);
    }
    // This hub became a Tutor-Hub.
    void clear() {
        _on = false;
        if (_shown) _gen++;
        _shown = false;
    }

    // The session that ended, nullptr = none, it had no round, or the next
    // one runs. gen() changes with it.
    const SessionEnd* get() const { return _shown ? &_e : nullptr; }
    uint16_t gen() const { return _gen; }

   private:
    SessionEnd _e = {};
    bool _on = false, _shown = false, _console = false;
    uint16_t _session = 0;
    uint16_t _gen = 0;

    // The Teilnehmende as they stand; the last view of the session counts.
    void _players(const HubView& v) {
        _e.count = 0;
        _e.anonymous = 0;
        for (uint8_t i = 0; i < v.players() && _e.count < HubView::kMaxDevs; i++) {
            const HubDev& d = v.dev[i];
            if (!d.inSession || d.teacher) continue;
            if (d.anonymous && !d.score) {
                _e.anonymous++;
                continue;
            }
            EndPlayer& p = _e.player[_e.count++];
            memset(&p, 0, sizeof(p));
            p.n = d.n;
            p.score = d.score;
            p.anonymous = d.anonymous;
            if (d.anonymous) continue;
            p.person = d.people > 1 || d.person > 1 ? (d.person > 1 ? d.person : 1) : 0;
            p.nameNo = d.nameNo;
            p.avatar = d.avatar;
            memcpy(p.name, d.name, sizeof(p.name));
        }
    }

    void _finish(const HubView& v, const HubRounds& rounds, const LogEnd& log) {
        const uint16_t seen = rounds.total();
        _e.rounds = log.rounds > seen ? log.rounds : seen;
        if (!_e.rounds) return;
        _e.seconds = log.seconds;
        _e.members = log.members;
        _e.laptop = _console;
        _e.partial = log.resumed;
        _e.store = !log.rounds ? v.sdState ? SessionEnd::Store::Full : SessionEnd::Store::None
                   : log.failed || log.rounds < seen ? SessionEnd::Store::Part
                                                     : SessionEnd::Store::Card;
        memcpy(_e.level, log.level, sizeof(_e.level));
        memcpy(_e.name, log.name, sizeof(_e.name));
        _e.points = false;
        for (uint8_t i = 0; i < _e.count; i++) _e.points |= _e.player[i].score != 0;
        for (uint8_t i = 0; i < rounds.kept(); i++) {
            const PastRound& p = rounds.rounds()[i];
            _e.points |= p.rights && !p.anonymous && !p.struck;
        }
        endPlaces(_e.player, _e.count);
        _shown = true;
        _gen++;
    }
};

}  // namespace display
