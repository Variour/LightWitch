// Host test: several hubs on one mesh (src/display/HubSync.h): roles, the
// rules for sessions and the mesh analysis, the main hub's session on a tutor
// hub, and a tutor hub's actions on the main hub.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_sync_test.cpp -o /tmp/hst
//   /tmp/hst
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "../../src/display/HubSync.h"

using display::HubCmd;
using display::HubDev;
using display::HubSync;
using display::HubView;

namespace {

struct Frame {
    std::vector<uint8_t> d;
};

// Two or three hubs in reach of each other: what one sends, the others hear.
struct Hub {
    HubSync sync;
    uint8_t mac[6];
    bool session = false;  // its bridge runs a session (sendDown works)
    int storedRole = -1;
    std::vector<Frame> out;
    uint32_t downFrames = 0;
};

uint32_t now = 1000;

void begin(Hub& h, uint8_t last, uint8_t role, const char* name) {
    static const uint8_t base[6] = {0x24, 0x0A, 0xC4, 0x11, 0x22, 0x00};
    memcpy(h.mac, base, 6);
    h.mac[5] = last;
    HubSync::Io io;
    io.sendUp = [&h](const uint8_t* d, size_t n) {
        h.out.push_back(Frame{std::vector<uint8_t>(d, d + n)});
    };
    io.sendDown = [&h](uint8_t* d, size_t n) {
        if (!h.session) return false;
        // The bridge fills the header and the session.
        game::HubSyncHead* s = (game::HubSyncHead*)d;
        s->h.origin = 0;
        s->session = 77;
        h.downFrames++;
        h.out.push_back(Frame{std::vector<uint8_t>(d, d + n)});
        return true;
    };
    io.storeRole = [&h](uint8_t r) { h.storedRole = r; };
    h.sync.begin(io, h.mac, role, name, now);
}

void deliver(std::vector<Hub*> hubs) {
    for (Hub* from : hubs) {
        for (const Frame& f : from->out)
            for (Hub* to : hubs)
                if (to != from) to->sync.onFrame(f.d.data(), f.d.size(), now);
        from->out.clear();
    }
}

HubView idle() {
    HubView v;
    v.session = false;
    v.devCount = 0;
    return v;
}

void run(std::vector<Hub*> hubs, std::vector<HubView*> views, uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 50) {
        now += 50;
        for (size_t i = 0; i < hubs.size(); i++) hubs[i]->sync.tick(*views[i], false, now);
        deliver(hubs);
    }
}

HubDev dev(uint8_t last, uint16_t n, const char* name, bool inSession) {
    HubDev d;
    memset(&d, 0, sizeof(d));
    static const uint8_t base[6] = {0xA0, 0xB1, 0xC2, 0xD3, 0xE4, 0x00};
    memcpy(d.mac, base, 6);
    d.mac[5] = last;
    d.n = n;
    strncpy(d.name, name, sizeof(d.name) - 1);
    d.inSession = inSession;
    d.state = inSession ? HubDev::State::Playing : HubDev::State::Nearby;
    d.mark = game::kNoMark;
    d.battery = 80;
    d.avatar = 3;
    return d;
}

HubCmd cmd(HubCmd::Kind k, uint8_t a = 0, uint16_t b = 0) {
    HubCmd c;
    c.kind = k;
    c.a = a;
    c.b = b;
    return c;
}

}  // namespace

int main() {
    // Frames: every kind fits the 1.0 frame limit; short ones are refused.
    static_assert(sizeof(game::HubStateMsg) <= 226, "state frame");
    static_assert(
        game::kHubMembersHeadLen + game::kHubMembersPerFrame * sizeof(game::HubMember) <= 226,
        "members frame");
    static_assert(sizeof(game::HubTextMsg) <= 226, "text frame");
    {
        game::HubAnnounceMsg m{};
        m.s.h.type = game::kMsgHubSync;
        m.s.h.proto = game::kProto;
        m.s.kind = (uint8_t)game::HubSyncKind::Announce;
        assert(game::quizFrameLenOk((const uint8_t*)&m, sizeof(m)));
        // An announce needs the room colour.
        assert(!game::quizFrameLenOk((const uint8_t*)&m, sizeof(m) - 1));
        // A later kind: the mesh passes it on.
        m.s.kind = 9;
        assert(game::quizFrameLenOk((const uint8_t*)&m, sizeof(m)));
    }

    Hub a, t;
    begin(a, 1, game::kHubRoleMain, "hub-a");
    begin(t, 2, game::kHubRoleMain, "hub-b");
    HubView va = idle(), vt = idle();

    // Two main hubs in reach: neither leads, both say so.
    run({&a, &t}, {&va, &vt}, 3000);
    assert(!a.sync.mayLead(now) && !t.sync.mayLead(now));
    assert(a.sync.refusal(now) && strstr(a.sync.refusal(now), "another main hub"));
    assert(!a.sync.allowed(cmd(HubCmd::Kind::SessionStart), now));
    assert(!a.sync.allowed(cmd(HubCmd::Kind::Mesh, 1), now));
    assert(a.sync.allowed(cmd(HubCmd::Kind::Mesh, 0), now));  // ending the analysis
    assert(a.sync.meshRefusal(true, now) && !a.sync.meshRefusal(false, now));
    a.sync.fillView(va, now);
    assert(va.otherMain && strcmp(va.otherName, "hub-b") == 0);

    // One becomes the tutor hub: the role is stored, the other one leads.
    assert(t.sync.setRole(game::kHubRoleTutor, false));
    assert(t.storedRole == game::kHubRoleTutor);
    run({&a, &t}, {&va, &vt}, 3000);
    assert(a.sync.mayLead(now) && !a.sync.refusal(now));
    assert(a.sync.allowed(cmd(HubCmd::Kind::SessionStart), now));
    assert(t.sync.refusal(now) && strstr(t.sync.refusal(now), "tutor hub"));
    assert(t.sync.meshRefusal(false, now));
    assert(!t.sync.allowed(cmd(HubCmd::Kind::SessionStart), now));
    assert(!t.sync.allowed(cmd(HubCmd::Kind::SessionEnd), now));
    assert(!t.sync.allowed(cmd(HubCmd::Kind::RoundStart), now));
    assert(t.sync.allowed(cmd(HubCmd::Kind::PairStart), now));
    a.sync.fillView(va, now);
    assert(!va.otherMain && va.tutors == 1);
    vt = idle();
    t.sync.fillView(vt, now);
    assert(vt.role == game::kHubRoleTutor && vt.mainHeard && !vt.session);
    assert(strcmp(vt.mainName, "hub-a") == 0);

    // Outside a session the main hub sends nothing down.
    assert(a.downFrames == 0);

    // The main hub's session reaches the tutor hub.
    a.session = true;
    va = idle();
    va.session = true;
    va.sessionId = 77;
    va.console = false;
    va.leads = true;
    va.type = game::RoundType::Choice;
    va.phase = game::Phase::Open;
    va.round = 5;
    va.roundNo = 3;
    va.remainingMs = 20000;
    va.members = 3;
    va.present = 3;
    va.answered = 2;
    va.counts[1] = 1;
    va.counts[3] = 1;
    va.marks = 1u << 2;  // answer 3 marked ahead
    va.dev[0] = dev(10, 1, "Wal", true);
    va.dev[1] = dev(11, 2, "Koi", true);
    va.dev[1].anonymous = true;
    va.dev[1].pseudo = 4711;
    va.dev[2] = dev(12, 3, "Unke", true);
    va.dev[3] = dev(13, 4, "Kiesel", false);
    va.devCount = 4;
    // The answer and the right answers of the session go along.
    va.dev[0].value = 2;
    va.dev[0].score = 3;
    va.dev[1].value = 4;
    va.dev[1].score = 1;
    display::QuizQuestion q;
    memset(&q, 0, sizeof(q));
    strcpy(q.category, "Kat");
    memset(q.question, 'x', sizeof(q.question) - 1);  // long: several parts
    strcpy(q.answers[0], "eins");
    strcpy(q.answers[1], "zwei");
    strcpy(q.answers[2], "drei");
    q.count = 3;
    q.correct = 2;
    strcpy(q.solution, "Loesung");
    va.roundQ = &q;
    // The Presenter-Zeile: the main hub's Quizfrage, its Bereit in set2.
    va.roundPreset = (uint8_t)display::HubPreset::Choice3;
    va.roundQuiz = true;
    va.keyMask = (uint16_t)((1u << (uint8_t)game::Key::Up) | (1u << (uint8_t)game::Key::Right) |
                            (1u << (uint8_t)game::Key::Down));
    va.presenter.ready = display::PresenterReady::Flow;
    va.presenter.flowMore = true;
    va.presenter.offer = (uint8_t)display::HubPreset::Scale5;

    HubView own = idle();  // what the tutor hub hears itself
    own.dev[0] = dev(10, 1, "Wal", false);
    own.dev[0].hops = 2;
    own.dev[0].fw = 0x01000000;
    own.dev[1] = dev(20, 9, "Lux", false);
    own.devCount = 2;
    vt = own;
    run({&a, &t}, {&va, &vt}, 8000);
    assert(a.downFrames > 0);
    vt = own;
    t.sync.fillView(vt, now);
    assert(vt.session && vt.sessionId == 77);
    assert(vt.round == 5 && vt.roundNo == 3 && vt.type == game::RoundType::Choice);
    assert(vt.phase == game::Phase::Open && vt.answered == 2 && vt.members == 3);
    assert(vt.counts[1] == 1 && vt.counts[3] == 1 && vt.leads);
    // The answer marked at the main hub shows on the tutor hub, not as a result.
    assert(vt.marks == 1u << 2 && vt.rights == 0 && vt.correct == 0 && !vt.multi);
    assert(vt.remainingMs > 0 && vt.remainingMs <= 20000);
    // Members first, in the main hub's order; then the devices only this hub hears.
    assert(vt.devCount == 4);
    assert(vt.dev[0].n == 1 && vt.dev[0].inSession && strcmp(vt.dev[0].name, "Wal") == 0);
    assert(vt.dev[0].hops == 2 && vt.dev[0].fw == 0x01000000);  // its own details
    assert(vt.dev[0].value == 2 && vt.dev[0].score == 3);
    assert(vt.dev[1].n == 2 && vt.dev[1].anonymous && vt.dev[1].name[0] == 0);
    assert(vt.dev[1].avatar == 0 && vt.dev[1].pseudo == 4711);
    assert(vt.dev[1].value == 0 && vt.dev[1].score == 1);
    assert(vt.dev[2].n == 3 && vt.dev[2].inSession);
    assert(vt.dev[3].n == 9 && !vt.dev[3].inSession);
    // The question, put together from its parts.
    assert(vt.roundQ);
    assert(strcmp(vt.roundQ->category, "Kat") == 0);
    assert(strlen(vt.roundQ->question) == sizeof(q.question) - 1);
    assert(strcmp(vt.roundQ->answers[1], "zwei") == 0);
    assert(vt.roundQ->answers[3][0] == 0);
    assert(vt.roundQ->count == 3 && vt.roundQ->correct == 2);
    assert(strcmp(vt.roundQ->solution, "Loesung") == 0);
    // The Presenter-Zeile shows the main hub's keys.
    {
        const display::PresenterCtx& c = vt.presenter;
        assert(c.stage == display::PresenterStage::Open && c.choice && !c.vote && !c.raise);
        assert(c.keyMask == va.keyMask);
        assert(c.ready == display::PresenterReady::Flow && c.flowMore);
        assert(c.offer == (uint8_t)display::HubPreset::Scale5);
        assert(display::presenterDo(c, game::Key::Right) == display::PresenterDo::Mark);
    }
    // A Schnellrunde waiting for Ja or Nein: the tutor hub's line shows Oben
    // and Unten; rated right, the round is resolved.
    {
        const HubView keep = va;
        va.type = game::RoundType::Race;
        va.phase = game::Phase::Closed;
        va.roundPreset = (uint8_t)display::HubPreset::Race;
        va.roundQuiz = false;
        va.keyMask = 0;
        va.winner = 2;
        va.winnerWrong = false;
        va.verdictKnown = false;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.type == game::RoundType::Race && vt.winner == 2 && !vt.verdictKnown);
        assert(vt.presenter.stage == display::PresenterStage::Closed && vt.presenter.judge);
        assert(display::presenterDo(vt.presenter, game::Key::Up) ==
               display::PresenterDo::RateRight);
        va.verdictKnown = true;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.presenter.stage == display::PresenterStage::Resolved && !vt.presenter.judge);
        // Who got which Urteil, and the earlier round corrected last (#589).
        va.order[0] = 1;
        va.order[1] = 3;
        va.order[2] = 2;
        va.orderCount = 3;
        va.verdicts[0] = (uint8_t)display::Verdict::Wrong;
        va.verdicts[2] = (uint8_t)display::Verdict::Right;
        va.judged = true;
        va.fix.round = 4;
        va.fix.rights = 1u << 1;
        va.fix.struck = true;
        va.fix.verdicts = 0;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.judged && vt.verdicts[0] == (uint8_t)display::Verdict::Wrong);
        assert(vt.verdicts[1] == (uint8_t)display::Verdict::Open);
        assert(vt.verdicts[2] == (uint8_t)display::Verdict::Right);
        assert(vt.fix.round == 4 && vt.fix.rights == 1u << 1 && vt.fix.struck);
        assert(display::presenterDo(vt.presenter, game::Key::Enter) ==
               display::PresenterDo::RateBack);
        // A main hub of release 1.0 sends the frame without these fields: the
        // winner alone has an Urteil, no earlier round is corrected.
        {
            std::vector<uint8_t> f;
            for (uint32_t i = 0; i < 60 && f.empty(); i++) {
                now += 50;
                a.sync.tick(va, false, now);
                for (const Frame& fr : a.out)
                    if (((const game::HubSyncHead*)fr.d.data())->kind ==
                        (uint8_t)game::HubSyncKind::State)
                        f = fr.d;
                a.out.clear();
            }
            assert(f.size() == sizeof(game::HubStateMsg));
            f.resize(game::kHubStateMinLen);
            assert(game::quizFrameLenOk(f.data(), f.size()));
            assert(!game::quizFrameLenOk(f.data(), f.size() - 1));
            t.sync.onFrame(f.data(), f.size(), now);
            vt = own;
            t.sync.fillView(vt, now);
            assert(vt.type == game::RoundType::Race && vt.winner == 2);
            assert(vt.verdicts[0] == (uint8_t)display::Verdict::Open && !vt.judged);
            assert(vt.verdicts[2] == (uint8_t)display::Verdict::Right);
            assert(vt.fix.round == 0 && !vt.fix.struck);
        }
        va = keep;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.type == game::RoundType::Choice && vt.phase == game::Phase::Open);
        assert(!vt.judged && vt.fix.round == 0);
    }
    // The last preset the frame has room for: the Skala 0 bis 10 (#587).
    {
        const HubView keep = va;
        va.presenter.offer = (uint8_t)display::HubPreset::Scale0;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.presenter.offer == (uint8_t)display::HubPreset::Scale0);
        va = keep;
        run({&a, &t}, {&va, &vt}, 1500);
    }
    // The time after reading aloud, the round that closes once everybody has
    // answered, the Proberunde, a Kennenlernfrage (owner, 2026-12-21).
    {
        const HubView keep = va;
        va.readFirst = true;
        va.clockWait = 45;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.readFirst && vt.clockWait == 45 && !vt.closesIn && !vt.practice);
        assert(display::presenterDo(vt.presenter, game::Key::Buzz) ==
               display::PresenterDo::StartTime);
        assert(HubSync::forwards(HubCmd::Kind::RoundClock));
        for (HubCmd::Kind k : {HubCmd::Kind::Practice, HubCmd::Kind::MeetPick,
                               HubCmd::Kind::MeetOther, HubCmd::Kind::MeetAsk}) {
            assert(!HubSync::forwards(k) && HubSync::mainOnly(k));
        }

        // The seconds run on the tutor hub, one frame says that it closes.
        va.clockWait = 0;
        run({&a, &t}, {&va, &vt}, 1500);
        va.closesIn = 3;
        run({&a, &t}, {&va, &vt}, 300);
        va.closesIn = 2;
        for (int i = 0; i < 6; i++) {
            now += 50;
            a.sync.tick(va, false, now);
            for (const Frame& f : a.out)
                assert(((const game::HubSyncHead*)f.d.data())->kind !=
                       (uint8_t)game::HubSyncKind::State);
            deliver({&a, &t});
        }
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.closesIn == 3);
        now += 1000;
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.closesIn == 2);
        now += 2500;
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.closesIn == 1);
        va.closesIn = 0;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(!vt.closesIn && vt.readFirst);

        va.practice = true;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.practice && !vt.meetAsking);
        assert(display::presenterDo(vt.presenter, game::Key::Buzz) == display::PresenterDo::Weiter);
        va.practice = false;
        va.meetAsking = true;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(!vt.practice && vt.meetAsking);
        va = keep;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(!vt.meetAsking && !vt.readFirst);
    }
    // Mehrere richtige: the marks, then the right answers, as masks.
    {
        const HubView keep = va;
        va.multi = true;
        // One mark resolves already (game::marksResolve, owner 2026-12-19).
        va.marks = 1u << 0;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.multi && vt.marks == va.marks && vt.presenter.marked);
        va.marks = (1u << 0) | (1u << 2);
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.multi && vt.marks == va.marks && vt.rights == 0);
        assert(vt.presenter.multi && vt.presenter.marked);
        assert(display::presenterDo(vt.presenter, game::Key::Up) == display::PresenterDo::Mark);
        // Closed with the answers only marked: still marks.
        va.phase = game::Phase::Closed;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.multi && vt.marks == va.marks && vt.rights == 0);
        assert(vt.presenter.stage == display::PresenterStage::Closed);
        // Resolved: the right answers.
        va.marks = 0;
        va.rights = (1u << 0) | (1u << 2);
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.multi && vt.rights == va.rights && vt.marks == 0);
        assert(vt.presenter.stage == display::PresenterStage::Resolved);
        // Nochmal on this hub starts mehrere richtig again.
        assert(vt.lastMulti && vt.lastQuiz);
        va = keep;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(!vt.multi && !vt.lastMulti && vt.marks == 1u << 2 && vt.phase == game::Phase::Open);
    }
    // Pause: a tutor hub shows it with who started it, how the round is held
    // and how each device is held; the time left stands still, and Weiter
    // goes to the main hub.
    {
        const HubView keep = va;
        va.paused = true;
        va.pauseBy = 3;
        va.direct = true;
        va.firstOnly = true;
        va.hold = game::Hold::Waehlen;
        va.allow = 0x03;
        va.remainingMs = 12000;
        va.dev[0].lage = (uint8_t)game::Lage::Quer;
        va.dev[2].lage = (uint8_t)game::Lage::Liegend;
        va.dev[2].outcome = 2;
        va.dev[2].kid = true;
        run({&a, &t}, {&va, &vt}, 4000);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.paused && vt.pauseBy == 3 && vt.direct && vt.firstOnly && vt.presenter.paused);
        assert(vt.hold == game::Hold::Waehlen && vt.allow == 0x03);
        assert(vt.remainingMs == 12000);
        assert(vt.dev[0].lage == va.dev[0].lage && vt.dev[1].lage == 0);
        assert(vt.dev[2].lage == va.dev[2].lage && vt.dev[2].outcome == 2 && vt.dev[2].kid);
        assert(HubSync::forwards(HubCmd::Kind::Pause));
        va = keep;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(!vt.paused && !vt.pauseBy && !vt.presenter.paused);
        // A main hub from before the pause sends 142 bytes.
        game::HubStateMsg m{};
        m.s.h.type = game::kMsgHubSync;
        m.s.h.proto = game::kProto;
        m.s.kind = (uint8_t)game::HubSyncKind::State;
        assert(game::kHubStateMinLen == 142);
        assert(game::quizFrameLenOk((const uint8_t*)&m, 142));
        assert(!game::quizFrameLenOk((const uint8_t*)&m, 141));
    }
    // Buzzer teilen: the persons at a shared buzzer follow the devices on the
    // tutor hub as on the main hub, with their own answers and points; the
    // devices only it hears come before them.
    {
        const HubView keep = va;
        va.sharing = game::share::Mode::On;
        va.dev[0].people = 3;
        va.dev[2].people = 2;
        va.playCount = va.devCount;
        auto person = [&](uint8_t i, uint8_t k, uint8_t value, uint8_t score) {
            HubDev& d = va.dev[va.playCount++];
            d = va.dev[i];
            d.person = k;
            d.n = game::share::personNumber(va.dev[i].n, k);
            d.answered = value != 0;
            d.value = value;
            d.score = score;
        };
        va.dev[0].answered = true;
        person(0, 2, 4, 5);
        person(0, 3, 0, 1);
        person(2, 2, 1, 0);
        va.members = va.present = 6;
        run({&a, &t}, {&va, &vt}, 8000);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.sharing == game::share::Mode::On && vt.members == 6);
        assert(vt.devCount == 4 && vt.playCount == 7);
        assert(vt.dev[0].n == 1 && vt.dev[0].people == 3 && vt.dev[0].person == 0);
        assert(vt.dev[2].people == 2 && vt.dev[1].people == 0 && vt.dev[3].n == 9);
        assert(vt.dev[4].n == game::share::personNumber(1, 2) && vt.dev[4].person == 2);
        assert(vt.dev[4].value == 4 && vt.dev[4].score == 5 && strcmp(vt.dev[4].name, "Wal") == 0);
        assert(&vt.deviceOf(vt.dev[4]) == &vt.dev[0] && &vt.deviceOf(vt.dev[6]) == &vt.dev[2]);
        assert(vt.answeredAt(vt.dev[0]) == 2 && !vt.allInAt(vt.dev[0]));
        assert(vt.bestAt(vt.dev[0]) == 5);
        assert(HubSync::forwards(HubCmd::Kind::Share));
        va = keep;
        run({&a, &t}, {&va, &vt}, 8000);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.sharing == game::share::Mode::Off && vt.playCount == vt.devCount);
        assert(vt.devCount == 4 && vt.dev[0].people == 0);
    }
    // Stimmen verteilen: the votes per answer past 255, the votes each,
    // Nochmal starts it again; the spread byte of a visible member.
    {
        const HubView keep = va;
        va.type = game::RoundType::Votes;
        va.roundQuiz = false;
        va.roundPreset = (uint8_t)display::HubPreset::Choice4;
        va.max = 6;
        va.marks = 0;
        va.counts[1] = 300;
        va.counts[3] = 2;
        const uint8_t spread[4] = {2, 0, 0, 1};
        va.dev[0].value = game::votes::encode(spread);
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.type == game::RoundType::Votes && vt.max == 6);
        assert(vt.counts[1] == 300 && vt.counts[3] == 2);
        assert(vt.lastVotes && !vt.lastQuiz && vt.lastPreset == va.roundPreset);
        assert(vt.dev[0].value == va.dev[0].value);
        assert(!vt.presenter.choice);
        va = keep;
        run({&a, &t}, {&va, &vt}, 1500);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.type == game::RoundType::Choice && !vt.lastVotes);
    }

    // A member list cut short: only the whole entries count.
    {
        std::vector<uint8_t> f;
        for (uint32_t i = 0; i < 40 && f.empty(); i++) {
            now += 50;
            a.sync.tick(va, false, now);
            for (const Frame& fr : a.out) {
                const game::HubSyncHead* s = (const game::HubSyncHead*)fr.d.data();
                if (fr.d.size() >= sizeof(*s) && s->kind == (uint8_t)game::HubSyncKind::Members)
                    f = fr.d;
            }
            a.out.clear();
        }
        assert(!f.empty());
        const game::HubMembersMsg* m = (const game::HubMembersMsg*)f.data();
        assert(m->count == 3 && f.size() == game::kHubMembersHeadLen + 3 * sizeof(game::HubMember));
        std::vector<uint8_t> cut(f.begin(), f.end() - 2);
        t.sync.onFrame(cut.data(), cut.size(), now);
        HubView vo = own;
        t.sync.fillView(vo, now);
        assert(vo.dev[0].n == 1 && strcmp(vo.dev[0].name, "Wal") == 0);
        assert(vo.dev[0].value == 2 && vo.dev[0].score == 3);
        t.sync.onFrame(f.data(), f.size(), now);
        vo = own;
        t.sync.fillView(vo, now);
        assert(vo.dev[0].value == 2 && vo.dev[0].score == 3);
        assert(vo.dev[2].n == 3 && strcmp(vo.dev[2].name, "Unke") == 0);
    }

    // A tutor hub's action runs once on the main hub, for the round it showed.
    HubCmd c;
    assert(t.sync.forward(cmd(HubCmd::Kind::RoundClose), 5, now));
    run({&a, &t}, {&va, &vt}, 600);  // all three copies
    assert(a.sync.popRequest(c, va) && c.kind == HubCmd::Kind::RoundClose);
    assert(!a.sync.popRequest(c, va));
    // One made for an earlier round is dropped; one without a round stays.
    assert(t.sync.forward(cmd(HubCmd::Kind::Next), 4, now));
    run({&a, &t}, {&va, &vt}, 600);
    assert(t.sync.forward(cmd(HubCmd::Kind::Login, 1), 4, now));
    run({&a, &t}, {&va, &vt}, 600);
    assert(a.sync.popRequest(c, va) && c.kind == HubCmd::Kind::Login && c.a == 1);
    assert(!a.sync.popRequest(c, va));
    // A call of the tutor hub shows on the main hub with the tutor's name
    // and is no action to carry out; an unknown call is dropped.
    assert(t.sync.forward(cmd(HubCmd::Kind::Call, 2), 5, now));
    run({&a, &t}, {&va, &vt}, 600);
    assert(!a.sync.popRequest(c, va));
    {
        HubView vc = va;
        a.sync.fillView(vc, now);
        assert(vc.call == 2 && vc.callNo == 1 && strcmp(vc.callFrom, "hub-b") == 0);
        assert(t.sync.forward(cmd(HubCmd::Kind::Call, 9), 5, now));
        run({&a, &t}, {&va, &vt}, 600);
        a.sync.fillView(vc, now);
        assert(vc.call == 2 && vc.callNo == 1);
        assert(t.sync.forward(cmd(HubCmd::Kind::Call, 4), 5, now));
        run({&a, &t}, {&va, &vt}, 600);
        a.sync.fillView(vc, now);
        assert(vc.call == 4 && vc.callNo == 2);
        HubView vtc = own;
        t.sync.fillView(vtc, now);
        assert(vtc.call == 0);
        // The end of the session takes it down.
        HubView ended = va;
        ended.session = false;
        a.sync.tick(ended, false, now);
        a.sync.fillView(ended, now);
        assert(ended.call == 0 && ended.callNo == 2);
        a.sync.tick(va, false, now);
    }
    // The main hub takes only the actions a tutor hub sends.
    {
        game::HubRequestMsg m{};
        m.s.h.type = game::kMsgHubSync;
        m.s.h.proto = game::kProto;
        m.s.h.origin = game::kNoNumber;
        m.s.kind = (uint8_t)game::HubSyncKind::Request;
        m.s.session = 77;
        memcpy(m.s.hub, t.mac, 6);
        m.seq = 999;
        m.cmd = (uint8_t)HubCmd::Kind::SessionEnd;
        a.sync.onFrame((const uint8_t*)&m, sizeof(m), now);
        assert(!a.sync.popRequest(c, va));
        // For another session: dropped.
        m.seq = 1000;
        m.cmd = (uint8_t)HubCmd::Kind::RoundClose;
        m.s.session = 78;
        m.round = 5;
        a.sync.onFrame((const uint8_t*)&m, sizeof(m), now);
        assert(!a.sync.popRequest(c, va));
    }

    // The main hub keeps its role while its session runs.
    assert(!a.sync.setRole(game::kHubRoleTutor, true));
    assert(a.sync.role() == game::kHubRoleMain);

    // The session ends at the main hub: the tutor hub says so, until the next
    // one shows.
    {
        assert(!vt.mainEnded);
        const HubView keep = va;
        va = idle();
        a.session = false;
        run({&a, &t}, {&va, &vt}, 10000);
        vt = own;
        t.sync.fillView(vt, now);
        assert(!vt.session && vt.mainHeard && vt.mainEnded);
        va = keep;
        a.session = true;
        run({&a, &t}, {&va, &vt}, 8000);
        vt = own;
        t.sync.fillView(vt, now);
        assert(vt.session && vt.round == 5 && !vt.mainEnded);
    }

    // A second main hub with a session of its own: the tutor hub stays with
    // the one it follows; the main hubs see each other.
    Hub b;
    begin(b, 3, game::kHubRoleMain, "hub-c");
    b.session = true;
    HubView vb = va;
    vb.sessionId = 99;
    vb.round = 40;
    run({&a, &t, &b}, {&va, &vt, &vb}, 3000);
    vt = own;
    t.sync.fillView(vt, now);
    assert(vt.session && vt.round == 5 && strcmp(vt.mainName, "hub-a") == 0);
    a.sync.fillView(va, now);
    assert(va.otherMain);
    assert(!a.sync.allowed(cmd(HubCmd::Kind::QuizStart), now));

    // The main hub out of reach: after a while the tutor hub shows no session.
    for (int i = 0; i < 200; i++) {
        now += 50;
        t.sync.tick(vt, false, now);
        t.out.clear();
    }
    vt = own;
    t.sync.fillView(vt, now);
    assert(!vt.session && !vt.mainHeard && !vt.mainEnded);
    assert(!t.sync.forward(cmd(HubCmd::Kind::RoundClose), 5, now));

    printf("hub_sync_test: ok\n");
    return 0;
}
