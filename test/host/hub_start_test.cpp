// Host test of the Schnellstart (src/display/HubStart.h, HubStartCard.h): each
// path from its first step to the first question as the hub sees it happen, by
// hand where it sees nothing, back again when the cable, the program or the
// session is gone; and the card's file with docs/examples/schnellstart.json.
// Run from the repository root.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "display/HubStart.h"
#include "display/HubStartCard.h"

using namespace display;
using Move = HubStart::Move;
using Step = StartStep;

namespace {

struct Run {
    HubStart s;
    StartIn in;
    uint32_t now;
    explicit Run(uint32_t from = 1000) : now(from) {}
    // ms with frames of a second; the last move that was one.
    Move wait(uint32_t ms) {
        Move m = Move::None;
        for (uint32_t t = 0; t <= ms; t += 200, now += 200) {
            const Move one = s.tick(in, now);
            if (one != Move::None) m = one;
        }
        return m;
    }
    bool at(Step step, uint8_t index) const { return s.step() == step && s.index() == index; }
};

void hubPath() {
    // Over the wrap of millis().
    Run r(0xFFFFFFFFu - 2000);
    r.s.pick(StartPath::Hub, r.in);
    assert(r.s.count() == 3 && r.at(Step::Wake, 0));
    assert(r.wait(20000) == Move::None && r.at(Step::Wake, 0));
    r.in.session = r.in.own = true;
    assert(r.s.tick(r.in, r.now) == Move::None && r.s.done(r.in));  // shows its tick
    assert(r.wait(2000) == Move::Step && r.at(Step::Join, 1));
    r.in.out = 3;
    assert(r.wait(5000) == Move::None);
    r.in.in = 2, r.in.out = 1;
    assert(r.wait(5000) == Move::None && r.at(Step::Join, 1));
    r.in.in = 3, r.in.out = 0;
    assert(r.wait(1000) == Move::None);
    r.in.out = 1;  // one woke late
    assert(r.wait(5000) == Move::None && r.at(Step::Join, 1));
    r.in.in = 4, r.in.out = 0;
    assert(r.wait(4000) == Move::Step && r.at(Step::Ask, 2) && r.s.last());
    r.in.out = 1;  // later ones do not turn it back
    assert(r.wait(5000) == Move::None && r.at(Step::Ask, 2));
    r.in.round = true;
    assert(r.s.tick(r.in, r.now) == Move::End && !r.s.running());
    assert(r.wait(5000) == Move::None && r.s.step() == Step::None);

    // The session ends in between: from the start, at once.
    r.in = StartIn{};
    r.in.session = r.in.own = true;
    r.s.pick(StartPath::Hub, r.in);
    assert(r.at(Step::Join, 1));
    r.in.session = false;
    assert(r.s.tick(r.in, r.now) == Move::Step && r.at(Step::Wake, 0));
    // Somebody starts a round without the guide.
    r.in.session = r.in.round = true;
    assert(r.s.tick(r.in, r.now) == Move::End);
}

void laptopPath(StartPath p) {
    Run r;
    r.s.pick(p, r.in);
    assert(r.s.count() == (p == StartPath::Devkit ? 4 : 5) && r.at(Step::Cable, 0));
    assert(r.wait(20000) == Move::None);
    r.in.laptop = true;
    assert(r.wait(2000) == Move::Step && r.at(Step::Files, 1));
    r.in.atLaptop = true;
    r.in.laptop = false;  // the laptop looks for the hub again
    assert(r.wait(2000) == Move::Step && r.at(Step::Program, 2));
    r.in.laptop = true;
    assert(r.wait(20000) == Move::None && r.at(Step::Program, 2));
    r.in.program = true;
    r.in.atLaptop = false;
    assert(r.wait(2000) == Move::Step && r.at(Step::Begin, 3));
    assert(r.wait(20000) == Move::None && r.at(Step::Begin, 3));
    r.in.session = true;
    r.in.out = 2;
    if (p == StartPath::Devkit) {
        assert(r.s.last() && r.wait(5000) == Move::None && r.at(Step::Begin, 3));
    } else {
        assert(r.wait(2000) == Move::Step && r.at(Step::Join, 4) && r.s.last());
        r.in.in = 2, r.in.out = 0;
        assert(r.wait(20000) == Move::None && r.at(Step::Join, 4) && r.s.done(r.in));
    }
    r.in.round = true;
    assert(r.s.tick(r.in, r.now) == Move::End && !r.s.running());
}

void jumps() {
    // What is there already is no step: the program runs, the cable is in.
    Run r;
    r.in.laptop = true;
    r.s.pick(StartPath::Slides, r.in);
    assert(r.at(Step::Files, 1));
    r.in.program = true;
    r.s.pick(StartPath::Slides, r.in);
    assert(r.at(Step::Begin, 3));
    r.in.session = true;
    r.s.pick(StartPath::Quiz, r.in);
    assert(r.at(Step::Join, 4));
    // A program that connects during the files is enough.
    r.in = StartIn{};
    r.in.laptop = true;
    r.s.pick(StartPath::Quiz, r.in);
    r.in.program = true;
    assert(r.wait(2000) == Move::Step && r.at(Step::Begin, 3));
}

void byHand() {
    // Nothing is seen: "Weiter" goes through every step, "Zurück" back.
    Run r;
    r.s.pick(StartPath::Slides, r.in);
    for (uint8_t i = 1; i < 5; i++) {
        assert(r.s.next(r.in) == Move::Step && r.s.index() == i);
        if (i < 4) assert(r.wait(20000) == Move::None && r.s.index() == i);
    }
    // The last one waits for the session the program starts.
    assert(r.wait(2000) == Move::None && r.at(Step::Join, 4));
    assert(r.wait(8000) == Move::Step && r.at(Step::Begin, 3));
    assert(r.s.back(r.in) && r.s.back(r.in) && r.s.back(r.in) && r.at(Step::Cable, 0) && !r.s.back(r.in));
    assert(r.s.running());
    // Gone back to a done step: it stays, "Weiter" goes on.
    r.in.laptop = true;
    assert(r.wait(2000) == Move::Step && r.at(Step::Files, 1));
    assert(r.s.back(r.in) && r.wait(20000) == Move::None && r.at(Step::Cable, 0));
    assert(r.s.next(r.in) == Move::Step && r.at(Step::Files, 1));
    // Or it is done anew.
    r.s.back(r.in);
    r.in.laptop = false;
    r.wait(1000);
    r.in.laptop = true;
    assert(r.wait(2000) == Move::Step && r.at(Step::Files, 1));
    // "Fertig" on the last step.
    r.s.pick(StartPath::Devkit, r.in);
    r.s.next(r.in), r.s.next(r.in);
    assert(r.at(Step::Begin, 3) && r.s.next(r.in) == Move::End && !r.s.running());
    assert(r.s.next(r.in) == Move::None && !r.s.back(r.in));
}

void gone() {
    Run r;
    r.in.laptop = true;
    r.s.pick(StartPath::Quiz, r.in);
    r.wait(1000);
    // The cable comes off: a short gap is none, a long one is.
    r.in.laptop = false;
    assert(r.wait(4000) == Move::None && r.at(Step::Files, 1));
    r.in.laptop = true;
    r.wait(1000);
    r.in.laptop = false;
    assert(r.wait(4000) == Move::None);
    assert(r.wait(4000) == Move::Step && r.at(Step::Cable, 0));
    // The program closes before the session: back to starting it.
    r.in.laptop = r.in.program = true;
    r.wait(2000);
    assert(r.at(Step::Begin, 3));
    r.in.program = false;
    assert(r.wait(4000) == Move::None);
    assert(r.wait(4000) == Move::Step && r.at(Step::Program, 2));
    // Skipped by hand it does not come back.
    r.s.next(r.in);
    assert(r.wait(20000) == Move::None && r.at(Step::Begin, 3));
    // A session of the hub's own is not the laptop's.
    r.in.session = r.in.own = r.in.round = true;
    assert(r.wait(20000) == Move::None && r.at(Step::Begin, 3));
    r.s.leave();
    assert(!r.s.running() && r.s.count() == 0);
}

std::string file(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f);
    char buf[StartCard::kMaxBytes + 1];
    const size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    assert(n && n <= StartCard::kMaxBytes);
    return std::string(buf, n);
}

void card() {
    StartCard c;
    const std::string ex = file("docs/examples/schnellstart.json");
    assert(StartCard::parse(ex.data(), ex.size(), c));
    assert(c.files() && !c.folder[0] && !strcmp(c.start[1], "Start Windows.cmd"));
    assert(c.again[0] && c.after(StartPath::Slides)[0] && c.after(StartPath::Quiz)[0] &&
           c.after(StartPath::Devkit)[0] && !c.after(StartPath::Hub)[0]);
    // The example fits as it is.
    JsonDocument doc;
    assert(!deserializeJson(doc, ex));
    assert(!strcmp(doc["danach"]["powerpoint"] | "", c.after(StartPath::Slides)));
    assert(!strcmp(doc["danach"]["quiz"] | "", c.after(StartPath::Quiz)));

    // Everything but the format may be missing.
    const std::string bare = "{\"format\":\"hub-schnellstart/1\"}";
    assert(StartCard::parse(bare.data(), bare.size(), c));
    assert(!c.files() && !c.again[0] && !c.after(StartPath::Quiz)[0]);

    // Too long is cut between characters, a line break is a space.
    std::string many;
    for (int i = 0; i < 100; i++) many += "ü";
    const std::string wild = "{\"format\":\"hub-schnellstart/1\",\"ordner\":\"" + many +
                             "\",\"wieder\":\"a\\nb\",\"start\":{\"mac\":7}}";
    assert(StartCard::parse(wild.data(), wild.size(), c));
    assert(strlen(c.folder) == sizeof(c.folder) - 2 && !strcmp(c.again, "a b") && !c.files());

    // Another file, half a file, none: empty.
    for (const char* bad : {"{\"format\":\"hub-stil/1\",\"ordner\":\"x\"}",
                            "{\"format\":\"hub-schnellstart/1\",\"ordner\":\"x\"", "", "[]"}) {
        assert(!StartCard::parse(bad, strlen(bad), c));
        assert(!c.folder[0]);
    }
}

}  // namespace

int main() {
    hubPath();
    laptopPath(StartPath::Slides);
    laptopPath(StartPath::Quiz);
    laptopPath(StartPath::Devkit);
    jumps();
    byHand();
    gone();
    card();
    puts("hub_start ok");
}
