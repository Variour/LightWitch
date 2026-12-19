// Host test for rooms (owner, 2026-12-10; src/game/RoomColor.h): a buzz
// press joins the nearest room, the invite ring shows its colour, a teacher
// device follows the hub that made it the teacher, a member shows its room
// colour when admitted and on the centre key between rounds, and another
// room's hub fetches a member.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;
using S = Participant::State;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};

void start(Participant& p, uint32_t now) {
    Participant::Io io;
    io.send = [](const uint8_t*, size_t) {};
    io.setChannel = [](uint8_t) {};
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    io.restart = [] {};
    p.begin(io, kMac, 0, 0, 0, Participant::Naming::None, now);
    p.setCanJoin(true);
}

QuizInviteMsg invite(uint16_t session, uint8_t channel, uint8_t color, uint16_t room,
                     uint8_t hops) {
    QuizInviteMsg m{};
    m.h.type = kMsgQuizInvite;
    m.h.proto = kProto;
    m.h.hops = hops;
    m.session = session;
    m.channel = channel;
    m.color = color;
    m.room = room;
    return m;
}

void hear(Participant& p, const QuizInviteMsg& m, int8_t rssi, uint32_t now,
          size_t len = sizeof(QuizInviteMsg)) {
    p.onFrame((const uint8_t*)&m, len, rssi, now);
}

void press(Participant& p, uint32_t now) {
    p.onKey(Key::Buzz, true, now, now);
    p.onKey(Key::Buzz, false, now + 50, now + 50);
}

const uint8_t kGreen = (uint8_t)Color::Green, kYellow = (uint8_t)Color::Yellow;

// Straight from its bridge beats a relayed invite, even a stronger one.
void directBeatsRelayed() {
    Participant p;
    start(p, 0);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -75, 1000);
    hear(p, invite(200, 6, kYellow, 0x2222, 2), -40, 1200);
    assert(p.inviteVisible(1300));
    assert(p.inviteColor(1300) == kGreen);
    press(p, 1300);
    assert(p.state() == S::Joining && p.session() == 100);
    printf("  straight from the bridge beats a relayed invite\n");
}

// Two invites straight from their bridges: the stronger, whichever came last.
void strongerWins() {
    Participant p;
    start(p, 0);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -45, 1000);
    hear(p, invite(200, 6, kYellow, 0x2222, 0), -80, 1100);
    assert(p.inviteColor(1200) == kGreen);
    press(p, 1200);
    assert(p.session() == 100);
    printf("  the stronger room wins over the last heard\n");
}

// An invite heard long ago yields to one heard just now.
void freshBeatsStale() {
    Participant p;
    start(p, 0);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -40, 1000);
    hear(p, invite(200, 6, kYellow, 0x2222, 0), -80, 1000 + kInviteCollectMs + 500);
    uint32_t t = 1000 + kInviteCollectMs + 600;
    assert(p.inviteColor(t) == kYellow);
    press(p, t);
    assert(p.session() == 200);
    printf("  an invite heard just now beats an old one\n");
}

// An invite without a colour pulses blue; one cut before the room is broken.
void inviteWithoutColor() {
    Participant p;
    start(p, 0);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -50, 1000, sizeof(QuizInviteMsg) - 3);
    assert(!p.inviteVisible(1100));
    hear(p, invite(100, 6, room::kNone, 0x1111, 0), -50, 1000);
    assert(p.inviteVisible(1100));
    assert(p.inviteColor(1100) == room::kNone);
    Rgb ring[kRingCount];
    assert(renderInviteOverlay(p, 1100, ring));
    assert(ring[0].r == 0 && ring[0].g == 0 && ring[0].b > 0);
    printf("  an invite without a colour pulses blue\n");
}

// A teacher device of hub 0x2222 joins only that hub's session by itself.
void teacherFollowsItsHub() {
    Participant p;
    start(p, 0);
    p.setTeacher(true, 0x2222);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -40, 1000);
    p.tick(1000 + kInviteCollectMs + 100);
    assert(p.state() == S::Normal);
    hear(p, invite(200, 6, kYellow, 0x2222, 0), -80, 5000);
    assert(p.state() == S::Joining && p.session() == 200);
    printf("  a teacher device joins its own hub's session only\n");
}

// A teacher device without a hub waits for the invites, then the nearest.
void teacherWithoutHub() {
    Participant p;
    start(p, 0);
    p.setTeacher(true, 0);
    hear(p, invite(200, 6, kYellow, 0x2222, 0), -80, 1000);
    p.tick(1100);
    assert(p.state() == S::Normal);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -40, 1500);
    p.tick(1000 + kInviteCollectMs - 1);
    assert(p.state() == S::Normal);
    p.tick(1000 + kInviteCollectMs);
    assert(p.state() == S::Joining && p.session() == 100);
    printf("  a teacher device without a hub joins the nearest room\n");
}

// Admitted: the ring shows the admit's room colour; the centre key between
// rounds shows it again for kRoomFlashMs.
void memberShowsRoom() {
    Participant p;
    start(p, 0);
    hear(p, invite(100, 6, room::kNone, 0, 0), -40, 1000);
    press(p, 1100);
    QuizAdmitMsg a{};
    a.h.type = kMsgQuizAdmit;
    a.h.proto = kProto;
    a.session = 100;
    memcpy(a.mac, kMac, 6);
    a.number = 4;
    a.color = kYellow;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, 1200);
    assert(p.state() == S::Member && p.roomColor() == kYellow);
    Rgb px[kLedCount];
    renderParticipant(p, 1300, px);
    Rgb y = colorRgb(Color::Yellow);
    assert(px[kZones.ring[0]].r == y.r && px[kZones.ring[0]].g == y.g);
    uint32_t t = 1200 + kAdmittedShowMs + 100;
    assert(!p.roomFlashOn(t));
    p.onKey(Key::Enter, true, t, t);
    p.onKey(Key::Enter, false, t + 80, t + 80);
    assert(p.roomFlashOn(t + 100));
    assert(!p.roomFlashOn(t + 80 + kRoomFlashMs));
    printf("  a member shows its room when admitted and on the centre key\n");
}

// The hub of another room fetches a member (fleet op Move): it says goodbye
// in its session and restarts into the new one; outside a session it joins
// at once.
void moveToAnotherRoom() {
    static int byes = 0, restarts = 0;
    static uint16_t storedSession = 0;
    static uint8_t storedChannel = 0;
    byes = restarts = 0;
    Participant p;
    Participant::Io io;
    io.send = [](const uint8_t* d, size_t len) {
        QuizStatusMsg m;
        if (decodeFrame(d, len, kMsgQuizStatus, m) && (m.h.flags & kByeLeave)) byes++;
    };
    io.setChannel = [](uint8_t) {};
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    io.restart = [] { restarts++; };
    io.storeSession = [](uint16_t s, uint8_t ch) {
        storedSession = s;
        storedChannel = ch;
    };
    p.begin(io, kMac, 0, 0, 0, Participant::Naming::None, 0);
    p.setCanJoin(true);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -40, 1000);
    press(p, 1100);
    QuizAdmitMsg a{};
    a.h.type = kMsgQuizAdmit;
    a.h.proto = kProto;
    a.session = 100;
    memcpy(a.mac, kMac, 6);
    a.number = 4;
    a.color = kGreen;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, 1200);
    assert(p.state() == S::Member);
    p.moveFromHub(100, 6, 1300);  // its own session: nothing
    assert(p.state() == S::Member && byes == 0);
    p.moveFromHub(200, 11, 1400);
    assert(byes == kByeRepeats);
    assert(p.state() == S::Leaving);
    assert(storedSession == 200 && storedChannel == 11);
    p.tick(1400 + kLeaveRestartDelayMs);
    assert(restarts == 1);

    // After the restart: back with the stored session, it waits for it.
    Participant q;
    q.begin(io, kMac, 4, storedSession, storedChannel, Participant::Naming::None, 0);
    assert(q.state() == S::RejoinListen && q.session() == 200);

    // Outside a session the move is a join.
    Participant r;
    start(r, 0);
    r.moveFromHub(300, 6, 500);
    assert(r.state() == S::Joining && r.session() == 300);
    printf("  another room's hub fetches a member\n");
}

}  // namespace

int main() {
    printf("room_invite_test\n");
    directBeatsRelayed();
    strongerWins();
    freshBeatsStale();
    inviteWithoutColor();
    teacherFollowsItsHub();
    teacherWithoutHub();
    memberShowsRoom();
    moveToAnotherRoom();
    printf("ok\n");
    return 0;
}
