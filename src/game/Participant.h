#pragma once
#include <stdint.h>
#include <string.h>

#include <functional>

#include "Beat.h"
#ifdef BOARD_BUZZERBOARD
#include "DirectTilt.h"
#endif
#include "GameConfig.h"
#include "GameFrames.h"
#include "GameTypes.h"
#include "InputRule.h"
#include "Lage.h"
#include "RoomColor.h"
#include "Share.h"
#include "Tilt.h"
#include "Votes.h"

namespace game {

// Participant role: joins a session on a buzz press during an invite, then
// shows the bridge's round state, takes key input and reports its value until
// the bridge's echo matches. Leaving the session always ends in a restart
// into normal operation (round format v0, "Zurück in den Normalbetrieb").
// In a round with firstOnly (owner, 2026-11-10) the first answer that goes
// out stays; a scale value goes out kScaleCommitMs after the last tap. A
// scale with tilt takes its value from the accelerometer (onTilt, Tilt.h);
// a letgo round reports holding and letting go of the buzzer.
//
// Orientation (firmware spec "Lage v0"): the sensor's position goes through
// LageFilter; keys are read as logical inputs in the orientation whose
// mapping applies (inputLage()). Owner (2026-12-07): the device turns only
// when the console asks. Hold frei keeps the mapping in use; with waehlen a
// newly accepted, allowed orientation with another mapping waits for Enter
// (lageOffer()); auto takes it by itself; a required hold switches every
// device to its mapping at once and locks the keys until the device fits;
// fest keeps the mapping of the open. Keys take a new mapping at once, its
// change animation runs on top. Liegend keeps the mapping in use. In a move
// round each press is a key event with its own counter, repeated until the
// bridge's echo shows it.
//
// The centre key (owner, 2026-12-07: much more robust against misuse) counts
// on its release, and only when no direction key was held during the press.
// It takes an answer back only when held for kReleaseHoldMs.
// While login is open and no round runs, the device reports the keys it holds
// and its orientation on every change (QuizLive), for the console's live view.
//
// Scenes and direct mode (Buzzer API levels 2 and 3): a round's display rules
// for the device's state (QuizShow, showLayers()), a scene look at rest
// (QuizScene), a flash (QuizEffect), and direct mode (QuizDirect): the device
// leaves the round, shows the pixels of QuizLeds and sends its key edges and
// orientation changes as QuizRaw. In direct mode QuizLocal adds a beat (the
// device rates presses against it itself, Beat.h, and sends the result as
// QuizRaw), a hold (the column fills while a key is held) and counting (the
// device counts quick presses of the buzz key and sends their number every
// kCountReportMs).
//
// Buzzer teilen (Share.h): while the bridge asks for it, Up and Down set how
// many people share this buzzer. In a choice, scale or votes round each of
// them answers in turn: _val and its companions belong to the person whose
// turn it is, the others wait in _seats. An answer passes the buzzer on after
// kSharePassMs, the big button at once; the centre key held takes back the
// answer shown, else the last one given.
//
// Plain C++: time, randomness, radio, storage and restart come in through Io,
// so this builds and runs on the host.
class Participant {
   public:
    enum class State : uint8_t {
        Normal,        // regular LightWitch device, watching for invites
        RejoinListen,  // booted with a session entry, waiting for that session's bridge
        Joining,       // sending join requests until admitted
        Member,        // admitted quiet participant
        Leaving,       // LEDs off, restart pending
    };

    struct Health {
        uint8_t battery = kNoBattery;
        bool charging = false;
    };

    // Named or anonymous (owner, 2026-11-10 and 2026-12-04): chosen with
    // Up / Down while the console asks for it; without a choice the device
    // plays visibly.
    enum class Naming : uint8_t { None = 0, Anonymous = 1, Named = 2 };

    struct Io {
        std::function<void(const uint8_t*, size_t)> send;
        // True while frames toward the gateway go to a parent with a MAC ACK
        // (meshnet::Router::upAcked()); unset counts as false.
        std::function<bool()> upAcked;
        std::function<void(uint8_t)> setChannel;
        std::function<uint32_t(uint32_t, uint32_t)> randomRange;  // inclusive
        std::function<void(uint16_t)> storeNumber;                // 0 = none
        std::function<void(uint16_t, uint8_t)> storeSession;      // session 0 = clear
        std::function<void(Naming)> storeNaming;                  // kept with the session entry
        std::function<void(uint8_t)> storePeople;                 // the same, 1 = one person
        std::function<void()> enterQuiet;  // runtime join: stop normal operation
        std::function<void()> restart;
        std::function<Health()> health;
        std::function<uint32_t()> fwBuild;
#ifdef BOARD_BUZZERBOARD
        // A sound from the console (QuizSound, docs/sound.md): a sound::Cue,
        // or count steps with cue 0. Unset on devices without a piezo.
        std::function<void(uint8_t cue, const sound::Step* steps, uint8_t count)> sound;
#endif
        std::function<const caps::Ident&()> ident;  // version, board, capabilities
        // The battery's report for the hub's technical log (energy::Meter),
        // taken with each status. Unset without a charger.
        std::function<energy::Report()> power;
        // Volume and brightness as the device keeps them (FleetManager::
        // settingsReport), in each status; a change goes out at once.
        std::function<fleet::SettingsReport()> settings;
        // Rest state and radio counters (FleetManager::diagReport), in each
        // status; a change waits for the next one.
        std::function<fleet::DiagReport()> diag;
    };

    struct Round {
        bool known = false;
        uint16_t id = 0;
        uint16_t seq = 0;
        RoundType type = RoundType::Idle;
        Phase phase = Phase::Closed;
        uint16_t keyMask = 0;
        uint8_t keyColor[5] = {};
        uint8_t min = 0, max = 0;
        uint8_t look = 0;  // how the column shows a scale (QuizState scaleLook)
        uint16_t winner = 0;
        uint8_t correct = 0;
        bool multi = false;  // correct is a mask of the right answers (kState2Multi)
        Hold hold = Hold::Frei;
        uint8_t allow = 0;         // allowed orientations (lageBit), 0 = all
        bool firstOnly = false;    // only the first answer counts (kStateFirstOnly)
        bool winnerWrong = false;  // the race winner's answer rated wrong (kStateWinnerWrong)
        bool rainbow = false;      // a scale of 21 steps in the rainbow colours (kStateRainbow)
        bool anonymous = false;    // no result colours after the resolution (kStateAnonymous)
        bool ended = false;        // idle after a block of the quiz ended (kStateEnded)
        uint32_t endedMs = 0;      // when that was seen
        bool tilt = false;         // a scale whose value comes from the tilt (kStateTilt)
        bool hasStart = false;     // a zone scale starting at `correct` (kStateStart)
        bool review = false;       // the answer review is released (kStateReview)
        bool reviewNoted = false;  // the newest review entry is this round's
        uint16_t answering = 0;    // race: the number answering now, 0 = none
        uint16_t answerMs = 0;     // its answer time
        bool raise = false;        // Melden (kState2Raise): a race round of raised hands
        bool paused = false;       // the session pauses (kState2Pause)
        bool share = false;        // several people may share a buzzer (kState2Share)
        bool shareAsk = false;     // the players set their number (kState2ShareAsk)
        Tones tones = Tones::All;  // Töne of the session (kState2Tones), with every state
        bool deadlineKnown = false;
        uint32_t deadline = 0;    // local end of the answer time
        uint32_t turnSeenMs = 0;  // when this turn came
        uint32_t resultMs = 0;    // when correct, winner or the rating last changed
        uint32_t closedMs = 0;    // when the round was seen closing
        bool fixedKnown = false;  // hold fest: the orientation at the open
        Lage fixed = Lage::Unknown;
        bool startKnown = false;
        uint32_t startMs = 0;  // local round start (bridge open moment)
    };

    // One unacknowledged press of a move round.
    struct Press {
        uint8_t kseq;
        Key key;       // logical (round key slot)
        Key physical;  // the key that was pressed
        Lage lage;     // the orientation it was read in
    };

    // A question in the answer review.
    enum class Outcome : uint8_t { Unanswered, Right, Wrong };

    // Change animation toward a new orientation.
    struct LageAnim {
        bool on = false;
        Lage from = Lage::Unknown;
        Lage to = Lage::Unknown;
        uint32_t start = 0;
    };

    // True if the stored session entry asks for a quiet boot (round format v0,
    // "Neustart mitten in der Sitzung").
    static bool wantsQuietBoot(uint16_t storedSession, uint8_t storedChannel) {
        return storedSession != 0 && storedChannel >= kMinChannel && storedChannel <= kMaxChannel;
    }

    void begin(const Io& io, const uint8_t* mac, uint16_t number, uint16_t storedSession,
               uint8_t storedChannel, Naming storedNaming, uint32_t now, uint8_t storedPeople = 1) {
        _io = io;
        memcpy(_mac, mac, 6);
        _comboFrom = now;
        _number = (number >= 1 && number <= kMaxNumber) ? number : 0;
        if (wantsQuietBoot(storedSession, storedChannel)) {
            _session = storedSession;
            _sessionChannel = storedChannel;
            _naming = storedNaming <= Naming::Named ? storedNaming : Naming::None;
            if (storedPeople >= 1 && storedPeople <= share::kMaxPeople) _people = storedPeople;
            _tune(storedChannel);
            _state = State::RejoinListen;
            _deadline = now + kRejoinListenMs;
        }
    }

    // Whether this device may join on a buzz press: it has a buzz key and is
    // not the bridge.
    void setCanJoin(bool can) { _canJoin = can; }

    // Teacher device (owner, 2026-11-18, lehrer-geraet-hub-und-sitzung.md):
    // joins a session it is invited to without a press. A remote, not a
    // player (owner, 2026-12-08, variant A): it answers in no round; every
    // press goes to the bridge at once as a QuizTeacher frame (hold 0, for
    // the hub; the centre key's on its release), and a key held
    // kTeacherHoldMs once more (hold 1, for the console; the centre key is
    // the bridge's pause). Owner (2026-12-10): room, the room tag
    // of the hub that made it the teacher (0 = none): without a press it
    // joins only that hub's session; without a room it joins the nearest
    // room kInviteCollectMs after the first invite.
    void setTeacher(bool t, uint16_t room = 0) {
        _teacher = t;
        _teacherRoom = t ? room : 0;
        _teacherWaitFrom = 0;
    }
    bool teacher() const { return _teacher; }
    uint16_t teacherRoom() const { return _teacherRoom; }
    bool keyDown(Key k) const { return (uint8_t)k < kKeySlots && _down[(uint8_t)k]; }
    // Teacher: the key whose hold went out while it is still held, else None.
    Key teacherHeldKey() const { return _teacherHeld ? _teacherDown : Key::None; }
    // Teacher: when the last press went out, 0 = none yet.
    uint32_t teacherPressMs() const { return _teacherPressMs; }

    void onFrame(const uint8_t* d, size_t len, int8_t rssi, uint32_t now) {
        if (!quizFrameLenOk(d, len)) return;
        QuizHeader h;
        memcpy(&h, d, sizeof(h));
        if (h.proto != kProto || h.origin != 0) return;  // bridge frames only
        if (_state == State::Leaving) return;
        if (_state == State::Normal) {
            if (h.type == kMsgQuizInvite) _onInviteNormal(d, len, rssi, now);
            return;
        }
        uint16_t session;
        memcpy(&session, d + sizeof(QuizHeader), 2);
        if (session != _session) {
            // Its own session went silent and a gateway invites to another:
            // leave, and join the new one like any device.
            if (h.type == kMsgQuizInvite && now - _lastGatewayMs >= kForeignSessionMs) _leave(now);
            return;
        }

        switch (h.type) {
            case kMsgQuizInvite: {
                QuizInviteMsg m;
                decodeFrame(d, len, kMsgQuizInvite, m);
                if (room::valid(m.color)) _roomColor = m.color;
                _followChannel(m.channel);
                _loginOpenUntil = now + kLoginOpenHoldMs;
                if (m.inviteFlags & kInviteAskChoice) _askUntil = now + kLoginOpenHoldMs;
                if (m.inviteFlags & kInviteAskAnon) _askAnonUntil = now + kLoginOpenHoldMs;
                break;
            }
            case kMsgQuizRelease: {
                QuizReleaseMsg m;
                decodeFrame(d, len, kMsgQuizRelease, m);
                if (memcmp(m.mac, _mac, 6) == 0 || memcmp(m.mac, kBroadcastMac, 6) == 0) {
                    _leave(now);
                    return;
                }
                break;
            }
            case kMsgQuizChannel: {
                QuizChannelMsg m;
                decodeFrame(d, len, kMsgQuizChannel, m);
                if (m.channel >= kMinChannel && m.channel <= kMaxChannel) {
                    _pendingChannel = m.channel;
                    _switchAt = now + m.switchInMs;
                }
                break;
            }
            default:
                break;
        }
        _gatewayHeard(h.type, rssi, now);

        switch (_state) {
            case State::RejoinListen:
                _startJoin(/*pressed=*/false, /*rejoin=*/true, now);
                break;
            case State::Joining:
                if (h.type == kMsgQuizAdmit) _onAdmit(d, len, now);
                break;
            case State::Member:
                if (h.type == kMsgQuizAdmit)
                    _onAdmit(d, len, now);
                else if (h.type == kMsgQuizState)
                    _onState(d, len, now);
                else if (h.type == kMsgQuizRules)
                    _onRules(d, len);
                else if (h.type == kMsgQuizMarks)
                    _onMarks(d, len);
                else if (h.type == kMsgQuizShow)
                    _onShow(d, len);
                else if (h.type == kMsgQuizPalette)
                    _onPalette(d, len);
                else if (h.type == kMsgQuizKeyColors)
                    _onKeyColors(d, len);
                else if (h.type == kMsgQuizScene)
                    _onScene(d, len);
                else if (h.type == kMsgQuizEffect)
                    _onEffect(d, len, now);
                else if (h.type == kMsgQuizDirect)
                    _onDirect(d, len, now);
                else if (h.type == kMsgQuizLeds)
                    _onLeds(d, len);
                else if (h.type == kMsgQuizLocal)
                    _onLocal(d, len, now);
#ifdef BOARD_BUZZERBOARD
                else if (h.type == kMsgQuizSound)
                    _onSound(d, len);
#endif
                else if (h.type == kMsgQuizLooks)
                    _onLooks(d, len, now);
                break;
            default:
                break;
        }
    }

    // The orientation sensor's current position (lageFromAccel), every poll.
    void onRawLage(Lage raw, uint32_t now) {
        if (_state != State::Normal && _state != State::Leaving) _lage.onRaw(raw, now);
    }

    // Raw key edge. ms is the moment of the edge (millis()). The power key
    // and keys without a role are not part of the game.
    void onKey(Key k, bool pressed, uint32_t ms, uint32_t now) {
        if ((uint8_t)k >= (uint8_t)Key::Power) return;
        _down[(uint8_t)k] = pressed;
        if (pressed) _downAt[(uint8_t)k] = ms;
        _serviceLive(now);
        // Direct mode: every key edge goes to the bridge as it is, a press of
        // the beat with its rating; a press the device counts sends nothing.
        if (_state == State::Member && _direct) {
            if (k == Key::Buzz && !_countEdge(pressed, now)) return;
            _pushRaw(QuizRawEvent{0, (uint8_t)RawKind::Key, (uint8_t)k, (uint8_t)(pressed ? 1 : 0),
                                  0, 0, 0});
            Beat::Press b;
            if (pressed && _beat.press(k, ms, b))
                _pushRaw(QuizRawEvent{0, (uint8_t)RawKind::Beat, b.key, (uint8_t)b.rating, b.offset,
                                      b.beat, b.period});
            _sendRawNow(now);
            return;
        }
        bool player = _state == State::Member;
        if (player && pressed) {
            _glowKey = k;
            _glowAt = now;
            if (k == Key::Enter) _turnConfirm = false;
        }
        if (player && _teacher) {
            _teacherEdge(k, pressed, ms, now);
            return;
        }
        if (player && k == Key::Buzz && letgoRound()) {
            _letgoKey(pressed, ms, now);
            return;
        }
        if (player && k == Key::Enter) {
            _enterEdge(pressed, ms, now);
            return;
        }
        if (player && pressed && _isDirection(k)) _enterClean = false;
        if (!pressed) return;
        if (_state == State::Normal) {
            if (k == Key::Buzz && inviteVisible(now)) _joinFromInvite(now);
        } else if (_state == State::Member) {
            _onMemberPress(k, ms, now);
            // Held, Up and Down step on in a scale round (kScaleRepeatDelayMs).
            _repeatKey = k;
            _repeatAt = ms + kScaleRepeatDelayMs;
        }
    }

    void tick(uint32_t now) {
        _tickNow = now;
        if (_help && now - _helpAt >= kHelpReportMs) _help = 0;
        if (_state != State::Normal && _state != State::Leaving) _tickLage(now);
        switch (_state) {
            case State::Normal:
                _serviceTeacherJoin(now);
                return;
            case State::Leaving:
                if ((int32_t)(now - _deadline) >= 0) {
                    _deadline = now + 0x7FFFFFFF;
                    if (_io.restart) _io.restart();
                }
                return;
            case State::RejoinListen:
                if ((int32_t)(now - _deadline) >= 0) _leave(now);
                return;
            case State::Joining:
                if (_comboHeld(now) || now - _joinStart >= kJoinTimeoutMs) {
                    _leave(now);
                    return;
                }
                _serviceChannelSwitch(now);
                if ((int32_t)(now - _nextJoinAt) >= 0) {
                    _sendStatus(_joinFlags);
                    _nextJoinAt = now + _rand(kJoinRepeatMinMs, kJoinRepeatMaxMs);
                }
                return;
            case State::Member:
                break;
        }
        // A letgo round holds the buzzer for long, a move round can take both
        // keys of the leave combination: while announced or open, it counts
        // from the close on.
        if (_comboBlocked()) _comboFrom = now;
        if (_comboHeld(now)) {
            sayBye(/*off=*/false);
            _leave(now);
            return;
        }
        if (now - _lastGatewayMs >= kAutoReleaseMs) {
            _leave(now);
            return;
        }
        _serviceChannelSwitch(now);
        _serviceSearch(now);
        if (_direct && now - _directSeenMs >= kDirectHoldMs) _leaveDirect();
        if (_direct) _beat.advance(now);
        if (_direct) _serviceCount(now);
        _serviceRaw(now);
        _serviceTeacher(now);
        _serviceShare(now);
        _serviceSend(now);
        _serviceSeats(now);
        _serviceKeys(now);
        _serviceRepeat(now);
        _serviceEnterHold(now);
        _serviceLive(now);
        if ((int32_t)(now - _nextStatusAt) >= 0) {
            _sendStatus(0);
            _nextStatusAt = now + _statusInterval();
        }
        // R2 changed the brightness, the hub the volume: the hub shows it.
        if (_state == State::Member && _io.settings && now - _settingsSentAt >= kSettingsGapMs) {
            const fleet::SettingsReport r = _io.settings();
            if (memcmp(&r, &_settingsSent, sizeof(r)) != 0) _sendStatus(0);
        }
        if (_helpRepeats && (int32_t)(now - _helpNextAt) >= 0) {
            _helpRepeats--;
            _helpNextAt = now + kHelpRepeatMs;
            _sendStatus(0);
        }
    }

    // A new help mark of the device (FleetManager, #603): its QuizStatus
    // carries the running number until kHelpReportMs passed (tick()); a
    // member sends one at once and kHelpRepeats more.
    void noteHelp(uint8_t seq, uint32_t now) {
        _help = seq;
        _helpAt = now;
        if (_state != State::Member) return;
        _sendStatus(0);
        _helpRepeats = kHelpRepeats;
        _helpNextAt = now + kHelpRepeatMs;
    }

    // ── View for rendering and the bridge glue ──────────────────────────────
    State state() const { return _state; }
    bool inSession() const { return _state != State::Normal; }
    // In a session while the round is anonymous (from its first state until
    // the next round) or the player plays anonymously: the event memory
    // takes no keys and no orientation (fleet::TraceRecorder::secret).
    bool secret() const {
        return inSession() && (_naming == Naming::Anonymous || (_round.known && _round.anonymous));
    }
    // Values and key presses sent again because no echo came. Wraps.
    uint16_t againCount() const { return _again; }
    bool inviteVisible(uint32_t now) const { return _canJoin && bestInvite(now) != nullptr; }

    // Invites heard in normal operation, one entry per session (owner,
    // 2026-12-10).
    struct Invite {
        bool used;
        uint16_t session;
        uint8_t channel;
        uint8_t color;      // room::kNone = none
        uint16_t room;      // room tag, 0 = none
        int8_t rssi;        // smoothed while it keeps coming
        uint32_t at;        // last heard
        uint32_t directAt;  // last heard straight from its bridge (hops 0), 0 = never
    };
    static constexpr uint8_t kInvites = 4;
    const Invite* invites() const { return _invites; }
    // The invite a buzz press joins, nullptr = none: of those heard within
    // kInviteCollectMs (else within kInviteVisibleMs), one heard straight
    // from its bridge before a relayed one, then the strongest.
    const Invite* bestInvite(uint32_t now) const {
        const Invite* best = nullptr;
        bool bestFresh = false, bestDirect = false;
        for (const Invite& e : _invites) {
            if (!e.used || now - e.at >= kInviteVisibleMs) continue;
            bool fresh = now - e.at < kInviteCollectMs;
            bool direct = e.directAt && now - e.directAt < kInviteCollectMs;
            bool better = !best || (fresh && !bestFresh) ||
                          (fresh == bestFresh && ((direct && !bestDirect) ||
                                                  (direct == bestDirect && e.rssi > best->rssi)));
            if (better) {
                best = &e;
                bestFresh = fresh;
                bestDirect = direct;
            }
        }
        return best;
    }
    // The colour the invite ring shows: the room a buzz press joins.
    uint8_t inviteColor(uint32_t now) const {
        const Invite* b = bestInvite(now);
        return b ? b->color : room::kNone;
    }
    // A member's room colour (room::kNone = not known yet), and whether it
    // shows now: kRoomFlashMs after the centre key between rounds (the ring
    // of the admission shows it too, GameRender.h).
    uint8_t roomColor() const { return _roomColor; }
    bool roomFlashOn(uint32_t now) const {
        return _state == State::Member && room::valid(_roomColor) && _roomFlashAt != 0 &&
               now - _roomFlashAt < kRoomFlashMs;
    }
    uint16_t number() const { return _number; }
    uint16_t session() const { return _session; }
    uint8_t channel() const { return _channel; }
    const Round& round() const { return _round; }
    // The input rule of the current round (InputRule.h).
    const InputRule& rule() const { return _rule; }
    uint8_t value() const { return _val; }
    // The own colour mark of the running move round (QuizMarksMsg), kNoMark
    // = none.
    uint8_t mark() const {
        return _round.known && _markKnown && _markRound == _round.id ? _mark : kNoMark;
    }
    // The look of the avatar this device shows now (QuizLooksMsg, owner
    // 2026-12-08), nullptr = none: between rounds its own, in a pick round
    // the one under its frame (kLookPreview) or its own (kLookOwn).
    const QuizLook* avatarLook() const {
        return _round.known && _avatarLookKnown && _avatarLookRound == _round.id &&
                       _avatarLook.style
                   ? &_avatarLook
                   : nullptr;
    }
    // When its frame took the avatar under it in a pick round (millis()), 0 =
    // not in this session.
    uint32_t avatarTakenMs() const { return _avatarTakenMs; }
    bool confirmed() const { return _confirmed; }
    // When the bridge's echo last confirmed the value (millis()).
    uint32_t confirmedMs() const { return _confirmedMs; }
    // A round with firstOnly or release whose answer has gone out: the keys
    // take no other answer (with release, until Enter releases it). A votes
    // round takes votes until all are given.
    bool answerLocked() const {
        return (_round.firstOnly || confirmEnter() || _rule.release) &&
               _rule.mode != InputMode::Spread && _val != kNoValue && _reported;
    }
    // Votes round (Stimmen verteilen): the votes given and whether all of
    // them are; the answer (0-3, kAnswerKeys) of the newest vote, kNoValue
    // when unknown; when a direction last met a full hand (millis(), 0 =
    // not in this round).
    uint8_t votesGiven() const { return votes::total(_val); }
    bool votesFull() const {
        return _rule.mode == InputMode::Spread && votes::total(_val) >= _rule.max;
    }
    uint8_t lastVote() const { return _lastVote; }
    uint32_t votesFullMs() const { return _votesFullMs; }
    // An anonymous round with its resolution (kStateAnonymous).
    bool anonymousResolved() const {
        return _round.known && _round.anonymous && _round.phase == Phase::Closed &&
               _round.correct != 0;
    }
    // An own value of a scale may show on the column: always, in an anonymous
    // round only while the player sets it (kAnonValueMs).
    bool valueShown(uint32_t now) const {
        if (!_round.anonymous) return true;
        if (_round.phase != Phase::Open) return false;
        return confirmEnter() ? !_reported : now - _inputMs < kAnonValueMs;
    }
    // The anonymous result shown on Enter: since when, or false.
    bool peeking(uint32_t now) const { return _peeked && now - _peekMs < kPeekMs; }
    uint32_t peekMs() const { return _peekMs; }
    // The centre key held for kReleaseHoldMs takes back the answer given now
    // (InputRule::release).
    bool releasable(uint32_t ms) const {
        // A counter's value set but not logged in yet goes in with Enter.
        if (sharing())
            return _backSeat() >= 0 && _round.phase == Phase::Open && _round.startKnown &&
                   (int32_t)(ms - _round.startMs) >= 0;
        if (_rule.mode == InputMode::Counter && !answerLocked()) return false;
        return _rule.release && _val != kNoValue && !_answerGiven && _round.known &&
               _round.phase == Phase::Open && _round.startKnown &&
               (int32_t)(ms - _round.startMs) >= 0;
    }
    // A scale that Enter logs in (link `confirm`): Up and Down set the value,
    // Enter sends it, then it stays.
    bool confirmEnter() const { return _rule.mode == InputMode::Counter && _rule.confirmed(); }
    // A zone scale's value before the first tap (link `start`), else kNoValue.
    uint8_t scaleStart() const {
        return _round.hasStart && _rule.mode == InputMode::Counter ? _round.correct : kNoValue;
    }
    uint32_t gatewayAgeMs(uint32_t now) const { return now - _lastGatewayMs; }
    uint32_t admittedAgeMs(uint32_t now) const { return now - _admittedAt; }
    bool searching() const { return _searching; }
    bool loginOpen(uint32_t now) const { return (int32_t)(_loginOpenUntil - now) > 0; }
    // The console asks every player to choose name or anonymous (invite flag
    // kInviteAskChoice, owner, 2026-12-04).
    bool askOpen(uint32_t now) const { return (int32_t)(_askUntil - now) > 0; }
    // The hub asks the devices that play anonymously whether they play with
    // their name (invite flag kInviteAskAnon, owner, 2026-12-07).
    bool askAnonOpen(uint32_t now) const { return (int32_t)(_askAnonUntil - now) > 0; }

    Naming naming() const { return _naming; }
    bool named() const { return _naming == Naming::Named; }
    uint32_t namingMs() const { return _namingMs; }  // the last choice (millis())
    // Up / Down choose named or anonymous: a member while the console asks
    // for it (login open, kInviteAskChoice) and no round other than idle
    // runs. Without a choice the device plays visibly.
    // This device answers in the race now (link `game answering`).
    bool answeringMe() const {
        return _round.known && _round.type == RoundType::Race && !_round.raise &&
               _round.answering != 0 && _round.answering == _number && _round.winner != _number;
    }
    // Melden (owner, 2026-12-15): this device is called on.
    bool calledMe() const {
        return _round.known && _round.raise && _round.answering != 0 && _round.answering == _number;
    }
    // Melden: the hand's place in line as the bridge confirmed it, 1 = next;
    // 0 = no hand up or not confirmed yet.
    uint8_t raisePlace() const {
        return _round.raise && _val != kNoValue && _confirmed ? _raisePlace : 0;
    }
    // It has given its answer with an answer key.
    bool answerGiven() const { return _answerGiven; }
    uint32_t inputMs() const { return _inputMs; }
    // Its answer time runs at moment ms and it has not answered yet.
    // An answer time of 0 has no limit.
    bool answerOpen(uint32_t ms) const {
        return answeringMe() && !_answerGiven &&
               (_round.answerMs == 0 ||
                (_round.deadlineKnown && (int32_t)(ms - _round.deadline) < 0));
    }

    // The console's countdown for the devices without an answer (link
    // `game countdown`) runs for this one: an open choice, zone scale or race
    // (not Melden).
    bool countdownMe() const {
        return _round.known && _round.phase == Phase::Open && _round.answering == 0 &&
               _round.answerMs != 0 && _round.deadlineKnown && _val == kNoValue &&
               (_round.type == RoundType::Choice || _round.type == RoundType::Votes ||
                (_round.type == RoundType::Scale && !_round.rainbow) ||
                (_round.type == RoundType::Race && !_round.raise));
    }

    // Buzzer teilen (Share.h): the people at this buzzer, 1 while the option
    // is off or the buzzer plays alone.
    uint8_t people() const { return _round.share && !_teacher ? _people : 1; }
    // Up and Down set the number of people now: between rounds, while the
    // bridge asks for it and not for the name.
    bool peopleOpen(uint32_t now) const {
        return _state == State::Member && !_teacher && !_direct && _round.known &&
               _round.shareAsk && _round.type == RoundType::Idle && share::canShare(_number) &&
               !namingOpen(now);
    }
    uint32_t peopleMs() const { return _peopleMs; }  // the last change (millis())
    // The people answer one after the other in this round.
    bool sharing() const {
        return !_direct && _round.known && people() > 1 &&
               share::perPerson(_round.type, _round.tilt);
    }
    // The person whose turn it is, 1-4.
    uint8_t person() const { return (uint8_t)(_seat + 1); }
    // Its answer is in and shows before the buzzer passes on.
    bool passing() const { return _passAt != 0; }
    uint32_t passingMs(uint32_t now) const {  // since when
        return passing() ? kSharePassMs - (uint32_t)(_passAt - now) : 0;
    }
    // The person whose answer the centre key takes back when held, 0 = none.
    uint8_t backPerson() const {
        return sharing() && _round.phase == Phase::Open ? (uint8_t)(_backSeat() + 1) : 0;
    }
    // The answer of person 1-4 as it went out, kNoValue = none yet.
    uint8_t personValue(uint8_t person) const {
        if (person < 1 || person > share::kMaxPeople) return kNoValue;
        const uint8_t i = (uint8_t)(person - 1);
        if (i == _seat) return _reported ? _val : kNoValue;
        return _seats[i].reported ? _seats[i].val : kNoValue;
    }
    bool personConfirmed(uint8_t person) const {
        const uint8_t i = (uint8_t)(person - 1);
        return i == _seat ? _confirmed : i < share::kMaxPeople && _seats[i].confirmed;
    }
    // Every person's answer is in and none of them waits for its turn.
    bool everyoneIn() const {
        for (uint8_t i = 1; i <= people(); i++)
            if (personValue(i) == kNoValue) return false;
        return _passAt == 0;
    }

    bool namingOpen(uint32_t now) const {
        return !_teacher && _state == State::Member && loginOpen(now) &&
               (askOpen(now) || (askAnonOpen(now) && _naming == Naming::Anonymous)) &&
               !(_round.known && _round.type != RoundType::Idle);
    }

    // The hub asks this device to join its session (fleet op `join`), as an
    // invite would with a press.
    void joinFromHub(uint16_t session, uint8_t channel, uint32_t now) {
        if (_state != State::Normal || !_canJoin || session == 0 || channel < kMinChannel ||
            channel > kMaxChannel)
            return;
        _joinSession(session, channel, room::kNone, /*pressed=*/false, now);
    }

    // From another session to this one (fleet op Move, owner 2026-12-10): a
    // device outside a session joins it at once; one in another session says
    // goodbye there and restarts into this one, which admits it as a device
    // back after its restart.
    void moveFromHub(uint16_t session, uint8_t channel, uint32_t now) {
        if (session == 0 || channel < kMinChannel || channel > kMaxChannel) return;
        if (_state == State::Normal) return joinFromHub(session, channel, now);
        if (_state == State::Leaving || session == _session) return;
        sayBye(false);
        if (_io.storeSession) _io.storeSession(session, channel);
        if (_io.storeNaming) _io.storeNaming(Naming::None);
        if (_io.storePeople) _io.storePeople(1);
        _state = State::Leaving;
        _deadline = now + kLeaveRestartDelayMs;
    }

    // Owner (2026-12-10): a member says goodbye, so the bridge knows at once.
    // off: switched off (power key, fleet `off`); it keeps its session and
    // comes back with it when switched on. Else it leaves with the leave
    // combination. kByeRepeats statuses at once: the device is gone next.
    void sayBye(bool off) {
        if (_state != State::Member) return;
        for (uint8_t i = 0; i < kByeRepeats; i++) _sendStatus(0, off ? kByeOff : kByeLeave);
    }

    // The hub makes this device play anonymously (fleet op `anonymous`).
    // Only the device's own press makes it visible again (namingOpen).
    void makeAnonymous(uint32_t now) {
        if (_state == State::Member) _setNaming(Naming::Anonymous, now);
    }

    // The hub sets the key mapping of this device (fleet op `lage`), above
    // every round's hold; Unknown hands it back to the rounds.
    void setLageOverride(Lage l) {
        if (l == _lageOverride) return;
        _lageOverride = l;
        // The reported orientation changes also when the key mapping stays.
        if (_state == State::Member) _sendStatus(0);
    }
    Lage lageOverride() const { return _lageOverride; }

    // The answer review shows (owner, 2026-11-10): the console released it
    // (link `game review`), the centre key is held, and the device takes no
    // input: no round is open and it has no answer turn.
    // Not while an orientation waits for Enter (owner, 2026-11-28: then the
    // centre key does nothing else).
    bool reviewShown() const {
        return _state == State::Member && _round.review && people() == 1 &&
               _down[(uint8_t)Key::Enter] && lageOffer() == Lage::Unknown &&
               !(_round.type != RoundType::Idle && _round.phase == Phase::Open) && !answeringMe();
    }
    // The questions in the review since the join, the newest kColumnValues;
    // i = 0 is the oldest.
    uint8_t reviewCount() const { return _reviewCount; }
    Outcome reviewOutcome(uint8_t i) const { return _reviewLog[i]; }

    // The accepted orientation (reported in status frames), Unknown until one is.
    Lage lage() const { return _lage.accepted(); }
    // The orientation that waits for Enter, else Unknown: only while the
    // console asks for a choice (hold waehlen, owner 2026-12-07), the device
    // stands in an allowed orientation whose key mapping differs from the one
    // in use. Liegend keeps the mapping in use; the change animation and a
    // tilt round offer nothing.
    Lage lageOffer() const {
        if (_state != State::Member || _anim.on || _lageOverride != Lage::Unknown)
            return Lage::Unknown;
        if (!_round.known || _round.hold != Hold::Waehlen || _round.tilt) return Lage::Unknown;
        Lage a = _lage.accepted();
        if (a == Lage::Unknown || a == Lage::Liegend || !_allowed(a)) return Lage::Unknown;
        if (lageRotation(a) == lageRotation(_shown)) return Lage::Unknown;
        return a;
    }
    // The orientation whose key mapping applies now: during the change
    // animation already the new one.
    Lage inputLage() const { return _anim.on ? _anim.to : _shown; }

    // The console asks for an orientation (a required hold), also between
    // rounds; not in a closed round, which shows its result.
    bool lageRequested() const {
        return _state == State::Member && _round.known && _lageOverride == Lage::Unknown &&
               requiredLage(_round.hold) != Lage::Unknown &&
               !(_round.type != RoundType::Idle && _round.phase == Phase::Closed);
    }
    // The device stands in an orientation that meets the request.
    bool lageFulfilled() const {
        Lage a = _lage.accepted();
        return lageRequested() && a != Lage::Unknown &&
               (fitMask(_round.hold, _round.allow) & lageBit(a)) != 0;
    }
    // When the device last came to meet a request it did not meet before.
    uint32_t fulfilledMs() const { return _fulfilledMs; }
    bool fulfilledSeen() const { return _fulfilledSeen; }
    // The device came to meet a request between rounds and Enter was not
    // pressed since (owner, 2026-12-11, LightWitch #575: Enter pulses to
    // confirm the turn).
    bool turnConfirmShown() const {
        return _turnConfirm && !_direct && _round.known && _round.type == RoundType::Idle &&
               lageFulfilled();
    }
    // The physical key pressed within the last kGlowMs in a session, outside
    // direct mode; Key::None otherwise (owner, 2026-11-14, "Aufglimmen").
    Key glowKey(uint32_t now) const {
        if (_state != State::Member || _direct || _glowKey == Key::None) return Key::None;
        return now - _glowAt < kGlowMs ? _glowKey : Key::None;
    }

    // How long the centre key has been held toward taking an answer back, 0
    // when it is not held cleanly.
    uint32_t enterHeldMs(uint32_t now) const {
        if (!_down[(uint8_t)Key::Enter] || !_enterClean || _enterHoldDone) return 0;
        return now - _enterAt;
    }
    // A hold that does something when it is full (owner, 2026-12-07: a hold
    // shows at once how far it is; 2026-12-15: every hold): BUZZ + centre
    // key toward leaving the session, the centre key taking an answer back,
    // or a key of the teacher device toward its hold. need 0 when none runs.
    struct HoldView {
        uint32_t heldMs;
        uint32_t needMs;
    };
    HoldView holdView(uint32_t now) const {
        if (_state != State::Member) return {0, 0};
        const uint8_t bz = (uint8_t)Key::Buzz, en = (uint8_t)Key::Enter;
        if (_down[bz] && _down[en] && !_comboBlocked()) return {now - _comboSince(), kLeaveComboMs};
        if (_down[(uint8_t)Key::Enter] && _enterClean && !_enterHoldDone &&
            lageOffer() == Lage::Unknown && !locked() && releasable(_enterAt))
            return {now - _enterAt, kReleaseHoldMs};
        if (_teacher && _teacherDown != Key::None && !_teacherHeld)
            return {now - _teacherDownAt, kTeacherHoldMs};
        return {0, 0};
    }
    // When the last hold went off (release or teacher command), 0 = none yet.
    uint32_t holdDoneMs() const { return _holdDoneMs; }
    const LageAnim& lageAnim() const { return _anim; }
    uint8_t pressCount() const { return _logCount; }
    const Press& press(uint8_t i) const { return _log[i]; }

    // The round requires another orientation: keys do nothing, nothing is
    // reported (announced and open; a closed round shows its result). An
    // unknown orientation and direct mode never lock. A pause locks as well.
    bool locked() const {
        if (!_direct && _round.paused) return true;
        if (_direct || !_round.known || _round.type == RoundType::Idle ||
            _round.phase == Phase::Closed)
            return false;
        Lage a = _lage.accepted();
        return lageRequested() && a != Lage::Unknown && !lageFulfilled();
    }

    // Whether key k accepts input at moment ms (round format v0: free keys in
    // phase open, after the announced start).
    bool keyFree(Key k, uint32_t ms) const {
        if (!_round.known || _round.type == RoundType::Idle || _round.phase != Phase::Open)
            return false;
        if ((uint8_t)k >= kKeySlots || !(_round.keyMask & (1u << (uint8_t)k))) return false;
        return _round.startKnown && (int32_t)(ms - _round.startMs) >= 0;
    }

    // A scale with tilt as the source, open and started: the device feeds
    // the accelerometer through onTilt.
    bool tiltOpen(uint32_t now) const {
        return _state == State::Member && !_direct && _round.known &&
               _round.type == RoundType::Scale && _round.tilt && _round.phase == Phase::Open &&
               _round.startKnown && (int32_t)(now - _round.startMs) >= 0 && !locked();
    }

    // One accelerometer reading (g) while tiltOpen(): a new step goes out at
    // once, then at most once per kTiltReportMs, always the newest.
    void onTilt(float x, float y, uint32_t now) {
        if (!tiltOpen(now) || _round.max < _round.min) return;
        int step = _tilt.feed(x, y, now, (uint8_t)(_round.max - _round.min + 1));
        if (step < 0) return;
        uint8_t v = (uint8_t)(_round.min + step);
        if (v == _val) return;
        uint32_t since = now - _lastSendMs;
        _setValue(v, now, now, _reported && since < kTiltReportMs ? kTiltReportMs - since : 0);
    }

#ifdef BOARD_BUZZERBOARD
    // Direct mode with tilt (link `game tilt`): the device feeds the
    // accelerometer through onDirectTilt. Only the Buzzerboard has one.
    bool directTiltOn() const { return _state == State::Member && _direct && _directTilt.on(); }

    // One accelerometer reading (g, all three axes) while directTiltOn():
    // a report goes out once (QuizTilt) when DirectTilt says so.
    void onDirectTilt(float x, float y, float z, uint32_t now) {
        int8_t tx, ty;
        if (!directTiltOn() || !_directTilt.sample(x, y, z, _reportedLage(), now, tx, ty)) return;
        QuizTiltMsg m{};
        _fillHeader(m.h, kMsgQuizTilt);
        m.session = _session;
        m.x = tx;
        m.y = ty;
        _send(&m, sizeof(m));
    }
#endif

    // A letgo round (owner, 2026-11-10): before the start the buzzer held
    // is kLetgoHolding, let go kLetgoOff; a device that holds at the start
    // reports kLetgoReleased with the moment it lets go, once.
    bool letgoRound() const { return _round.known && _round.type == RoundType::Letgo; }
    // The start of the round has come at moment ms (closed counts as started).
    bool started(uint32_t ms) const {
        return _round.phase == Phase::Closed || (_round.phase == Phase::Open && _round.startKnown &&
                                                 (int32_t)(ms - _round.startMs) >= 0);
    }

    // Before the announced race start: open, start known, start in the future.
    bool beforeStart(uint32_t now) const {
        return _round.known && _round.phase == Phase::Open && _round.startKnown &&
               (int32_t)(now - _round.startMs) < 0;
    }

    // ── Scenes and direct mode ───────────────────────────────────────────────
    // The logical key of the own answer (a once or pick rule, or the race
    // answer key), Key::None without one.
    Key ownKey() const {
        if (_val == kNoValue) return Key::None;
        InputRule r = _answerGiven ? turnRule(_round.keyMask) : _rule;
        if (r.mode != InputMode::Once && r.mode != InputMode::Pick) return Key::None;
        for (Key k : kLitKeys)
            if (r.valueOf(k) == _val) return k;
        return Key::None;
    }

    // The device's state for the round's display rules: announced; right or
    // wrong (a choice with `correct` and an own answer, not anonymous; the
    // race winner as rated); turn (the race device that answers); closed;
    // chosen (an input given: a counter with a confirm key once logged in; a
    // round of presses for kPressShownMs after each own press); open.
    ShowState showState(uint32_t now) const {
        const Round& r = _round;
        if (r.phase == Phase::Announced) return ShowState::Announced;
        if (r.type == RoundType::Race && r.winner != 0 && r.winner == _number)
            return r.winnerWrong ? ShowState::Wrong : ShowState::Right;
        Key own = ownKey();
        if (r.type == RoundType::Choice && r.phase == Phase::Closed && r.correct != 0 &&
            !r.anonymous && own != Key::None)
            return rightAnswer(r.correct, r.multi, choiceAnswer(own)) ? ShowState::Right
                                                                      : ShowState::Wrong;
        if (answeringMe()) return ShowState::Turn;
        if (r.phase == Phase::Closed) return ShowState::Closed;
        if (_rule.mode == InputMode::Log)
            return _pressShown && now - _pressShownMs < kPressShownMs ? ShowState::Chosen
                                                                      : ShowState::Open;
        bool given = _val != kNoValue && !(confirmEnter() && !_reported);
        return given ? ShowState::Chosen : ShowState::Open;
    }

    // The round's display rules for the device's state (QuizShow), or
    // nullptr for the house style.
    const ShowLayer* showLayers(uint8_t& count, uint32_t now) const {
        count = 0;
        if (!_showKnown || !_round.known || _show.roundId != _round.id ||
            _round.type == RoundType::Idle)
            return nullptr;
        uint8_t st = (uint8_t)showState(now), from = 0;
        for (uint8_t s = 0; s < st; s++) from = (uint8_t)(from + _show.count[s]);
        count = _show.count[st];
        return count ? &_show.layers[from] : nullptr;
    }

    // The answer keys' LED colours of the session (QuizKeyColors), in the
    // order up, right, down, left, enter. set false: the built-in colours
    // (GameRender.h directionRgb()); a new session starts with them.
    struct KeyColors {
        bool set = false;
        Rgb rgb[kKeyColorCount] = {};
    };
    const KeyColors& keyColors() const { return _keyColors; }

    // The colour of value idx (0 = min) of the running scale: the round's
    // own colour once its QuizPalette arrived, else the default colour
    // (scaleDefaultRgb()).
    Rgb scaleColor(uint8_t idx) const {
        uint8_t steps = _round.max >= _round.min ? (uint8_t)(_round.max - _round.min + 1) : 1;
        if ((_round.look & kScaleOwnColors) && _paletteKnown && _palette.roundId == _round.id &&
            idx < _palette.count)
            return {_palette.rgb[idx][0], _palette.rgb[idx][1], _palette.rgb[idx][2]};
        return scaleDefaultRgb(_round.min == 0, steps, idx);
    }

    // The scene look at rest (QuizScene): no round other than idle runs.
    bool lookShown() const {
        return _lookCount > 0 && _round.known && _round.type == RoundType::Idle;
    }
    const ShowLayer* look() const { return _look; }
    uint8_t lookCount() const { return _lookCount; }

    // A flash (QuizEffect) shows now, in flashRgb().
    bool flashOn(uint32_t now) const { return _flashMs != 0 && now - _flashAt < _flashMs; }
    Rgb flashRgb() const { return {_flashRgb[0], _flashRgb[1], _flashRgb[2]}; }

    // Direct mode (QuizDirect): the device shows only the pixels of QuizLeds
    // (kDirectPixels, in QuizLedsMsg order).
    bool direct() const { return _direct; }
    const uint8_t* directPixels() const { return &_pixels[0][0]; }
    // The beat of direct mode (QuizLocal), and how far the hold's column is
    // at now: 0 to columnCount * 256 (1/256 LED) while it fills, kHoldDone
    // while it shows full, kHoldNone otherwise.
    const Beat& beat() const { return _beat; }
    static constexpr uint16_t kHoldNone = 0xFFFF;
    static constexpr uint16_t kHoldDone = 0xFFFE;
    uint16_t holdFill(uint32_t now, uint8_t columnCount) const {
        if (!_direct || _holdKey >= kKeySlots || !_down[_holdKey]) return kHoldNone;
        uint32_t held = now - _downAt[_holdKey];
        if ((int32_t)held < 0) held = 0;
        if (held < _holdMs) return (uint16_t)((uint32_t)columnCount * 256u * held / _holdMs);
        return held < _holdMs + kHoldDoneMs ? kHoldDone : kHoldNone;
    }
    Rgb holdRgb() const { return {_holdRgb[0], _holdRgb[1], _holdRgb[2]}; }
    // The hold's length in ms (QuizLocal), 0 = none.
    uint16_t holdMs() const { return _holdKey < kKeySlots ? _holdMs : 0; }

    // Choice answer for a logical key: up 1, right 2, down 3, left 4 (gateway
    // protocol v0, "Erlaubte Tasten"), enter 5 (owner, 2026-11-10); 0 for
    // other keys.
    static uint8_t choiceAnswer(Key k) {
        switch (k) {
            case Key::Enter:
                return 5;
            case Key::Up:
                return 1;
            case Key::Right:
                return 2;
            case Key::Down:
                return 3;
            case Key::Left:
                return 4;
            default:
                return 0;
        }
    }

   private:
    Io _io;
    uint8_t _mac[6] = {};
    State _state = State::Normal;
    bool _canJoin = false;
    uint16_t _number = 0;  // 0 = none
    uint16_t _msgId = 0;

    // Invites seen in normal operation.
    Invite _invites[kInvites] = {};
    uint16_t _teacherRoom = 0;      // see setTeacher
    uint32_t _teacherWaitFrom = 0;  // teacher without a room: the first invite, 0 = none
    uint8_t _roomColor = room::kNone;
    uint32_t _roomFlashAt = 0;

    // Session.
    uint16_t _session = 0;
    uint8_t _sessionChannel = 0;  // stored session channel
    uint8_t _channel = 0;         // tuned channel
    uint32_t _deadline = 0;
    uint32_t _joinStart = 0;
    uint32_t _nextJoinAt = 0;
    uint8_t _joinFlags = 0;
    uint32_t _admittedAt = 0;
    uint32_t _lastGatewayMs = 0;
    int8_t _lastRssi = 0;
    uint32_t _loginOpenUntil = 0;
    uint32_t _askUntil = 0;
    uint32_t _askAnonUntil = 0;
    Lage _lageOverride = Lage::Unknown;  // set from the hub, Unknown = the round decides
    uint32_t _nextStatusAt = 0;
    uint8_t _help = 0;  // running number of the last help mark, 0 = none (#603)
    // The settings report in the last status and when it went (tick's now).
    static constexpr uint32_t kSettingsGapMs = 1000;
    fleet::SettingsReport _settingsSent{};
    uint32_t _settingsSentAt = 0;
    uint32_t _tickNow = 0;
    uint8_t _raisePlace = 0;       // Melden: the place in line of the last echo
    uint8_t _lastVote = kNoValue;  // votes round: answer of the newest vote
    uint32_t _votesFullMs = 0;     // votes round: a direction met a full hand
    uint32_t _helpAt = 0;
    uint8_t _helpRepeats = 0;
    uint32_t _helpNextAt = 0;
    uint8_t _pendingChannel = 0;
    uint32_t _switchAt = 0;
    bool _searching = false;
    uint32_t _searchNextAt = 0;
    Naming _naming = Naming::None;
    uint32_t _namingMs = 0;

    // Answer review, oldest first; RAM only.
    Outcome _reviewLog[kColumnValues] = {};
    uint8_t _reviewCount = 0;

    // Round and own value.
    Round _round;
    InputRule _rule;        // from the round: its QuizRules frame, else presetRule of its type
    QuizRulesMsg _rules{};  // the last QuizRules frame
    bool _rulesKnown = false;
    bool _markKnown = false;  // the last QuizMarks covered this device
#ifdef BOARD_BUZZERBOARD
    uint8_t _soundSeq = 0;  // the last QuizSound played, 0 = none
#endif
    uint16_t _markRound = 0;  // the round of _mark
    uint8_t _mark = kNoMark;
    QuizLook _avatarLook{};         // the last QuizLooks entry of this device
    bool _avatarLookKnown = false;  // _avatarLook is set
    uint16_t _avatarLookRound = 0;  // the round of _avatarLook
    uint32_t _avatarTakenMs = 0;
    QuizLook _ownLook{};  // the last own look (kLookOwn) of the session
    bool _ownLookKnown = false;
    uint8_t _val = kNoValue;
    uint8_t _vseq = 0;
    uint32_t _inputMs = 0;  // moment of the last input (millis())
    bool _confirmed = false;
    uint32_t _confirmedMs = 0;
    bool _reported = false;     // the value went out at least once
    bool _answerGiven = false;  // race: this device answered with an answer key
    bool _teacher = false;
    Key _teacherDown = Key::None;  // the key held now
    uint32_t _teacherDownAt = 0;
    bool _teacherHeld = false;  // its hold went out
    uint8_t _teacherSeq = 0;
    uint8_t _teacherKey = 0, _teacherLeft = 0;
    bool _teacherHold = false;
    uint32_t _teacherNextAt = 0;
    uint32_t _teacherPressMs = 0;
    bool _peeked = false;  // anonymous result shown on Enter (kPeekMs)
    uint32_t _peekMs = 0;
    bool _sendArmed = false;
    uint32_t _nextSendAt = 0;
    uint32_t _lastSendMs = 0;  // the last report sent
    TiltFilter _tilt;
    uint32_t _retryMs = 0;

    uint8_t _valLage = 0;  // Lage of the last input

    // Buzzer teilen: the people at this buzzer as set at it, whose turn it is
    // (0-3; its answer is _val), who answered last (kNoSeat = nobody), when
    // the buzzer passes on (0 = not), and the answers of the others.
    struct Seat {
        uint8_t val = kNoValue;
        uint8_t vseq = 0;
        uint8_t lage = 0;
        uint8_t lastVote = kNoValue;
        bool confirmed = false;
        bool reported = false;
        bool sendArmed = false;
        uint32_t inputMs = 0;
        uint32_t confirmedMs = 0;
        uint32_t nextSendAt = 0;
        uint32_t retryMs = 0;
    };
    static constexpr uint8_t kNoSeat = 0xFF;
    Seat _seats[share::kMaxPeople];
    uint8_t _people = 1;
    uint32_t _peopleMs = 0;
    uint32_t _shareOffAt = 0;
    uint8_t _seat = 0;
    uint8_t _lastSeat = kNoSeat;
    uint32_t _passAt = 0;
    // Move round: unacknowledged presses, oldest first.
    Press _log[kKeyLogDepth] = {};
    uint8_t _logCount = 0;
    uint8_t _kseq = 0;
    // The last own press, for the state `chosen` of a scene round of presses.
    bool _pressShown = false;
    uint32_t _pressShownMs = 0;
    uint32_t _nextKeysAt = 0;
    uint32_t _keysRetryMs = 0;
    uint16_t _again = 0;  // values and key presses sent again, since the start

    // Orientation.
    LageFilter _lage;
    Lage _shown = Lage::Unknown;
    Lage _chosen = Lage::Unknown;  // the mapping to show: Enter, hold auto or a required hold
    LageAnim _anim;
    bool _lageMissed = false;     // a request was open and not met
    bool _fulfilledSeen = false;  // _fulfilledMs is set
    uint32_t _fulfilledMs = 0;
    bool _turnConfirm = false;  // met between rounds after it was not; Enter not pressed yet
    // Aufglimmen: the last key pressed in a session and when (kGlowMs).
    Key _glowKey = Key::None;
    uint32_t _glowAt = 0;
    // Live view (QuizLive): what went out last.
    bool _liveSent = false;
    uint16_t _liveKeys = 0;
    uint8_t _liveLage = 0, _livePose = 0;
    uint8_t _liveRepeats = 0;  // repeats of the last live view still to send
    uint32_t _liveRepeatAt = 0;

    // Scenes and direct mode.
    QuizShowMsg _show{};  // the last QuizShow frame
    bool _showKnown = false;
    QuizPaletteMsg _palette{};  // the last QuizPalette frame
    bool _paletteKnown = false;
    KeyColors _keyColors{};  // the last QuizKeyColors frame of the session
    ShowLayer _look[kShowLayersMax] = {};
    uint8_t _lookCount = 0;
    bool _lookKnown = false;  // _lookGen holds the newest look taken
    uint16_t _lookGen = 0;
    uint8_t _flashSeq = 0;
    uint8_t _flashRgb[3] = {};
    uint16_t _flashMs = 0;
    uint32_t _flashAt = 0;
    bool _direct = false;
    uint32_t _directSeenMs = 0;  // the last QuizDirect that listed this device
    uint8_t _pixels[kDirectPixels][3] = {};
    QuizRawEvent _raw[kRawDepth] = {};  // the newest raw events, oldest first
    uint8_t _rawCount = 0, _rawSeq = 0, _rawLeft = 0;
    uint32_t _rawNextAt = 0;
    Beat _beat;
#ifdef BOARD_BUZZERBOARD
    DirectTilt _directTilt;
#endif
    // Counting (QuizLocal list entry counting): on, a report time runs, the
    // presses counted since the last report, the buzz key is down from a
    // press that did not go out.
    bool _counting = false;
    bool _countRun = false;
    uint8_t _countN = 0;
    bool _countHidden = false;
    uint32_t _countAt = 0;          // the next report time
    uint8_t _holdKey = kNoHoldKey;  // Key of the hold (QuizLocal), kNoHoldKey = none
    uint16_t _holdMs = 0;
    uint8_t _holdRgb[3] = {};

    // Key state for the leave combination.
    bool _down[11] = {};
    uint32_t _downAt[11] = {};
    Key _repeatKey = Key::None;  // the last key pressed, for the scale repeat
    uint32_t _repeatAt = 0;
    uint32_t _comboFrom = 0;  // the leave combination counts from here on
    // The centre key: pressed at, no direction key held during the press,
    // its hold took an answer back.
    uint32_t _enterAt = 0;
    bool _enterClean = false;
    bool _enterHoldDone = false;
    uint32_t _holdDoneMs = 0;

    uint32_t _rand(uint32_t lo, uint32_t hi) {
        return _io.randomRange ? _io.randomRange(lo, hi) : lo;
    }

    void _tune(uint8_t ch) {
        _channel = ch;
        if (_io.setChannel) _io.setChannel(ch);
    }

    void _persistSession() {
        if (_state != State::Member) return;
        if (_io.storeSession) _io.storeSession(_session, _sessionChannel);
        if (_io.storeNaming) _io.storeNaming(_naming);
    }

    void _onInviteNormal(const uint8_t* d, size_t len, int8_t rssi, uint32_t now) {
        QuizInviteMsg m;
        if (!decodeFrame(d, len, kMsgQuizInvite, m)) return;
        if (m.h.fleet != 0 && m.h.fleet != kDeviceFleet) return;
        if (m.session == 0 || m.channel < kMinChannel || m.channel > kMaxChannel) return;
        Invite* e = nullptr;
        Invite* spare = nullptr;
        for (Invite& x : _invites) {
            if (x.used && x.session == m.session) {
                e = &x;
                break;
            }
            if (!spare || (spare->used && (!x.used || (int32_t)(x.at - spare->at) < 0))) spare = &x;
        }
        bool fresh = e && now - e->at < kInviteCollectMs;
        if (!e) {
            e = spare;
            memset(e, 0, sizeof(*e));
            e->used = true;
            e->session = m.session;
        }
        e->channel = m.channel;
        e->color = m.color;
        e->room = m.room;
        e->rssi = fresh ? (int8_t)((e->rssi * 3 + rssi) / 4) : rssi;
        e->at = now;
        if (m.h.hops == 0) e->directAt = now;
        if (!_teacher || !_canJoin) return;
        if (_teacherRoom) {
            if (m.room == _teacherRoom) _joinSession(m.session, m.channel, m.color, true, now);
        } else if (!_teacherWaitFrom) {
            _teacherWaitFrom = now;
        }
    }

    // A teacher device without a room joins the nearest room once the
    // invites had kInviteCollectMs to come in.
    void _serviceTeacherJoin(uint32_t now) {
        if (!_teacherWaitFrom || now - _teacherWaitFrom < kInviteCollectMs) return;
        _teacherWaitFrom = 0;
        if (_teacher && !_teacherRoom && _canJoin) _joinFromInvite(now);
    }

    // A buzz press (or a teacher device without a room): the nearest room.
    void _joinFromInvite(uint32_t now, bool pressed = true) {
        const Invite* b = bestInvite(now);
        if (b) _joinSession(b->session, b->channel, b->color, pressed, now);
    }

    void _joinSession(uint16_t session, uint8_t channel, uint8_t color, bool pressed,
                      uint32_t now) {
        if (_io.enterQuiet) _io.enterQuiet();
        _session = session;
        _sessionChannel = channel;
        _roomColor = room::valid(color) ? color : room::kNone;
        _roomFlashAt = 0;
        _teacherWaitFrom = 0;
        memset(_invites, 0, sizeof(_invites));
        _naming = Naming::None;
        _reviewCount = 0;
        _keyColors = KeyColors{};
        _tune(channel);
        _lastGatewayMs = now;
        _startJoin(pressed, /*rejoin=*/false, now);
    }

    void _startJoin(bool pressed, bool rejoin, uint32_t now) {
        _state = State::Joining;
        _joinStart = now;
        _joinFlags = kStatusJoin | (pressed ? kStatusPressed : 0) | (rejoin ? kStatusRejoin : 0);
        _sendStatus(_joinFlags);
        _nextJoinAt = now + _rand(kJoinRepeatMinMs, kJoinRepeatMaxMs);
    }

    void _followChannel(uint8_t ch) {
        if (ch < kMinChannel || ch > kMaxChannel) return;
        if (ch != _channel) _tune(ch);
        if (ch != _sessionChannel) {
            _sessionChannel = ch;
            _persistSession();
        }
    }

    void _gatewayHeard(uint8_t type, int8_t rssi, uint32_t now) {
        _lastGatewayMs = now;
        _lastRssi = rssi;
        if (_searching) {
            _searching = false;
            // An invite names the session channel itself (see _followChannel);
            // any other bridge frame is sent on it.
            if (type != kMsgQuizInvite) _followChannel(_channel);
        }
    }

    void _onAdmit(const uint8_t* d, size_t len, uint32_t now) {
        QuizAdmitMsg m;
        if (!decodeFrame(d, len, kMsgQuizAdmit, m)) return;
        if (memcmp(m.mac, _mac, 6) != 0) return;
        if (m.number < 1 || m.number > kMaxNumber) return;
        if (m.number != _number) {
            _number = m.number;
            if (_io.storeNumber) _io.storeNumber(_number);
        }
        if (room::valid(m.color)) _roomColor = m.color;
        if (_state == State::Joining) {
            _state = State::Member;
            _admittedAt = now;
            _round = Round{};
            _shareOffAt = now;
            _resetValue();
            _markKnown = false;
            _avatarLookKnown = false;
            _avatarTakenMs = 0;
            _ownLookKnown = false;
            _persistSession();
        }
        _sendStatus(0);
        _nextStatusAt = now + _statusInterval();
    }

    void _onState(const uint8_t* d, size_t len, uint32_t now) {
        QuizStateMsg m;
        if (!decodeFrame(d, len, kMsgQuizState, m)) return;
        if (m.roundType >= kRoundTypeCount || m.phase >= kPhaseCount ||
            (m.hold & kHoldModeMask) >= kHoldCount)
            return;
        // The bridge sends only its current state, in order over one hop, so
        // any frame that differs from the applied state is the newer one. A
        // stateSeq that did not move forward means the bridge restarted and
        // the console resent the round: the bridge's round clock restarted too.
        bool newRound = !_round.known || m.roundId != _round.id;
        bool differs = newRound || !_sameState(m);
        bool restarted = differs && !newRound && !seq16Newer(m.stateSeq, _round.seq);
        if (differs) {
            if (newRound) {
                const bool share = _round.share;
                _round = Round{};
                _round.share = share;  // a change shows below (_onShare)
                _resetValue();
                if (_markRound != m.roundId) _markKnown = false;
            }
            // A round other than idle ends the scene look; a restarted
            // bridge holds no look.
            if ((newRound && m.roundType != (uint8_t)RoundType::Idle) || restarted) {
                _lookCount = 0;
                _lookKnown = false;
            }
            // A round other than idle ends the wait for the turn's confirmation.
            if (m.roundType != (uint8_t)RoundType::Idle) _turnConfirm = false;
            if (restarted) {
                // The new bridge holds no values yet: report the own one again.
                _round.startKnown = false;
                auto again = [&] {
                    if (_val == kNoValue) return;
                    _confirmed = false;
                    _sendArmed = true;
                    _retryMs = 0;
                    _nextSendAt = now + _rand(kRetryMinMs, kRetryMaxMs);
                };
                again();
                _otherSeats(again);
                if (_logCount > 0) {
                    _keysRetryMs = 0;
                    _nextKeysAt = now + _rand(kRetryMinMs, kRetryMaxMs);
                }
            }
            _round.known = true;
            _round.id = m.roundId;
            _round.seq = m.stateSeq;
            _round.type = (RoundType)m.roundType;
            if ((Phase)m.phase == Phase::Closed && _round.phase != Phase::Closed)
                _round.closedMs = now;
            _round.phase = (Phase)m.phase;
            _round.keyMask = m.keyMask;
            memcpy(_round.keyColor, m.keyColor, sizeof(_round.keyColor));
            _round.min = m.scaleMin;
            _round.max = m.scaleMax;
            _round.look = m.scaleLook;
            bool winnerWrong = (m.h.flags & kStateWinnerWrong) != 0;
            const bool multi = (m.flags2 & kState2Multi) != 0;
            if (m.winner != _round.winner || m.correct != _round.correct || multi != _round.multi ||
                winnerWrong != _round.winnerWrong)
                _round.resultMs = now;
            _round.winner = m.winner;
            _round.correct = m.correct;
            _round.multi = multi;
            _round.winnerWrong = winnerWrong;
            _round.hold = (Hold)(m.hold & kHoldModeMask);
            _round.allow = (uint8_t)(m.hold >> 4);
            _round.firstOnly = (m.h.flags & kStateFirstOnly) != 0;
            _round.rainbow = (m.h.flags & kStateRainbow) != 0;
            _round.anonymous = (m.h.flags & kStateAnonymous) != 0;
            bool ended = (m.h.flags & kStateEnded) != 0;
            if (ended && !_round.ended) _round.endedMs = now;
            _round.ended = ended;
            _round.tilt = (m.h.flags & kStateTilt) != 0;
            _round.hasStart = (m.h.flags & kStateStart) != 0;
            _round.review = (m.h.flags & kStateReview) != 0;
            _round.raise = (m.flags2 & kState2Raise) != 0 && _round.type == RoundType::Race;
            // The bridge's round clock stood still: taken anew.
            const bool paused = (m.flags2 & kState2Pause) != 0;
            if (paused != _round.paused) _round.startKnown = _round.deadlineKnown = false;
            _round.paused = paused;
            _round.shareAsk = (m.flags2 & kState2ShareAsk) != 0;
            _onShare((m.flags2 & kState2Share) != 0, now);
            _applyRule();
            if (m.turn != _round.answering || m.turnMs != _round.answerMs) {
                _round.answering = m.turn;
                _round.answerMs = m.turnMs;
                _round.turnSeenMs = now;
                _round.deadlineKnown = false;
                _answerGiven = false;
                // Melden: called on, the hand goes down (the bridge holds no
                // value for it any more).
                if (_round.raise && _number != 0 && m.turn == _number && _val != kNoValue) {
                    _val = kNoValue;
                    _confirmed = false;
                    _sendArmed = false;
                    _raisePlace = 0;
                }
            }
            // Fest: the orientation at the moment the round opens stays.
            if (_fixesLage() && !_round.fixedKnown && _round.type != RoundType::Idle &&
                _round.phase == Phase::Open) {
                _round.fixed = _chosen;
                _round.fixedKnown = true;
            }
        }
        _round.tones = tonesOf(m.flags2);
        // Local round start = receive time - openOffsetMs; keep the smallest,
        // since every delay only makes it larger (gateway protocol v0).
        if (m.roundType != (uint8_t)RoundType::Idle && m.phase != (uint8_t)Phase::Announced) {
            uint32_t cand = now - (uint32_t)m.openOffsetMs;
            if (!_round.startKnown || (int32_t)(cand - _round.startMs) < 0) {
                _round.startMs = cand;
                _round.startKnown = true;
            }
        }
        // Answer time: local end = receive time + time left; keep the
        // earliest, as for the round start.
        if (_round.answerMs != 0) {
            uint32_t end = now + m.turnLeftMs;
            if (!_round.deadlineKnown || (int32_t)(end - _round.deadline) < 0) {
                _round.deadline = end;
                _round.deadlineKnown = true;
            }
        }
        // Direct mode: the device takes no part in the round.
        if (_direct) return _noteOutcome();
        // A buzzer already held when a letgo round comes holds.
        if (newRound && letgoRound() && _down[(uint8_t)Key::Buzz]) _letgoKey(true, now, now);
        _applyEcho(m, _ownNumber(), now);
        _otherSeats([&] { _applyEcho(m, _ownNumber(), now); });
        _noteOutcome();
    }

    // The entry of number n (this device, or a person at it) in the bridge's
    // echo.
    void _applyEcho(const QuizStateMsg& m, uint16_t n, uint32_t now) {
        if (n == 0 || n < m.echoFirst || n >= m.echoFirst + m.echoCount) return;
        uint8_t echo = m.echo[n - m.echoFirst];
        if (_rule.mode == InputMode::Log) {
            // The last press the bridge passed on.
            if (echo == kNoKeySeq || _logCount == 0) return;
            uint8_t keep = 0;
            for (uint8_t i = 0; i < _logCount; i++)
                if (seq8Newer(_log[i].kseq, echo)) _log[keep++] = _log[i];
            _logCount = keep;
            if (_logCount == 0) _keysRetryMs = 0;
            return;
        }
        // The bridge holds this device's race answer (kEchoAnswer): after a
        // restart in the round it is the device's answer again.
        bool echoAnswer =
            _round.type == RoundType::Race && echo != kNoValue && (echo & kEchoAnswer);
        if (echoAnswer && !_answerGiven) {
            _answerGiven = true;
            _val = (uint8_t)(echo & ~kEchoAnswer);
            _confirmed = true;
            _confirmedMs = now;
            _reported = true;
            _sendArmed = false;
            return;
        }
        // Letgo: a let go the bridge holds stays (after a restart in the round).
        if (letgoRound() && echo == kLetgoReleased && _val != kLetgoReleased) {
            _val = echo;
            _confirmed = true;
            _confirmedMs = now;
            _reported = true;
            _sendArmed = false;
            return;
        }
        // First answer only: the value the bridge holds is the answer.
        if (_round.firstOnly && !_answerGiven && echo != kNoValue && echo != _val) {
            _val = echo;
            _confirmed = true;
            _confirmedMs = now;
            _reported = true;
            _sendArmed = false;
            return;
        }
        // A released answer: confirmed once the bridge holds no value.
        if (_val == kNoValue) {
            if (_sendArmed && echo == kNoValue) _sendArmed = false;
            return;
        }
        // Melden: the echo of a raised hand is its place in line.
        if (_round.raise && !_teacher) {
            if (echo != kNoValue && echo <= kRaisePlaceMax) {
                if (!_confirmed) _confirmedMs = now;
                _confirmed = true;
                _sendArmed = false;
                _raisePlace = echo;
            } else if (_confirmed) {
                _confirmed = false;
                _raisePlace = 0;
                _sendArmed = true;
                _retryMs = 0;
                _nextSendAt = now + _rand(kRetryMinMs, kRetryMaxMs);
            }
            return;
        }
        // Echo: confirm, or resend if the bridge holds something else. A
        // race answer counts only as its marked echo, not as the buzz.
        uint8_t want = _answerGiven ? (uint8_t)(kEchoAnswer | _val) : _val;
        if (echo == want) {
            if (!_confirmed) _confirmedMs = now;
            _confirmed = true;
            _sendArmed = false;
        } else if (_confirmed) {
            _confirmed = false;
            _sendArmed = true;
            _retryMs = 0;
            _nextSendAt = now + _rand(kRetryMinMs, kRetryMaxMs);
        }
    }

    // The round's rule: from its QuizRules frame if one came, else the
    // preset of its type.
    void _applyRule() {
        // A tilt scale takes no keys: its value comes from onTilt.
        if (_round.type == RoundType::Scale && _round.tilt) {
            _rule = InputRule{};
            return;
        }
        if (_rulesKnown && _rules.roundId == _round.id &&
            ruleFromFrame(_rules, _round.keyMask, _rule))
            return;
        _rule = presetRule(_round.type, _round.keyMask, _round.min, _round.max, _round.firstOnly);
        // Melden: the centre key held takes the hand down again.
        if (_round.raise) _rule.release = true;
        // A zone scale with a start value (link `start`, carried in correct):
        // the first tap steps from it.
        if (_rule.mode == InputMode::Counter && _round.hasStart) {
            uint8_t s = _round.correct;
            _rule.firstUp = s < _rule.max ? (uint8_t)(s + 1) : s;
            _rule.firstDown = s > _rule.min ? (uint8_t)(s - 1) : s;
        }
    }

#ifdef BOARD_BUZZERBOARD
    // A sound for the targets, each seq once. Reads the fields it knows
    // from a longer frame too.
    void _onSound(const uint8_t* d, size_t len) {
        if (!_io.sound) return;
        QuizSoundMsg m;
        memset(&m, 0, sizeof(m));
        memcpy(&m, d, len < sizeof(m) ? len : sizeof(m));
        if (m.seq == _soundSeq || !_targeted(m.flags, m.data, m.mapBytes)) return;
        _soundSeq = m.seq;
        sound::Step steps[sound::kMaxSteps];
        uint8_t count = m.count <= sound::kMaxSteps ? m.count : 0;
        memcpy(steps, m.data + m.mapBytes, (size_t)count * sizeof(sound::Step));
        _io.sound(m.cue, steps, count);
    }
#endif

    void _onMarks(const uint8_t* d, size_t len) {
        QuizMarksMsg m;
        if (!decodeFrame(d, len, kMsgQuizMarks, m)) return;
        if (_number < m.first || _number - m.first >= m.count) return;
        uint8_t mark = m.mark[_number - m.first];
        if ((uint8_t)markColorA(mark) >= kColorCount || (uint8_t)markColorB(mark) >= kColorCount)
            mark = kNoMark;
        _markKnown = true;
        _markRound = m.roundId;
        _mark = mark;
    }

    // A pick round shows the moment the frame takes an avatar: within the
    // round the entry turns from a preview into an own look that differs from
    // the own look before (the frame only came back to the own avatar else).
    void _onLooks(const uint8_t* d, size_t len, uint32_t now) {
        QuizLooksMsg m;
        if (!decodeFrame(d, len, kMsgQuizLooks, m)) return;
        if (_number < m.first || _number - m.first >= m.count) return;
        const QuizLook& e = m.look[_number - m.first];
        if (e.style & kLookOwn) {
            bool preview = _avatarLookKnown && _avatarLookRound == m.roundId &&
                           (_avatarLook.style & kLookPreview);
            bool other = !_ownLookKnown || !_sameLook(e, _ownLook);
            if (preview && other) _avatarTakenMs = now ? now : 1;
            _ownLook = e;
            _ownLookKnown = true;
        }
        _avatarLook = e;
        _avatarLookKnown = true;
        _avatarLookRound = m.roundId;
    }
    static bool _sameLook(const QuizLook& x, const QuizLook& y) {
        return memcmp(x.a, y.a, 3) == 0 && memcmp(x.b, y.b, 3) == 0 &&
               (x.style & 0x3F) == (y.style & 0x3F);
    }

    void _onRules(const uint8_t* d, size_t len) {
        QuizRulesMsg m;
        if (!decodeFrame(d, len, kMsgQuizRules, m)) return;
        if (_rulesKnown &&
            memcmp((const uint8_t*)&m + sizeof(m.h), (const uint8_t*)&_rules + sizeof(m.h),
                   sizeof(m) - sizeof(m.h)) == 0)
            return;
        _rules = m;
        _rulesKnown = true;
        if (_round.known && m.roundId == _round.id) _applyRule();
    }

    void _onShow(const uint8_t* d, size_t len) {
        QuizShowMsg m;
        if (!decodeFrame(d, len, kMsgQuizShow, m)) return;
        for (uint8_t i = 0; i < showLayerCount(m.count); i++)
            if (!showLayerOk(m.layers[i], true)) return;
        _show = m;
        _showKnown = true;
    }

    void _onPalette(const uint8_t* d, size_t len) {
        QuizPaletteMsg m;
        if (!decodeFrame(d, len, kMsgQuizPalette, m)) return;
        _palette = m;
        _paletteKnown = true;
    }

    void _onKeyColors(const uint8_t* d, size_t len) {
        QuizKeyColorsMsg m;
        if (!decodeFrame(d, len, kMsgQuizKeyColors, m)) return;
        for (uint8_t i = 0; i < kKeyColorCount; i++)
            _keyColors.rgb[i] = {m.rgb[i][0], m.rgb[i][1], m.rgb[i][2]};
        _keyColors.set = true;
    }

    // A scene or effect frame names this device: kTargetAll (every device
    // but the teacher device), or its number in the targets.
    bool _targeted(uint8_t flags, const uint8_t* map, uint8_t mapBytes) const {
        return (flags & kTargetAll) ? !_teacher : targetHas(map, mapBytes, _number);
    }

    // The newest look that names this device, while an idle round runs.
    void _onScene(const uint8_t* d, size_t len) {
        QuizSceneMsg m;
        if (!decodeFrame(d, len, kMsgQuizScene, m)) return;
        if (!_round.known || m.roundId != _round.id || _round.type != RoundType::Idle) return;
        if (!_targeted(m.flags, m.targets, m.mapBytes)) return;
        if (_lookKnown && !seq16Newer(m.gen, _lookGen)) return;
        for (uint8_t i = 0; i < m.count; i++)
            if (!showLayerOk(m.layers[i], false)) return;
        memcpy(_look, m.layers, sizeof(_look));
        _lookCount = m.count;
        _lookGen = m.gen;
        _lookKnown = true;
    }

    // A flash, once per seq, also over the picture of direct mode; one that
    // starts within kFlashMinGapMs of the last one is left out (nothing
    // blinks faster than 3 Hz).
    void _onEffect(const uint8_t* d, size_t len, uint32_t now) {
        QuizEffectMsg m;
        if (!decodeFrame(d, len, kMsgQuizEffect, m)) return;
        if (m.effect != kEffectFlash || m.seq == _flashSeq ||
            !_targeted(m.flags, m.targets, m.mapBytes))
            return;
        _flashSeq = m.seq;
        if (_flashMs != 0 && now - _flashAt < kFlashMinGapMs) return;
        memcpy(_flashRgb, m.rgb, 3);
        _flashMs = m.ms;
        _flashAt = now;
    }

    // Direct mode while QuizDirect lists this device; a device that plays
    // anonymously stays out.
    void _onDirect(const uint8_t* d, size_t len, uint32_t now) {
        QuizDirectMsg m;
        if (!decodeFrame(d, len, kMsgQuizDirect, m)) return;
        if (!targetHas(m.targets, m.mapBytes, _number)) {
            if (_direct) _leaveDirect();
            return;
        }
        _directSeenMs = now;
        if (_direct || _naming == Naming::Anonymous) return;
        // The round's value goes, as on the bridge; the picture starts dark.
        _direct = true;
        _resetValue();
        _teacherDown = Key::None;
        _repeatKey = Key::None;
        _flashMs = 0;
        memset(_pixels, 0, sizeof(_pixels));
    }

    void _leaveDirect() {
        _direct = false;
        _rawCount = 0;
        _rawLeft = 0;
        _beat.stop();
        _holdKey = kNoHoldKey;
        _counting = false;
        _countRun = false;
        _countN = 0;
        _countHidden = false;
#ifdef BOARD_BUZZERBOARD
        _directTilt.stop();
#endif
    }

    void _onLeds(const uint8_t* d, size_t len) {
        QuizLedsMsg m;
        if (!_direct || !decodeFrame(d, len, kMsgQuizLeds, m) || m.number != _number) return;
        memcpy(_pixels, m.rgb, sizeof(_pixels));
    }

    // The beat, the hold, the tilt and the counting of this device in direct
    // mode.
    void _onLocal(const uint8_t* d, size_t len, uint32_t now) {
        QuizLocalMsg m;
        if (!_direct || !decodeFrame(d, len, kMsgQuizLocal, m)) return;
        for (uint8_t i = 0; i < m.count; i++) {
            const LocalEntry& e = m.entries[i];
            if (e.number != _number) continue;
            _beat.apply(e, now);
            _setCounting((localCounting(d, len) >> i & 1) != 0, now);
            bool hold = e.holdKey < kKeySlots && e.holdMs >= kHoldMinMs && e.holdMs <= kHoldMaxMs;
            _holdKey = hold ? e.holdKey : kNoHoldKey;
            _holdMs = e.holdMs;
            memcpy(_holdRgb, e.holdRgb, 3);
#ifdef BOARD_BUZZERBOARD
            _directTilt.apply(e);
#endif
            return;
        }
    }

    // Counting: whether this edge of the buzz key goes out. The first press
    // goes out at once with both edges and starts the report times; each
    // press after it counts until a report time passes without one. The
    // release of a counted press stays back, also once counting is off.
    bool _countEdge(bool pressed, uint32_t now) {
        if (!pressed) {
            bool out = !_countHidden;
            _countHidden = false;
            return out;
        }
        if (!_counting) return true;
        if (!_countRun) {
            _countRun = true;
            _countAt = now + kCountReportMs;
            return true;
        }
        _countHidden = true;
        if (++_countN == UINT8_MAX) _reportCount(now);
        return false;
    }

    // Every kCountReportMs while counting runs: the presses since the last
    // report as one Count event; a report time without a press ends the run.
    void _serviceCount(uint32_t now) {
        if (!_countRun || (int32_t)(now - _countAt) < 0) return;
        if (_countN == 0) {
            _countRun = false;
            return;
        }
        _reportCount(now);
        _countAt = now + kCountReportMs;
    }

    void _reportCount(uint32_t now) {
        _pushRaw(QuizRawEvent{0, (uint8_t)RawKind::Count, (uint8_t)Key::Buzz, _countN, 0, 0, 0});
        _countN = 0;
        _sendRawNow(now);
    }

    // Counting off reports the presses still counted.
    void _setCounting(bool on, uint32_t now) {
        if (on == _counting) return;
        _counting = on;
        if (on) return;
        if (_countN) _reportCount(now);
        _countRun = false;
    }

    // A key edge, orientation change or rated press in direct mode: the
    // newest kRawDepth go out with the next _sendRawNow, once while the
    // radio confirms frames to the parent, else kRawRepeats times.
    // seq counts on across direct modes.
    void _pushRaw(QuizRawEvent e) {
        _rawSeq = (uint8_t)(_rawSeq % 255 + 1);
        e.seq = _rawSeq;
        if (_rawCount == kRawDepth) {
            for (uint8_t i = 1; i < _rawCount; i++) _raw[i - 1] = _raw[i];
            _rawCount--;
        }
        _raw[_rawCount++] = e;
    }

    void _sendRawNow(uint32_t now) {
        _rawLeft = _io.upAcked && _io.upAcked() ? 1 : kRawRepeats;
        _rawNextAt = now;
        _serviceRaw(now);
    }

    void _serviceRaw(uint32_t now) {
        if (_rawLeft == 0 || (int32_t)(now - _rawNextAt) < 0) return;
        QuizRawMsg m{};
        _fillHeader(m.h, kMsgQuizRaw);
        m.session = _session;
        m.count = _rawCount;
        memcpy(m.events, _raw, sizeof(_raw));
        _send(&m, rawFrameLen(m));
        _rawLeft--;
        _rawNextAt = now + kRawRepeatMs;
    }

    // The current round's entry in the answer review, once it counts: a
    // choice with `correct` and a rainbow scale with `correct` (own value
    // against it), a race once it has a winner or is closed (a winner right
    // or wrong as rated, the others unanswered; each device keeps the last
    // rating it had). The entry follows later changes of the round. Polls,
    // zone scales, move rounds and anonymous rounds do not count.
    void _noteOutcome() {
        const Round& r = _round;
        // Several people at one buzzer have no common result.
        if (r.anonymous || sharing()) return;
        Outcome o = Outcome::Unanswered;
        switch (r.type) {
            case RoundType::Choice:
                if (r.phase != Phase::Closed || r.correct == 0) return;
                if (_val != kNoValue)
                    o = rightAnswer(r.correct, r.multi, _val) ? Outcome::Right : Outcome::Wrong;
                break;
            case RoundType::Scale:
                if (!r.rainbow || r.phase != Phase::Closed || r.correct == 0) return;
                if (_val != kNoValue) {
                    int off = (int)_val - (int)r.correct;
                    o = (off < 0 ? -off : off) <= kReviewScaleSteps ? Outcome::Right
                                                                    : Outcome::Wrong;
                }
                break;
            case RoundType::Race:
                if (r.raise) return;  // Melden is no question
                if (r.phase != Phase::Closed && r.winner == 0) return;
                if (r.winner != 0 && r.winner == _number)
                    o = r.winnerWrong ? Outcome::Wrong : Outcome::Right;
                else if (r.reviewNoted)
                    return;
                break;
            default:
                return;
        }
        if (!r.reviewNoted) {
            if (_reviewCount == kColumnValues) {
                for (uint8_t i = 1; i < kColumnValues; i++) _reviewLog[i - 1] = _reviewLog[i];
                _reviewCount--;
            }
            _reviewCount++;
            _round.reviewNoted = true;
        }
        _reviewLog[_reviewCount - 1] = o;
    }

    bool _sameState(const QuizStateMsg& m) const {
        const Round& r = _round;
        return m.stateSeq == r.seq && m.roundType == (uint8_t)r.type &&
               m.phase == (uint8_t)r.phase && m.keyMask == r.keyMask &&
               memcmp(m.keyColor, r.keyColor, sizeof(r.keyColor)) == 0 && m.scaleMin == r.min &&
               m.scaleMax == r.max && m.scaleLook == r.look && m.winner == r.winner &&
               m.correct == r.correct && m.hold == holdByte(r.hold, r.allow) &&
               ((m.h.flags & kStateFirstOnly) != 0) == r.firstOnly &&
               ((m.h.flags & kStateWinnerWrong) != 0) == r.winnerWrong &&
               ((m.h.flags & kStateRainbow) != 0) == r.rainbow &&
               ((m.h.flags & kStateAnonymous) != 0) == r.anonymous &&
               ((m.h.flags & kStateEnded) != 0) == r.ended &&
               ((m.h.flags & kStateReview) != 0) == r.review &&
               ((m.h.flags & kStateTilt) != 0) == r.tilt &&
               ((m.h.flags & kStateStart) != 0) == r.hasStart && m.turn == r.answering &&
               m.turnMs == r.answerMs &&
               ((m.flags2 & kState2Raise) != 0 && m.roundType == (uint8_t)RoundType::Race) ==
                   r.raise &&
               ((m.flags2 & kState2Multi) != 0) == r.multi &&
               ((m.flags2 & kState2Pause) != 0) == r.paused &&
               ((m.flags2 & kState2Share) != 0) == r.share &&
               ((m.flags2 & kState2ShareAsk) != 0) == r.shareAsk;
    }

    void _resetValue() {
        for (Seat& s : _seats) s = Seat{};
        _seat = 0;
        _lastSeat = kNoSeat;
        _passAt = 0;
        _val = kNoValue;
        _raisePlace = 0;
        _lastVote = kNoValue;
        _votesFullMs = 0;
        _vseq = 0;
        _inputMs = 0;
        _valLage = 0;
        _confirmed = false;
        _confirmedMs = 0;
        _reported = false;
        _answerGiven = false;
        _peeked = false;
        _sendArmed = false;
        _retryMs = 0;
        // Move: the press counter restarts per round and with every join.
        _logCount = 0;
        _pressShown = false;
        _kseq = 0;
        _keysRetryMs = 0;
        _tilt.reset();
    }

    // Hold fest, and every tilt round: the orientation at the open stays
    // (keys, display and reading direction; no change animation).
    bool _fixesLage() const { return _round.hold == Hold::Fest || _round.tilt; }

    // The buzzer's edges in a letgo round.
    void _letgoKey(bool pressed, uint32_t ms, uint32_t now) {
        if (locked() || _round.phase == Phase::Closed || _val == kLetgoReleased) return;
        uint8_t v;
        if (!started(ms))
            v = pressed ? kLetgoHolding : kLetgoOff;
        else if (!pressed && _val == kLetgoHolding)
            v = kLetgoReleased;
        else
            return;
        if (v != _val) _setValue(v, ms, now, 0);
    }

    // phys: the physical key; k: its logical input as a round key slot.
    void _onMemberPress(Key phys, uint32_t ms, uint32_t now) {
        // Enter takes an orientation that waits for it, and does nothing else.
        if (phys == Key::Enter && lageOffer() != Lage::Unknown) {
            _chosen = lageOffer();
            return;
        }
        if (locked()) return;
        // Between rounds the centre key shows the room colour (owner, 2026-12-10).
        if (phys == Key::Enter && (!_round.known || _round.type == RoundType::Idle))
            _roomFlashAt = now;
        Key k = roundKey(logicalInput(inputLage(), phys));
        if (namingOpen(now) && (k == Key::Up || k == Key::Down)) {
            _setNaming(k == Key::Up ? Naming::Named : Naming::Anonymous, now);
            return;
        }
        if (peopleOpen(now) && (k == Key::Up || k == Key::Down)) {
            if (k == Key::Up && _people < share::kMaxPeople) _setPeople(_people + 1, now);
            if (k == Key::Down && _people > 1) _setPeople(_people - 1, now);
            return;
        }
        // The answering race device: its first answer key is the answer, in
        // any phase, within its answer time.
        if (answerOpen(ms)) {
            uint8_t a = turnRule(_round.keyMask).valueOf(k);
            if (a != 0) {
                _answerGiven = true;
                _setValue(a, ms, now, 0);
                return;
            }
        }
        // Anonymous round resolved: Enter shows the result for kPeekMs.
        if (k == Key::Enter && anonymousResolved()) {
            if (sharing()) return;  // the answers belong to others too
            _peeked = true;
            _peekMs = now;
            return;
        }
        // Melden: called on, the device raises no hand until the turn moves on.
        if (calledMe()) return;
        if (sharing() && _round.phase == Phase::Open && started(ms)) {
            if (k == Key::Buzz && !_rule.takes(k)) return _passKey(ms, now);
            // The answer in front is complete; a second press counts for
            // nobody.
            if (_passAt != 0 || (_val != kNoValue && _lastSeat == _seat)) return;
        }
        if (!keyFree(k, ms)) {
            // Round format v0, "Nummern": a member pressing the buzzer while
            // login is open reports itself again, marked as pressed.
            if (k == Key::Buzz && loginOpen(now)) _sendStatus(kStatusJoin | kStatusPressed);
            return;
        }
        if (!_rule.takes(k)) return;
        switch (_rule.mode) {
            case InputMode::Once:
                if (_val != kNoValue) break;
                _setValue(_rule.valueOf(k), ms, now, _rule.sendDelayMs);
                _answerIn(now);
                break;
            case InputMode::Pick: {
                uint8_t a = _rule.valueOf(k);
                if (_val != kNoValue && (_rule.firstOnly || _rule.release || a == _val)) break;
                _setValue(a, ms, now, _rule.sendDelayMs);
                _answerIn(now);
                break;
            }
            case InputMode::Counter:
                if (k == _rule.confirmKey)
                    _counterConfirm(ms, now);
                else
                    _counterStep(k, ms, now);
                break;
            case InputMode::Log:
                // One press, one event: only press edges of free keys (the
                // directions, and enter and buzz when the round has them).
                _pressKey(k, phys, now);
                break;
            case InputMode::Spread:
                _spreadVote(_rule.valueOf(k), ms, now);
                break;
            default:
                break;
        }
    }

    // One vote more on answer a (1-4) of a votes round (owner, 2026-12-19);
    // with every vote given the press changes nothing and the column shows
    // it (votesFullMs).
    void _spreadVote(uint8_t a, uint32_t ms, uint32_t now) {
        if (a < 1 || a > votes::kAnswers) return;
        uint8_t c[votes::kAnswers];
        votes::decode(_val, c);
        if (votes::total(_val) >= _rule.max) {
            _votesFullMs = now ? now : 1;
            return;
        }
        c[a - 1]++;
        _lastVote = (uint8_t)(a - 1);
        _setValue(votes::encode(c), ms, now, _rule.sendDelayMs);
        if (votesFull()) _answerIn(now);
    }

    // One step of a counter with its up or down key (k: logical).
    void _counterStep(Key k, uint32_t ms, uint32_t now) {
        const InputRule& r = _rule;
        if ((k != r.upKey && k != r.downKey) || r.max < r.min || answerLocked()) return;
        bool up = k == r.upKey;
        uint8_t v;
        if (_val == kNoValue) {
            v = up ? r.firstUp : r.firstDown;
        } else if (up) {
            v = _val < r.max ? (uint8_t)(_val + 1) : _val;
        } else {
            v = _val > r.min ? (uint8_t)(_val - 1) : _val;
        }
        if (v == _val) return;
        if (r.confirmed()) {
            // Held until the confirm key logs it in.
            _val = v;
            _reported = false;
            _inputMs = ms;
            _valLage = (uint8_t)inputLage();
            _confirmed = false;
            _sendArmed = false;
            return;
        }
        _setValue(v, ms, now, r.sendDelayMs);
    }

    // The confirm key of a counter: sends the value set, or the start value
    // before the first tap (link `start`), which then stays.
    void _counterConfirm(uint32_t ms, uint32_t now) {
        uint8_t v = _val != kNoValue ? _val : scaleStart();
        if (!_rule.confirmed() || v == kNoValue || answerLocked()) return;
        _setValue(v, ms, now, 0);
        _answerIn(now);
    }

    // ── Buzzer teilen (Share.h) ──────────────────────────────────────────────
    // The number the value goes out under: the person whose turn it is.
    uint16_t _ownNumber() const {
        return sharing() ? share::personNumber(_number, person()) : _number;
    }

    void _setPeople(uint8_t n, uint32_t now) {
        if (n == _people) return;
        _takeSeat(0);
        _lastSeat = kNoSeat;
        _passAt = 0;
        _people = n;
        _peopleMs = now;
        if (_state != State::Member) return;
        if (_io.storePeople) _io.storePeople(n);
        _sendStatus(0);
        _nextStatusAt = now + kSharePassMs;  // once more soon, should the first get lost
    }

    // The option goes on or off with the state (Round::share). Off, the
    // buzzer plays alone at once and forgets its people after
    // kShareForgetMs: a gateway that restarts has the option back by then.
    void _onShare(bool on, uint32_t now) {
        if (on == _round.share) return;
        if (!on) {
            _takeSeat(0);
            _lastSeat = kNoSeat;
            _passAt = 0;
            _shareOffAt = now;
        } else if (_people > 1) {
            _nextStatusAt = now + _rand(kRetryMinMs, kRetryMaxMs);
        }
        _round.share = on;
    }

    // Person i (0-3) comes to the front: its answer moves into _val and its
    // companions, the one there before goes back to its place.
    void _takeSeat(uint8_t i) {
        if (i == _seat || i >= share::kMaxPeople) return;
        Seat& out = _seats[_seat];
        out.val = _val;
        out.vseq = _vseq;
        out.lage = _valLage;
        out.lastVote = _lastVote;
        out.confirmed = _confirmed;
        out.reported = _reported;
        out.sendArmed = _sendArmed;
        out.inputMs = _inputMs;
        out.confirmedMs = _confirmedMs;
        out.nextSendAt = _nextSendAt;
        out.retryMs = _retryMs;
        const Seat& in = _seats[i];
        _val = in.val;
        _vseq = in.vseq;
        _valLage = in.lage;
        _lastVote = in.lastVote;
        _confirmed = in.confirmed;
        _reported = in.reported;
        _sendArmed = in.sendArmed;
        _inputMs = in.inputMs;
        _confirmedMs = in.confirmedMs;
        _nextSendAt = in.nextSendAt;
        _retryMs = in.retryMs;
        _seat = i;
    }

    // f() for each person who waits, as if it were at the front.
    template <typename F>
    void _otherSeats(F f) {
        if (!sharing()) return;
        const uint8_t front = _seat;
        for (uint8_t i = 0; i < people(); i++) {
            if (i == front) continue;
            _takeSeat(i);
            f();
        }
        _takeSeat(front);
    }

    // Reports of the persons who passed the buzzer on already.
    void _serviceSeats(uint32_t now) {
        _otherSeats([&] { _serviceSend(now); });
    }

    // The answer of the person at the front is complete: it shows for
    // kSharePassMs, then the next one is on.
    void _answerIn(uint32_t now) {
        if (!sharing()) return;
        _lastSeat = _seat;
        _passAt = now + kSharePassMs;
        if (_passAt == 0) _passAt = 1;
    }

    // The next person without an answer after the front one, kNoSeat = none.
    uint8_t _nextSeat() const {
        for (uint8_t k = 1; k < people(); k++) {
            const uint8_t i = (uint8_t)((_seat + k) % people());
            if (_seats[i].val == kNoValue) return i;
        }
        return kNoSeat;
    }

    void _passTo(uint8_t i) {
        _passAt = 0;
        _repeatKey = Key::None;  // a key still held belongs to the one before
        if (i != kNoSeat) _takeSeat(i);
    }

    // The big button: done, or not here, the next person. With every answer
    // in it goes round the persons of a visible round, so that one of them
    // can take its answer back.
    void _passKey(uint32_t ms, uint32_t now) {
        if (confirmEnter() && _val != kNoValue && !_reported) _setValue(_val, ms, now, 0);
        if (_val != kNoValue) {
            _lastSeat = _seat;
            _nextSendAt = now;  // the last step need not wait for another
            _serviceSend(now);
        }
        uint8_t next = _nextSeat();
        if (next == kNoSeat && _val != kNoValue && !_round.anonymous)
            next = (uint8_t)((_seat + 1) % people());
        _passTo(next);
    }

    // The person whose answer the centre key takes back when held: the one at
    // the front, else the one who answered last; -1 = none.
    int8_t _backSeat() const {
        if (_round.firstOnly || !(_rule.release || _rule.mode == InputMode::Counter)) return -1;
        if (_val != kNoValue) return _reported ? (int8_t)_seat : -1;
        if (_lastSeat == kNoSeat || _lastSeat == _seat || _lastSeat >= people()) return -1;
        return _seats[_lastSeat].val != kNoValue ? (int8_t)_lastSeat : -1;
    }

    void _serviceShare(uint32_t now) {
        if (_people > 1 && !_round.share && _round.known && now - _shareOffAt >= kShareForgetMs)
            _setPeople(1, now);
        if (!sharing() || _round.phase != Phase::Open || _round.paused) return;
        // A scale without a confirm key: the steps came to rest.
        if (_rule.mode == InputMode::Counter && !_rule.confirmed() && _passAt == 0 &&
            _val != kNoValue && _reported && _lastSeat != _seat && now - _inputMs >= kShareScaleMs)
            _answerIn(now);
        if (_passAt != 0 && (int32_t)(now - _passAt) >= 0) _passTo(_nextSeat());
    }

    // The last key pressed, still held in a scale round: one more step per
    // kScaleRepeatMs after kScaleRepeatDelayMs.
    void _serviceRepeat(uint32_t now) {
        if (_repeatKey == Key::None) return;
        if (!_down[(uint8_t)_repeatKey] || !_round.known || _rule.mode != InputMode::Counter ||
            !_rule.repeat) {
            _repeatKey = Key::None;
            return;
        }
        if ((int32_t)(now - _repeatAt) < 0) return;
        _repeatAt = now + kScaleRepeatMs;
        if (locked()) return;
        Key k = roundKey(logicalInput(inputLage(), _repeatKey));
        if (keyFree(k, now)) _counterStep(k, now, now);
    }

    void _pressKey(Key k, Key phys, uint32_t now) {
        _kseq = (uint8_t)(_kseq % 255 + 1);  // 1-255, then 1: 0 means none
        if (_logCount == kKeyLogDepth) {     // keep the newest kKeyLogDepth
            for (uint8_t i = 1; i < _logCount; i++) _log[i - 1] = _log[i];
            _logCount--;
        }
        _log[_logCount++] = Press{_kseq, k, phys, inputLage()};
        _pressShown = true;
        _pressShownMs = now;
        _keysRetryMs = 0;
        _nextKeysAt = now;
        _serviceKeys(now);
    }

    void _serviceKeys(uint32_t now) {
        if (_logCount == 0 || (int32_t)(now - _nextKeysAt) < 0) return;
        QuizKeysMsg m{};
        _fillHeader(m.h, kMsgQuizKeys);
        m.session = _session;
        m.roundId = _round.id;
        m.count = _logCount;
        for (uint8_t i = 0; i < _logCount; i++)
            m.keys[i] = QuizKey{_log[i].kseq, (uint8_t)_log[i].key, (uint8_t)_log[i].lage};
        _send(&m, keysFrameLen(m));
        if (_keysRetryMs) _again++;
        _keysRetryMs = _keysRetryMs == 0
                           ? _rand(kRetryMinMs, kRetryMaxMs)
                           : (_keysRetryMs * 2 > kRetryCapMs ? kRetryCapMs : _keysRetryMs * 2);
        _nextKeysAt = now + _keysRetryMs;
    }

    Lage _targetLage() const {
        if (_lageOverride != Lage::Unknown) return _lageOverride;
        if (_round.known && _fixesLage() && _round.fixedKnown) return _round.fixed;
        return _chosen;
    }

    // Set from the hub (a device that stays in one orientation): reported and
    // counted as the orientation it stands in.
    Lage _reportedLage() const {
        return _lageOverride != Lage::Unknown ? _lageOverride : _lage.accepted();
    }

    bool _allowed(Lage l) const { return _round.allow == 0 || (_round.allow & lageBit(l)) != 0; }

    // A newly accepted orientation goes out at once. Hold auto takes it by
    // itself; a required hold sets its mapping at once (owner, 2026-12-07:
    // the console sets the orientation for everyone), or the one the device
    // stands in when that fits as well (quer-links for quer). Keys follow a
    // new mapping at once; the change animation shows it. A mapping with the
    // same keys and display (hochkant and liegend) switches without one.
    void _tickLage(uint32_t now) {
        uint32_t settle =
            _round.known && _round.hold == Hold::Auto ? kLageAutoSettleMs : kLageSettleMs;
        if (_lage.tick(now, settle) && _state == State::Member) {
            _sendStatus(0);
            if (_direct) {
                _pushRaw(
                    QuizRawEvent{0, (uint8_t)RawKind::Lage, 0, (uint8_t)_lage.accepted(), 0, 0, 0});
                _sendRawNow(now);
            }
        }
        Lage a = _lage.accepted();
        if (_round.known) {
            Lage need = requiredLage(_round.hold);
            if (need != Lage::Unknown)
                _chosen = a != Lage::Unknown && a != Lage::Liegend &&
                                  (fitMask(_round.hold, _round.allow) & lageBit(a))
                              ? a
                              : need;
            else if (_round.hold == Hold::Auto && a != Lage::Unknown && a != Lage::Liegend &&
                     _allowed(a))
                _chosen = a;
        }
        // A new target during the animation starts the next one at once.
        Lage target = _targetLage();
        if (_anim.on &&
            (now - _anim.start >= lageAnimMs(_anim.from, _anim.to) || target != _anim.to)) {
            _shown = _anim.to;
            _anim.on = false;
        }
        if (!_anim.on && target != _shown) {
            if (lageRotation(target) == lageRotation(_shown)) {
                _shown = target;
                if (_state == State::Member) _sendStatus(0);
            } else {
                _anim.on = true;
                _anim.from = _shown;
                _anim.to = target;
                _anim.start = now;
                if (_state == State::Member) _sendStatus(0);
            }
        }
        // A request met after it was not: shown once (kLageFulfilledShowMs).
        bool requested = lageRequested();
        bool met = lageFulfilled();
        if (requested && !met) {
            _lageMissed = true;
            _turnConfirm = false;
        } else if (met && _lageMissed) {
            _lageMissed = false;
            _fulfilledMs = now;
            _fulfilledSeen = true;
            _turnConfirm = _round.type == RoundType::Idle;
        } else if (!requested) {
            _lageMissed = false;
            _turnConfirm = false;
        }
    }

    static bool _isDirection(Key k) {
        return k == Key::Up || k == Key::Right || k == Key::Down || k == Key::Left;
    }

    // The centre key of a player (owner, 2026-12-07): it counts on its
    // release, and only when no direction key was held during the press, so
    // rolling over the D-pad or pressing the centre key "to confirm" right after a
    // direction does nothing. Held for kReleaseHoldMs it takes the answer
    // back (_serviceEnterHold); that press then counts for nothing else.
    // While an orientation is offered, the centre key only takes the offer.
    void _enterEdge(bool pressed, uint32_t ms, uint32_t now) {
        if (pressed) {
            _enterAt = ms;
            _enterHoldDone = false;
            _enterClean = !(_down[(uint8_t)Key::Up] || _down[(uint8_t)Key::Right] ||
                            _down[(uint8_t)Key::Down] || _down[(uint8_t)Key::Left]);
            return;
        }
        bool tap = _enterClean && !_enterHoldDone;
        _enterClean = false;
        if (tap) _onMemberPress(Key::Enter, _enterAt, now);
    }

    void _serviceEnterHold(uint32_t now) {
        if (enterHeldMs(now) < kReleaseHoldMs) return;
        if (lageOffer() != Lage::Unknown || locked() || !releasable(_enterAt)) return;
        _enterHoldDone = true;
        _holdDoneMs = now;
        if (sharing()) {
            _passTo((uint8_t)_backSeat());
            _lastSeat = kNoSeat;
        }
        _setValue(kNoValue, now, now, 0);  // the bridge holds no value again
    }

    void _setValue(uint8_t v, uint32_t ms, uint32_t now, uint32_t delayMs) {
        _val = v;
        _vseq++;
        _inputMs = ms;
        _valLage = (uint8_t)inputLage();
        _confirmed = false;
        _sendArmed = true;
        _retryMs = 0;
        _nextSendAt = delayMs == 0 ? now : ms + delayMs;
        _serviceSend(now);
    }

    void _serviceSend(uint32_t now) {
        if (!_sendArmed || _confirmed || (int32_t)(now - _nextSendAt) < 0) return;
        QuizReportMsg m{};
        _fillHeader(m.h, kMsgQuizReport);
        if (sharing()) m.h.origin = _ownNumber();
        m.session = _session;
        m.roundId = _round.id;
        m.valueSeq = _vseq;
        m.value = _val;
        // Against the current round start, which a bridge restart moves.
        m.pressOffsetMs = _round.startKnown ? (int32_t)(_inputMs - _round.startMs) : 0;
        m.battery = _health().battery;
        m.rssi = _lastRssi;
        m.lage = _valLage;
        _send(&m, sizeof(m));
        _reported = true;
        _lastSendMs = now;
        if (_retryMs) _again++;
        _retryMs = _retryMs == 0 ? _rand(kRetryMinMs, kRetryMaxMs)
                                 : (_retryMs * 2 > kRetryCapMs ? kRetryCapMs : _retryMs * 2);
        _nextSendAt = now + _retryMs;
    }

    void _serviceChannelSwitch(uint32_t now) {
        if (_pendingChannel == 0 || (int32_t)(now - _switchAt) < 0) return;
        uint8_t ch = _pendingChannel;
        _pendingChannel = 0;
        _followChannel(ch);
    }

    void _serviceSearch(uint32_t now) {
        if (!_searching) {
            if (now - _lastGatewayMs < kNoGatewaySearchMs) return;
            _searching = true;
            _searchNextAt = now;
        }
        if ((int32_t)(now - _searchNextAt) < 0) return;
        _tune((uint8_t)(_channel % kMaxChannel + 1));
        _searchNextAt = now + kSearchDwellMs;
    }

    // A round that plays with BUZZ and the centre key together (letgo, or a
    // move round with both keys) until it closes: the leave combination
    // does not count.
    bool _comboBlocked() const {
        const uint16_t combo = (1u << (uint8_t)Key::Buzz) | (1u << (uint8_t)Key::Enter);
        return (letgoRound() || (_round.known && _round.type == RoundType::Move &&
                                 (_round.keyMask & combo) == combo)) &&
               _round.phase != Phase::Closed;
    }

    // Since when the leave combination is held (both keys down).
    uint32_t _comboSince() const {
        const uint8_t b = (uint8_t)Key::Buzz, e = (uint8_t)Key::Enter;
        uint32_t since = (int32_t)(_downAt[b] - _downAt[e]) > 0 ? _downAt[b] : _downAt[e];
        if ((int32_t)(_comboFrom - since) > 0) since = _comboFrom;
        return since;
    }

    bool _comboHeld(uint32_t now) const {
        const uint8_t b = (uint8_t)Key::Buzz, e = (uint8_t)Key::Enter;
        if (!_down[b] || !_down[e]) return false;
        return (int32_t)(now - _comboSince()) >= (int32_t)kLeaveComboMs;
    }

    void _setNaming(Naming n, uint32_t now) {
        if (n == _naming) return;
        _naming = n;
        _namingMs = now;
        _persistSession();
        _sendStatus(0);
    }

    void _leave(uint32_t now) {
        if (_io.storeSession) _io.storeSession(0, 0);
        if (_io.storeNaming) _io.storeNaming(Naming::None);
        if (_io.storePeople) _io.storePeople(1);
        _state = State::Leaving;
        _deadline = now + kLeaveRestartDelayMs;
    }

    uint32_t _statusInterval() {
        return _rand(kStatusPeriodMs - kStatusJitterMs, kStatusPeriodMs + kStatusJitterMs);
    }

    Health _health() { return _io.health ? _io.health() : Health{}; }

    // While login is open and no round runs, and in a pause: the held keys
    // and the orientation go out on every change (owner, 2026-11-28). Never
    // while a round takes answers, so no press of an answer leaves the
    // device this way.
    void _serviceLive(uint32_t now) {
        if (_state != State::Member || _teacher || _direct ||
            (!_round.paused &&
             (!loginOpen(now) || (_round.known && _round.type != RoundType::Idle)))) {
            _liveSent = false;
            return;
        }
        uint16_t keys = 0;
        for (uint8_t i = 0; i < (uint8_t)Key::Power; i++)
            if (_down[i]) keys |= (uint16_t)(1u << i);
        uint8_t lage = (uint8_t)(_anim.on ? _anim.to : _shown);
        uint8_t pose = (uint8_t)_reportedLage();
        if (_liveSent && keys == _liveKeys && lage == _liveLage && pose == _livePose) {
            if (_liveRepeats == 0 || (int32_t)(now - _liveRepeatAt) < 0) return;
            _liveRepeats--;
            _liveRepeatAt = now + kLiveRepeatGapMs * (uint32_t)(kLiveRepeats + 1 - _liveRepeats);
        } else {
            _liveSent = true;
            _liveKeys = keys;
            _liveLage = lage;
            _livePose = pose;
            _liveRepeats = kLiveRepeats;
            _liveRepeatAt = now + kLiveRepeatGapMs;
        }
        QuizLiveMsg m{};
        _fillHeader(m.h, kMsgQuizLive);
        m.session = _session;
        m.keys = keys;
        m.lage = lage;
        m.pose = pose;
        _send(&m, sizeof(m));
    }

    void _fillHeader(QuizHeader& h, uint8_t type) {
        h.type = type;
        h.proto = kProto;
        h.fleet = kDeviceFleet;
        h.origin = _number == 0 ? kNoNumber : _number;
        h.msgId = _msgId++;
        h.ttl = 0;
        h.hops = 0;
        h.dist = 1;
        h.flags = 0;
    }

    // Teacher: a press goes out at once and may become a hold; the centre
    // key's goes out on its release, held it is the pause (owner, 2026-12-21).
    void _teacherEdge(Key k, bool pressed, uint32_t ms, uint32_t now) {
        if (!pressed) {
            if (k == _teacherDown) {
                if (k == Key::Enter && !_teacherHeld) _teacherCommand(k, false, now);
                _teacherDown = Key::None;
                _teacherHeld = false;
            }
            return;
        }
        _teacherPressMs = now;
        if (k != Key::Enter) _teacherCommand(k, false, now);
        _teacherDown = k;
        _teacherDownAt = ms;
        _teacherHeld = false;
    }

    // Teacher: a held key sends its hold once after kTeacherHoldMs; each
    // command goes out kTeacherRepeats times.
    void _serviceTeacher(uint32_t now) {
        if (!_teacher) return;
        if (_teacherDown != Key::None && !_teacherHeld && now - _teacherDownAt >= kTeacherHoldMs &&
            !(_teacherDown == Key::Enter && _down[(uint8_t)Key::Buzz])) {
            _teacherHeld = true;
            _holdDoneMs = now;
            _teacherCommand(_teacherDown, true, now);
        }
        if (_teacherLeft == 0 || (int32_t)(now - _teacherNextAt) < 0) return;
        _sendTeacher(now);
    }

    // A new command replaces the repeats of the last one; its first copy
    // goes out now.
    void _teacherCommand(Key k, bool hold, uint32_t now) {
        _teacherSeq = (uint8_t)(_teacherSeq % 255 + 1);
        _teacherKey = (uint8_t)k;
        _teacherHold = hold;
        _teacherLeft = kTeacherRepeats;
        _sendTeacher(now);
    }

    void _sendTeacher(uint32_t now) {
        QuizTeacherMsg m{};
        _fillHeader(m.h, kMsgQuizTeacher);
        m.session = _session;
        m.key = _teacherKey;
        m.hold = _teacherHold ? 1 : 0;
        m.seq = _teacherSeq;
        _send(&m, sizeof(m));
        _teacherLeft--;
        _teacherNextAt = now + kTeacherRepeatMs;
    }

    void _sendStatus(uint8_t flags, uint8_t bye = 0) {
        QuizStatusMsg m{};
        _fillHeader(m.h, kMsgQuizStatus);
        m.h.flags = (uint8_t)(bye | (_round.share ? share::peopleBits(people()) : 0));
        m.session = _session;
        memcpy(m.mac, _mac, 6);
        m.fwBuild = _io.fwBuild ? _io.fwBuild() : 0;
        Health hl = _health();
        m.battery = hl.battery;
        m.flags = (uint8_t)(flags | (hl.charging ? kStatusCharging : 0) |
                            (named() ? kStatusNamed : 0) | (_teacher ? kStatusTeacher : 0) |
                            (_naming == Naming::Anonymous ? kStatusAnonymous : 0));
        m.rssi = _lastRssi;
        m.lastRoundId = _round.known ? _round.id : 0;
        m.lastStateSeq = _round.known ? _round.seq : 0;
        // Low nibble: the orientation the device stands in (the one set from
        // the hub counts as that); high nibble: the key mapping in use
        // (hochkant until one is chosen).
        m.lage = (uint8_t)((uint8_t)_reportedLage() | (uint8_t)effectiveLage(inputLage()) << 4);
        if (_io.ident) m.ident = _io.ident();
        if (_io.power) {
            m.power = _io.power();
            m.power.mode |= energy::kModeSession;
            if (_round.known && _round.type != RoundType::Idle && _round.phase == Phase::Open)
                m.power.mode |= energy::kModeRound;
        }
        m.help = _help;
        if (_io.settings) {
            m.settings = _io.settings();
            _settingsSent = m.settings;
            _settingsSentAt = _tickNow;
        }
        if (_io.diag) m.diag = _io.diag();
        _send(&m, sizeof(m));
    }

    void _send(const void* m, size_t len) {
        if (_io.send) _io.send((const uint8_t*)m, len);
    }
};

}  // namespace game
