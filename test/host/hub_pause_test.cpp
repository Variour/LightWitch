// Host test: the Pausenblatt's facts (src/display/HubPause.h, docs/hub.md
// "Pause"): how the round is held and who holds how, what the keys do, the
// builds that play along and who is there.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_pause_test.cpp -o /tmp/hpt
//   /tmp/hpt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubPause.h"

using namespace display;
using game::Hold;
using game::Lage;
using game::lageBit;
using game::RoundType;

namespace {

HubDev dev(uint16_t n, Lage lage) {
    HubDev d;
    memset(&d, 0, sizeof(d));
    d.mac[5] = (uint8_t)n;
    d.n = n;
    d.inSession = true;
    d.state = HubDev::State::Playing;
    d.lage = (uint8_t)lage;
    d.battery = 80;
    d.rssi = -50;
    return d;
}

// Two upright, one across, one across the other way, one flat, one unknown;
// a presenter, who does not count.
void session(HubView& v) {
    v.session = true;
    v.devCount = 0;
    static const Lage kLagen[] = {Lage::Hochkant,  Lage::Hochkant, Lage::Quer,
                                  Lage::QuerLinks, Lage::Liegend,  Lage::Unknown};
    for (Lage l : kLagen) {
        v.dev[v.devCount] = dev(v.devCount + 1, l);
        v.devCount++;
    }
    v.dev[v.devCount] = dev(30, Lage::Quer);
    v.dev[v.devCount++].teacher = true;
    v.members = v.present = 6;
}

void held() {
    static HubView v;
    session(v);
    // Nothing asked for: upright or flat, both keep the keys as they are.
    PauseHold h = pauseHold(v);
    assert(!h.must && h.ok[0] && !h.ok[1] && h.ok[2] && !h.choice());
    assert(h.first() == PausePose::Upright);
    assert(h.held[0] == 2 && h.held[1] == 2 && h.held[2] == 1);
    assert(h.known == 5 && h.right == 3);
    // Quer: both ways round are fine; the others have to turn.
    v.hold = Hold::Quer;
    h = pauseHold(v);
    assert(h.must && h.first() == PausePose::Across && !h.ok[0] && !h.ok[2]);
    assert(h.right == 2);
    assert(pauseTurns(v, v.dev[0]) && !pauseTurns(v, v.dev[2]) && !pauseTurns(v, v.dev[3]));
    assert(!pauseTurns(v, v.dev[5]) && !pauseTurns(v, v.dev[6]));
    // Several ways fit: they stand side by side.
    v.hold = Hold::Waehlen;
    h = pauseHold(v);
    assert(!h.must && h.choice() && h.ok[2] && h.right == 5);
    v.allow = (uint8_t)(lageBit(Lage::Hochkant) | lageBit(Lage::Quer));
    h = pauseHold(v);
    assert(h.choice() && !h.ok[2]);
    // A device out of reach is not counted.
    v.dev[0].state = HubDev::State::Away;
    assert(pauseHold(v).held[0] == 1);
    puts("held ok");
}

void rows() {
    static HubView v;
    PauseRow r[kPauseRows];
    v.type = RoundType::Idle;
    assert(pauseRows(v, r) == 3 && r[0].key == PauseKey::Buzz && r[1].key == PauseKey::Cross);
    v.type = RoundType::Choice;
    v.keyMask = 0x0E;
    assert(pauseRows(v, r) == 2 && r[0].key == PauseKey::Cross && r[0].keys == 0x0E);
    assert(r[1].key == PauseKey::Mitte);
    // An answer stays until the Mitte is held.
    assert(!strstr(r[0].does, "ndern"));
    // A scale takes something back only with the Mitte as its key.
    v.type = RoundType::Scale;
    assert(pauseRows(v, r) == 1 && r[0].key == PauseKey::UpDown);
    v.keyMask |= 1u << (uint8_t)game::Key::Enter;
    assert(pauseRows(v, r) == 3 && r[1].key == PauseKey::Mitte && r[2].key == PauseKey::Mitte);
    v.keyMask = 0x0E;
    // The first press counts: nothing speaks of taking it back.
    v.firstOnly = true;
    assert(pauseRows(v, r) == 1 && r[0].key == PauseKey::UpDown);
    v.type = game::RoundType::Choice;
    assert(pauseRows(v, r) == 1 && r[0].key == PauseKey::Cross);
    v.firstOnly = false;
    v.type = RoundType::Race;
    assert(pauseRows(v, r) == 1 && r[0].key == PauseKey::Buzz);
    v.raise = true;
    assert(pauseRows(v, r) == 2);
    v.pick = true;
    assert(pauseRows(v, r) == 2 && strcmp(r[1].does, "Nimmt die Figur") == 0);
    // Buzzer teilen: pass on; how many they are while the hub asks. A race
    // takes the buzzer as one.
    v.pick = v.raise = false;
    v.sharing = game::share::Mode::On;
    assert(pausePeople(v) == 0 && pauseRows(v, r) == 1);
    v.type = RoundType::Choice;
    assert(pauseRows(v, r) == 3 && r[0].key == PauseKey::Cross && r[1].key == PauseKey::Buzz);
    assert(r[2].key == PauseKey::Mitte && pausePeople(v) == 2);
    v.firstOnly = true;
    assert(pauseRows(v, r) == 2);
    v.firstOnly = false;
    v.type = RoundType::Scale;
    assert(pauseRows(v, r) == 3 && r[0].key == PauseKey::UpDown);
    v.tilt = true;
    assert(pausePeople(v) == 0 && pauseRows(v, r) == 1);
    v.type = RoundType::Idle;
    v.sharing = game::share::Mode::Ask;
    assert(pauseRows(v, r) == 1 && r[0].key == PauseKey::UpDown);
    v.devCount = 1;
    v.dev[0] = dev(1, Lage::Hochkant);
    v.dev[0].people = 4;
    assert(pausePeople(v) == 4);
    puts("rows ok");
}

void builds() {
    static HubView v;
    session(v);
    PauseBuilds b = pauseBuilds(v);
    assert(b.v1 && b.v2);  // nothing reported: both
    v.dev[0].ident.board = caps::kBoardBuzzerRev2;
    b = pauseBuilds(v);
    assert(!b.v1 && b.v2);
    v.dev[1].ident.board = caps::kBoardBuzzerRev1;
    b = pauseBuilds(v);
    assert(b.v1 && b.v2);
    v.dev[0].inSession = false;
    assert(!pauseBuilds(v).v2);
    puts("builds ok");
}

void crowd() {
    static HubView v;
    session(v);
    PauseCrowd c = pauseCrowd(v);
    assert(c.here == 6 && c.all == 6 && !c.weak && !c.low && !c.away);
    v.dev[1].state = HubDev::State::Away;
    v.present = 5;
    v.dev[2].rssi = (int8_t)(HubView::kWeakRssi - 5);
    v.dev[3].battery = 5;
    v.dev[4].battery = 5;
    v.dev[4].rssi = (int8_t)(HubView::kWeakRssi - 5);
    c = pauseCrowd(v);
    assert(c.here == 5 && c.all == 6 && c.away == 1 && c.weak == 2 && c.low == 2);
    // Each device is named once, for what matters most.
    assert(pauseCare(v, v.dev[0]) == PauseCare::Fine);
    assert(pauseCare(v, v.dev[1]) == PauseCare::Away);
    assert(pauseCare(v, v.dev[2]) == PauseCare::Weak);
    assert(pauseCare(v, v.dev[4]) == PauseCare::Battery);
    // The Presenter-Buzzer needs a look as well.
    v.dev[6].battery = 5;
    assert(pauseCrowd(v).low == 3 && pauseCrowd(v).here == 5);
    puts("crowd ok");
}

}  // namespace

int main() {
    held();
    rows();
    builds();
    crowd();
    puts("hub_pause_test: all ok");
    return 0;
}
