// Host test: the Ablauf on Tutor-Hubs (#593, src/display/HubFlowSync.h with
// HubSync): the list of the main hub's own session, changes made on a
// Tutor-Hub, waiting until the main hub took them up, lost frames, two
// Tutor-Hubs at once, a main hub without the list.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_flow_sync_test.cpp -o /tmp/hfs && /tmp/hfs
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "../../src/display/HubSync.h"

using namespace display;

namespace {

uint32_t now = 1000;
uint32_t rnd = 12345;
uint32_t roll() { return rnd = rnd * 1103515245u + 12345u, (rnd >> 16) & 0x7FFF; }

using Frame = std::vector<uint8_t>;

struct Hub {
    HubSync sync;
    uint8_t mac[6];
    bool main;
    std::vector<Frame> out;
};

// The main hub's flow (HubGame.h _planAdd to _planGo) and its catalog as
// numbered questions.
struct World {
    Flow<HubView::kPlanMax> flow;
    HubView v;
    QuizQuestion q[2] = {};
    uint16_t no = 0;
    uint16_t started = 0;  // steps that left by Stellen
    uint8_t startedStep = 0;
    bool offers = true;

    World() {
        v.session = v.leads = true;
        v.sessionId = 77;
        v.round = 5;
        v.quizState = 2;
        v.quizLevel = 1;
        v.quizCats[0] = {4, 12, 40, "Erdkunde", 0};
        v.quizCatCount = 1;
        v.quizCat = 4;
        draw();
        fill();
    }
    void draw() {
        no++;
        QuizQuestion& n = q[no % 2];
        memset(&n, 0, sizeof(n));
        snprintf(n.id, sizeof(n.id), "k-%u", no);
        snprintf(n.category, sizeof(n.category), "Fach %u", no);
        snprintf(n.question, sizeof(n.question), "Text %u ", no);
        const size_t l = strlen(n.question);
        memset(n.question + l, 'x', 190 - l);
        n.count = 4;
        n.correct = 2;
        for (uint8_t i = 0; i < 4; i++) snprintf(n.answers[i], sizeof(n.answers[i]), "A%u", i + 1);
        snprintf(n.solution, sizeof(n.solution), "L%u", no);
    }
    void fill() {
        v.planCount = flow.count;
        memcpy(v.plan, flow.step, sizeof(v.plan));
        memcpy(v.planSet, flow.set, sizeof(v.planSet));
        memcpy(v.planId, flow.id, sizeof(v.planId));
        memcpy(v.planBy, flow.by, sizeof(v.planBy));
        const bool offer = offers && flow.count && flow.step[0] == kHubPlanRandom;
        v.nextQ = offer ? &q[no % 2] : nullptr;
        v.quizOffer = offer;
    }
    void run(const HubCmd& c) {
        using Do = FlowDo<HubView::kPlanMax>;
        switch (c.kind) {
            case HubCmd::Kind::PlanAdd:
                Do::add(flow, c);
                break;
            case HubCmd::Kind::PlanMove:
                Do::move(flow, c);
                break;
            case HubCmd::Kind::PlanEdit: {
                const uint8_t i = Do::place(flow, c, (uint8_t)c.b);
                if (flow.edit(i, c.a, (uint8_t)(c.b >> 8))) flow.by[i] = Do::by(c);
                break;
            }
            case HubCmd::Kind::PlanGo: {
                uint8_t s, st;
                if (!Do::goes(flow, c) || !flow.pop(s, st)) break;
                started++;
                startedStep = s;
                if (s == kHubPlanRandom) draw();
                break;
            }
            case HubCmd::Kind::QuizSkip:
                if (Do::skips(c, &q[no % 2])) draw();
                break;
            default:
                assert(false);
        }
    }
};

struct Net {
    std::vector<Hub*> hubs;
    World w;
    std::vector<HubView> view;
    int loss = 0;          // percent of the frames each hub misses
    bool oldMain = false;  // a main hub of 1.0: knows no Flow, takes no card
    bool deaf = false;     // the main hub hears nothing
    uint32_t flowFrames = 0, textFrames = 0, flowBytes = 0;

    // The main hub first, then the Tutor-Hubs.
    explicit Net(uint8_t tutors) {
        for (uint8_t k = 0; k <= tutors; k++) {
            Hub* h = new Hub();
            const uint8_t mac[6] = {0x24, 0x0A, 0xC4, 0x11, 0x22, (uint8_t)(k + 1)};
            memcpy(h->mac, mac, 6);
            h->main = k == 0;
            HubSync::Io io;
            io.sendUp = [h](const uint8_t* d, size_t n) { h->out.push_back(Frame(d, d + n)); };
            io.sendDown = [h](uint8_t* d, size_t n) {
                if (!h->main) return false;
                assert(n <= 206 || d[offsetof(game::HubSyncHead, kind)] != 6);
                game::HubSyncHead* s = (game::HubSyncHead*)d;
                s->h.origin = 0;
                s->session = 77;
                assert(game::quizFrameLenOk(d, n));
                h->out.push_back(Frame(d, d + n));
                return true;
            };
            char name[8];
            snprintf(name, sizeof(name), "hub-%c", 'a' + k);
            h->sync.begin(io, h->mac, k ? game::kHubRoleTutor : game::kHubRoleMain, name, now);
            hubs.push_back(h);
        }
        view.resize(hubs.size());
    }
    ~Net() {
        for (Hub* h : hubs) delete h;
    }
    void step() {
        now += 50;
        w.fill();
        hubs[0]->sync.tick(w.v, false, now);
        HubCmd c;
        while (hubs[0]->sync.popRequest(c, w.v)) {
            assert(c.tutor);
            w.run(c);
        }
        for (size_t i = 1; i < hubs.size(); i++) {
            view[i] = HubView();
            hubs[i]->sync.tick(view[i], false, now);
            hubs[i]->sync.fillView(view[i], now);
        }
        for (Hub* from : hubs) {
            for (const Frame& f : from->out) {
                const uint8_t kind = f[offsetof(game::HubSyncHead, kind)];
                const bool flow = kind == (uint8_t)game::HubSyncKind::Flow;
                if (flow) {
                    flowFrames++;
                    flowBytes += (uint32_t)f.size();
                    if (f[offsetof(game::HubFlowHead, part)] == 2) textFrames++;
                }
                for (Hub* to : hubs) {
                    if (to == from || (int)(roll() % 100) < loss) continue;
                    if (flow && oldMain) continue;
                    if (to->main && deaf && kind == (uint8_t)game::HubSyncKind::Request) continue;
                    to->sync.onFrame(f.data(), f.size(), now);
                }
            }
            from->out.clear();
        }
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 50) step();
    }
    // A tap on Tutor-Hub i on the card at place p, as HubUi sends it.
    bool tap(size_t i, HubCmd::Kind k, uint8_t p, uint8_t a = 0, uint16_t b = 0) {
        HubCmd c;
        c.kind = k;
        c.a = a;
        c.b = b;
        if (p < view[i].planCount) c.mac[0] = view[i].planId[p];
        const bool ok = hubs[i]->sync.forward(c, view[i].round, now);
        hubs[i]->sync.fillView(view[i], now);
        return ok;
    }
    // Every Tutor-Hub shows the main hub's list, nothing waits.
    bool same() {
        w.fill();
        for (size_t i = 1; i < hubs.size(); i++) {
            const HubView& t = view[i];
            if (!t.planShared || t.planGrey || t.planCount != w.v.planCount ||
                memcmp(t.plan, w.v.plan, t.planCount) != 0 ||
                memcmp(t.planSet, w.v.planSet, t.planCount) != 0 ||
                memcmp(t.planId, w.v.planId, t.planCount) != 0)
                return false;
        }
        return true;
    }
};

HubCmd local(HubCmd::Kind k, uint8_t a, uint16_t b = 0) {
    HubCmd c;
    c.kind = k;
    c.a = a;
    c.b = b;
    return c;
}

void plan(World& w, std::vector<uint8_t> steps) {
    for (uint8_t s : steps) w.run(local(HubCmd::Kind::PlanAdd, s));
}

}  // namespace

int main() {
    using K = HubCmd::Kind;
    static_assert(sizeof(game::HubFlowMsg) <= 206 && sizeof(game::HubFlowTextMsg) <= 206 &&
                      sizeof(game::HubFlowWordMsg) <= 206,
                  "HubFlow frames");
    assert((uint8_t)K::FlowAsk == 78);

    // The list shows on the Tutor-Hub with what it needs around it.
    {
        Net n(1);
        plan(n.w, {kHubPlanRandom, 3, 0x42, 6});
        n.w.flow.set[2] = PlanSet::make(2, 3, 0);
        n.run(6000);
        const HubView& t = n.view[1];
        assert(t.session && n.same() && t.planCount == 4 && t.planSet[2] == PlanSet::make(2, 3, 0));
        assert(t.quizState == 2 && t.quizLevel == 1 && !t.quizOn && !t.planLost);
        assert(t.quizCatCount == 1 && strcmp(t.quizCats[0].name, "Erdkunde") == 0);
        assert(t.quizCats[0].open == 12 && t.quizCat == 4);
        // The question offered: its category, the text only on request.
        assert(t.quizOffer && t.nextQ && strcmp(t.nextQ->category, "Fach 1") == 0);
        assert(!t.nextQ->question[0] && t.offerText == 0 && n.textFrames == 0);
        n.tap(1, K::FlowAsk, 0xFF);
        assert(n.view[1].offerText == 1);
        n.run(1500);
        assert(n.view[1].offerText == 2 && n.textFrames >= 2 && n.textFrames <= 5);
        assert(strcmp(n.view[1].nextQ->question, n.w.v.nextQ->question) == 0);
        assert(n.view[1].nextQ->count == 4 && strcmp(n.view[1].nextQ->answers[3], "A4") == 0);
        // Überspringen with the text open brings the next one's text along.
        assert(n.tap(1, K::QuizSkip, 0xFF) && (n.view[1].planGrey & 1));
        n.run(3000);
        assert(n.w.no == 2 && n.view[1].offerText == 2 && !n.view[1].planGrey);
        assert(strcmp(n.view[1].nextQ->category, "Fach 2") == 0);
        assert(strncmp(n.view[1].nextQ->question, "Text 2", 6) == 0);
        // Another question by itself: only its category again.
        n.w.draw();
        n.run(2000);
        assert(n.view[1].offerText == 0 && !n.view[1].nextQ->question[0]);
        assert(strcmp(n.view[1].nextQ->category, "Fach 3") == 0);
        // Bedienen (#573): the text stays at the main hub.
        n.w.v.operating = true;
        const uint32_t before = n.textFrames;
        n.run(1000);
        n.tap(1, K::FlowAsk, 0xFF);
        n.run(3500);
        assert(n.textFrames == before && n.view[1].offerText == 0);
    }

    // A change shows at once and waits, then it is the main hub's.
    {
        Net n(1);
        plan(n.w, {0, 1, 2, 3});
        n.run(4000);
        assert(n.same());
        assert(n.tap(1, K::PlanMove, 2, 2, 0));  // Früher
        assert(n.view[1].plan[1] == 2 && n.view[1].planGrey == 1u << 1);
        assert(n.tap(1, K::PlanMove, 1, 1, 0));  // and again, still waiting
        assert(n.view[1].plan[0] == 2 && n.view[1].planGrey == 1);
        n.run(1500);
        assert(n.same() && n.view[1].plan[0] == 2 && n.w.flow.by[0] == flowHub(n.hubs[1]->mac));
        assert(n.view[1].planBy[0] == kFlowBySelf && n.view[1].planBy[1] == 0);
        // Entfernen: in grey until it is out; Rückgängig puts it back.
        assert(n.tap(1, K::PlanMove, 1, 1, 2));
        assert(n.view[1].planCount == 4 && n.view[1].planGrey == 1u << 1);
        n.run(1500);
        assert(n.same() && n.view[1].planCount == 3 && n.view[1].plan[1] == 1);
        assert(n.tap(1, K::PlanAdd, 0xFF, 0, PlanAddArg::make(0, false, 1)));
        assert(n.view[1].planCount == 4 && n.view[1].plan[1] == 0 && !n.view[1].planId[1]);
        // A card the main hub does not know yet cannot be moved.
        assert(!n.tap(1, K::PlanMove, 1, 1, 0));
        n.run(1500);
        assert(n.same() && n.view[1].plan[1] == 0);
        // Ändern, a new one at the end and as the next one.
        assert(n.tap(1, K::PlanEdit, 3, 0x40, (uint16_t)(PlanSet::make(0, 2, 0) << 8)));
        assert(n.view[1].plan[3] == 0x40 && n.view[1].planGrey == 1u << 3);
        assert(n.tap(1, K::PlanAdd, 0xFF, 5, PlanAddArg::make(0, false)));
        n.run(200);
        assert(n.tap(1, K::PlanAdd, 0xFF, 6, PlanAddArg::make(0, true)));
        n.run(1500);
        assert(n.same() && n.view[1].planCount == 6 && n.view[1].plan[0] == 6);
        assert(n.view[1].plan[5] == 5 && n.view[1].planSet[4] == PlanSet::make(0, 2, 0));
        // Stellen starts the card seen, once.
        assert(n.tap(1, K::PlanGo, 0));
        assert((n.view[1].planGrey & 1) && n.view[1].planCount == 6);
        n.run(1500);
        assert(n.w.started == 1 && n.w.startedStep == 6 && n.same());
        // Another card is first by the time it arrives: nothing starts.
        HubCmd c = local(K::PlanGo, 0);
        assert(n.hubs[1]->sync.forward(c, 0, now));
        n.w.flow.move(3, 3);
        n.run(1500);
        assert(n.w.started == 1 && n.same() && !n.view[1].planLost);
    }

    // No answer: after 3 s the change is taken back and the hub says so.
    {
        Net n(1);
        plan(n.w, {0, 1, 2});
        n.run(4000);
        n.deaf = true;
        assert(n.tap(1, K::PlanMove, 0, 0, 1));
        n.run(2800);
        assert(n.view[1].plan[0] == 1 && n.view[1].planGrey && !n.view[1].planLost);
        n.run(400);
        assert(n.view[1].plan[0] == 0 && !n.view[1].planGrey && n.view[1].planLost);
        n.run(4200);
        assert(!n.view[1].planLost);
    }

    // Two Tutor-Hubs and the main hub's own screen at once: each action hits
    // the card it was tapped on.
    {
        Net n(2);
        plan(n.w, {0, 1, 2, 3, 4});
        n.run(5000);
        assert(n.same());
        n.tap(1, K::PlanMove, 1, 0, 2);  // 1 out
        n.tap(2, K::PlanMove, 3, 0, 3);  // 3 to the front
        n.w.flow.move(4, 3);             // 4 to the front at the main hub
        n.run(2500);
        assert(n.same() && n.w.flow.count == 4);
        const uint8_t* s = n.w.flow.step;
        assert(s[0] == 3 && s[1] == 4 && s[2] == 0 && s[3] == 2);
        assert(n.view[1].planBy[0] == flowHub(n.hubs[2]->mac));
        assert(n.view[2].planBy[0] == kFlowBySelf);
        // Both start the same card: it starts once.
        n.tap(1, K::PlanGo, 0);
        n.tap(2, K::PlanGo, 0);
        n.run(2500);
        assert(n.w.started == 1 && n.w.flow.count == 3 && n.same());
        // Both skip the same question: one is skipped.
        n.w.run(local(K::PlanAdd, kHubPlanRandom, PlanAddArg::make(0, true)));
        n.run(2500);
        const uint16_t no = n.w.no;
        n.tap(1, K::QuizSkip, 0xFF);
        n.tap(2, K::QuizSkip, 0xFF);
        n.run(2500);
        assert(n.w.no == no + 1 && n.same());
    }

    // Every third frame lost, taps all the time, across the clock's turn:
    // the lists agree in the end.
    {
        now = 0xFFFFFFFFu - 20000;
        Net n(2);
        n.loss = 33;
        plan(n.w, {0, 1, 2, 3, kHubPlanRandom});
        n.run(8000);
        for (int k = 0; k < 120; k++) {
            const size_t i = 1 + roll() % 2;
            const HubView& t = n.view[i];
            const uint8_t p = t.planCount ? (uint8_t)(roll() % t.planCount) : 0;
            switch (roll() % 6) {
                case 0:
                    n.tap(i, K::PlanAdd, 0xFF, (uint8_t)(roll() % 8),
                          PlanAddArg::make(0, roll() % 2));
                    break;
                case 1:
                    if (n.w.flow.count > 3) n.tap(i, K::PlanMove, p, p, 2);
                    break;
                case 2:
                    n.tap(i, K::PlanEdit, p, 0x41);
                    break;
                default:
                    n.tap(i, K::PlanMove, p, p, (uint16_t)(roll() % 4 == 2 ? 3 : roll() % 2));
            }
            n.run(50 + roll() % 700);
        }
        n.loss = 0;
        n.run(7000);
        assert(n.same());
        for (uint8_t i = 0; i < n.w.flow.count; i++)
            for (uint8_t j = 0; j < i; j++) assert(n.w.flow.id[i] != n.w.flow.id[j]);
        now = 100000;
    }

    // 24 steps, the most of a list, in one frame; the hub shows its ten.
    {
        FlowOut out;
        FlowIn in;
        in.begin(7);
        Flow<24> f;
        for (uint8_t i = 0; i < 24; i++) assert(f.add(i % 8, 0, false));
        FlowSource s;
        s.on = true;
        s.count = 24;
        s.max = 24;
        s.step = f.step;
        s.set = f.set;
        s.id = f.id;
        s.by = f.by;
        uint8_t frame[game::kMaxFrameLen] = {};
        const size_t len = out.next(s, frame, now);
        assert(len == game::kHubFlowHeadLen + 24 * 5 && len <= 206);
        in.onFrame(frame, len, now);
        assert(in.known() && in.shown().count == 24 && in.shown().id[23] == f.id[23]);
        HubView v;
        in.fill(v);
        assert(v.planShared && v.planCount == HubView::kPlanMax && v.plan[9] == 1);
        // Cut or with too many steps: left alone.
        in.clear();
        in.onFrame(frame, len - 1, now);
        assert(!in.known());
        // A later version's longer steps: read by their size.
        uint8_t wide[game::kMaxFrameLen] = {};
        game::HubFlowMsg& m = *(game::HubFlowMsg*)frame;
        m.count = 3;
        m.each = 7;
        memcpy(wide, frame, game::kHubFlowHeadLen);
        for (uint8_t i = 0; i < 3; i++)
            memcpy(wide + game::kHubFlowHeadLen + i * 7, frame + game::kHubFlowHeadLen + i * 5, 5);
        in.onFrame(wide, game::kHubFlowHeadLen + 21, now);
        assert(in.shown().count == 3 && in.shown().id[2] == f.id[2]);
    }

    // A main hub of 1.0: the Tutor-Hub has no list and sends no action on it.
    {
        Net n(1);
        n.oldMain = true;
        plan(n.w, {0, 1});
        n.run(8000);
        assert(n.view[1].session && !n.view[1].planShared && !n.view[1].planCount);
        assert(!n.tap(1, K::PlanMove, 0, 0, 1) && !n.tap(1, K::PlanAdd, 0xFF, 1));
        assert(!n.tap(1, K::FlowAsk, 0xFF) && n.w.flow.count == 2);
    }

    // A laptop leads: no list. Its session ends: none left.
    {
        Net n(1);
        plan(n.w, {0, 1});
        n.run(4000);
        assert(n.view[1].planShared);
        n.w.v.console = true;
        n.w.v.leads = false;
        n.w.flow.count = 0;
        const uint32_t frames = n.flowFrames;
        n.run(3000);
        assert(!n.view[1].planShared && !n.view[1].planCount && n.flowFrames == frames);
    }

    // No steady load: a minute without a change costs ten lists and a word
    // or two each 12 s; without a Tutor-Hub nothing goes out.
    {
        Net n(1);
        plan(n.w, {kHubPlanRandom, 1, 2, 3, 4, 5, 6, 7, 0, 1});
        n.run(6000);
        n.flowFrames = n.flowBytes = 0;
        n.run(60000);
        printf("a minute at rest: %u frames, %u bytes\n", n.flowFrames, n.flowBytes);
        assert(n.flowFrames <= 21 && n.flowBytes < 2000);
        Net alone(0);
        plan(alone.w, {1});
        alone.run(10000);
        assert(alone.flowFrames == 0);
    }

    // A kind this firmware does not know: passed on, left alone.
    {
        uint8_t d[40] = {};
        game::HubSyncHead& h = *(game::HubSyncHead*)d;
        h.h.type = game::kMsgHubSync;
        h.h.proto = game::kProto;
        h.kind = 9;
        assert(game::quizFrameLenOk(d, sizeof(d)));
        Net n(1);
        n.hubs[0]->sync.onFrame(d, sizeof(d), now);
    }

    printf("hub_flow_sync_test: ok\n");
    return 0;
}
