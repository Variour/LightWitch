// Kennenlernfragen (owner, 2026-12-21, docs/hub.md "Kennenlernfragen"): what
// the hub reads from /kennenlernen/workshop-fragen.json and which question it
// offers. The file is one long buzzer-library/0; the hub finds each entry's
// place once and reads one entry at a time from then on.
//
// Host-testable: no Arduino, no card (test/host/meet_catalog_test.cpp).
#pragma once

#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

#include "MeetQuestion.h"

namespace display {

// Copies s cut to the room in out, never inside an UTF-8 character.
inline void meetCopy(char* out, size_t cap, const char* s) {
    size_t n = s ? strlen(s) : 0;
    if (n >= cap) {
        n = cap - 1;
        while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
    }
    if (n) memcpy(out, s, n);
    memset(out + n, 0, cap - n);
}

// HubQuiz::hashId: the id in the played lists.
inline uint32_t meetHash(const char* s) {
    uint32_t h = 2166136261u;
    for (; s && *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

// Walks the text of a library once, entry by entry, without a document of
// the whole file.
class MeetWalk {
   public:
    // To the first entry. False: no buzzer-library/0 with entries.
    bool begin(const char* b, size_t n) {
        _b = b;
        _n = n;
        _at = 0;
        bool format = false;
        if (n >= 3 && !memcmp(b, "\xEF\xBB\xBF", 3)) _at = 3;
        if (!_take('{')) return false;
        for (;;) {
            size_t k = 0, kl = 0, v = 0, vl = 0;
            if (!_string(k, kl) || !_take(':')) return false;
            if (kl == 7 && !memcmp(b + k, "entries", 7)) return format && _take('[');
            _space();
            if (kl == 6 && !memcmp(b + k, "format", 6)) {
                if (!_string(v, vl)) return false;
                format = vl == 16 && !memcmp(b + v, "buzzer-library/0", 16);
            } else if (!_skip()) {
                return false;
            }
            if (!_take(',')) return false;
        }
    }
    // The next entry's place and length; false at the end.
    bool next(size_t& at, size_t& len) {
        _space();
        if (_at < _n && _b[_at] == ',') _at++;
        _space();
        if (_at >= _n || _b[_at] != '{') return false;
        at = _at;
        if (!_skip()) return false;
        len = _at - at;
        return true;
    }

   private:
    const char* _b = nullptr;
    size_t _n = 0, _at = 0;

    void _space() {
        while (_at < _n && strchr(" \t\r\n", _b[_at]) && _b[_at]) _at++;
    }
    bool _take(char c) {
        _space();
        if (_at >= _n || _b[_at] != c) return false;
        _at++;
        return true;
    }
    bool _string(size_t& at, size_t& len) {
        if (!_take('"')) return false;
        at = _at;
        while (_at < _n && _b[_at] != '"') _at += _b[_at] == '\\' ? 2 : 1;
        if (_at >= _n) return false;
        len = _at++ - at;
        return true;
    }
    // Over one value of any kind.
    bool _skip() {
        _space();
        int depth = 0;
        while (_at < _n) {
            const char c = _b[_at];
            if (c == '"') {
                size_t a, l;
                if (!_string(a, l)) return false;
                if (!depth) return true;
                continue;
            }
            if (c == '{' || c == '[') depth++;
            if (c == '}' || c == ']') {
                if (!depth) return true;  // the end of what holds a number or null
                _at++;
                if (!--depth) return true;
                continue;
            }
            if (c == ',' && !depth) return true;
            _at++;
        }
        return false;
    }
};

// The Anlässe an entry fits, by its "anlass"; without one it fits all.
inline uint8_t meetWhenMask(JsonVariantConst list) {
    uint8_t m = 0;
    for (JsonVariantConst v : list.as<JsonArrayConst>()) {
        const char* s = v.as<const char*>();
        for (uint8_t w = 0; s && w < kMeetWhens; w++)
            if (!strcmp(s, kMeetWhenKey[w])) m |= (uint8_t)(1u << w);
    }
    return m ? m : (uint8_t)((1u << kMeetWhens) - 1);
}

// One entry as the hub asks it: "meinung" a Skala with its poles, "raum" Ja /
// Nein, "minderheit" 2 to 4 answers, none of them with a right answer. False:
// an entry of another kind, or without what a round needs.
inline bool meetParse(JsonObjectConst e, MeetQuestion& m) {
    memset(&m, 0, sizeof(m));
    const char* mech = e["mechanic"] | "";
    JsonObjectConst r = e["round"];
    const char* id = r["id"] | "";
    const char* text = r["question"] | "";
    if (!id[0] || strlen(id) >= sizeof(m.q.id) || !text[0]) return false;
    QuizQuestion& q = m.q;
    JsonArrayConst from;
    if (!strcmp(mech, "meinung")) {
        const int lo = r["min"] | -1, hi = r["max"] | -1;
        if (lo < 0 || hi <= lo || hi > kMeetScaleMax) return false;
        m.scale = true;
        m.min = (uint8_t)lo;
        m.max = (uint8_t)hi;
        from = e["pole"].as<JsonArrayConst>();
        if (from.size() == 2) q.count = 2;
    } else if (!strcmp(mech, "raum") || !strcmp(mech, "minderheit")) {
        from = r["answers"].as<JsonArrayConst>();
        if (from.size() < 2 || from.size() > 4) return false;
        q.count = (uint8_t)from.size();
    } else {
        return false;
    }
    for (uint8_t i = 0; i < q.count; i++) {
        const char* a = from[i] | "";
        if (!a[0] && !m.scale) return false;
        meetCopy(q.answers[i], sizeof(q.answers[i]), a);
    }
    meetCopy(q.id, sizeof(q.id), id);
    meetCopy(q.question, sizeof(q.question), text);
    meetCopy(q.category, sizeof(q.category), e["unterkategorie"] | "Sonstige");
    m.anonymous = r["anonymous"] | false;
    const char* after = e["danach"] | "";
    m.after = after[0] ? meetHash(after) : 0;
    return true;
}

struct __attribute__((packed)) MeetEntry {
    uint32_t id;     // meetHash of its round.id
    uint32_t after;  // of the question that follows it, 0 = none
    uint32_t at;     // its place in the file
    uint16_t len;
    uint8_t cat;
    uint8_t flags;  // bits 0-2 its Anlässe, kMeet*
};
static constexpr uint8_t kMeetPlayed = 1 << 3;
static constexpr uint8_t kMeetFollows = 1 << 4;  // comes only after its estimate
static constexpr uint8_t kMeetShown = 1 << 5;    // offered since the last one asked
static constexpr uint8_t kMeetBad = 1 << 6;      // could not be read

// Every question's place, and the draw: at random from an Anlass and a
// Kategorie, none twice before all were asked.
class MeetDeck {
   public:
    static constexpr uint16_t kMax = 2048;
    static constexpr uint8_t kAll = 0xFF;

    // e: room for kMax entries.
    void begin(MeetEntry* e) {
        _e = e;
        clear();
    }
    bool ready() const { return _e != nullptr; }
    void clear() {
        _n = 0;
        _cats = 0;
    }
    bool add(const MeetQuestion& m, uint8_t when, uint32_t at, size_t len) {
        if (!_e || _n >= kMax || !len || len > 0xFFFF) return false;
        const uint8_t c = _cat(m.q.category);
        if (c == kAll) return false;
        _e[_n++] = {meetHash(m.q.id), m.after, at, (uint16_t)len, c, when};
        return true;
    }
    // All are in: the ones that follow another never come by themselves.
    void finish() {
        for (uint16_t i = 0; i < _n; i++) {
            const int32_t f = _e[i].after ? find(_e[i].after) : -1;
            if (f < 0)
                _e[i].after = 0;
            else
                _e[f].flags |= kMeetFollows;
        }
    }
    uint16_t count() const { return _n; }
    uint8_t categories() const { return _cats; }
    const char* category(uint8_t c) const { return c < _cats ? _name[c] : ""; }
    const MeetEntry& entry(uint16_t i) const { return _e[i]; }
    int32_t find(uint32_t id) const {
        for (uint16_t i = 0; i < _n; i++)
            if (_e[i].id == id) return i;
        return -1;
    }
    bool fits(uint16_t i, uint8_t when, uint8_t cat) const {
        const MeetEntry& e = _e[i];
        return !(e.flags & (kMeetFollows | kMeetBad)) && ((e.flags >> when) & 1) &&
               (cat == kAll || e.cat == cat);
    }
    // Questions of an Anlass and a Kategorie: all, and those not asked yet.
    uint16_t total(uint8_t when, uint8_t cat) const { return _countOf(when, cat, 0); }
    uint16_t open(uint8_t when, uint8_t cat) const { return _countOf(when, cat, kMeetPlayed); }

    void setPlayed(uint16_t i, bool on) { _flag(i, kMeetPlayed, on); }
    void setBad(uint16_t i) { _flag(i, kMeetBad, true); }
    // One was asked: the ones browsed past come again.
    void asked() {
        for (uint16_t i = 0; i < _n; i++) _flag(i, kMeetShown, false);
    }

    // A question to offer, rnd any number; not the one offered now (cur, -1 =
    // none) and none browsed past while others are left. -1: none open.
    int32_t draw(uint8_t when, uint8_t cat, int32_t cur, uint32_t rnd) {
        for (uint8_t pass = 0; pass < 3; pass++) {
            // Browsed through: again from the start, at last cur itself.
            if (pass) asked();
            if (pass == 1 && cur >= 0 && cur < _n) _flag((uint16_t)cur, kMeetShown, true);
            uint16_t n = 0;
            for (uint8_t round = 0; round < 2; round++) {
                uint16_t k = 0;
                for (uint16_t i = 0; i < _n; i++) {
                    if (!fits(i, when, cat) || (_e[i].flags & (kMeetPlayed | kMeetShown)) ||
                        (pass < 2 && i == cur))
                        continue;
                    if (round && k == rnd % n) {
                        _flag(i, kMeetShown, true);
                        return i;
                    }
                    k++;
                }
                n = k;
                if (!n) break;
            }
        }
        return -1;
    }

   private:
    MeetEntry* _e = nullptr;
    uint16_t _n = 0;
    char _name[kMeetCats][32] = {};
    uint8_t _cats = 0;

    void _flag(uint16_t i, uint8_t f, bool on) {
        _e[i].flags = (uint8_t)(on ? _e[i].flags | f : _e[i].flags & ~f);
    }
    uint8_t _cat(const char* name) {
        for (uint8_t i = 0; i < _cats; i++)
            if (!strcmp(_name[i], name)) return i;
        if (_cats >= kMeetCats) return kAll;
        meetCopy(_name[_cats], sizeof(_name[0]), name);
        return _cats++;
    }
    uint16_t _countOf(uint8_t when, uint8_t cat, uint8_t without) const {
        uint16_t n = 0;
        for (uint16_t i = 0; i < _n; i++) n += fits(i, when, cat) && !(_e[i].flags & without);
        return n;
    }
};

}  // namespace display
