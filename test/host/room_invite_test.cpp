// Host test for rooms (owner, 2026-12-10; src/game/RoomColor.h): a buzz
// press joins the nearest room, the invite ring shows its colour, a teacher
// device follows the hub that made it the teacher, and a member shows its
// room colour when admitted and on the centre key between rounds.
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

// An invite of an older bridge: no colour, the ring stays blue.
void oldInvite() {
    Participant p;
    start(p, 0);
    hear(p, invite(100, 6, kGreen, 0x1111, 0), -50, 1000, kInviteLenNoRoom);
    assert(p.inviteVisible(1100));
    assert(p.inviteColor(1100) == room::kNone);
    Rgb ring[4];
    assert(renderInviteOverlay(p, 1100, ring));
    assert(ring[0].r == 0 && ring[0].g == 0 && ring[0].b > 0);
    printf("  an older bridge's invite pulses blue\n");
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
    hear(p, invite(100, 6, room::kNone, 0, 0), -40, 1000, kInviteLenNoRoom);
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

}  // namespace

int main() {
    printf("room_invite_test\n");
    directBeatsRelayed();
    strongerWins();
    freshBeatsStale();
    oldInvite();
    teacherFollowsItsHub();
    teacherWithoutHub();
    memberShowsRoom();
    printf("ok\n");
    return 0;
}
