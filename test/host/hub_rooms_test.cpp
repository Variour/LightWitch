// Host test: rooms of several main hubs (owner, 2026-12-10; src/display/HubSync.h,
// docs/hub.md "Rooms"): two main hubs clash until one keeps its own room,
// every hub announces its room colour, a hub shows which device plays in
// the other room, and a tutor hub follows the main hub it was made the
// tutor of.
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

struct Hub {
    HubSync sync;
    uint8_t mac[6];
    uint16_t session = 0;  // its bridge runs this session, 0 = none
    bool ownRoom = false;  // as stored
    uint8_t follow[6] = {};
    std::vector<Frame> out;
};

uint32_t now = 1000;
const uint8_t kGreen = (uint8_t)game::Color::Green, kYellow = (uint8_t)game::Color::Yellow;

void begin(Hub& h, uint8_t last, uint8_t role, const char* name, uint8_t color) {
    static const uint8_t base[6] = {0x24, 0x0A, 0xC4, 0x11, 0x22, 0x00};
    memcpy(h.mac, base, 6);
    h.mac[5] = last;
    HubSync::Io io;
    io.sendUp = [&h](const uint8_t* d, size_t n) {
        h.out.push_back(Frame{std::vector<uint8_t>(d, d + n)});
    };
    io.sendDown = [&h](uint8_t* d, size_t n) {
        if (!h.session) return false;
        game::HubSyncHead* s = (game::HubSyncHead*)d;
        s->h.origin = 0;
        s->session = h.session;
        h.out.push_back(Frame{std::vector<uint8_t>(d, d + n)});
        return true;
    };
    io.storeRole = [](uint8_t) {};
    io.storeOwnRoom = [&h](bool on) { h.ownRoom = on; };
    io.storeFollow = [&h](const uint8_t* m) { memcpy(h.follow, m, 6); };
    h.sync.begin(io, h.mac, role, name, now);
    h.sync.setColor(color);
}

void deliver(std::vector<Hub*> hubs) {
    for (Hub* from : hubs) {
        for (const Frame& f : from->out)
            for (Hub* to : hubs)
                if (to != from) to->sync.onFrame(f.d.data(), f.d.size(), now);
        from->out.clear();
    }
}

HubDev dev(uint8_t last, uint16_t n, bool inSession) {
    HubDev d;
    memset(&d, 0, sizeof(d));
    static const uint8_t base[6] = {0xA0, 0xB1, 0xC2, 0xD3, 0xE4, 0x00};
    memcpy(d.mac, base, 6);
    d.mac[5] = last;
    d.n = n;
    d.inSession = inSession;
    d.state = inSession ? HubDev::State::Playing : HubDev::State::Nearby;
    d.mark = game::kNoMark;
    return d;
}

HubView idle() {
    HubView v;
    v.session = false;
    v.devCount = 0;
    return v;
}

HubView inSession(uint16_t id) {
    HubView v = idle();
    v.session = true;
    v.sessionId = id;
    v.leads = true;
    return v;
}

void run(std::vector<Hub*> hubs, std::vector<HubView*> views, uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 50) {
        now += 50;
        for (size_t i = 0; i < hubs.size(); i++) hubs[i]->sync.tick(*views[i], false, now);
        deliver(hubs);
    }
}

HubCmd cmd(HubCmd::Kind k, uint8_t a = 0) {
    HubCmd c;
    c.kind = k;
    c.a = a;
    return c;
}

// Two main hubs clash; once one keeps its own room both lead, each in its
// colour, and neither starts the mesh analysis while the other is in reach.
void ownRoom() {
    Hub a, b;
    begin(a, 1, game::kHubRoleMain, "Hubert", kGreen);
    begin(b, 2, game::kHubRoleMain, "Hubi", kYellow);
    HubView va = idle(), vb = idle();
    run({&a, &b}, {&va, &vb}, 3000);
    assert(!a.sync.mayLead(now) && !b.sync.mayLead(now));
    a.sync.fillView(va, now);
    assert(va.otherMain && va.roomCount == 1 && va.rooms[0].color == kYellow);

    b.sync.setOwnRoom(true);
    assert(b.ownRoom);
    run({&a, &b}, {&va, &vb}, 3000);
    assert(a.sync.mayLead(now) && b.sync.mayLead(now));
    assert(!a.sync.refusal(now) && !b.sync.refusal(now));
    assert(a.sync.allowed(cmd(HubCmd::Kind::SessionStart), now));
    assert(!a.sync.allowed(cmd(HubCmd::Kind::Mesh, 1), now));
    va = idle();
    a.sync.fillView(va, now);
    assert(!va.otherMain && va.roomColor == kGreen);
    assert(va.roomCount == 1 && va.rooms[0].ownRoom && strcmp(va.rooms[0].name, "Hubi") == 0);
    vb = idle();
    b.sync.fillView(vb, now);
    assert(vb.ownRoom && !vb.otherMain && vb.rooms[0].color == kGreen);

    // A tutor hub keeps no room of its own.
    assert(b.sync.setRole(game::kHubRoleTutor, false));
    assert(!b.ownRoom && !b.sync.ownRoom());
    printf("  two main hubs lead once one keeps its own room\n");
}

// A hub's announce without a colour: a room without one. One cut before the
// colour is broken.
void hubWithoutColor() {
    Hub a;
    begin(a, 1, game::kHubRoleMain, "Hubert", kGreen);
    game::HubAnnounceMsg m{};
    m.s.h.type = game::kMsgHubSync;
    m.s.h.proto = game::kProto;
    m.s.kind = (uint8_t)game::HubSyncKind::Announce;
    m.s.hub[0] = 0x55;
    m.role = game::kHubRoleMain;
    strcpy(m.name, "Alt");
    m.color = kYellow;  // cut off below
    a.sync.onFrame((const uint8_t*)&m, sizeof(m) - 1, now);
    HubView v = idle();
    a.sync.fillView(v, now);
    assert(v.roomCount == 0 && !v.otherMain);
    m.color = game::room::kNone;
    a.sync.onFrame((const uint8_t*)&m, sizeof(m), now);
    v = idle();
    a.sync.fillView(v, now);
    assert(v.roomCount == 1 && v.rooms[0].color == game::room::kNone);
    assert(v.otherMain);
    printf("  a hub's announce without a colour is a room without one\n");
}

// A device that plays at the other main hub shows as there, and as itself
// again once that hub's member list stops naming it.
void elsewhere() {
    Hub a, b;
    begin(a, 1, game::kHubRoleMain, "Hubert", kGreen);
    begin(b, 2, game::kHubRoleMain, "Hubi", kYellow);
    b.sync.setOwnRoom(true);
    a.session = 300;
    HubView va = inSession(300);
    va.dev[0] = dev(10, 1, true);
    va.dev[1] = dev(11, 2, true);
    va.devCount = 2;
    b.session = 400;
    HubView vb = inSession(400);
    run({&a, &b}, {&va, &vb}, 4000);

    HubView show = inSession(400);
    show.dev[0] = dev(10, 0, false);  // b knows it from before, not in its session
    show.dev[1] = dev(12, 0, false);  // plays nowhere
    show.devCount = 2;
    show.nearby = 2;
    b.sync.fillView(show, now);
    assert(show.dev[0].state == HubDev::State::Elsewhere);
    assert(strcmp(show.rooms[show.dev[0].room].name, "Hubert") == 0);
    assert(show.rooms[show.dev[0].room].color == kGreen);
    assert(show.dev[1].state == HubDev::State::Nearby);
    assert(show.nearby == 1);

    // Hubert's session ends: after kElsewhereMs the device is itself again.
    a.session = 0;
    va = idle();
    run({&a, &b}, {&va, &vb}, HubSync::kElsewhereMs + 500);
    show.dev[0] = dev(10, 0, false);
    show.devCount = 1;
    b.sync.fillView(show, now);
    assert(show.dev[0].state == HubDev::State::Nearby);
    printf("  a hub shows which device plays in the other room\n");
}

// Without another main hub in reach a main hub keeps its member list to
// itself; with one it sends the list, but no state for tutors.
void membersOnlyForRooms() {
    Hub a;
    begin(a, 1, game::kHubRoleMain, "Hubert", kGreen);
    a.session = 300;
    HubView va = inSession(300);
    va.dev[0] = dev(10, 1, true);
    va.devCount = 1;
    for (uint32_t t = 0; t < 3000; t += 50) {
        now += 50;
        a.sync.tick(va, false, now);
        for (const Frame& f : a.out)
            assert(f.d[offsetof(game::HubSyncHead, kind)] == (uint8_t)game::HubSyncKind::Announce);
        a.out.clear();
    }
    Hub b;
    begin(b, 2, game::kHubRoleMain, "Hubi", kYellow);
    b.sync.setOwnRoom(true);
    HubView vb = idle();
    bool members = false, state = false;
    for (uint32_t t = 0; t < 4000; t += 50) {
        now += 50;
        a.sync.tick(va, false, now);
        b.sync.tick(vb, false, now);
        for (const Frame& f : a.out) {
            uint8_t k = f.d[offsetof(game::HubSyncHead, kind)];
            members |= k == (uint8_t)game::HubSyncKind::Members;
            state |= k == (uint8_t)game::HubSyncKind::State;
        }
        deliver({&a, &b});
    }
    assert(members && !state);
    printf("  a main hub sends its members only with another room in reach\n");
}

// A tutor hub follows the main hub it was made the tutor of, also beside
// another room whose state it hears first.
void tutorFollows() {
    Hub a, b, t;
    begin(a, 1, game::kHubRoleMain, "Hubert", kGreen);
    begin(b, 2, game::kHubRoleMain, "Hubi", kYellow);
    begin(t, 3, game::kHubRoleMain, "Hubbel", kGreen);
    a.sync.setOwnRoom(true);
    b.sync.setOwnRoom(true);
    assert(t.sync.setRole(game::kHubRoleTutor, false, b.mac));
    assert(memcmp(t.follow, b.mac, 6) == 0);
    a.session = 300;
    b.session = 400;
    HubView va = inSession(300), vb = inSession(400), vt = idle();
    run({&a, &b, &t}, {&va, &vb, &vt}, 4000);
    assert(t.sync.followedSession(now) == 400);
    vt = idle();
    t.sync.fillView(vt, now);
    assert(vt.mainHeard && strcmp(vt.mainName, "Hubi") == 0);
    assert(vt.roomColor == kYellow && vt.session && vt.sessionId == 400);
    bool followed = false;
    for (uint8_t i = 0; i < vt.roomCount; i++)
        if (vt.rooms[i].followed) followed = strcmp(vt.rooms[i].name, "Hubi") == 0;
    assert(followed);
    // Its announce carries its main hub's colour.
    assert(t.sync.announcedColor(now) == kYellow);

    // Hubi gone: the tutor hub is alone, it does not take Hubert.
    run({&a, &t}, {&va, &vt}, HubSync::kPeerMs + 500);
    vt = idle();
    t.sync.fillView(vt, now);
    assert(!vt.mainHeard && !vt.session);
    printf("  a tutor hub follows the main hub it was made the tutor of\n");
}

}  // namespace

int main() {
    printf("hub_rooms_test\n");
    ownRoom();
    hubWithoutColor();
    elsewhere();
    membersOnlyForRooms();
    tutorFollows();
    printf("ok\n");
    return 0;
}
