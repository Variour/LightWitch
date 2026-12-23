#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HubRounds.h"

namespace display {

// The rows of protokoll.csv (HubLog; docs/hub.md "Session log") read back:
// the rounds of a session as they stand, and the row a correction appends
// (#589, docs/glossary.md "Corrections"). The last row of a round counts, no
// row is changed. Pure: no card, no clock.

enum class LogCol : uint8_t {
    Time,
    Minute,
    Round,
    Kind,
    Anonymous,
    Present,
    Answered,
    Result,
    Right,
    RightCount,
    Id,
    Category,
    Question,
    Answers,
    Solution,
    Entry,
    Changed,
    Was,
    Source,
    Count
};

// The first line of the file.
static constexpr const char* kLogHead =
    "Uhrzeit;Minute;Runde;Art;Anonym;Anwesend;Abgegeben;Ergebnis;Richtig;"
    "Richtig (Anzahl);Katalog-ID;Kategorie;Frage;Antworten;Lösung;Eintrag;"
    "Geändert;Vorher;Quelle\r\n";

// The column Art of the counts of the Feedback-Buzzers (docs/room-games.md).
static constexpr const char* kLogFeedback = "Feedback";

// The column Eintrag.
static constexpr const char* kLogRound = "Runde";
static constexpr const char* kLogFixed = "Korrektur";
static constexpr const char* kLogStruck = "Gestrichen";
static constexpr const char* kLogUnstruck = "Streichen zurückgenommen";

// The names of the answers in Ergebnis and Richtig, by answer value 1-5.
inline const char* logAnswer(uint8_t value) {
    static const char* const kNames[6] = {"", "Hoch", "Rechts", "Runter", "Links", "Mitte"};
    return value <= 5 ? kNames[value] : "";
}

// One correction of a round (HubLog, HubLogBook).
struct LogFix {
    enum class What : uint8_t {
        Right,     // other right answers: rights
        Result,    // other verdicts: result
        Strike,    // Streichen
        Unstrike,  // Streichen zurückgenommen
    };
    What what;
    uint8_t rights;       // Right: the mask as HubView::rights, 0 = none
    const char* result;   // Result: the column Ergebnis
    const char* changed;  // when, as the column Geändert shows it
    const char* source;   // the column Quelle
};

// One row in its columns. Rows of logs from before #589 end before Eintrag.
class LogRow {
   public:
    static constexpr uint8_t kCols = (uint8_t)LogCol::Count;

    // Takes line apart in place (without its line break); false: no row of
    // a round (the head, an empty line, another file).
    bool parse(char* line) {
        for (const char*& c : _col) c = "";
        char* in = line;
        if (memcmp(in, "\xEF\xBB\xBF", strnlen(in, 3)) == 0 && strlen(in) >= 3) in += 3;
        char* out = in;
        uint8_t n = 0;
        while (n < kCols) {
            _col[n++] = out;
            if (*in == '"') {
                for (in++; *in; in++) {
                    if (*in == '"' && *++in != '"') break;
                    *out++ = *in;
                }
            }
            while (*in && *in != ';') *out++ = *in++;
            const bool more = *in == ';';
            *out++ = 0;
            if (!more) break;
            in++;
        }
        const char* no = get(LogCol::Round);
        return n > (uint8_t)LogCol::RightCount && *no >= '0' && *no <= '9';
    }

    const char* get(LogCol c) const { return _col[(uint8_t)c]; }
    void set(LogCol c, const char* s) { _col[(uint8_t)c] = s; }
    uint16_t no() const { return (uint16_t)strtoul(get(LogCol::Round), nullptr, 10); }

   private:
    const char* _col[kCols];
};

// "Rot 2 | Gelb 1 | Grün 11": the presses of the Feedback-Buzzers, of the
// colours that were there (bit 0 red, 1 yellow, 2 green). Returns their sum.
inline uint32_t feedbackResult(const uint16_t counts[3], uint8_t colors, char* out, size_t len) {
    static const char* const kNames[3] = {"Rot", "Gelb", "Grün"};
    uint32_t sum = 0;
    size_t at = 0;
    if (len) out[0] = 0;
    for (uint8_t i = 0; i < 3; i++) {
        if (!(colors & (1u << i))) continue;
        sum += counts[i];
        if (at < len)
            at += (size_t)snprintf(out + at, len - at, "%s%s %u", at ? " | " : "", kNames[i],
                                   counts[i]);
    }
    return sum;
}

// Appends a field to a line, quoted where it holds the separator, a quote or
// a line break; at: its length so far. Returns the new length.
inline size_t logField(char* line, size_t cap, size_t at, const char* s, bool last) {
    auto put = [&](char c) {
        if (at + 1 < cap) line[at++] = c;
    };
    const bool quote = strpbrk(s, ";\"\r\n") != nullptr;
    if (quote) put('"');
    // Room for the quote, a doubled one and the line's end.
    for (; *s && at + 6 < cap; s++) {
        if (*s == '"') put('"');
        put(*s == '\r' || *s == '\n' ? ' ' : *s);
    }
    if (quote) put('"');
    if (last) {
        put('\r');
        put('\n');
    } else {
        put(';');
    }
    line[at] = 0;
    return at;
}

// The row of the Feedback-Buzzers' counts: clock when they were read, "" =
// unknown, seconds since they hang. Returns its length.
inline size_t feedbackRow(char* line, size_t cap, const char* clock, uint32_t seconds,
                          const uint16_t counts[3], uint8_t colors) {
    char col[LogRow::kCols][64] = {};
    auto set = [&](LogCol c) { return col[(uint8_t)c]; };
    const uint32_t sum = feedbackResult(counts, colors, set(LogCol::Result), sizeof(col[0]));
    snprintf(set(LogCol::Time), sizeof(col[0]), "%s", clock);
    snprintf(set(LogCol::Minute), sizeof(col[0]), "%lu:%02lu", (unsigned long)(seconds / 60),
             (unsigned long)(seconds % 60));
    snprintf(set(LogCol::Round), sizeof(col[0]), "1");
    snprintf(set(LogCol::Kind), sizeof(col[0]), "%s", kLogFeedback);
    snprintf(set(LogCol::Anonymous), sizeof(col[0]), "ja");
    snprintf(set(LogCol::Answered), sizeof(col[0]), "%lu", (unsigned long)sum);
    snprintf(set(LogCol::Entry), sizeof(col[0]), "%s", kLogRound);
    snprintf(set(LogCol::Source), sizeof(col[0]), "hub");
    size_t at = 0;
    for (uint8_t c = 0; c < LogRow::kCols; c++)
        at = logField(line, cap, at, col[c], c + 1 == LogRow::kCols);
    return at;
}

namespace logrows {

// The answers of a column Ergebnis "Hoch 9 | Rechts 6": their counts, and
// which there are as a mask.
inline uint8_t counts(const char* s, uint16_t* out) {
    uint8_t keys = 0;
    while (*s) {
        for (uint8_t v = 1; v <= 5; v++) {
            const size_t n = strlen(logAnswer(v));
            if (strncmp(s, logAnswer(v), n) != 0 || s[n] != ' ') continue;
            if (s[n + 1] < '0' || s[n + 1] > '9') continue;
            out[v] = (uint16_t)strtoul(s + n + 1, nullptr, 10);
            keys |= (uint8_t)(1u << (v - 1));
        }
        s = strstr(s, " | ");
        if (!s) break;
        s += 3;
    }
    return keys;
}

// The right answers of a column Richtig as a mask: "Hoch+Rechts", with the
// catalog's text "Hoch: Text".
inline uint8_t rights(const char* s) {
    uint8_t mask = 0;
    while (*s) {
        uint8_t v = 1;
        size_t n = 0;
        for (; v <= 5; v++) {
            n = strlen(logAnswer(v));
            if (strncmp(s, logAnswer(v), n) == 0 && (!s[n] || s[n] == '+' || s[n] == ':')) break;
        }
        if (v > 5) return mask;
        mask |= (uint8_t)(1u << (v - 1));
        if (s[n] != '+') return mask;
        s += n + 1;
    }
    return mask;
}

// The part "Hoch: Text" of one answer in a column Antworten ("Hoch: Text |
// Rechts: Text"); returns its length, 0 = there is none.
inline size_t answerPart(const char* answers, uint8_t value, const char*& part) {
    const char* name = logAnswer(value);
    const size_t n = strlen(name);
    for (const char* s = answers; n && s && *s;) {
        const char* end = strstr(s, " | ");
        // A text may hold the separator itself: the next answer starts
        // with a direction.
        while (end) {
            bool next = false;
            for (uint8_t v = 1; v <= 5 && !next; v++) {
                const size_t l = strlen(logAnswer(v));
                next = strncmp(end + 3, logAnswer(v), l) == 0 && end[3 + l] == ':';
            }
            if (next) break;
            end = strstr(end + 3, " | ");
        }
        if (strncmp(s, name, n) == 0 && s[n] == ':') {
            part = s;
            return end ? (size_t)(end - s) : strlen(s);
        }
        if (!end) return 0;
        s = end + 3;
    }
    return 0;
}

// The column Richtig for a mask; one answer of a question from the catalog
// with its text from the column Antworten.
inline void rightText(uint8_t mask, const char* answers, char* out, size_t cap) {
    size_t at = 0;
    uint8_t one = 0;
    out[0] = 0;
    for (uint8_t v = 1; v <= 5; v++) {
        if (!(mask & (1u << (v - 1)))) continue;
        one = v;
        const int n = snprintf(out + at, cap - at, "%s%s", at ? "+" : "", logAnswer(v));
        if (n > 0 && at + (size_t)n < cap) at += (size_t)n;
    }
    if (game::maskCount(mask) != 1) return;
    const char* part = nullptr;
    size_t l = answerPart(answers, one, part);
    if (!l) return;
    if (l >= cap) l = cap - 1;
    memmove(out, part, l);
    out[l] = 0;
}

}  // namespace logrows

// Takes a row into p, the round as its rows so far left it (all zero before
// the first one).
inline void roundFromRow(const LogRow& row, PastRound& p) {
    const char* kind = row.get(LogCol::Kind);
    const char* entry = row.get(LogCol::Entry);
    const bool fixed = p.fixed || strcmp(entry, kLogFixed) == 0;
    memset(&p, 0, sizeof(p));
    p.no = row.no();
    p.step = PastRound::kNoStep;
    p.struck = strcmp(entry, kLogStruck) == 0;
    p.fixed = fixed;
    p.anonymous = row.get(LogCol::Anonymous)[0] != 0;
    p.catalog = row.get(LogCol::Question)[0] != 0;
    p.of = (uint16_t)strtoul(row.get(LogCol::Present), nullptr, 10);
    p.answered = (uint16_t)strtoul(row.get(LogCol::Answered), nullptr, 10);
    const char* result = row.get(LogCol::Result);
    unsigned a = 0, b = 0;
    if (strcmp(kind, "Schnellrunde") == 0 || strcmp(kind, "Melden") == 0) {
        p.type = game::RoundType::Race;
        p.raise = kind[0] == 'M';
    } else if (sscanf(kind, "Skala %u-%u", &a, &b) == 2) {
        p.type = game::RoundType::Scale;
        p.min = (uint8_t)a;
        p.max = (uint8_t)b;
        // "Ø 6,3 (1: 2 | 5: 3)"
        const char* s = strchr(result, '(');
        while (s && sscanf(s + 1, " %u: %u", &a, &b) == 2) {
            if (a <= HubView::kMaxValue) p.counts[a] = (uint16_t)b;
            s = strchr(s + 1, '|');
        }
    } else if (strstr(kind, " Stimmen")) {
        p.type = game::RoundType::Votes;
        p.keys = logrows::counts(result, p.counts);
    } else if (strncmp(kind, "Auswahl", 7) == 0 || strcmp(kind, "Ja / Nein") == 0) {
        p.type = game::RoundType::Choice;
        p.ask = true;
        p.keys = logrows::counts(result, p.counts);
        p.rights = logrows::rights(row.get(LogCol::Right)) & p.keys;
    } else {
        p.type = game::RoundType::Idle;
        p.feedback = strcmp(kind, kLogFeedback) == 0;
    }
    HubRounds::copyText(p.text, sizeof(p.text),
                        p.catalog ? row.get(LogCol::Question)
                        : p.type == game::RoundType::Race || p.type == game::RoundType::Idle
                            ? result
                            : "");
}

// A round's texts in full, read from the log for its result on the screen
// (HubLogBook::readDetail): what PastRound has no room for.
struct RoundDetail {
    bool saved;    // of the saved session opened, else of the running one
    uint16_t key;  // its index there, else the round's id
    char question[204];
    char answer[5][84];  // by answer value 1-5
    char result[400];    // the column Ergebnis
};

inline void detailFromRow(const LogRow& row, RoundDetail& d) {
    HubRounds::copyText(d.question, sizeof(d.question), row.get(LogCol::Question));
    HubRounds::copyText(d.result, sizeof(d.result), row.get(LogCol::Result));
    for (uint8_t v = 1; v <= 5; v++) {
        char* out = d.answer[v - 1];
        const char* part = nullptr;
        const size_t name = strlen(logAnswer(v)) + 1;  // "Hoch:"
        size_t l = logrows::answerPart(row.get(LogCol::Answers), v, part);
        out[0] = 0;
        if (l <= name) continue;
        part += name, l -= name;
        while (l && *part == ' ') part++, l--;
        if (l >= sizeof(d.answer[0])) l = sizeof(d.answer[0]) - 1;
        // Never inside an UTF-8 character.
        while (l && ((uint8_t)part[l] & 0xC0) == 0x80) l--;
        memcpy(out, part, l);
        out[l] = 0;
    }
}

// The row a correction appends, from the last row of its round. row is
// changed; tmp keeps the texts the new row needs. Returns the length, 0 =
// the round does not take it.
inline size_t logFixRow(LogRow& row, const LogFix& fix, char* tmp, size_t tmpCap, char* out,
                        size_t cap) {
    PastRound p = {};
    roundFromRow(row, p);
    const bool strike = fix.what == LogFix::What::Strike;
    if (strike ? p.struck : p.struck != (fix.what == LogFix::What::Unstrike)) return 0;
    char count[8] = "";
    const char* was = "";
    if (fix.what == LogFix::What::Right) {
        if (p.type != game::RoundType::Choice || (fix.rights & ~p.keys)) return 0;
        logrows::rightText(fix.rights, row.get(LogCol::Answers), tmp, tmpCap);
        was = row.get(LogCol::Right);
        if (strcmp(was, tmp) == 0) return 0;
        p.rights = fix.rights;
        if (fix.rights) snprintf(count, sizeof(count), "%u", p.rightCount());
        row.set(LogCol::Right, tmp);
        row.set(LogCol::RightCount, count);
        if (!was[0]) was = "keine";
    } else if (fix.what == LogFix::What::Result) {
        was = row.get(LogCol::Result);
        if (strcmp(was, fix.result) == 0) return 0;
        row.set(LogCol::Result, fix.result);
    }
    row.set(LogCol::Entry, strike                               ? kLogStruck
                           : fix.what == LogFix::What::Unstrike ? kLogUnstruck
                                                                : kLogFixed);
    row.set(LogCol::Changed, fix.changed);
    row.set(LogCol::Was, was);
    row.set(LogCol::Source, fix.source);
    size_t at = 0;
    for (uint8_t c = 0; c < LogRow::kCols; c++)
        at = logField(out, cap, at, row.get((LogCol)c), c + 1 == LogRow::kCols);
    return at;
}

}  // namespace display
