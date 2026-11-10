#pragma once
#include <stdint.h>
#include <string.h>

#include <functional>

#include "GameConfig.h"
#include "GameFrames.h"
#include "GameTypes.h"
#include "Lage.h"
#include "Tilt.h"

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
// mapping applies (inputLage()), which follows a newly accepted orientation
// after its change animation. In a move round each press is a key event with
// its own counter, repeated until the bridge's echo shows it.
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

    // Named or anonymous (owner, 2026-11-10): chosen with Up / Down after
    // the admission while login is open; without a choice anonymous.
    enum class Naming : uint8_t { None = 0, Anonymous = 1, Named = 2 };

    struct Io {
        std::function<void(const uint8_t*, size_t)> send;
        std::function<void(uint8_t)> setChannel;
        std::function<uint32_t(uint32_t, uint32_t)> randomRange;  // inclusive
        std::function<void(uint16_t)> storeNumber;                // 0 = none
        std::function<void(uint16_t, uint8_t)> storeSession;      // session 0 = clear
        std::function<void(Naming)> storeNaming;                  // kept with the session entry
        std::function<void()> enterQuiet;  // runtime join: stop normal operation
        std::function<void()> restart;
        std::function<Health()> health;
        std::function<uint32_t()> fwBuild;
    };

    struct Round {
        bool known = false;
        uint16_t id = 0;
        uint16_t seq = 0;
        RoundType type = RoundType::Idle;
        Phase phase = Phase::Closed;
        uint16_t keyMask = 0;
        uint8_t keyColor[5] = {};
        uint8_t min = 0, max = 0, redMax = 0, greenMin = 0;
        uint16_t winner = 0;
        uint8_t correct = 0;
        Hold hold = Hold::Frei;
        bool firstOnly = false;    // only the first answer counts (kStateFirstOnly)
        bool winnerWrong = false;  // the race winner's answer rated wrong (kStateWinnerWrong)
        bool rainbow = false;      // a scale of 24 steps in the rainbow colours (kStateRainbow)
        bool tilt = false;         // a scale whose value comes from the tilt (kStateTilt)
        bool hasStart = false;     // a zone scale starting at `correct` (kStateStart)
        bool review = false;       // the answer review is released (kStateReview)
        bool reviewNoted = false;  // the newest review entry is this round's
        uint16_t answering = 0;    // race: the number answering now, 0 = none
        uint16_t answerMs = 0;     // its answer time
        bool deadlineKnown = false;
        uint32_t deadline = 0;    // local end of the answer time
        uint32_t turnSeenMs = 0;  // when this turn came
        uint32_t resultMs = 0;    // when correct, winner or the rating last changed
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
               uint8_t storedChannel, Naming storedNaming, uint32_t now) {
        _io = io;
        memcpy(_mac, mac, 6);
        _comboFrom = now;
        _number = (number >= 1 && number <= kMaxNumber) ? number : 0;
        if (wantsQuietBoot(storedSession, storedChannel)) {
            _session = storedSession;
            _sessionChannel = storedChannel;
            _naming = storedNaming <= Naming::Named ? storedNaming : Naming::None;
            _tune(storedChannel);
            _state = State::RejoinListen;
            _deadline = now + kRejoinListenMs;
        }
    }

    // Whether this device may join on a buzz press: it has a buzz key and is
    // not the bridge.
    void setCanJoin(bool can) { _canJoin = can; }

    void onFrame(const uint8_t* d, size_t len, int8_t rssi, uint32_t now) {
        if (!quizFrameLenOk(d, len)) return;
        QuizHeader h;
        memcpy(&h, d, sizeof(h));
        if (h.proto != kProto || h.origin != 0) return;  // bridge frames only
        if (_state == State::Leaving) return;
        if (_state == State::Normal) {
            if (h.type == kMsgQuizInvite) _onInviteNormal(d, len, now);
            return;
        }
        uint16_t session;
        memcpy(&session, d + sizeof(QuizHeader), 2);
        if (session != _session) return;

        switch (h.type) {
            case kMsgQuizInvite: {
                QuizInviteMsg m;
                decodeFrame(d, len, kMsgQuizInvite, m);
                _followChannel(m.channel);
                _loginOpenUntil = now + kLoginOpenHoldMs;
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
                break;
            default:
                break;
        }
    }

    // The orientation sensor's current 6D position (lageFromD6d), on every
    // change it reports.
    void onRawLage(Lage raw, uint32_t now) {
        if (_state != State::Normal && _state != State::Leaving) _lage.onRaw(raw, now);
    }

    // Raw key edge. ms is the moment of the edge (millis()). The power key
    // and keys without a role are not part of the game.
    void onKey(Key k, bool pressed, uint32_t ms, uint32_t now) {
        if ((uint8_t)k >= (uint8_t)Key::Power) return;
        _down[(uint8_t)k] = pressed;
        if (pressed) _downAt[(uint8_t)k] = ms;
        if (_state == State::Member && k == Key::Buzz && letgoRound()) {
            _letgoKey(pressed, ms, now);
            return;
        }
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
        if (_state != State::Normal && _state != State::Leaving) _tickLage(now);
        switch (_state) {
            case State::Normal:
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
        const uint16_t combo = (1u << (uint8_t)Key::Buzz) | (1u << (uint8_t)Key::Enter);
        if ((letgoRound() || (_round.known && _round.type == RoundType::Move &&
                              (_round.keyMask & combo) == combo)) &&
            _round.phase != Phase::Closed)
            _comboFrom = now;
        if (_comboHeld(now) || now - _lastGatewayMs >= kAutoReleaseMs) {
            _leave(now);
            return;
        }
        _serviceChannelSwitch(now);
        _serviceSearch(now);
        _serviceSend(now);
        _serviceKeys(now);
        _serviceRepeat(now);
        if ((int32_t)(now - _nextStatusAt) >= 0) {
            _sendStatus(0);
            _nextStatusAt = now + _statusInterval();
        }
    }

    // ── View for rendering and the bridge glue ──────────────────────────────
    State state() const { return _state; }
    bool inSession() const { return _state != State::Normal; }
    bool inviteVisible(uint32_t now) const {
        return _canJoin && _inviteValid && now - _inviteMs < kInviteVisibleMs;
    }
    uint16_t number() const { return _number; }
    uint16_t session() const { return _session; }
    uint8_t channel() const { return _channel; }
    const Round& round() const { return _round; }
    uint8_t value() const { return _val; }
    bool confirmed() const { return _confirmed; }
    // When the bridge's echo last confirmed the value (millis()).
    uint32_t confirmedMs() const { return _confirmedMs; }
    // A round with firstOnly whose answer has gone out: the keys take no
    // other answer.
    bool answerLocked() const {
        return (_round.firstOnly || confirmEnter()) && _val != kNoValue && _reported;
    }
    // A scale that Enter logs in (link `confirm`): Up and Down set the value,
    // Enter sends it, then it stays.
    bool confirmEnter() const {
        return _round.type == RoundType::Scale && (_round.keyMask & (1u << (uint8_t)Key::Enter));
    }
    // A zone scale's value before the first tap (link `start`), else kNoValue.
    uint8_t scaleStart() const { return _round.hasStart ? _round.correct : kNoValue; }
    uint32_t gatewayAgeMs(uint32_t now) const { return now - _lastGatewayMs; }
    uint32_t admittedAgeMs(uint32_t now) const { return now - _admittedAt; }
    bool searching() const { return _searching; }
    bool loginOpen(uint32_t now) const { return (int32_t)(_loginOpenUntil - now) > 0; }

    Naming naming() const { return _naming; }
    bool named() const { return _naming == Naming::Named; }
    uint32_t namingMs() const { return _namingMs; }  // the last choice (millis())
    // Up / Down choose named or anonymous: a member while login is open and
    // no round other than idle runs.
    // This device answers in the race now (link `game answering`).
    bool answeringMe() const {
        return _round.known && _round.type == RoundType::Race && _round.answering != 0 &&
               _round.answering == _number && _round.winner != _number;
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
    // `game countdown`) runs for this one: an open choice or zone scale.
    bool countdownMe() const {
        return _round.known && _round.phase == Phase::Open && _round.answering == 0 &&
               _round.answerMs != 0 && _round.deadlineKnown && _val == kNoValue &&
               (_round.type == RoundType::Choice ||
                (_round.type == RoundType::Scale && !_round.rainbow));
    }

    bool namingOpen(uint32_t now) const {
        return _state == State::Member && loginOpen(now) &&
               !(_round.known && _round.type != RoundType::Idle);
    }

    // The answer review shows (owner, 2026-11-10): the console released it
    // (link `game review`), the centre key is held, and the device takes no
    // input: no round is open and it has no answer turn.
    bool reviewShown() const {
        return _state == State::Member && _round.review && _down[(uint8_t)Key::Enter] &&
               !(_round.type != RoundType::Idle && _round.phase == Phase::Open) && !answeringMe();
    }
    // The questions in the review since the join, the newest kScoreCount;
    // i = 0 is the oldest.
    uint8_t reviewCount() const { return _reviewCount; }
    Outcome reviewOutcome(uint8_t i) const { return _reviewLog[i]; }

    // The accepted orientation (reported in status frames), Unknown until one is.
    Lage lage() const { return _lage.accepted(); }
    // The orientation whose key mapping and display apply now.
    Lage inputLage() const { return _shown; }
    const LageAnim& lageAnim() const { return _anim; }
    uint8_t pressCount() const { return _logCount; }
    const Press& press(uint8_t i) const { return _log[i]; }

    // The round requires another orientation: keys do nothing, nothing is
    // reported (announced and open; a closed round shows its result). An
    // unknown orientation never locks.
    bool locked() const {
        if (!_round.known || _round.type == RoundType::Idle || _round.phase == Phase::Closed ||
            _shown == Lage::Unknown)
            return false;
        Lage need = requiredLage(_round.hold);
        return need != Lage::Unknown && !lageFits(_shown, need);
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
        return _state == State::Member && _round.known && _round.type == RoundType::Scale &&
               _round.tilt && _round.phase == Phase::Open && _round.startKnown &&
               (int32_t)(now - _round.startMs) >= 0 && !locked();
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

    // Invite seen in normal operation.
    bool _inviteValid = false;
    uint32_t _inviteMs = 0;
    uint16_t _inviteSession = 0;
    uint8_t _inviteChannel = 0;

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
    uint32_t _nextStatusAt = 0;
    uint8_t _pendingChannel = 0;
    uint32_t _switchAt = 0;
    bool _searching = false;
    uint32_t _searchNextAt = 0;
    Naming _naming = Naming::None;
    uint32_t _namingMs = 0;

    // Answer review, oldest first; RAM only.
    Outcome _reviewLog[kScoreCount] = {};
    uint8_t _reviewCount = 0;

    // Round and own value.
    Round _round;
    uint8_t _val = kNoValue;
    uint8_t _vseq = 0;
    uint32_t _inputMs = 0;  // moment of the last input (millis())
    bool _confirmed = false;
    uint32_t _confirmedMs = 0;
    bool _reported = false;     // the value went out at least once
    bool _answerGiven = false;  // race: this device answered with an answer key
    bool _sendArmed = false;
    uint32_t _nextSendAt = 0;
    uint32_t _lastSendMs = 0;  // the last report sent
    TiltFilter _tilt;
    uint32_t _retryMs = 0;

    uint8_t _valLage = 0;  // Lage of the last input
    // Move round: unacknowledged presses, oldest first.
    Press _log[kKeyLogDepth] = {};
    uint8_t _logCount = 0;
    uint8_t _kseq = 0;
    uint32_t _nextKeysAt = 0;
    uint32_t _keysRetryMs = 0;

    // Orientation.
    LageFilter _lage;
    Lage _shown = Lage::Unknown;
    LageAnim _anim;

    // Key state for the leave combination.
    bool _down[11] = {};
    uint32_t _downAt[11] = {};
    Key _repeatKey = Key::None;  // the last key pressed, for the scale repeat
    uint32_t _repeatAt = 0;
    uint32_t _comboFrom = 0;  // the leave combination counts from here on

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

    void _onInviteNormal(const uint8_t* d, size_t len, uint32_t now) {
        QuizInviteMsg m;
        if (!decodeFrame(d, len, kMsgQuizInvite, m)) return;
        if (m.h.fleet != 0 && m.h.fleet != kDeviceFleet) return;
        if (m.session == 0 || m.channel < kMinChannel || m.channel > kMaxChannel) return;
        _inviteValid = true;
        _inviteMs = now;
        _inviteSession = m.session;
        _inviteChannel = m.channel;
    }

    void _joinFromInvite(uint32_t now) {
        if (_io.enterQuiet) _io.enterQuiet();
        _session = _inviteSession;
        _sessionChannel = _inviteChannel;
        _naming = Naming::None;
        _reviewCount = 0;
        _tune(_inviteChannel);
        _lastGatewayMs = now;
        _startJoin(/*pressed=*/true, /*rejoin=*/false, now);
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
        if (_state == State::Joining) {
            _state = State::Member;
            _admittedAt = now;
            _round = Round{};
            _resetValue();
            _persistSession();
        }
        _sendStatus(0);
        _nextStatusAt = now + _statusInterval();
    }

    void _onState(const uint8_t* d, size_t len, uint32_t now) {
        QuizStateMsg m;
        if (!decodeFrame(d, len, kMsgQuizState, m)) return;
        if (m.roundType >= kRoundTypeCount || m.phase >= kPhaseCount || m.hold >= kHoldCount)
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
                _round = Round{};
                _resetValue();
            }
            if (restarted) {
                // The new bridge holds no values yet: report the own one again.
                _round.startKnown = false;
                if (_val != kNoValue) {
                    _confirmed = false;
                    _sendArmed = true;
                    _retryMs = 0;
                    _nextSendAt = now + _rand(kRetryMinMs, kRetryMaxMs);
                }
                if (_logCount > 0) {
                    _keysRetryMs = 0;
                    _nextKeysAt = now + _rand(kRetryMinMs, kRetryMaxMs);
                }
            }
            _round.known = true;
            _round.id = m.roundId;
            _round.seq = m.stateSeq;
            _round.type = (RoundType)m.roundType;
            _round.phase = (Phase)m.phase;
            _round.keyMask = m.keyMask;
            memcpy(_round.keyColor, m.keyColor, sizeof(_round.keyColor));
            _round.min = m.scaleMin;
            _round.max = m.scaleMax;
            _round.redMax = m.redMax;
            _round.greenMin = m.greenMin;
            bool winnerWrong = (m.h.flags & kStateWinnerWrong) != 0;
            if (m.winner != _round.winner || m.correct != _round.correct ||
                winnerWrong != _round.winnerWrong)
                _round.resultMs = now;
            _round.winner = m.winner;
            _round.correct = m.correct;
            _round.winnerWrong = winnerWrong;
            _round.hold = (Hold)m.hold;
            _round.firstOnly = (m.h.flags & kStateFirstOnly) != 0;
            _round.rainbow = (m.h.flags & kStateRainbow) != 0;
            _round.tilt = (m.h.flags & kStateTilt) != 0;
            _round.hasStart = (m.h.flags & kStateStart) != 0;
            _round.review = (m.h.flags & kStateReview) != 0;
            if (m.turn != _round.answering || m.turnMs != _round.answerMs) {
                _round.answering = m.turn;
                _round.answerMs = m.turnMs;
                _round.turnSeenMs = now;
                _round.deadlineKnown = false;
                _answerGiven = false;
            }
            // Fest: the orientation at the moment the round opens stays.
            if (_fixesLage() && !_round.fixedKnown && _round.type != RoundType::Idle &&
                _round.phase == Phase::Open) {
                _round.fixed = _lage.accepted();
                _round.fixedKnown = true;
            }
        }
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
        // A buzzer already held when a letgo round comes holds.
        if (newRound && letgoRound() && _down[(uint8_t)Key::Buzz]) _letgoKey(true, now, now);
        _applyEcho(m, now);
        _noteOutcome();
    }

    // This device's entry of the bridge's echo.
    void _applyEcho(const QuizStateMsg& m, uint32_t now) {
        if (_number == 0 || _number < m.echoFirst || _number >= m.echoFirst + m.echoCount) return;
        uint8_t echo = m.echo[_number - m.echoFirst];
        if (_round.type == RoundType::Move) {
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
        bool echoAnswer = echo != kNoValue && (echo & kEchoAnswer);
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
        // Echo: confirm, or resend if the bridge holds something else. A
        // race answer counts only as its marked echo, not as the buzz.
        if (_val == kNoValue) return;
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

    // The current round's entry in the answer review, once it counts: a
    // choice with `correct` and a rainbow scale with `correct` (own value
    // against it), a race once it has a winner or is closed (a winner right
    // or wrong as rated, the others unanswered; each device keeps the last
    // rating it had). The entry follows later changes of the round. Polls,
    // zone scales and move rounds do not count.
    void _noteOutcome() {
        const Round& r = _round;
        Outcome o = Outcome::Unanswered;
        switch (r.type) {
            case RoundType::Choice:
                if (r.phase != Phase::Closed || r.correct == 0) return;
                if (_val != kNoValue) o = _val == r.correct ? Outcome::Right : Outcome::Wrong;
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
            if (_reviewCount == kScoreCount) {
                for (uint8_t i = 1; i < kScoreCount; i++) _reviewLog[i - 1] = _reviewLog[i];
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
               m.scaleMax == r.max && m.redMax == r.redMax && m.greenMin == r.greenMin &&
               m.winner == r.winner && m.correct == r.correct && m.hold == (uint8_t)r.hold &&
               ((m.h.flags & kStateFirstOnly) != 0) == r.firstOnly &&
               ((m.h.flags & kStateWinnerWrong) != 0) == r.winnerWrong &&
               ((m.h.flags & kStateRainbow) != 0) == r.rainbow &&
               ((m.h.flags & kStateReview) != 0) == r.review &&
               ((m.h.flags & kStateTilt) != 0) == r.tilt &&
               ((m.h.flags & kStateStart) != 0) == r.hasStart && m.turn == r.answering &&
               m.turnMs == r.answerMs;
    }

    void _resetValue() {
        _val = kNoValue;
        _vseq = 0;
        _inputMs = 0;
        _valLage = 0;
        _confirmed = false;
        _confirmedMs = 0;
        _reported = false;
        _answerGiven = false;
        _sendArmed = false;
        _retryMs = 0;
        // Move: the press counter restarts per round and with every join.
        _logCount = 0;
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
        if (locked()) return;
        Key k = roundKey(logicalInput(_shown, phys));
        if (namingOpen(now) && (k == Key::Up || k == Key::Down)) {
            _setNaming(k == Key::Up ? Naming::Named : Naming::Anonymous, now);
            return;
        }
        // The answering race device: its first answer key is the answer, in
        // any phase, within its answer time.
        if (answerOpen(ms) && choiceAnswer(k) != 0 && (_round.keyMask & (1u << (uint8_t)k))) {
            _answerGiven = true;
            _setValue(choiceAnswer(k), ms, now, 0);
            return;
        }
        if (!keyFree(k, ms)) {
            // Round format v0, "Nummern": a member pressing the buzzer while
            // login is open reports itself again, marked as pressed.
            if (k == Key::Buzz && loginOpen(now)) _sendStatus(kStatusJoin | kStatusPressed);
            return;
        }
        switch (_round.type) {
            case RoundType::Race:
                if (k == Key::Buzz && _val == kNoValue) _setValue(1, ms, now, 0);
                break;
            case RoundType::Choice: {
                uint8_t a = choiceAnswer(k);
                if (a == 0) break;
                if (_val == kNoValue || (kChoiceChangeAllowed && !_round.firstOnly && a != _val))
                    _setValue(a, ms, now, 0);
                break;
            }
            case RoundType::Scale:
                if (k == Key::Enter)
                    _scaleEnter(ms, now);
                else
                    _scaleTap(k, ms, now);
                break;
            case RoundType::Move:
                // One press, one event: only press edges of free keys (the
                // directions, enter and buzz in the round) reach this point.
                _pressKey(k, phys, now);
                break;
            default:
                break;
        }
    }

    // One step of a scale value with Up or Down (k: logical).
    void _scaleTap(Key k, uint32_t ms, uint32_t now) {
        if ((k != Key::Up && k != Key::Down) || _round.max < _round.min || answerLocked()) return;
        uint8_t steps = (uint8_t)(_round.max - _round.min + 1);
        uint8_t v;
        if (_val == kNoValue && _round.hasStart) {
            // The first tap steps from the start value (link `start`).
            uint8_t s = scaleStart();
            v = k == Key::Up ? (s < _round.max ? (uint8_t)(s + 1) : s)
                             : (s > _round.min ? (uint8_t)(s - 1) : s);
        } else if (_val == kNoValue) {
            // Proposal 2: the first tap sets the middle.
            v = k == Key::Up ? (uint8_t)(_round.min + steps / 2)
                             : (uint8_t)(_round.min + (steps - 1) / 2);
        } else if (k == Key::Up) {
            v = _val < _round.max ? (uint8_t)(_val + 1) : _val;
        } else {
            v = _val > _round.min ? (uint8_t)(_val - 1) : _val;
        }
        if (v == _val) return;
        if (confirmEnter()) {
            // Held until Enter logs it in.
            _val = v;
            _inputMs = ms;
            _valLage = (uint8_t)_shown;
            _confirmed = false;
            _sendArmed = false;
            return;
        }
        _setValue(v, ms, now, _round.firstOnly ? kScaleCommitMs : kScaleSendDelayMs);
    }

    // Enter in a scale with confirm: sends the value set, which then stays.
    void _scaleEnter(uint32_t ms, uint32_t now) {
        uint8_t v = _val != kNoValue ? _val : scaleStart();
        if (!confirmEnter() || v == kNoValue || answerLocked()) return;
        _setValue(v, ms, now, 0);
    }

    // The last key pressed, still held in a scale round: one more step per
    // kScaleRepeatMs after kScaleRepeatDelayMs.
    void _serviceRepeat(uint32_t now) {
        if (_repeatKey == Key::None) return;
        if (!_down[(uint8_t)_repeatKey] || !_round.known || _round.type != RoundType::Scale) {
            _repeatKey = Key::None;
            return;
        }
        if ((int32_t)(now - _repeatAt) < 0) return;
        _repeatAt = now + kScaleRepeatMs;
        if (locked()) return;
        Key k = roundKey(logicalInput(_shown, _repeatKey));
        if (keyFree(k, now)) _scaleTap(k, now, now);
    }

    void _pressKey(Key k, Key phys, uint32_t now) {
        _kseq = (uint8_t)(_kseq % 255 + 1);  // 1-255, then 1: 0 means none
        if (_logCount == kKeyLogDepth) {     // keep the newest kKeyLogDepth
            for (uint8_t i = 1; i < _logCount; i++) _log[i - 1] = _log[i];
            _logCount--;
        }
        _log[_logCount++] = Press{_kseq, k, phys, _shown};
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
        _keysRetryMs = _keysRetryMs == 0
                           ? _rand(kRetryMinMs, kRetryMaxMs)
                           : (_keysRetryMs * 2 > kRetryCapMs ? kRetryCapMs : _keysRetryMs * 2);
        _nextKeysAt = now + _keysRetryMs;
    }

    Lage _targetLage() const {
        if (_round.known && _fixesLage() && _round.fixedKnown) return _round.fixed;
        return _lage.accepted();
    }

    // A newly accepted orientation goes out at once; its key mapping applies
    // once its change animation has run.
    void _tickLage(uint32_t now) {
        if (_lage.tick(now) && _state == State::Member) _sendStatus(0);
        if (_anim.on && now - _anim.start >= lageAnimMs(_anim.from, _anim.to)) {
            _shown = _anim.to;
            _anim.on = false;
        }
        Lage target = _targetLage();
        if (!_anim.on && target != _shown) {
            _anim.on = true;
            _anim.from = _shown;
            _anim.to = target;
            _anim.start = now;
        }
    }

    void _setValue(uint8_t v, uint32_t ms, uint32_t now, uint32_t delayMs) {
        _val = v;
        _vseq++;
        _inputMs = ms;
        _valLage = (uint8_t)_shown;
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

    bool _comboHeld(uint32_t now) const {
        const uint8_t b = (uint8_t)Key::Buzz, e = (uint8_t)Key::Enter;
        if (!_down[b] || !_down[e]) return false;
        uint32_t since = (int32_t)(_downAt[b] - _downAt[e]) > 0 ? _downAt[b] : _downAt[e];
        if ((int32_t)(_comboFrom - since) > 0) since = _comboFrom;
        return (int32_t)(now - since) >= (int32_t)kLeaveComboMs;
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
        _state = State::Leaving;
        _deadline = now + kLeaveRestartDelayMs;
    }

    uint32_t _statusInterval() {
        return _rand(kStatusPeriodMs - kStatusJitterMs, kStatusPeriodMs + kStatusJitterMs);
    }

    Health _health() { return _io.health ? _io.health() : Health{}; }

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

    void _sendStatus(uint8_t flags) {
        QuizStatusMsg m{};
        _fillHeader(m.h, kMsgQuizStatus);
        m.session = _session;
        memcpy(m.mac, _mac, 6);
        m.fwBuild = _io.fwBuild ? _io.fwBuild() : 0;
        Health hl = _health();
        m.battery = hl.battery;
        m.flags =
            (uint8_t)(flags | (hl.charging ? kStatusCharging : 0) | (named() ? kStatusNamed : 0));
        m.rssi = _lastRssi;
        m.lastRoundId = _round.known ? _round.id : 0;
        m.lastStateSeq = _round.known ? _round.seq : 0;
        m.lage = (uint8_t)_lage.accepted();
        _send(&m, sizeof(m));
    }

    void _send(const void* m, size_t len) {
        if (_io.send) _io.send((const uint8_t*)m, len);
    }
};

}  // namespace game
