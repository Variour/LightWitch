// Host test: Regie's flow with each card's settings (docs/hub.md "Ablauf",
// src/display/HubFlow.h):
// - A card's Zeit, Anonym and Auflösung stay "wie vorher" (0) unless set;
//   a set field becomes the settings line's value at the card's start, and
//   only a changed one is marked.
// - Into the flow at the end or as the next step; Früher, Später, Als
//   Nächstes and Entfernen move a card with its settings; Ändern replaces a
//   card in place; the first card leaves the flow when it starts.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_flow_test.cpp -o /tmp/hft && /tmp/hft
#include <assert.h>
#include <stdio.h>

#include "../../src/display/HubFlow.h"

using namespace display;

int main() {
    // Settings byte.
    assert(PlanSet::make(0, 0, 0) == 0 && PlanSet::fields(0) == 0);
    const uint8_t anon = PlanSet::make(2, 0, 0);
    assert(PlanSet::anon(anon) == 2 && PlanSet::time(anon) == 0 && PlanSet::reveal(anon) == 0);
    assert(PlanSet::fields(anon) == PlanSet::kAnon);
    const uint8_t all = PlanSet::make(3, 4, 2);
    assert(PlanSet::anon(all) == 3 && PlanSet::time(all) == 4 && PlanSet::reveal(all) == 2);
    assert(PlanSet::fields(all) == (PlanSet::kAnon | PlanSet::kTime | PlanSet::kReveal));
    assert(PlanSet::valid(all, 4) && !PlanSet::valid(PlanSet::make(0, 5, 0), 4));
    assert(!PlanSet::valid(0x80, 4));

    // Start: wie vorher keeps the line, set fields override it, a field
    // set to the line's own value is no change.
    uint8_t level = 0, time = 1;
    bool share = true;
    assert(PlanSet::apply(0, level, time, share) == 0 && level == 0 && time == 1 && share);
    assert(PlanSet::apply(anon, level, time, share) == PlanSet::kAnon && level == 1);
    assert(PlanSet::apply(PlanSet::make(2, 2, 1), level, time, share) == 0);
    assert(PlanSet::apply(PlanSet::make(0, 4, 2), level, time, share) ==
           (PlanSet::kTime | PlanSet::kReveal));
    assert(level == 1 && time == 3 && !share);

    // The flow.
    Flow<4> f;
    assert(f.add(10, 0, false) && f.add(11, anon, false) && f.add(12, 0, true));
    assert(f.count == 3 && f.step[0] == 12 && f.step[1] == 10 && f.step[2] == 11);
    assert(f.set[2] == anon);
    assert(f.add(13, 0, false) && !f.add(14, 0, true) && f.count == 4);
    // Früher, Später, Als Nächstes, Entfernen: the settings go along.
    assert(f.move(2, 0) == 1 && f.step[1] == 11 && f.set[1] == anon && f.set[2] == 0);
    assert(f.move(0, 0) == 0 && f.step[0] == 12);
    assert(f.move(3, 1) == 3);
    assert(f.move(3, 3) == 0 && f.step[0] == 13 && f.step[1] == 12 && f.step[2] == 11);
    assert(f.set[2] == anon);
    assert(f.move(2, 2) == 4 && f.count == 3 && f.step[2] == 10 && f.set[2] == 0);
    assert(f.move(5, 0) == 4 && f.move(0, 4) == 4);
    // Ändern: in place.
    assert(f.edit(1, 20, all) && f.step[1] == 20 && f.set[1] == all && !f.edit(3, 1, 0));
    // Presenter Right and Left.
    f.turn(true);
    assert(f.step[0] == 20 && f.step[2] == 13 && f.set[0] == all);
    f.turn(false);
    assert(f.step[0] == 13 && f.step[1] == 20);
    // Start: the first card leaves.
    uint8_t s = 0, st = 0;
    assert(f.pop(s, st) && s == 13 && st == 0 && f.count == 2 && f.step[0] == 20);
    assert(f.pop(s, st) && s == 20 && st == all);
    assert(f.pop(s, st) && s == 10 && !f.pop(s, st) && f.count == 0);

    // Rückgängig: Entfernen, then back at its place with its settings.
    assert(PlanAddArg::at(PlanAddArg::make(anon, false)) == 0xFF);
    assert(PlanAddArg::front(PlanAddArg::make(0, true)));
    const uint16_t back = PlanAddArg::make(all, false, 1);
    assert(PlanAddArg::at(back) == 1 && PlanAddArg::set(back) == all && !PlanAddArg::front(back));
    assert(f.add(1, 0, false) && f.add(2, all, false) && f.add(3, 0, false));
    assert(f.move(1, 2) == 4 && f.count == 2 && f.step[1] == 3);
    assert(f.add(2, back) && f.count == 3 && f.step[1] == 2 && f.set[1] == all && f.step[2] == 3);
    // A place past the end: at the end.
    assert(f.add(4, PlanAddArg::make(0, false, 9)) && f.step[3] == 4 && !f.add(5, back));

    printf("hub_flow_test: ok\n");
    return 0;
}
