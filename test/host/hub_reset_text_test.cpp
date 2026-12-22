// Host test for the words of Zurücksetzen (src/display/HubResetText.h).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubResetText.h"

using display::HubReset;
using display::HubResetText;
using display::HubStock;

namespace {

HubStock stock(uint16_t sessions, uint16_t groups, uint16_t released, const char* oldest) {
    HubStock s;
    s.sessions = sessions;
    s.groups = groups;
    s.released = released;
    strcpy(s.oldest, oldest);
    return s;
}

bool line(const HubStock& s, const char* want) {
    char b[96];
    HubResetText::stock(s, b, sizeof(b));
    if (strcmp(b, want) != 0) printf("%s\n", b);
    return strcmp(b, want) == 0;
}

bool ask(HubReset l, const HubStock& s, const char* want) {
    char b[256];  // HubUi::_confirmText
    HubResetText::ask(l, s, b, sizeof(b));
    if (strcmp(b, want) != 0) printf("%s\n", b);
    return strcmp(b, want) == 0;
}

}  // namespace

int main() {
    assert(line(stock(120, 12, 4, "2026-10-03"), "120 Sitzungen seit 03.10.2026, 12 Gruppen"));
    assert(line(stock(1, 1, 0, "2026-10-03"), "1 Sitzung vom 03.10.2026, 1 Gruppe"));
    assert(line(stock(3, 0, 0, ""), "3 Sitzungen, 0 Gruppen"));
    assert(line(stock(0, 0, 0, ""), "Noch keine Sitzungen, keine Gruppen"));

    assert(ask(HubReset::Results, stock(120, 12, 4, "2026-10-03"),
               "Gelöscht werden 120 Sitzungen seit 03.10.2026, 4 freigegebene Ergebnisse und alle "
               "technischen Protokolle. Was die Gruppen gespielt haben, bleibt gespielt."));
    assert(ask(HubReset::Groups, stock(1, 1, 1, "2026-10-03"),
               "Gelöscht werden 1 Gruppe mit ihren Fragen, 1 Sitzung vom 03.10.2026, 1 "
               "freigegebenes Ergebnis und alle technischen Protokolle. Danach gilt jede Frage "
               "wieder als neu."));
    assert(
        ask(HubReset::Factory, stock(0, 0, 0, ""), "Gelöscht werden alle technischen Protokolle."));

    // The longest numbers fit the hub's buffer whole.
    char b[256];
    HubResetText::ask(HubReset::Groups, stock(65535, 65535, 65535, "2026-10-03"), b, sizeof(b));
    assert(strstr(b, "wieder als neu."));
    // A short buffer ends the text, nothing runs over.
    char tiny[12];
    HubResetText::stock(stock(120, 12, 4, "2026-10-03"), tiny, sizeof(tiny));
    assert(strlen(tiny) == sizeof(tiny) - 1);
    HubResetText::ask(HubReset::Groups, stock(120, 12, 4, ""), tiny, sizeof(tiny));
    printf("ok\n");
    return 0;
}
