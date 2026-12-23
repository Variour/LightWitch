#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <functional>

#include "../game/GameFrames.h"
#include "../game/RoomColor.h"
#include "HubCardsSync.h"
#include "HubFlowSync.h"
#include "HubRounds.h"
#include "HubView.h"

namespace display {

// Several hubs on one mesh (owner, 2026-12-08; docs/hub.md "Several hubs").
// Plain C++: the radio and the stored role come in through Io, so this runs
// on the host.
//
// - Each hub has a role, stored on it: main hub (the standard) or tutor hub.
// - Every hub announces its role, name and session.
// - Only a main hub starts a session or the mesh analysis, takes a console's
//   session and is the root of the mesh, and only while no other main hub is
//   in reach.
// - While a tutor hub is in reach, the main hub sends what its screen shows
//   of its session: session and round, the members, the round's question,
//   the Ablauf (#593): its own session's (HubFlowSync.h) or the console's
//   (HubCardsSync.h).
// - A tutor hub shows that in place of a session of its own and sends the
//   session's actions of its touch screen to the main hub, which carries
//   them out as if tapped there. An action made for a round that has moved
//   on by then is dropped.
// - A tutor hub's call ("Zuruf", owner 2026-12-10) shows on the main hub's
//   screen until tapped there.
// - Rooms (owner, 2026-12-10, docs/hub.md "Rooms"): every hub announces its
//   room colour. A main hub may keep its own room beside other main hubs
//   (stored); then each leads its own session. While another main hub is in
//   reach, a main hub in its session sends its members too, so the other
//   shows which devices play there. A tutor hub follows the main hub it was
//   made the tutor of (stored), else the one in reach.
class HubSync {
   public:
    struct Io {
        // Toward the root (origin kNoNumber): announce and request.
        std::function<void(const uint8_t*, size_t)> sendUp;
        // As the bridge's own frame (game::Bridge::sendHubSync): state,
        // members and text of the main hub's session. False outside one.
        std::function<bool(uint8_t*, size_t)> sendDown;
        std::function<void(uint8_t role)> storeRole;
        std::function<void(bool ownRoom)> storeOwnRoom;
        std::function<void(const uint8_t* mac)> storeFollow;  // zero = the one in reach
    };

    static constexpr uint32_t kAnnounceMs = 2000;
    static constexpr uint32_t kPeerMs = 7000;    // a hub not heard for this long is gone
    static constexpr uint32_t kMirrorMs = 5000;  // the main hub's state not heard for this long
    static constexpr uint32_t kStateGapMs = 300;
    static constexpr uint32_t kStateEveryMs = 1500;
    static constexpr uint32_t kMembersGapMs = 300;
    static constexpr uint32_t kMembersEveryMs = 600;
    static constexpr uint32_t kTextGapMs = 150;
    static constexpr uint32_t kTextEveryMs = 6000;
    static constexpr uint8_t kRequestSends = 3;
    static constexpr uint32_t kRequestGapMs = 150;
    static constexpr uint8_t kPeers = 4;
    static constexpr uint8_t kQueue = 8;
    static constexpr uint8_t kCalls = 4;  // HubCmd::Kind::Call values 1-4
    // Devices in other main hubs' sessions: kept this long after their
    // member list last named them.
    static constexpr uint32_t kElsewhereMs = 10000;
    static constexpr uint8_t kElsewhere = 24;
    static constexpr uint8_t kPages =
        (HubView::kMaxDevs + game::kHubMembersPerFrame - 1) / game::kHubMembersPerFrame;

    struct Peer {
        bool used;
        uint8_t mac[6];
        uint8_t role;
        uint8_t flags;  // game::kHubAnn*
        uint16_t session;
        char name[16];
        uint8_t color;  // game::room, 0 = none
        uint32_t at;
    };

    // ownRoom, follow: as stored (follow null = the main hub in reach).
    void begin(const Io& io, const uint8_t* mac, uint8_t role, const char* name, uint32_t now,
               bool ownRoom = false, const uint8_t* follow = nullptr) {
        _io = io;
        memcpy(_mac, mac, 6);
        _flowIn.begin(flowHub(mac));
        _cardsIn.begin(flowHub(mac));
        _role = role == game::kHubRoleTutor ? game::kHubRoleTutor : game::kHubRoleMain;
        _copyName(_name, name);
        _ownRoom = ownRoom;
        if (follow) memcpy(_follow, follow, 6);
        _seq = (uint16_t)(now * 2654435761u >> 16);
        _reqSeq = _seq;
        _nextAnnounceAt = now + 300 + (mac[5] & 0x7F) * 4;
    }

    // The Ablauf of the client on this hub's cable (HubLink::cards).
    void setCards(CardsDesk* desk) { _desk = desk; }

    uint8_t role() const { return _role; }
    bool tutor() const { return _role == game::kHubRoleTutor; }
    // A new name for this hub: the next announce carries it.
    void setName(const char* name) { _copyName(_name, name); }
    // This hub's room colour (game::room): the next announce carries it.
    void setColor(uint8_t c) { _color = c; }
    bool ownRoom() const { return _ownRoom; }

    // A running session of this hub keeps it main (end it first). follow:
    // for the tutor role the main hub to follow, null = the one in reach.
    bool setRole(uint8_t r, bool ownSession, const uint8_t* follow = nullptr) {
        if (r != game::kHubRoleMain && r != game::kHubRoleTutor) return false;
        uint8_t f[6] = {};
        if (r == game::kHubRoleTutor && follow) memcpy(f, follow, 6);
        if (r == _role && memcmp(f, _follow, 6) == 0) return true;
        if (r != _role && ownSession) return false;
        if (memcmp(f, _follow, 6) != 0) {
            memcpy(_follow, f, 6);
            _clearMirror();
            if (_io.storeFollow) _io.storeFollow(_follow);
        }
        if (r == _role) return true;
        _role = r;
        _call = 0;
        _clearMirror();
        if (_io.storeRole) _io.storeRole(r);
        // A tutor hub keeps no room of its own.
        if (tutor()) setOwnRoom(false);
        return true;
    }

    // This main hub keeps its own room beside other main hubs (stored).
    void setOwnRoom(bool on) {
        if (on && tutor()) return;
        if (on == _ownRoom) return;
        _ownRoom = on;
        if (_io.storeOwnRoom) _io.storeOwnRoom(on);
        _nextAnnounceAt = 0;  // the others learn it at once
    }

    // ── Rules ────────────────────────────────────────────────────────────────
    // Another main hub in reach, one with a session first; for a tutor hub
    // that follows one, only that one.
    const Peer* otherMain(uint32_t now) const {
        const bool only = tutor() && _following();
        const Peer* best = nullptr;
        for (const Peer& p : _peers) {
            if (!_fresh(p, now) || p.role != game::kHubRoleMain) continue;
            if (only && memcmp(p.mac, _follow, 6) != 0) continue;
            if (!best || p.session) best = &p;
        }
        return best;
    }

    // Another main hub in reach that is no room of its own while this one is
    // none either: one of them leads.
    const Peer* clashMain(uint32_t now) const {
        if (_ownRoom) return nullptr;
        for (const Peer& p : _peers)
            if (_fresh(p, now) && p.role == game::kHubRoleMain && !(p.flags & game::kHubAnnOwnRoom))
                return &p;
        return nullptr;
    }

    // This hub may start a session or take a console's session: it is a main
    // hub and no other main hub clashes with it.
    bool mayLead(uint32_t now) const { return !tutor() && !clashMain(now); }

    // Why this hub refuses a console's session, nullptr = it takes it.
    const char* refusal(uint32_t now) const {
        if (tutor()) return "this hub is a tutor hub; connect the console to the main hub";
        if (clashMain(now))
            return "another main hub is in reach; make one of them a tutor hub or give each its "
                   "own room";
        return nullptr;
    }

    // Why this hub refuses `mesh test` from its console, nullptr = it runs
    // it. start: a test starts (else it ends).
    const char* meshRefusal(bool start, uint32_t now) const {
        if (tutor()) return "this hub is a tutor hub; run the mesh analysis on the main hub";
        if (start && otherMain(now))
            return "another main hub is in reach; make one of them a tutor hub";
        return nullptr;
    }

    // A command of this hub's touch screen or of a tutor hub, to carry out
    // here. A tutor hub takes none of the session's own (see forwards).
    bool allowed(const HubCmd& c, uint32_t now) const {
        if (tutor()) return !forwards(c.kind) && !mainOnly(c.kind);
        if (c.kind == HubCmd::Kind::SessionStart || c.kind == HubCmd::Kind::QuizStart)
            return mayLead(now);
        if (c.kind == HubCmd::Kind::Mesh && c.a != 0) return !tutor() && !otherMain(now);
        return true;
    }

    // Tutor hub: the commands it sends to the main hub.
    static bool forwards(HubCmd::Kind k) {
        switch (k) {
            case HubCmd::Kind::Login:
            case HubCmd::Kind::RoundStart:
            case HubCmd::Kind::RoundClose:
            case HubCmd::Kind::Correct:
            case HubCmd::Kind::Verdict:
            case HubCmd::Kind::Next:
            case HubCmd::Kind::Back:
            case HubCmd::Kind::Device:
            case HubCmd::Kind::Remove:
            case HubCmd::Kind::Add:
            case HubCmd::Kind::Mesh:
            case HubCmd::Kind::Ask:
            case HubCmd::Kind::AllOff:
            case HubCmd::Kind::QuizNext:
            case HubCmd::Kind::QuizStop:
            case HubCmd::Kind::PickStart:
            case HubCmd::Kind::Call:
            case HubCmd::Kind::CallOn:
            case HubCmd::Kind::RoundSet:
            case HubCmd::Kind::Ready:
            case HubCmd::Kind::Pause:
            case HubCmd::Kind::Share:
            // Corrections (#589); an earlier round's names it itself.
            case HubCmd::Kind::VerdictBack:
            case HubCmd::Kind::PastCorrect:
            case HubCmd::Kind::PastVerdict:
            case HubCmd::Kind::PastStrike:
            case HubCmd::Kind::RoundClock:
            case HubCmd::Kind::CardDo:
                return true;
            default:
                // The Ablauf, once the main hub sent its list (#593).
                return FlowIn::acts(k);
        }
    }

    // Tutor hub: the commands only the main hub's own screen gives: the
    // session's start and end, its settings, groups and quiz mode, updates.
    static bool mainOnly(HubCmd::Kind k) {
        switch (k) {
            case HubCmd::Kind::SessionStart:
            case HubCmd::Kind::SessionEnd:
            case HubCmd::Kind::Mode:
            case HubCmd::Kind::QuizStart:
            case HubCmd::Kind::QuizLevel:
            case HubCmd::Kind::QuizTime:
            case HubCmd::Kind::QuizReset:
            case HubCmd::Kind::QuizCat:
            case HubCmd::Kind::QuizBonus:
            case HubCmd::Kind::PlayerRole:  // Tutor-Hubs show the roles (#573)
            case HubCmd::Kind::Kid:
            case HubCmd::Kind::Operate:
            case HubCmd::Kind::GroupPick:
            case HubCmd::Kind::GroupNew:
            case HubCmd::Kind::GroupRename:
            case HubCmd::Kind::GroupDelete:
            case HubCmd::Kind::Sessions:
            case HubCmd::Kind::SessionDelete:
            case HubCmd::Kind::LogOpen:
            case HubCmd::Kind::LogCorrect:
            case HubCmd::Kind::LogStrike:
            case HubCmd::Kind::LogRound:
            case HubCmd::Kind::Avatars:
            case HubCmd::Kind::UpdateAll:
            case HubCmd::Kind::UpdLook:
            case HubCmd::Kind::UpdAgain:
            case HubCmd::Kind::UpdStop:
            case HubCmd::Kind::RoomColor:
            case HubCmd::Kind::OwnRoom:
            case HubCmd::Kind::Reset:
            case HubCmd::Kind::SessionRelease:
            case HubCmd::Kind::NetGiveAll:
            case HubCmd::Kind::Practice:
            case HubCmd::Kind::MeetPick:
            case HubCmd::Kind::MeetOther:
            case HubCmd::Kind::MeetAsk:
                return true;
            default:
                return false;
        }
    }

    // ── Radio ────────────────────────────────────────────────────────────────
    void onFrame(const uint8_t* d, size_t len, uint32_t now) {
        if (!game::quizFrameLenOk(d, len) || d[0] != game::kMsgHubSync) return;
        game::HubSyncHead s;
        memcpy(&s, d, sizeof(s));
        if (s.h.proto != game::kProto || memcmp(s.hub, _mac, 6) == 0) return;
        switch ((game::HubSyncKind)s.kind) {
            case game::HubSyncKind::Announce: {
                game::HubAnnounceMsg m;
                _copy(m, d, len);
                Peer* p = _peer(m.s.hub, now);
                if (!p) return;
                p->role = m.role;
                p->flags = m.flags;
                p->session = m.s.session;
                p->color = game::room::valid(m.color) ? m.color : game::room::kNone;
                memcpy(p->name, m.name, sizeof(p->name));
                p->name[sizeof(p->name) - 1] = 0;
                return;
            }
            case game::HubSyncKind::State: {
                game::HubStateMsg m;
                _copy(m, d, len);
                // A main hub in its session, also beyond direct reach.
                Peer* p = _peer(m.s.hub, now);
                if (p) {
                    p->role = game::kHubRoleMain;
                    p->session = m.s.session;
                    if (m.flags & game::kHubStConsole)
                        p->flags |= game::kHubAnnConsole;
                    else
                        p->flags &= (uint8_t)~game::kHubAnnConsole;
                }
                if (!tutor()) return;
                if (_following() && memcmp(m.s.hub, _follow, 6) != 0) return;
                if (_stAt && memcmp(m.s.hub, _st.s.hub, 6) != 0 && now - _stAt < kMirrorMs)
                    return;  // another main hub: keep the one followed
                if (memcmp(m.s.hub, _st.s.hub, 6) != 0 || m.s.session != _st.s.session) {
                    _mbTotal = 0;
                    _questionRound = 0;
                    _txtHash = 0;
                    _flowIn.clear();
                    _cardsIn.reset();
                }
                _st = m;
                _stAt = now;
                return;
            }
            case game::HubSyncKind::Members: {
                if (!tutor() || !_mirrorOf(d, now)) {
                    _onElsewhere(d, len, now);
                    return;
                }
                game::HubMembersMsg m;
                const uint8_t count = _readMembers(m, d, len);
                _mbTotal = m.total > HubView::kMaxDevs ? HubView::kMaxDevs : m.total;
                for (uint8_t i = 0; i < count; i++) {
                    uint16_t at = (uint16_t)m.first + i;
                    if (at < _mbTotal) _mb[at] = m.member[i];
                }
                _mbAt = now;
                return;
            }
            case game::HubSyncKind::Text:
                if (tutor() && _mirrorOf(d, now)) _onText(d, len);
                return;
            case game::HubSyncKind::Request: {
                if (tutor()) return;
                game::HubRequestMsg m;
                _copy(m, d, len);
                _onRequest(m, now);
                return;
            }
            case game::HubSyncKind::Flow:
                if (!tutor() || !_mirrorOf(d, now)) return;
                _flowIn.onFrame(d, len, now);
                _cardsIn.onFrame(d, len, now);
                return;
        }
    }

    // ── Every loop ───────────────────────────────────────────────────────────
    // v: this hub's own view, before fillView. console: a console is
    // connected here.
    void tick(const HubView& v, bool console, uint32_t now) {
        _ownSession = v.session && !tutor() ? v.sessionId : 0;
        if (!_ownSession) _call = 0;  // a call belongs to the session
        if ((int32_t)(now - _nextAnnounceAt) >= 0) {
            _announce(console, now);
            _nextAnnounceAt = now + kAnnounceMs - 150 + (now % 300);
        }
        _serviceRequests(now);
        if (tutor()) {
            _cardsIn.tick(now);
            if (const uint16_t offer = _flowIn.tick(!_reqLeft, now)) {
                HubCmd ask;
                ask.kind = HubCmd::Kind::FlowAsk;
                ask.b = offer;
                forward(ask, 0, now);
            }
        }
        bool tutors = !tutor() && _ownSession && _tutorHeard(now);
        // Another main hub learns from the members which devices play here.
        bool rooms = !tutor() && _ownSession && otherMain(now);
        if (!tutors) {
            // A tutor hub that comes (back) gets everything at once.
            _stSent = false;
            _txtSentHash = 0;
            _flowOut.stop();
            _cardsOut.stop();
        }
        if (!tutors && !rooms) {
            memset(_pageSent, 0, sizeof(_pageSent));
            return;
        }
        if (tutors) _sendState(v, now);
        _sendMembers(v, now);
        if (tutors) _sendText(v, now);
        if (tutors) _sendFlow(v, now);
        if (tutors) _sendCards(v, now);
    }

    // ── Main hub: requests ───────────────────────────────────────────────────
    // The next action of a tutor hub to carry out here; one made for another
    // round than v shows is dropped.
    bool popRequest(HubCmd& c, const HubView& v) {
        while (_qCount) {
            Queued q = _q[0];
            _qCount--;
            for (uint8_t i = 0; i < _qCount; i++) _q[i] = _q[i + 1];
            if (_roundBound(q.cmd.kind) && q.round != v.round) continue;
            if (FlowIn::acts(q.cmd.kind)) {
                // The next list tells the Tutor-Hub, whatever comes of it.
                _flowOut.took(q.from, q.seq);
            }
            c = q.cmd;
            c.tutor = true;
            return true;
        }
        return false;
    }

    // ── Tutor hub: actions ───────────────────────────────────────────────────
    // Sends c to the main hub followed (round: the round shown), repeated a
    // few times with one seq; false without a main hub in reach.
    bool forward(const HubCmd& cmd, uint16_t round, uint32_t now) {
        if (!tutor() || !_mainHeard(now)) return false;
        HubCmd c = cmd;
        const bool flow = FlowIn::acts(c.kind);
        if (flow && (!_mirror(now) || !_flowIn.act(c, now))) return false;
        const bool card = c.kind == HubCmd::Kind::CardDo;
        if (card && (!_mirror(now) || !_cardsIn.act(CardAct::parse(c.a, c.b, c.mac), now)))
            return false;
        game::HubRequestMsg& m = _req;
        memset(&m, 0, sizeof(m));
        _head(m.s, game::HubSyncKind::Request);
        m.s.session = _mirror(now) ? _st.s.session : 0;
        m.seq = ++_reqSeq;
        m.round = round;
        m.cmd = (uint8_t)c.kind;
        m.a = c.a;
        m.b = c.b;
        memcpy(m.mac, c.mac, 6);
        if (flow) _flowIn.sentAs(m.seq);
        if (card) _cardsIn.sentAs(m.seq);
        _reqLeft = kRequestSends;
        _reqAt = now;
        _serviceRequests(now);
        return true;
    }

    // ── View ─────────────────────────────────────────────────────────────────
    // The fields of several hubs; on a tutor hub that follows a main hub's
    // session also the session, the round and the devices (the main hub's
    // members first, then the devices this hub hears itself).
    void fillView(HubView& v, uint32_t now) {
        memcpy(v.selfName, _name, sizeof(v.selfName));
        v.role = _role;
        v.mainHeard = false;
        v.mainName[0] = 0;
        v.mainConsole = false;
        v.mainEnded = false;
        v.otherMain = false;
        v.otherName[0] = 0;
        v.tutors = 0;
        v.ownRoom = _ownRoom;
        v.roomColor = _color;
        _fillRooms(v, now);
        _markHubs(v, now);
        v.call = tutor() ? 0 : _call;
        v.callNo = _callNo;
        memcpy(v.callFrom, _callFrom, sizeof(v.callFrom));
        for (const Peer& p : _peers)
            if (_fresh(p, now) && p.role == game::kHubRoleTutor) v.tutors++;
        const Peer* m = otherMain(now);
        if (!tutor()) {
            if (const Peer* c = clashMain(now)) {
                v.otherMain = true;
                memcpy(v.otherName, c->name, sizeof(v.otherName));
            }
            _markElsewhere(v, now);
            return;
        }
        // The main hub followed, else any in reach.
        if (_mirror(now)) {
            const Peer* f = _peerOf(_st.s.hub, now);
            if (f) m = f;
        }
        if (!m) {
            _markElsewhere(v, now);
            return;
        }
        v.mainHeard = true;
        memcpy(v.mainName, m->name, sizeof(v.mainName));
        v.mainConsole = (m->flags & game::kHubAnnConsole) != 0;
        v.roomColor = m->color;
        for (uint8_t i = 0; i < v.roomCount; i++)
            v.rooms[i].followed = memcmp(v.rooms[i].mac, m->mac, 6) == 0;
        if (!_mirror(now)) {
            // Its own session never runs on a tutor hub: show none. The main
            // hub still heard without a session: the one shown here ended.
            v.session = false;
            v.mainEnded =
                _stAt && _st.s.session && !m->session && memcmp(_st.s.hub, m->mac, 6) == 0;
            _markElsewhere(v, now);
            return;
        }
        _fillSession(v, now);
        _flowIn.fill(v);
        v.cards = v.console ? _cardsIn.shown() : nullptr;
        v.cardsGen = _cardsIn.gen();
        _fillDevices(v);
        _markElsewhere(v, now);
        v.roundQ = _questionRound && _questionRound == v.round ? &_question : nullptr;
        // A running Zufallsfrage with its text, as on the main hub.
        if (v.quizAsking) v.quizQ = v.roundQ;
    }

    const Peer* peers() const { return _peers; }
    // The color this hub announces (a tutor hub: its main hub's).
    uint8_t announcedColor(uint32_t now) const {
        if (!tutor()) return _color;
        const Peer* m = otherMain(now);
        return m ? m->color : game::room::kNone;
    }

    // Tutor hub: the session of the main hub it shows, 0 = none.
    uint16_t followedSession(uint32_t now) const { return _mirror(now) ? _st.s.session : 0; }

   private:
    struct Queued {
        HubCmd cmd;
        uint16_t round;
        uint16_t from, seq;  // the Tutor-Hub (flowHub) and its seq
    };
    struct Seen {
        bool used;
        uint8_t mac[6];
        uint16_t seq;
    };
    // A device another main hub's member list named.
    struct Elsewhere {
        uint8_t mac[6];
        uint8_t hub[6];
        uint32_t at;  // 0 = free
    };

    Io _io;
    uint8_t _mac[6] = {};
    uint8_t _role = game::kHubRoleMain;
    char _name[16] = {};
    uint16_t _seq = 0;     // msgId of what this hub sends
    uint16_t _reqSeq = 0;  // per action of this tutor hub
    uint16_t _ownSession = 0;
    uint32_t _nextAnnounceAt = 0;
    Peer _peers[kPeers] = {};
    uint8_t _color = 0;       // game::room
    bool _ownRoom = false;    // see setOwnRoom
    uint8_t _follow[6] = {};  // tutor: the main hub it follows, zero = the one in reach
    Elsewhere _else[kElsewhere] = {};

    // Main hub: what went out to the tutors.
    uint32_t _stHash = 0;
    uint32_t _stLastAt = 0;
    bool _stSent = false;
    game::HubMember _mbOut[HubView::kMaxDevs] = {};
    uint32_t _pageHash[kPages] = {};
    uint32_t _pageSent[kPages] = {};
    uint8_t _pageNext = 0;
    uint32_t _mbLastAt = 0;
    uint16_t _txtSentHash = 0;
    uint16_t _txtSentRound = 0;
    uint8_t _txtPart = 0, _txtParts = 0;
    uint32_t _txtLastAt = 0;
    uint32_t _txtAllAt = 0;
    FlowOut _flowOut;
    CardsDesk* _desk = nullptr;
    CardsOut _cardsOut;
    Queued _q[kQueue] = {};
    uint8_t _qCount = 0;
    Seen _seen[kPeers] = {};
    uint8_t _call = 0, _callNo = 0;  // the last call of a tutor hub (HubView::call)
    char _callFrom[16] = {};

    // Tutor hub: the main hub's session.
    game::HubStateMsg _st{};
    uint32_t _stAt = 0;  // 0 = none
    game::HubMember _mb[HubView::kMaxDevs] = {};
    uint8_t _mbTotal = 0;
    uint32_t _mbAt = 0;
    char _txt[(size_t)game::kHubTextPart * game::kHubTextParts] = {};
    uint8_t _txtHave = 0;  // bit per part received
    uint16_t _txtHash = 0, _txtRound = 0;
    uint8_t _txtCount = 0, _txtCorrect = 0, _txtPartsIn = 0;
    QuizQuestion _question{};
    uint16_t _questionRound = 0;
    HubDev _own[HubView::kMaxDevs] = {};
    game::HubRequestMsg _req{};
    uint8_t _reqLeft = 0;
    uint32_t _reqAt = 0;
    FlowIn _flowIn;
    CardsIn _cardsIn;

    template <typename T>
    static void _copy(T& out, const uint8_t* d, size_t len) {
        memset(&out, 0, sizeof(T));
        memcpy(&out, d, len < sizeof(T) ? len : sizeof(T));
    }

    // A member list frame, its entries in m.member. Returns how many entries
    // came.
    static uint8_t _readMembers(game::HubMembersMsg& m, const uint8_t* d, size_t len) {
        const size_t head = game::kHubMembersHeadLen;
        const size_t each = sizeof(game::HubMember);
        memset(&m, 0, sizeof(m));
        memcpy(&m, d, len < head ? len : head);
        uint8_t count = m.count < game::kHubMembersPerFrame ? m.count : game::kHubMembersPerFrame;
        if (len <= head || !count) return 0;
        const size_t body = len - head;
        if (body / each < count) count = (uint8_t)(body / each);
        for (uint8_t i = 0; i < count; i++) memcpy(&m.member[i], d + head + i * each, each);
        return count;
    }

    static void _copyName(char* out, const char* in) {
        memset(out, 0, 16);
        if (in) strncpy(out, in, 15);
    }

    static bool _fresh(const Peer& p, uint32_t now) { return p.used && now - p.at < kPeerMs; }

    Peer* _peer(const uint8_t* mac, uint32_t now) {
        Peer* free = nullptr;
        Peer* oldest = nullptr;
        for (Peer& p : _peers) {
            if (p.used && memcmp(p.mac, mac, 6) == 0) {
                p.at = now;
                return &p;
            }
            if (!p.used || !_fresh(p, now)) {
                if (!free) free = &p;
            } else if (!oldest || (int32_t)(p.at - oldest->at) < 0) {
                oldest = &p;
            }
        }
        Peer* p = free ? free : oldest;
        if (!p) return nullptr;
        memset(p, 0, sizeof(*p));
        p->used = true;
        memcpy(p->mac, mac, 6);
        p->at = now;
        return p;
    }

    const Peer* _peerOf(const uint8_t* mac, uint32_t now) const {
        for (const Peer& p : _peers)
            if (_fresh(p, now) && memcmp(p.mac, mac, 6) == 0) return &p;
        return nullptr;
    }

    bool _tutorHeard(uint32_t now) const {
        for (const Peer& p : _peers)
            if (_fresh(p, now) && p.role == game::kHubRoleTutor) return true;
        return false;
    }

    bool _mainHeard(uint32_t now) const { return otherMain(now) != nullptr; }
    bool _following() const {
        static const uint8_t zero[6] = {};
        return memcmp(_follow, zero, 6) != 0;
    }
    bool _mirror(uint32_t now) const { return _stAt && now - _stAt < kMirrorMs; }

    bool _mirrorOf(const uint8_t* d, uint32_t now) const {
        const game::HubSyncHead* s = (const game::HubSyncHead*)d;
        return _mirror(now) && memcmp(s->hub, _st.s.hub, 6) == 0 && s->session == _st.s.session;
    }

    void _clearMirror() {
        _stAt = 0;
        _mbTotal = 0;
        _questionRound = 0;
        _txtHash = 0;
        _reqLeft = 0;
        _qCount = 0;
        _flowIn.clear();
        _cardsIn.reset();
    }

    void _head(game::HubSyncHead& s, game::HubSyncKind kind) {
        s.h.type = game::kMsgHubSync;
        s.h.proto = game::kProto;
        s.h.fleet = 0;
        s.h.origin = game::kNoNumber;
        s.h.msgId = ++_seq;
        s.kind = (uint8_t)kind;
        memcpy(s.hub, _mac, 6);
    }

    void _announce(bool console, uint32_t now) {
        game::HubAnnounceMsg m{};
        _head(m.s, game::HubSyncKind::Announce);
        m.s.session = _ownSession;
        m.role = _role;
        m.flags =
            (uint8_t)((console ? game::kHubAnnConsole : 0) | (_ownRoom ? game::kHubAnnOwnRoom : 0));
        memcpy(m.name, _name, sizeof(m.name));
        m.color = announcedColor(now);
        if (_io.sendUp) _io.sendUp((const uint8_t*)&m, sizeof(m));
    }

    void _serviceRequests(uint32_t now) {
        if (!_reqLeft || (int32_t)(now - _reqAt) < 0) return;
        _req.s.h.msgId = ++_seq;  // a new msgId per copy, the same seq
        if (_io.sendUp) _io.sendUp((const uint8_t*)&_req, sizeof(_req));
        _reqLeft--;
        _reqAt = now + kRequestGapMs;
    }

    // Actions that belong to the round shown: dropped once it moved on.
    static bool _roundBound(HubCmd::Kind k) {
        switch (k) {
            case HubCmd::Kind::RoundStart:
            case HubCmd::Kind::RoundClose:
            case HubCmd::Kind::Correct:
            case HubCmd::Kind::Verdict:
            case HubCmd::Kind::VerdictBack:
            case HubCmd::Kind::Next:
            case HubCmd::Kind::Back:
            case HubCmd::Kind::QuizNext:
            case HubCmd::Kind::PickStart:
            case HubCmd::Kind::CallOn:
            case HubCmd::Kind::RoundClock:
                return true;
            default:
                return false;
        }
    }

    void _onRequest(const game::HubRequestMsg& m, uint32_t now) {
        if (!forwards((HubCmd::Kind)m.cmd)) return;
        // For this session, or outside one for none.
        if (m.s.session != _ownSession) return;
        Seen* slot = nullptr;
        for (Seen& s : _seen)
            if (s.used && memcmp(s.mac, m.s.hub, 6) == 0) slot = &s;
        if (slot && slot->seq == m.seq) return;  // a repeat
        if (!slot) {
            for (Seen& s : _seen)
                if (!s.used && !slot) slot = &s;
            if (!slot) slot = &_seen[m.seq % kPeers];
            slot->used = true;
            memcpy(slot->mac, m.s.hub, 6);
        }
        slot->seq = m.seq;
        Peer* p = _peer(m.s.hub, now);
        if (p) p->role = game::kHubRoleTutor;
        if ((HubCmd::Kind)m.cmd == HubCmd::Kind::Call) {
            // Shown on this hub's screen until tapped there.
            if (m.a < 1 || m.a > kCalls) return;
            _call = m.a;
            if (++_callNo == 0) _callNo = 1;
            _copyName(_callFrom, p && p->name[0] ? p->name : "Tutor-Hub");
            return;
        }
        if ((HubCmd::Kind)m.cmd == HubCmd::Kind::FlowAsk) return _flowOut.ask(m.b);
        if ((HubCmd::Kind)m.cmd == HubCmd::Kind::CardDo) {
            // On to the client, which answers it.
            if (_desk)
                _desk->tap(CardAct::parse(m.a, m.b, m.mac), flowHub(m.s.hub), m.seq,
                           p && p->name[0] ? p->name : "Tutor-Hub", now);
            return;
        }
        if (_qCount >= kQueue) return;
        Queued& q = _q[_qCount++];
        q.cmd = HubCmd{};
        q.cmd.kind = (HubCmd::Kind)m.cmd;
        q.cmd.a = m.a;
        q.cmd.b = m.b;
        memcpy(q.cmd.mac, m.mac, 6);
        q.round = m.round;
        q.from = flowHub(m.s.hub);
        q.seq = m.seq;
        if (FlowIn::acts(q.cmd.kind)) {
            q.cmd.mac[1] = (uint8_t)q.from;
            q.cmd.mac[2] = (uint8_t)(q.from >> 8);
        }
    }

    // ── Ablauf (#593) ────────────────────────────────────────────────────────
    void _sendFlow(const HubView& v, uint32_t now) {
        uint8_t frame[game::kMaxFrameLen] = {};
        const size_t len = _flowOut.next(flowOf(v), frame, now);
        if (!len) return;
        _head(*(game::HubSyncHead*)frame, game::HubSyncKind::Flow);
        if (_io.sendDown && _io.sendDown(frame, len)) _flowOut.sent(now);
    }
    void _sendCards(const HubView& v, uint32_t now) {
        if (!_desk) return;
        uint8_t frame[game::kMaxFrameLen] = {};
        const size_t len = _cardsOut.next(v.cards, *_desk, frame, now);
        if (!len) return;
        _head(*(game::HubSyncHead*)frame, game::HubSyncKind::Flow);
        if (_io.sendDown && _io.sendDown(frame, len)) _cardsOut.sent(now);
    }

    // ── Rooms ────────────────────────────────────────────────────────────────
    // Another main hub's member list: which devices play there.
    void _onElsewhere(const uint8_t* d, size_t len, uint32_t now) {
        game::HubMembersMsg m;
        const uint8_t count = _readMembers(m, d, len);
        const Peer* p = _peerOf(m.s.hub, now);
        if (!p || p->role != game::kHubRoleMain || !m.s.session) return;
        for (uint8_t i = 0; i < count; i++) {
            Elsewhere* slot = nullptr;
            Elsewhere* old = nullptr;
            for (Elsewhere& e : _else) {
                if (e.at && memcmp(e.mac, m.member[i].mac, 6) == 0) {
                    slot = &e;
                    break;
                }
                if (!old || !e.at || (old->at && (int32_t)(e.at - old->at) < 0)) old = &e;
            }
            if (!slot) slot = old;
            memcpy(slot->mac, m.member[i].mac, 6);
            memcpy(slot->hub, m.s.hub, 6);
            slot->at = now ? now : 1;
        }
    }

    // The other main hubs in reach, each a room.
    void _fillRooms(HubView& v, uint32_t now) const {
        v.roomCount = 0;
        for (const Peer& p : _peers) {
            if (!_fresh(p, now) || p.role != game::kHubRoleMain) continue;
            if (v.roomCount >= HubView::kRooms) break;
            HubView::Room& r = v.rooms[v.roomCount++];
            memcpy(r.mac, p.mac, 6);
            memcpy(r.name, p.name, sizeof(r.name));
            r.color = p.color;
            r.session = p.session;
            r.ownRoom = (p.flags & game::kHubAnnOwnRoom) != 0;
            r.followed = false;
        }
    }

    // Devices that play in another main hub's session, and not here.
    // The hubs of the Geräte page: role, session and colour as they announce
    // them, and the name they announce.
    void _markHubs(HubView& v, uint32_t now) const {
        for (uint8_t i = 0; i < v.hubCount; i++) {
            HubDev& h = v.hubs[i];
            const Peer* p = _peerOf(h.mac, now);
            h.hubHeard = p != nullptr;
            if (!p) continue;
            h.hubRole = p->role;
            h.hubSession = p->session;
            h.hubColor = p->color;
            if (p->name[0]) {
                strncpy(h.name, p->name, sizeof(h.name) - 1);
                h.name[sizeof(h.name) - 1] = 0;
            }
        }
    }

    void _markElsewhere(HubView& v, uint32_t now) const {
        for (uint8_t i = 0; i < v.devCount; i++) {
            HubDev& d = v.dev[i];
            if (d.inSession) continue;
            for (const Elsewhere& e : _else) {
                if (!e.at || now - e.at >= kElsewhereMs || memcmp(e.mac, d.mac, 6) != 0) continue;
                for (uint8_t r = 0; r < v.roomCount; r++) {
                    if (memcmp(v.rooms[r].mac, e.hub, 6) != 0 || !v.rooms[r].session) continue;
                    if (d.state == HubDev::State::Nearby && v.nearby) v.nearby--;
                    d.state = HubDev::State::Elsewhere;
                    d.room = r;
                }
                break;
            }
        }
    }

    // ── Main hub: what its screen shows ─────────────────────────────────────
    static uint32_t _fnv(const void* p, size_t n, uint32_t h = 2166136261u) {
        return flowFnv(p, n, h);
    }

    void _sendState(const HubView& v, uint32_t now) {
        game::HubStateMsg m{};
        _head(m.s, game::HubSyncKind::State);
        m.flags =
            (uint8_t)((v.login ? game::kHubStLogin : 0) | (v.secret ? game::kHubStSecret : 0) |
                      (v.ask ? game::kHubStAsk : 0) | (v.console ? game::kHubStConsole : 0) |
                      (v.opened ? game::kHubStOpened : 0) |
                      (v.anonymous ? game::kHubStAnonymous : 0) |
                      (v.rainbow ? game::kHubStRainbow : 0) |
                      (v.winnerWrong ? game::kHubStWinnerWrong : 0));
        m.flags2 =
            (uint8_t)((v.verdictKnown ? game::kHubSt2Verdict : 0) |
                      (v.quizOn ? game::kHubSt2Quiz : 0) |
                      (v.quizAsking ? game::kHubSt2Asking : 0) | (v.pick ? game::kHubSt2Pick : 0) |
                      ((v.operate << game::kHubSt2OperateShift) & game::kHubSt2Operate) |
                      (v.operating ? game::kHubSt2Operating : 0) |
                      (v.multi ? game::kHubSt2Multi : 0));
        m.channel = v.channel;
        m.type = (uint8_t)v.type;
        m.phase = (uint8_t)v.phase;
        // Open: the answer marked ahead (HubView::marks), never a result;
        // several as a mask (kHubSt2Multi), marks with kHubCorrectMarks.
        m.correct = _correctByte(v);
        m.round = v.round;
        m.roundNo = v.roundNo;
        m.countdownMs = v.countdownMs;
        m.keyMask = v.keyMask;
        m.members = v.members;
        m.present = v.present;
        m.answered = v.answered;
        m.answeredAway = v.answeredAway;
        m.answering = v.answering;
        m.winner = v.winner;
        m.min = v.min;
        m.max = v.max;
        m.roundSeconds = v.roundSeconds;
        m.quizNo = v.quizNo;
        m.pickCount = v.pickCount;
        m.pickCols = v.pickCols;
        m.picked = v.picked;
        m.valueSum = v.valueSum;
        m.valueCount = v.valueCount;
        m.orderCount = v.orderCount > game::kHubOrder ? game::kHubOrder : v.orderCount;
        for (uint8_t i = 0; i < m.orderCount; i++) m.order[i] = v.order[i];
        for (uint8_t i = 0; i < game::kHubValues && i <= HubView::kMaxValue; i++)
            m.counts[i] = v.counts[i];
        m.set = (uint8_t)((v.anonLevel & game::kHubSetAnon) |
                          ((v.timeIdx << game::kHubSetTimeShift) & game::kHubSetTime) |
                          (v.share ? 0 : game::kHubSetHubShare) |
                          (v.roundQuiz ? game::kHubSetQuiz : 0) |
                          (v.hubOnly ? game::kHubSetHubOnly : 0) |
                          (v.roundPoll ? game::kHubSetPoll : 0));
        m.preset = v.roundPreset < kHubPresetCount ? (uint8_t)(v.roundPreset + 1) : 0;
        m.set2 = v.tones < game::kTonesCount ? (uint8_t)((v.tones + 1) & game::kHubSet2Tones) : 0;
        m.set2 |=
            (uint8_t)((((uint8_t)v.presenter.ready << game::kHubSet2ReadyShift) &
                       game::kHubSet2Ready) |
                      (v.presenter.flowMore ? game::kHubSet2FlowMore : 0) |
                      ((v.presenter.offer << game::kHubSet2OfferShift) & game::kHubSet2Offer));
        m.hold = game::holdByte(v.hold, v.allow);
        m.pause = (uint8_t)((v.pauseBy & game::kHubPauseBy) | (v.paused ? game::kHubPause : 0) |
                            (v.firstOnly ? game::kHubPauseFirstOnly : 0) |
                            (v.direct ? game::kHubPauseGame : 0) |
                            (((uint8_t)v.sharing << game::kHubShareShift) & game::kHubShare));
        m.verdicts = packVerdicts(v.verdicts, m.orderCount);
        m.clockWait = v.clockWait;
        m.own = (uint8_t)((v.practice ? game::kHubRoundPractice : 0) |
                          (v.readFirst ? game::kHubRoundReadFirst : 0) |
                          (v.meetAsking ? game::kHubRoundMeet : 0));
        // What changes by itself (time, the corrected rounds in turn) stays
        // out of the comparison; a new correction goes at once.
        uint32_t hash = _fnv((const uint8_t*)&m + sizeof(game::HubSyncHead),
                             sizeof(m) - sizeof(game::HubSyncHead));
        hash = _fnv(&v.fixGen, 1, hash);
        // One frame when the round starts to close, the seconds run here.
        const uint8_t closes = v.closesIn != 0;
        hash = _fnv(&closes, 1, hash);
        bool changed = hash != _stHash || !_stSent;
        if (changed ? now - _stLastAt < kStateGapMs : now - _stLastAt < kStateEveryMs) return;
        m.sessionMs = v.sessionMs;
        m.remainingMs = v.remainingMs;
        m.fixRound = v.fix.round;
        m.fixRights = (uint8_t)(v.fix.rights | (v.fix.struck ? game::kHubFixStruck : 0));
        m.fixVerdicts = v.fix.verdicts;
        m.own |= v.closesIn & game::kHubRoundCloses;
        if (!_io.sendDown || !_io.sendDown((uint8_t*)&m, sizeof(m))) return;
        _stHash = hash;
        _stLastAt = now;
        _stSent = true;
    }

    static void _member(const HubDev& d, game::HubMember& e) {
        memset(&e, 0, sizeof(e));
        memcpy(e.mac, d.mac, 6);
        e.n = d.n;
        e.pseudo = d.pseudo;
        e.nameNo = d.nameNo;
        e.state = (uint8_t)d.state;
        e.flags =
            (uint8_t)((d.teacher ? game::kHubMbTeacher : 0) |
                      (d.anonymous ? game::kHubMbAnonymous : 0) | (d.dark ? game::kHubMbDark : 0) |
                      (d.answered ? game::kHubMbAnswered : 0) | (d.usb ? game::kHubMbUsb : 0) |
                      (d.outdated ? game::kHubMbOutdated : 0) |
                      (d.charging ? game::kHubMbCharging : 0) |
                      (d.operates ? game::kHubMbOperator : 0));
        e.outcome = (uint8_t)((d.outcome & game::kHubMbOutcome) |
                              ((d.lage << game::kHubMbLageShift) & game::kHubMbLage) |
                              (d.kid ? game::kHubMbKid : 0));
        // Anonymous devices go without name and figure, as on the main hub.
        e.avatar = d.anonymous ? 0 : d.avatar;
        e.battery = d.battery;
        e.rssi = d.rssi;
        e.value = d.anonymous ? 0 : d.value;
        e.score = d.score;
        if (!d.anonymous) {
            size_t l = strnlen(d.name, sizeof(e.name));
            memcpy(e.name, d.name, l);
        }
    }

    void _sendMembers(const HubView& v, uint32_t now) {
        if (now - _mbLastAt < kMembersGapMs) return;
        game::HubMember* all = _mbOut;
        uint8_t total = 0;
        // The persons at shared buzzers last, by their numbers (game/Share.h).
        for (uint8_t i = 0; i < v.players() && total < HubView::kMaxDevs; i++)
            if (v.dev[i].inSession) _member(v.dev[i], all[total++]);
        uint8_t pages =
            (uint8_t)((total + game::kHubMembersPerFrame - 1) / game::kHubMembersPerFrame);
        for (uint8_t p = 0; p < kPages; p++) {
            uint8_t first = (uint8_t)(p * game::kHubMembersPerFrame);
            uint8_t count = first < total ? (uint8_t)(total - first) : 0;
            if (count > game::kHubMembersPerFrame) count = game::kHubMembersPerFrame;
            _pageHash[p] = _fnv(&all[first], (size_t)count * sizeof(game::HubMember), total);
        }
        // A changed page first, else the next one in turn (an empty list as
        // one empty page).
        int16_t page = -1;
        for (uint8_t p = 0; p < pages && page < 0; p++)
            if (_pageHash[p] != _pageSent[p]) page = p;
        if (page < 0) {
            if (now - _mbLastAt < kMembersEveryMs) return;
            page = pages ? (int16_t)(_pageNext % pages) : 0;
        }
        game::HubMembersMsg m{};
        _head(m.s, game::HubSyncKind::Members);
        m.total = total;
        m.first = (uint8_t)(page * game::kHubMembersPerFrame);
        m.count = m.first < total ? (uint8_t)(total - m.first) : 0;
        if (m.count > game::kHubMembersPerFrame) m.count = game::kHubMembersPerFrame;
        for (uint8_t i = 0; i < m.count; i++) m.member[i] = all[m.first + i];
        size_t len = game::kHubMembersHeadLen + (size_t)m.count * sizeof(game::HubMember);
        if (!_io.sendDown || !_io.sendDown((uint8_t*)&m, len)) return;
        _pageSent[page] = _pageHash[page];
        _pageNext = (uint8_t)(page + 1);
        _mbLastAt = now;
    }

    void _sendText(const HubView& v, uint32_t now) {
        if (!v.roundQ || !v.round) return;
        char text[sizeof(_txt)];
        size_t len = FlowText::pack(*v.roundQ, text, sizeof(text));
        uint16_t hash = (uint16_t)(_fnv(text, len, v.round) & 0xFFFF);
        if (!hash) hash = 1;
        if (hash != _txtSentHash || v.round != _txtSentRound) {
            _txtSentHash = hash;
            _txtSentRound = v.round;
            _txtPart = 0;
            _txtParts = (uint8_t)((len + game::kHubTextPart - 1) / game::kHubTextPart);
            if (!_txtParts) _txtParts = 1;
            _txtAllAt = now;
        } else if (_txtPart >= _txtParts) {
            if (now - _txtAllAt < kTextEveryMs) return;
            _txtPart = 0;
            _txtAllAt = now;
        }
        if (now - _txtLastAt < kTextGapMs) return;
        game::HubTextMsg m{};
        _head(m.s, game::HubSyncKind::Text);
        m.round = v.round;
        m.hash = hash;
        m.part = _txtPart;
        m.parts = _txtParts;
        m.count = v.roundQ->count > 4 ? 4 : v.roundQ->count;
        m.correct = v.roundQ->correct;
        size_t at = (size_t)_txtPart * game::kHubTextPart;
        size_t l = at < len ? len - at : 0;
        if (l > game::kHubTextPart) l = game::kHubTextPart;
        memcpy(m.text, text + at, l);
        m.len = (uint8_t)l;
        if (!_io.sendDown || !_io.sendDown((uint8_t*)&m, game::kHubTextHeadLen + l)) return;
        _txtPart++;
        _txtLastAt = now;
    }

    // ── Tutor hub: the main hub's session ────────────────────────────────────
    void _onText(const uint8_t* d, size_t len) {
        game::HubTextMsg m;
        _copy(m, d, len);
        if (!m.parts || m.parts > game::kHubTextParts || m.part >= m.parts) return;
        size_t l = m.len;
        if (l > game::kHubTextPart) l = game::kHubTextPart;
        if (game::kHubTextHeadLen + l > len) return;
        if (m.hash != _txtHash || m.round != _txtRound) {
            _txtHash = m.hash;
            _txtRound = m.round;
            _txtHave = 0;
            _txtPartsIn = m.parts;
            memset(_txt, 0, sizeof(_txt));
        }
        memcpy(_txt + (size_t)m.part * game::kHubTextPart, m.text, l);
        _txtHave |= (uint8_t)(1u << m.part);
        _txtCount = m.count;
        _txtCorrect = m.correct;
        if (_txtHave != (uint8_t)((1u << _txtPartsIn) - 1)) return;
        FlowText::parse(_txt, (size_t)_txtPartsIn * game::kHubTextPart, _question);
        _question.count = _txtCount > 4 ? 4 : _txtCount;
        _question.correct = _txtCorrect;
        _questionRound = _txtRound;
    }

    void _fillSession(HubView& v, uint32_t now) {
        const game::HubStateMsg& m = _st;
        uint32_t since = now - _stAt;
        v.session = true;
        v.sessionId = m.s.session;
        v.console = (m.flags & game::kHubStConsole) != 0;
        v.leads = !v.console;  // as on the main hub; its actions go there
        v.channel = m.channel;
        v.login = (m.flags & game::kHubStLogin) != 0;
        v.secret = (m.flags & game::kHubStSecret) != 0;
        v.ask = (m.flags & game::kHubStAsk) != 0;
        v.sessionMs = m.sessionMs + since;
        v.type = (game::RoundType)m.type;
        v.phase = (game::Phase)m.phase;
        v.round = m.round;
        v.roundNo = m.roundNo;
        v.opened = (m.flags & game::kHubStOpened) != 0;
        v.countdownMs = m.countdownMs;
        v.remainingMs = m.remainingMs > since ? m.remainingMs - since : 0;
        v.keyMask = m.keyMask;
        v.anonymous = (m.flags & game::kHubStAnonymous) != 0;
        v.answered = m.answered;
        v.answeredAway = m.answeredAway;
        v.answering = m.answering;
        v.winner = m.winner;
        v.winnerWrong = (m.flags & game::kHubStWinnerWrong) != 0;
        v.verdictKnown = (m.flags2 & game::kHubSt2Verdict) != 0;
        v.multi = (m.flags2 & game::kHubSt2Multi) != 0;
        const bool open = v.phase == game::Phase::Open;
        const bool choice = v.type == game::RoundType::Choice;
        if (v.multi) {
            const bool marks = open || (m.correct & game::kHubCorrectMarks);
            const uint8_t mask = m.correct & 0x1F;
            v.correct = 0;
            v.rights = !marks && choice ? mask : 0;
            v.marks = marks ? mask : 0;
        } else {
            v.correct = open ? 0 : m.correct;
            v.rights = !open && choice ? game::rightMask(m.correct, false) : 0;
            v.marks = open ? game::rightMask(m.correct, false) : 0;
        }
        v.min = m.min;
        v.max = m.max;
        v.rainbow = (m.flags & game::kHubStRainbow) != 0;
        for (uint8_t i = 0; i <= HubView::kMaxValue; i++)
            v.counts[i] = i < game::kHubValues ? m.counts[i] : 0;
        v.valueSum = m.valueSum;
        v.valueCount = m.valueCount;
        v.orderCount = m.orderCount > HubView::kOrder ? HubView::kOrder : m.orderCount;
        for (uint8_t i = 0; i < v.orderCount; i++) v.order[i] = m.order[i];
        unpackVerdicts(m.verdicts, v.verdicts);
        // An older main hub reports only the winner.
        if (!m.verdicts && v.verdictKnown)
            for (uint8_t i = 0; i < v.orderCount; i++)
                if (v.order[i] == v.winner) v.verdicts[i] = (uint8_t)Verdict::Right;
        v.judged = m.verdicts != 0;
        v.fix = HubView::RoundFix{};
        v.fix.round = m.fixRound;
        v.fix.rights = m.fixRights & 0x1F;
        v.fix.struck = (m.fixRights & game::kHubFixStruck) != 0;
        v.fix.verdicts = m.fixVerdicts;
        v.roundSeconds = m.roundSeconds;
        v.pick = (m.flags2 & game::kHubSt2Pick) != 0;
        v.pickCount = m.pickCount;
        v.pickCols = m.pickCols;
        v.picked = m.picked;
        // The main hub's quiz mode shows with its Ablauf (FlowIn::fill).
        v.quizAsking = (m.flags2 & game::kHubSt2Asking) != 0;
        v.operate = (uint8_t)((m.flags2 & game::kHubSt2Operate) >> game::kHubSt2OperateShift);
        v.operating = (m.flags2 & game::kHubSt2Operating) != 0;
        v.quizNo = m.quizNo;
        v.members = m.members;
        v.present = m.present;
        v.anonLevel = m.set & game::kHubSetAnon;
        v.timeIdx = (uint8_t)((m.set & game::kHubSetTime) >> game::kHubSetTimeShift);
        v.share = !(m.set & game::kHubSetHubShare);
        v.roundQuiz = (m.set & game::kHubSetQuiz) != 0;
        v.hubOnly = (m.set & game::kHubSetHubOnly) != 0;
        v.roundPoll = (m.set & game::kHubSetPoll) != 0;
        v.roundPreset = m.preset ? (uint8_t)(m.preset - 1) : 0xFF;
        if (m.set2 & game::kHubSet2Tones) v.tones = (uint8_t)((m.set2 & game::kHubSet2Tones) - 1);
        // The main hub's own Nochmal is its own; this hub starts what it shows.
        v.lastPreset = v.roundPreset;
        v.lastQuiz = v.roundQuiz;
        v.lastMulti = v.multi;
        v.lastVotes = v.type == game::RoundType::Votes;
        v.hold = (game::Hold)(m.hold & game::kHoldModeMask);
        v.allow = (uint8_t)(m.hold >> 4);
        v.paused = (m.pause & game::kHubPause) != 0;
        v.pauseBy = v.paused ? (uint8_t)(m.pause & game::kHubPauseBy) : 0;
        v.firstOnly = (m.pause & game::kHubPauseFirstOnly) != 0;
        v.direct = (m.pause & game::kHubPauseGame) != 0;
        const uint8_t sharing = (uint8_t)((m.pause & game::kHubShare) >> game::kHubShareShift);
        v.sharing =
            sharing < game::share::kModeCount ? (game::share::Mode)sharing : game::share::Mode::Off;
        if (v.paused) v.remainingMs = m.remainingMs;
        v.clockWait = m.clockWait;
        v.practice = (m.own & game::kHubRoundPractice) != 0;
        v.readFirst = (m.own & game::kHubRoundReadFirst) != 0;
        v.meetAsking = (m.own & game::kHubRoundMeet) != 0;
        const uint8_t closes = m.own & game::kHubRoundCloses;
        // Down to 1; the main hub's next state closes the round.
        v.closesIn = !closes ? 0 : since / 1000 >= closes ? 1 : (uint8_t)(closes - since / 1000);
        _fillPresenter(v, m);
    }

    // HubStateMsg::correct of the view: one answer as its value (a rainbow
    // scale's step as it is), several as a mask.
    static uint8_t _correctByte(const HubView& v) {
        if (v.multi)
            return v.rights ? v.rights : v.marks ? (uint8_t)(v.marks | game::kHubCorrectMarks) : 0;
        bool multi = false;
        if (v.phase == game::Phase::Open) return game::correctOfMask(v.marks, multi);
        return v.type == game::RoundType::Choice ? game::correctOfMask(v.rights, multi) : v.correct;
    }

    // The Presenter-Zeile shows the main hub's state (PresenterKeys.h): its
    // round as the state carries it, its Bereit from set2.
    static void _fillPresenter(HubView& v, const game::HubStateMsg& m) {
        PresenterCtx& c = v.presenter;
        c = PresenterCtx{};
        const bool raise = v.roundPreset == (uint8_t)HubPreset::Raise;
        c.paused = v.paused;
        c.waits = v.clockWait != 0;
        c.practice = v.practice;
        c.raise = raise;
        c.choice = v.type == game::RoundType::Choice && !raise;
        c.vote = c.choice && ((v.roundPreset < kHubPresetCount && !v.roundQuiz) || v.roundPoll);
        c.catalog = v.quizAsking;
        c.keyMask = v.keyMask;
        c.ready = (PresenterReady)((m.set2 & game::kHubSet2Ready) >> game::kHubSet2ReadyShift);
        c.flowMore = (m.set2 & game::kHubSet2FlowMore) != 0;
        c.offer = (uint8_t)((m.set2 & game::kHubSet2Offer) >> game::kHubSet2OfferShift);
        // A Schnellrunde shows the one to rate as its winner (HubView), rated
        // once verdictKnown.
        const bool race = v.type == game::RoundType::Race && !raise;
        const bool resolved = (c.choice && v.rights) || (race && v.verdictKnown);
        c.multi = c.choice && !c.vote && v.multi;
        c.marked = game::marksResolve(v.marks);
        c.stage = v.type == game::RoundType::Idle  ? PresenterStage::Ready
                  : v.phase != game::Phase::Closed ? PresenterStage::Open
                  : resolved                       ? PresenterStage::Resolved
                                                   : PresenterStage::Closed;
        c.judge = race && c.stage == PresenterStage::Closed && v.winner;
        c.judged = race && v.phase == game::Phase::Closed && v.judged;
    }

    void _fillDevices(HubView& v) {
        // This hub's own list: details of the members it hears itself, and
        // the devices that are not members, listed after them.
        HubDev* own = _own;
        uint8_t ownCount = v.devCount;
        memcpy(own, v.dev, sizeof(HubDev) * ownCount);
        v.devCount = 0;
        v.lowBattery = 0;
        const bool shared = v.sharing != game::share::Mode::Off;
        auto person = [&](const game::HubMember& e) {
            return shared && game::share::isPerson(e.n) ? game::share::personOf(e.n) : 0;
        };
        for (uint8_t k = 0; k < _mbTotal && v.devCount < HubView::kMaxDevs; k++) {
            const game::HubMember& e = _mb[k];
            if (person(e)) continue;
            HubDev& d = v.dev[v.devCount++];
            const HubDev* heard = nullptr;
            for (uint8_t i = 0; i < ownCount && !heard; i++)
                if (memcmp(own[i].mac, e.mac, 6) == 0) heard = &own[i];
            if (heard) {
                d = *heard;  // version, hops, mark of this hub's own view
            } else {
                memset(&d, 0, sizeof(d));
                memcpy(d.mac, e.mac, 6);
                d.mark = game::kNoMark;
                d.hops = 0xFF;
            }
            d.n = e.n;
            d.pseudo = e.pseudo;
            d.nameNo = e.nameNo;
            const uint8_t gone = (uint8_t)HubDev::State::Gone;
            d.state = (HubDev::State)(e.state <= gone ? e.state : (uint8_t)HubDev::State::Away);
            d.inSession = true;
            d.teacher = (e.flags & game::kHubMbTeacher) != 0;
            d.anonymous = (e.flags & game::kHubMbAnonymous) != 0;
            d.dark = (e.flags & game::kHubMbDark) != 0;
            d.answered = (e.flags & game::kHubMbAnswered) != 0;
            d.usb = (e.flags & game::kHubMbUsb) != 0;
            d.charging = (e.flags & game::kHubMbCharging) != 0;
            d.outdated = (e.flags & game::kHubMbOutdated) != 0;
            d.operates = (e.flags & game::kHubMbOperator) != 0;
            d.kid = (e.outcome & game::kHubMbKid) != 0;
            d.outcome = e.outcome & game::kHubMbOutcome;
            d.lage = (uint8_t)((e.outcome & game::kHubMbLage) >> game::kHubMbLageShift);
            d.avatar = e.avatar;
            d.battery = e.battery;
            d.rssi = e.rssi;
            d.value = e.value;
            d.score = e.score;
            d.people = d.person = 0;
            memset(d.name, 0, sizeof(d.name));
            memcpy(d.name, e.name, sizeof(e.name));
            if (HubView::batteryLow(d)) v.lowBattery++;
        }
        for (uint8_t i = 0; i < ownCount && v.devCount < HubView::kMaxDevs; i++) {
            bool member = false;
            for (uint8_t k = 0; k < _mbTotal && !member; k++)
                member = memcmp(_mb[k].mac, own[i].mac, 6) == 0;
            if (member) continue;
            HubDev& d = v.dev[v.devCount++];
            d = own[i];
            d.inSession = false;
        }
        v.nearby = 0;
        for (uint8_t i = 0; i < v.devCount; i++)
            if (!v.dev[i].inSession && v.dev[i].state == HubDev::State::Nearby) v.nearby++;
        // Buzzer teilen: the persons behind the devices, as on the main hub.
        v.playCount = v.devCount;
        for (uint8_t k = 0; k < _mbTotal && v.playCount < HubView::kMaxDevs; k++) {
            const game::HubMember& e = _mb[k];
            if (!person(e)) continue;
            HubDev* at = nullptr;
            for (uint8_t i = 0; i < v.devCount && !at; i++)
                if (v.dev[i].inSession && v.dev[i].n == game::share::deviceOf(e.n)) at = &v.dev[i];
            if (!at) continue;
            HubDev& d = v.dev[v.playCount++];
            if (at->people < person(e)) at->people = person(e);
            d = *at;
            d.n = e.n;
            d.person = person(e);
            d.answered = (e.flags & game::kHubMbAnswered) != 0;
            d.outcome = e.outcome & game::kHubMbOutcome;
            d.value = e.value;
            d.score = e.score;
        }
    }
};

}  // namespace display
