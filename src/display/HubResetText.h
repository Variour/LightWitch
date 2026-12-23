#pragma once
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "HubStore.h"

namespace display {

// The words of Zurücksetzen (Einstellungen, owner 2026-12-12): what a level
// deletes, with the numbers the hub counted on the card. Pure text, tested
// on the host (test/host/hub_reset_text_test.cpp).
class HubResetText {
   public:
    // "120 Sitzungen seit 03.10.2026, 12 Gruppen"
    static void stock(const HubStock& s, char* out, size_t len) {
        if (!s.sessions && !s.groups) {
            snprintf(out, len, "Noch keine Sitzungen, keine Gruppen");
            return;
        }
        List l(out, len);
        l.add("%u %s", s.sessions, s.sessions == 1 ? "Sitzung" : "Sitzungen");
        since(s, l);
        l.add("%u %s", s.groups, s.groups == 1 ? "Gruppe" : "Gruppen");
        l.end(", ");
    }

    // The question before Ergebnisse or Gruppen löschen, and the first
    // sentence of Werkseinstellung.
    static void ask(HubReset level, const HubStock& s, char* out, size_t len) {
        const bool groups = level >= HubReset::Groups && s.groups;
        size_t at = (size_t)snprintf(out, len, "Gelöscht werden ");
        if (at >= len) return;
        List l(out + at, len - at);
        if (groups) l.add("%u %s mit ihren Fragen", s.groups, s.groups == 1 ? "Gruppe" : "Gruppen");
        if (s.sessions) {
            l.add("%u %s", s.sessions, s.sessions == 1 ? "Sitzung" : "Sitzungen");
            since(s, l);
        }
        if (s.released)
            l.add("%u %s", s.released,
                  s.released == 1 ? "freigegebenes Ergebnis" : "freigegebene Ergebnisse");
        l.add("alle technischen Protokolle");
        l.end(" und ");
        at = strlen(out);
        snprintf(out + at, len - at, ".%s",
                 level == HubReset::Results  ? " Was die Gruppen gespielt haben, bleibt gespielt."
                 : level == HubReset::Groups ? " Danach gilt jede Frage wieder als neu."
                                             : "");
    }

   private:
    // Parts joined with ", ", the last one with end()'s word.
    class List {
       public:
        List(char* out, size_t len) : _out(out), _len(len) { _out[0] = 0; }
        void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
            if (_part[0]) _join(", ");
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(_part, sizeof(_part), fmt, ap);
            va_end(ap);
        }
        // Onto the part just added.
        void more(const char* s) {
            const size_t n = strlen(_part);
            snprintf(_part + n, sizeof(_part) - n, "%s", s);
        }
        void end(const char* word) { _join(_out[0] ? word : ""); }

       private:
        char* _out;
        size_t _len;
        char _part[56] = "";
        void _join(const char* glue) {
            const size_t n = strlen(_out);
            snprintf(_out + n, _len - n, "%s%s", _out[0] ? glue : "", _part);
            _part[0] = 0;
        }
    };

    // " seit 03.10.2026" from the folder name's "2026-10-03".
    static void since(const HubStock& s, List& l) {
        const char* d = s.oldest;
        if (strlen(d) != 10) return;
        char b[24];
        snprintf(b, sizeof(b), " %s %.2s.%.2s.%.4s", s.sessions == 1 ? "vom" : "seit", d + 8, d + 5,
                 d);
        l.more(b);
    }
};

}  // namespace display
