// Host test: the list and the words of "Buzzer eines anderen Hubs"
// (src/display/HubMove.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_move_test.cpp -o /tmp/hmt && /tmp/hmt
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "display/HubMove.h"

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

using namespace display;
using S = HubMoveDev::State;

static HubMoveDev dev(uint16_t nr, S s = S::Asks) {
    HubMoveDev d = {};
    d.nr = nr;
    d.state = s;
    d.mac[5] = (uint8_t)nr;
    snprintf(d.name, sizeof(d.name), "B%u", nr);
    return d;
}

static void testOrder() {
    HubMoveView v;
    for (uint16_t nr : {12, 0, 3, 7, 1}) v.add(dev(nr));
    const uint16_t want[] = {1, 3, 7, 12, 0};
    CHECK(v.count == 5);
    for (uint8_t i = 0; i < 5; i++) CHECK(v.dev[i].nr == want[i]);
    for (uint8_t i = 0; i < 40; i++) v.add(dev((uint16_t)(20 + i)));
    CHECK(v.count == HubMoveView::kMax);
}

static void testWords() {
    char buf[64];
    auto head = [&](const HubMoveView& v, const char* s) {
        hubmove::headline(v, buf, sizeof(buf));
        return strcmp(buf, s) == 0;
    };
    auto key = [&](const HubMoveView& v, bool takes, const char* s) {
        return hubmove::button(v, buf, sizeof(buf)) == takes && strcmp(buf, s) == 0;
    };
    HubMoveView v;
    v.add(dev(1));
    CHECK(head(v, "1 Buzzer sucht einen neuen Hub") && key(v, true, "Aufnehmen"));
    v.add(dev(2));
    CHECK(head(v, "2 Buzzer suchen einen neuen Hub") && key(v, true, "Alle 2 aufnehmen"));
    v.dev[0].state = S::Taking;
    v.dev[1].state = S::Done;
    CHECK(head(v, "1 von 2 aufgenommen") && key(v, false, "Wird aufgenommen …"));
    v.dev[0].state = S::Failed;
    CHECK(head(v, "1 aufgenommen, 1 antwortet nicht") && key(v, true, "Noch einmal"));
    v.dev[1].state = S::Failed;
    CHECK(head(v, "0 aufgenommen, 2 antworten nicht"));
    v.dev[1].state = S::Done;
    v.dev[0].state = S::Done;
    CHECK(head(v, "2 Buzzer sind aufgenommen") && key(v, false, "Fertig"));
    v.count = 1;
    CHECK(head(v, "1 Buzzer ist aufgenommen"));
}

int main() {
    testOrder();
    testWords();
    if (fails) printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
