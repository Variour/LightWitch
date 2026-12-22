#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace display {

// A session in words, for Protokoll, "Sitzung beendet" and "Mitnehmen" on the
// hub's screen. Pure; German, as on the screen.
class HubSessionText {
   public:
    // A session's folder "2026-12-06 1432 Direkt, 8 Teilnehmende, 29 min, 12
    // Runden" (HubLog) as when "06.12.2026, 14:32" and what it holds, the
    // rounds first: "12 Runden, 8 Teilnehmende, 29 min, Direkt". Names from
    // before the mode (Standalone-Sitzung, Konsolen-Sitzung) with the mode
    // HubLog gives them; other names as they are.
    static void label(const char* name, char* when, size_t wl, char* what, size_t ml) {
        const char* rest = "";
        bool dated = strlen(name) >= 15 && name[4] == '-' && name[7] == '-' && name[10] == ' ';
        for (uint8_t i : {0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 13, 14})
            dated = dated && name[i] >= '0' && name[i] <= '9';
        if (dated) {
            snprintf(when, wl, "%.2s.%.2s.%.4s, %.2s:%.2s", name + 8, name + 5, name, name + 11,
                     name + 13);
            rest = name + 15;
        } else if (strncmp(name, "Ohne Datum ", 11) == 0) {
            snprintf(when, wl, "Ohne Datum, Nr. %d", atoi(name + 11));
            rest = name + 11;
            while (*rest >= '0' && *rest <= '9') rest++;
        } else {
            snprintf(when, wl, "%s", name);
        }
        while (*rest == ' ') rest++;
        const char* mode = nullptr;
        if (strncmp(rest, "Standalone-Sitzung, ", 20) == 0)
            mode = "Direkt", rest += 20;
        else if (strncmp(rest, "Konsolen-Sitzung, ", 18) == 0)
            mode = "Showtime", rest += 18;
        _holds(mode, rest, what, ml);
    }

    // "29 min", "1 h 05 min".
    static void duration(uint32_t seconds, char* out, size_t len) {
        const uint32_t min = (seconds + 30) / 60;
        if (!min)
            snprintf(out, len, "unter 1 min");
        else if (min < 60)
            snprintf(out, len, "%lu min", (unsigned long)min);
        else
            snprintf(out, len, "%lu h %02lu min", (unsigned long)(min / 60),
                     (unsigned long)(min % 60));
    }

    // What "Löschen" takes with it: the log, its released copy, and that the
    // catalog questions it played count as not played again (HubSessions).
    static void remove(const char* when, uint16_t played, bool released, char* out, size_t len) {
        char quiz[96] = "";
        if (played == 1)
            snprintf(quiz, sizeof(quiz), " Ihre Quizfrage gilt danach als nicht gespielt.");
        else if (played)
            snprintf(quiz, sizeof(quiz), " Ihre %u Quizfragen gelten danach als nicht gespielt.",
                     played);
        snprintf(out, len, "%s. Das Protokoll mit allen Runden wird gelöscht%s.%s", when,
                 released ? ", auch die Tabelle im Ordner ergebnisse" : "", quiz);
    }

   private:
    // The parts of the name in the order they matter: the rounds, then the
    // rest, the mode last; " (2)" of a second folder of that name stays at
    // the end.
    static void _holds(const char* mode, const char* rest, char* out, size_t len) {
        struct Part {
            const char* s;
            int n;
        } part[6];
        uint8_t count = 0;
        if (len) out[0] = 0;
        if (mode) part[count++] = {mode, (int)strlen(mode)};
        const char* tail = strstr(rest, " (");
        const char* end = tail ? tail : rest + strlen(rest);
        for (const char* s = rest; s < end && count < 6;) {
            const char* sep = strstr(s, ", ");
            if (!sep || sep > end || count == 5) sep = end;
            part[count++] = {s, (int)(sep - s)};
            s = sep < end ? sep + 2 : end;
        }
        int rounds = -1;
        for (uint8_t i = 1; i < count; i++) {
            const char* w = (const char*)memchr(part[i].s, ' ', (size_t)part[i].n);
            if (w && strncmp(w, " Runde", 6) == 0) rounds = i;
        }
        size_t at = 0;
        auto put = [&](const Part& p) {
            if (at < len) {
                const int n = snprintf(out + at, len - at, "%s%.*s", at ? ", " : "", p.n, p.s);
                at += n > 0 ? (size_t)n : 0;
            }
        };
        if (rounds > 0) put(part[rounds]);
        for (uint8_t i = rounds > 0 ? 1 : 0; i < count; i++)
            if (i != rounds) put(part[i]);
        if (rounds > 0) put(part[0]);
        if (tail && at < len) snprintf(out + at, len - at, "%s", tail);
    }
};

}  // namespace display
