#pragma once
#include <stdint.h>
#include <string.h>

#include <functional>
#include <new>

#include "GameConfig.h"
#include "GameFrames.h"
#include "GameTypes.h"
#include "InputRule.h"
#include "Lage.h"
#include "Share.h"
#include "Votes.h"

namespace game {

// Bridge (gateway) role, radio side: repeats the session and round state the
// console sets, invites while login is open, admits and releases devices,
// keeps the latest value per device for the echo, and hands everything to
// the USB link through Listener and the device table (gateway protocol v0).
// In a move round it passes each key press on once, through a queue the
// link drains (firmware spec "Lage v0"). Scenes and direct mode (Buzzer API
// levels 2 and 3): a round's display rules, scene looks at rest, flashes,
// the devices in direct mode with their pixels, beats and holds, and their
// raw key edges and rated presses.
//
// Plain C++: radio and channel come in through Io, so this runs on the host.
class Bridge {
   public:
    struct Io {
        std::function<void(const uint8_t*, size_t)> send;
        std::function<void(uint8_t)> setChannel;
        std::function<void()> enterQuiet;  // a session starts: the radio belongs to the game
        std::function<void()> leaveQuiet;  // the session ended: normal operation again
        std::function<uint32_t(uint32_t, uint32_t)> randomRange;  // inclusive
    };

    struct JoinInfo {
        uint8_t mac[6];
        uint16_t n;  // 0 = no stored number
        uint32_t fw;
        uint8_t proto;
        uint16_t fleet;
        uint8_t battery;
        bool charging;
        int8_t rssi;
        bool pressed;
        bool rejoin;
        bool named;      // plays visibly (playsVisibly)
        bool chosen;     // the player chose name or anonymous
        bool teacher;    // the teacher device (kStatusTeacher)
        uint8_t lage;    // Lage it stands in, 0 = unknown
        uint8_t keymap;  // Lage of its key mapping, 0 = unknown
        caps::Ident ident;
    };

    struct Listener {
        virtual ~Listener() = default;
        virtual void onJoin(const JoinInfo& j) = 0;
        virtual void onAdmitted(const ReqId& id, const uint8_t* mac, uint16_t n) = 0;
        virtual void onAdmitTimeout(const ReqId& id, const uint8_t* mac, uint16_t n) = 0;
        virtual void onSessionEnded(const ReqId& id) = 0;
        // A key of a teacher device (QuizTeacher), each command once.
        virtual void onTeacher(uint16_t n, const uint8_t* mac, uint8_t key, bool hold) = 0;
        // A member said goodbye (kByeOff, kByeLeave), once: off = switched
        // off, it keeps its number; else it left and its number is free.
        virtual void onBye(uint16_t n, const uint8_t* mac, bool off) {
            (void)n;
            (void)mac;
            (void)off;
        }
        // A member's help mark (owner, 2026-12-15, #603): its running number
        // 1-255, once per number and device.
        virtual void onHelp(uint16_t n, const uint8_t* mac, uint8_t seq) {
            (void)n;
            (void)mac;
            (void)seq;
        }
    };

    // Per device number, the latest value of the running round and the last status.
    struct Device {
        uint8_t mac[6];
        bool macKnown;
        bool hasValue;
        bool vseqReset;  // accept the next report regardless of valueSeq
        bool late;
        uint8_t value;
        uint8_t vseq;
        int8_t valueRssi;
        uint8_t valueBattery;
        uint16_t arr;
        int32_t t;
        bool hasStatus;
        bool charging;
        uint8_t proto;
        uint8_t battery;
        int8_t rssi;
        uint8_t rest;  // from the last status: fleet::Rest (provisional), 0 = unknown
        uint32_t fw;
        uint16_t lastRound;
        uint16_t lastSeq;
        uint8_t lage;        // from the last status, 0 = unknown
        uint8_t keymap;      // key mapping from the last status, 0 = not reported
        caps::Ident ident;   // from the last status, zero = not reported
        bool named;          // from the last status: plays visibly (playsVisibly)
        bool chosen;         // from the last status: the player chose
        bool teacher;        // from the last status (kStatusTeacher)
        uint8_t teacherSeq;  // last QuizTeacher seq passed on, 0 = none
        uint8_t valueLage;   // the value's input orientation, 0 = unknown
        uint8_t keySeq;      // move round: last kseq passed on, kNoKeySeq = none
        bool answerTaken;    // race: the value is the answering device's answer
        uint16_t pseudonym;  // its number in this round's lines, 0 = none yet
        uint8_t mark;        // move round: its colour mark, kNoMark = none yet
        uint8_t avatar;      // its avatar for the session, kNoAvatar = none
        uint8_t at;          // pick round: the avatar under its frame, 0 = not placed yet
        bool dirtyValue;
        bool dirtyDevice;
        bool dirtyPick;   // pick round: frame or avatar changed since the last `pick` line
        uint32_t seenAt;  // bridge time of its last frame (hub display)
        bool off;         // said goodbye switched off (kByeOff), until heard again
        uint8_t help;     // running number of its last help mark passed on, 0 = none
        // Roles for the session (#573, docs/glossary.md): it operates the
        // session between rounds, a kid plays.
        bool operates;
        bool kid;
        // Buzzer teilen (Share.h): the people at this buzzer as its status
        // says, 0 = not said; person 2-4: this entry is one of them, with a
        // number of its own (share::personNumber) and the buzzer's status.
        uint8_t people;
        uint8_t person;
    };

    // A key press of a move round waiting for its USB line.
    struct KeyEvent {
        uint16_t n;
        uint16_t round;
        uint8_t kseq;
        uint8_t key;   // Key
        uint8_t lage;  // Lage, 0 = unknown: key is the physical one
        bool anon;     // pressed in an anonymous round by a device other than the teacher
    };

    // Keys held and orientation of a device during login (QuizLive), waiting
    // for its USB line.
    struct LiveEvent {
        uint16_t n;
        uint16_t keys;  // physical, bit = (uint8_t)Key
        uint8_t lage;   // Lage of the key mapping, 0 = unknown (hochkant)
        uint8_t pose;   // Lage the device stands in, 0 = none
    };

    struct RoundCmd {
        uint16_t round = 0;
        RoundType type = RoundType::Idle;
        Phase phase = Phase::Closed;
        uint16_t keyMask = 0;
        uint8_t keyColor[5] = {};
        uint8_t min = 0, max = 0;
        // Owner (2026-11-14, "LED-Leiste"): how the column shows a scale
        // (QuizState scaleLook); with kScaleOwnColors one colour per value,
        // min first (QuizPalette).
        uint8_t look = 0;
        uint8_t colors[kScaleMaxSteps][3] = {};
        bool hasOpenIn = false;
        uint16_t openInMs = 0;
        uint16_t winner = 0;
        uint8_t correct = 0;
        // A choice with several right answers (kState2Multi): correct is a
        // mask (game::rightMask). Part of the result like correct.
        bool multi = false;
        Hold hold = Hold::Frei;
        uint8_t allow = 0;         // allowed orientations (lageBit), 0 = all
        bool firstOnly = false;    // only each device's first answer counts
        bool winnerWrong = false;  // the quizmaster rated the winner's answer wrong
        bool rainbow = false;      // scale of 21 steps shown as the rainbow
        bool anonymous = false;    // no result colours on the devices
        bool ended = false;        // idle: a block of the quiz ended (kStateEnded)
        bool hasInput = false;     // link field `input`: sent as QuizRules
        InputRule input;
        bool tilt = false;      // scale whose value comes from the device's tilt
        bool hasStart = false;  // zone scale: the value before the first tap
        uint8_t start = 0;
        // A pick round (link type pick, owner 2026-12-08): a move round on
        // the radio whose presses the bridge takes itself, to move each
        // player's frame over the avatars 1-pickCount on a grid of pickCols
        // columns and to give the avatar under it at Enter.
        bool pick = false;
        uint8_t pickCount = 0;
        uint8_t pickCols = 0;
        bool hasShow = false;  // link field `show`: sent as QuizShow
        QuizShowMsg show{};    // header filled at send
        // Melden (owner, 2026-12-15): a race round where the big button
        // raises the hand (QuizState kState2Raise).
        bool raise = false;
    };

    // Devices a scene or a flash is for: every device but the teacher
    // device, or the numbers in map (targetHas).
    struct Targets {
        bool all = false;
        uint8_t map[kTargetBytes] = {};
    };

    // A key edge, an orientation change, a rated press or counted presses
    // of a device in direct mode (QuizRaw), waiting for its USB line.
    struct RawEvent {
        uint16_t n;
        RawKind kind;
        uint8_t key;     // Key of an edge or a press
        uint8_t value;   // Key: 1 down, 0 up; Lage: the Lage; Beat: BeatRating; Count: presses
        int16_t offset;  // Beat: ms from the full moment
        uint16_t beat;   // Beat: the full moment
        uint16_t period;
    };

    // `game beat`: period 0 ends the beat.
    struct BeatCmd {
        uint16_t period = 0;
        uint16_t perfect = 0, good = 0;
        uint8_t rgb[3] = {};
        uint16_t keys = 0;  // bit = (uint8_t)Key
        bool restart = false;
        bool center = false;  // fill from both ends to the middle
        uint8_t base = 0;     // 0-kBeatBaseMax: share of the column that stays lit
    };

    // The keys of a pick round: the four directions move the frame, Enter
    // takes the avatar under it; all light white.
    static void pickKeys(RoundCmd& c) {
        c.keyMask = 0;
        memset(c.keyColor, 0, sizeof(c.keyColor));
        for (Key k : {Key::Up, Key::Down, Key::Left, Key::Right, Key::Enter}) {
            c.keyMask |= (uint16_t)(1u << (uint8_t)k);
            setKeyColor(c.keyColor, (uint8_t)k, (uint8_t)Color::White);
        }
    }

    struct StateInfo {
        uint16_t round;
        uint16_t seq;
        RoundType type;
        Phase phase;
        bool sinceOpenValid;
        int32_t sinceOpenMs;
        bool closedValid;
        int32_t closedAtMs;
    };

    enum class Err : uint8_t {
        None,
        NoSession,
        SessionActive,
        RoundFixed,
        BadPhase,
        NoMemory,
        Full,
        Anonymous,
        Taken  // the avatar belongs to another device
    };

    ~Bridge() {
        delete[] _devs;
        delete[] _admits;
        delete[] _keys;
        delete[] _live;
        delete[] _looks;
        delete[] _directs;
        delete[] _raw;
        delete[] _avatarLooks;
    }

    void begin(const Io& io, Listener* listener) {
        _io = io;
        _listener = listener;
    }

    // The hub's technical log (docs/techlog.md): each member's status with a
    // power report, and for each accepted value the time from the press to
    // its arrival here (the press's debounce included).
    using PowerFn =
        std::function<void(const uint8_t* mac, const energy::Report& r, uint8_t battery)>;
    using LatencyFn = std::function<void(const uint8_t* mac, uint32_t ms)>;
    void setTechFns(PowerFn power, LatencyFn latency) {
        _powerFn = power;
        _latencyFn = latency;
    }
    // The hub's device list: each member's volume and brightness as its
    // status reports them (owner, 2026-12-17).
    using SettingsFn = std::function<void(const uint8_t* mac, const fleet::SettingsReport& r,
                                          const fleet::DiagReport& diag)>;
    void setSettingsFn(SettingsFn f) { _settingsFn = f; }

    // ── Commands (fields already validated by the link) ──────────────────────
    Err session(uint16_t id, uint8_t channel, uint16_t fleet, bool login, uint32_t now) {
        if (_ending) return Err::NoSession;
        if (_active && id != _session) return Err::SessionActive;
        if (!_active) {
            if (!_devs) _devs = new (std::nothrow) Device[kMaxNumber + 1]();
            if (!_admits) _admits = new (std::nothrow) PendingAdmit[kMaxPendingAdmits]();
            if (!_keys) _keys = new (std::nothrow) KeyEvent[kKeyQueueBridge]();
            if (!_live) _live = new (std::nothrow) LiveEvent[kLiveQueueBridge]();
            if (!_looks) _looks = new (std::nothrow) Look[kSceneLooks]();
            if (!_raw) _raw = new (std::nothrow) RawEvent[kRawQueueBridge]();
            if (!_devs || !_admits || !_keys || !_live || !_looks || !_raw) return Err::NoMemory;
            if (!_quiet) {
                _quiet = true;
                if (_io.enterQuiet) _io.enterQuiet();
            }
            _clearTable();
            _keyHead = 0;
            _keyCount = 0;
            _liveHead = 0;
            _liveCount = 0;
            _rawHead = 0;
            _rawCount = 0;
            _clearLooks();
            _directCount = 0;
            _tiltPending = false;
            _ledsNext = 0;
            _directUsed = false;
            _effectLeft = 0;
            _active = true;
            _session = id;
            _channel = channel;
            _fleet = fleet;
            _login = login;
            _pendingChannel = 0;
            _admitCount = 0;
            _releaseCount = 0;
            _offChannel = false;
            _review = false;
            _paused = false;
            _pauseBy = PauseBy::None;
            _ask = false;
            _askAnon = false;
            _tones = Tones::All;
            _share = share::Mode::Off;
            _soundLeft = 0;
            _tune(channel);
            _round = RoundModel{};
            _markStateChanged(now);
            _nextInviteAt = now;
            _nextHopAt = now + kInviteHopPeriodMs;
            _lastHopAt = now;
            _hopIdx = channel;
            return Err::None;
        }
        _fleet = fleet;
        if (login && !_login) {
            _nextInviteAt = now;
            _nextHopAt = now + kInviteHopPeriodMs;
        }
        _login = login;
        if (channel != _channel && channel != _pendingChannel) {
            _pendingChannel = channel;
            _announceUntil = now + kChannelAnnounceMs;
            _nextAnnounceAt = now;
        } else if (channel == _channel) {
            _pendingChannel = 0;
        }
        return Err::None;
    }

    Err end(const ReqId& id, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        _ending = true;
        _endId = id;
        _endUntil = now + kEndReleaseMs;
        _nextEndReleaseAt = now;
        _login = false;
        _pendingChannel = 0;
        return Err::None;
    }

    Err admit(const uint8_t* mac, uint16_t n, const ReqId& id, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        // The numbers above belong to the persons at shared buzzers.
        if (_share != share::Mode::Off && n > share::kPersonBase) return Err::Full;
        PendingAdmit* slot = nullptr;
        for (uint16_t i = 0; i < _admitCount; i++)
            if (memcmp(_admits[i].mac, mac, 6) == 0) slot = &_admits[i];
        if (!slot) {
            if (_admitCount >= kMaxPendingAdmits) return Err::Full;
            slot = &_admits[_admitCount++];
        }
        memcpy(slot->mac, mac, 6);
        slot->n = n;
        slot->id = id;
        slot->startedAt = now;
        slot->nextAt = now;
        _serviceAdmits(now);
        return Err::None;
    }

    Err release(const uint8_t* mac, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        PendingRelease* slot = nullptr;
        for (uint8_t i = 0; i < _releaseCount; i++)
            if (memcmp(_releases[i].mac, mac, 6) == 0) slot = &_releases[i];
        if (!slot && _releaseCount < kMaxPendingReleases) slot = &_releases[_releaseCount++];
        if (!slot) {  // full: reuse the one closest to its end
            slot = &_releases[0];
            for (uint8_t i = 1; i < _releaseCount; i++)
                if ((int32_t)(_releases[i].until - slot->until) < 0) slot = &_releases[i];
        }
        memcpy(slot->mac, mac, 6);
        slot->until = now + kReleaseOneMs;
        slot->nextAt = now;
        for (uint16_t i = 0; i < _admitCount; i++)
            if (memcmp(_admits[i].mac, mac, 6) == 0) _removeAdmit(i--);
        for (uint16_t n = 1; n <= _maxNumber; n++)
            if (_devs[n].macKnown && memcmp(_devs[n].mac, mac, 6) == 0) {
                _clearDevice(n);
                _removeDirect(n);
            }
        _serviceReleases(now);
        return Err::None;
    }

    bool isNewRound(uint16_t roundId) const { return _active && roundId != _round.id; }

    // A frame of the hub's sync (HubSyncHead, src/display/HubSync.h) sent as
    // the bridge's own: origin 0 and the next msgId, so the mesh carries it
    // down the tree in order with the session's frames. The session's id
    // goes in as well. False outside a session.
    bool sendHubSync(uint8_t* frame, size_t len) {
        if (!_active || _ending || len < sizeof(HubSyncHead)) return false;
        HubSyncHead* s = (HubSyncHead*)frame;
        _fillHeader(s->h, kMsgHubSync);
        s->session = _session;
        _send(frame, len);
        return true;
    }

    Err round(const RoundCmd& c, uint32_t now, bool& changed) {
        changed = false;
        if (!_active || _ending) return Err::NoSession;
        RoundModel& r = _round;
        if (c.round != r.id) {
            // A new round ends the pause, whoever starts it.
            if (c.type != RoundType::Idle && _paused) {
                _paused = false;
                _pauseBy = PauseBy::None;
            }
            r = RoundModel{};
            r.id = c.round;
            r.seq = 1;
            r.type = c.type;
            r.phase = c.type == RoundType::Idle ? Phase::Closed : c.phase;
            r.keyMask = c.keyMask;
            memcpy(r.keyColor, c.keyColor, sizeof(r.keyColor));
            r.min = c.min;
            r.max = c.max;
            r.look = c.look;
            memcpy(r.colors, c.colors, sizeof(r.colors));
            r.winner = c.winner;
            r.correct = c.correct;
            r.multi = c.multi && c.correct;
            r.hold = c.hold;
            r.allow = c.allow;
            r.firstOnly = c.firstOnly;
            r.winnerWrong = c.winnerWrong;
            r.rainbow = c.rainbow;
            r.anonymous = c.anonymous;
            r.ended = c.ended;
            r.hasInput = c.hasInput;
            if (c.hasInput) ruleToFrame(c.input, r.rules);
            r.tilt = c.tilt;
            r.hasStart = c.hasStart;
            r.start = c.start;
            r.pick = c.pick && c.type == RoundType::Move;
            r.pickCount = r.pick ? c.pickCount : 0;
            r.pickCols = r.pick ? c.pickCols : 0;
            r.hasShow = c.hasShow;
            if (c.hasShow) r.show = c.show;
            r.raise = c.raise && c.type == RoundType::Race;
            // A scene lasts until the next round other than idle.
            if (r.type != RoundType::Idle) _clearLooks();
            if (r.type != RoundType::Idle) _enterPhase(r.phase, c, now);
            for (uint16_t n = nextNumber(0); n; n = nextNumber(n)) _clearValue(n);
            // The first round ends the question for the number of people.
            if (r.type != RoundType::Idle && _share == share::Mode::Ask) _share = share::Mode::On;
            if (r.pick)
                for (uint16_t n = 1; n <= _maxNumber; n++)
                    if (_devs[n].macKnown) _placeFrame(n);
            _arrivals = 0;
            changed = true;
            _markStateChanged(now);
            return Err::None;
        }
        if (c.type != r.type || c.keyMask != r.keyMask ||
            memcmp(c.keyColor, r.keyColor, sizeof(r.keyColor)) != 0 || c.min != r.min ||
            c.max != r.max || c.look != r.look ||
            memcmp(c.colors, r.colors, sizeof(r.colors)) != 0 || c.hold != r.hold ||
            c.allow != r.allow || c.firstOnly != r.firstOnly || c.rainbow != r.rainbow ||
            c.anonymous != r.anonymous || c.ended != r.ended || !_sameInput(c, r) ||
            c.tilt != r.tilt || c.hasStart != r.hasStart || c.start != r.start ||
            !_sameShow(c, r) || (c.pick && c.type == RoundType::Move) != r.pick ||
            (c.raise && c.type == RoundType::Race) != r.raise ||
            (r.pick && (c.pickCount != r.pickCount || c.pickCols != r.pickCols)))
            return Err::RoundFixed;
        Phase phase = r.type == RoundType::Idle ? Phase::Closed : c.phase;
        if ((uint8_t)phase < (uint8_t)r.phase) return Err::BadPhase;
        const bool multi = c.multi && c.correct;
        if (phase == r.phase && c.winner == r.winner && c.correct == r.correct &&
            multi == r.multi && c.winnerWrong == r.winnerWrong)
            return Err::None;
        if (phase != r.phase) _enterPhase(phase, c, now);
        r.phase = phase;
        r.winner = c.winner;
        r.correct = c.correct;
        r.multi = multi;
        r.winnerWrong = c.winnerWrong;
        r.seq++;
        changed = true;
        _markStateChanged(now);
        return Err::None;
    }

    // The race device that answers now (n 0 = none) and its answer time
    // (0 = no limit).
    Err answering(uint16_t n, uint16_t ms, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        RoundModel& r = _round;
        if (r.type != RoundType::Race) return Err::BadPhase;
        if (n == 0) ms = 0;
        if (n == r.answering && ms == r.answerMs) return Err::None;
        // Melden: the device called on puts its hand down; the others keep
        // their places and may raise theirs meanwhile.
        if (r.raise && n != 0 && n <= _maxNumber && _raised(_devs[n])) {
            Device& dv = _devs[n];
            dv.value = kNoValue;
            dv.arr = 0;
            _setDirtyValue(n);
        }
        r.answering = n;
        r.answerMs = ms;
        r.answerAt = roundClock(now);
        r.seq++;
        _markStateChanged(now);
        return Err::None;
    }

    // The running round open again (owner, 2026-12-08, the hub's teacher
    // remote: the centre key steps back from closed to open). The values
    // stay, the result and the answer time go. Not part of the link protocol.
    Err reopen(uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        RoundModel& r = _round;
        if (r.type == RoundType::Idle || r.phase != Phase::Closed) return Err::BadPhase;
        r.phase = Phase::Open;
        r.correct = 0;
        r.multi = false;
        r.winner = 0;
        r.winnerWrong = false;
        r.answering = 0;
        r.answerMs = 0;
        r.closedValid = false;
        r.seq++;
        _markStateChanged(now);
        return Err::None;
    }

    // A countdown for every device without an answer (ms 0 = none): an open
    // choice, votes or scale round, or an open race (not Melden) while no
    // device has the turn.
    Err countdown(uint16_t ms, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        RoundModel& r = _round;
        const bool race = r.type == RoundType::Race && !r.raise && r.answering == 0;
        if ((r.type != RoundType::Choice && r.type != RoundType::Votes &&
             r.type != RoundType::Scale && !race) ||
            r.phase != Phase::Open)
            return Err::BadPhase;
        if (r.answering == 0 && ms == r.answerMs) return Err::None;
        r.answering = 0;
        r.answerMs = ms;
        r.answerAt = roundClock(now);
        r.seq++;
        _markStateChanged(now);
        return Err::None;
    }

    // A sound for the devices with a piezo (docs/sound.md): a cue, or
    // stepCount steps (cue 0), for the targets. One QuizSound, kSoundRepeats
    // times. Full when the targets and the steps do not fit one frame.
    // Fields validated by the link.
    Err sound(const Targets& t, uint8_t cue, const sound::Step* steps, uint8_t stepCount,
              uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        QuizSoundMsg& m = _sound;
        m = QuizSoundMsg{};
        m.cue = cue;
        m.count = cue ? 0 : stepCount;
        m.flags = t.all ? kTargetAll : 0;
        m.mapBytes = t.all ? 0 : _mapBytes(t.map);
        if (m.count > sound::kMaxSteps || soundFrameLen(m.mapBytes, m.count) > sizeof(m))
            return Err::Full;
        memcpy(m.data, t.map, m.mapBytes);
        memcpy(m.data + m.mapBytes, steps, (size_t)m.count * sizeof(sound::Step));
        _soundSeq = (uint8_t)(_soundSeq % 255 + 1);
        m.seq = _soundSeq;
        _soundLeft = kSoundRepeats;
        _soundNextAt = now;
        if (!_offChannel) _serviceSound(now);
        return Err::None;
    }

    // The answer review for every device (owner, 2026-11-10): released
    // until switched off or the session ends, across rounds.
    Err review(bool on, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        if (on == _review) return Err::None;
        _review = on;
        _round.seq++;
        _markStateChanged(now);
        return Err::None;
    }

    // Buzzer teilen (owner, 2026-12-21, Share.h): Ask lets the players set the
    // number of people at their buzzer, until the next round starts or the
    // mode changes; Off makes every buzzer one player again, the answers of
    // the persons 2-4 go. Full: a buzzer has a number the persons need.
    Err setShare(share::Mode m, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        if ((uint8_t)m >= share::kModeCount) return Err::BadPhase;
        if (m == _share) return Err::None;
        if (m != share::Mode::Off && _maxNumber > share::kPersonBase) return Err::Full;
        if (m == share::Mode::Off)
            for (uint16_t n = 1; n <= _maxNumber; n++) _setPeople(n, 0);
        _share = m;
        _round.seq++;
        _markStateChanged(now);
        return Err::None;
    }
    share::Mode shareMode() const { return _share; }
    // Buzzers with more than one person.
    uint16_t sharedCount() const {
        uint16_t c = 0;
        for (uint16_t n = 1; n <= _maxNumber; n++) c += _devs[n].people > 1;
        return c;
    }

    // Pause of the session (owner, 2026-12-21, docs/glossary.md "Pause"):
    // the round's clocks stand still until it ends, and answers pressed
    // meanwhile do not count. It lasts until switched off, until a new round
    // or until the session ends. hold: how a program's game is held, for the
    // hub's Pausenblatt; a running pause takes a new one.
    enum class PauseBy : uint8_t { None, Program, Hub, Presenter };
    Err pause(bool on, PauseBy by, uint32_t now, Hold hold = Hold::Frei) {
        if (!_active || _ending) return Err::NoSession;
        if (by == PauseBy::Program || on != _paused) _pauseHold = hold;
        if (on == _paused) return Err::None;
        if (on) {
            _pausedAt = now;
        } else {
            uint32_t stood = now - _pausedAt;
            if (_round.opened && !_round.closedValid) _round.openAt += stood;
            _round.answerAt += stood;
        }
        _paused = on;
        _pauseBy = by;
        _round.seq++;
        _markStateChanged(now);
        return Err::None;
    }
    bool paused() const { return _active && !_ending && _paused; }
    // A device plays in direct mode: a program's game runs, its keys are the
    // program's.
    bool directRuns() const { return _directCount != 0; }
    Hold pauseHold() const { return _pauseHold; }
    // Who started or ended the last pause.
    PauseBy pauseBy() const { return _pauseBy; }
    uint32_t pausedMs(uint32_t now) const { return paused() ? now - _pausedAt : 0; }
    // The round's clock: it stands still while the session pauses.
    uint32_t roundClock(uint32_t now) const { return _paused ? _pausedAt : now; }

    // The avatar of device n (owner, 2026-12-08), kNoAvatar to take it away.
    // Each avatar belongs to at most one device; n need not have joined yet
    // (a console that restores the avatars after the bridge restarted).
    Err setAvatar(uint16_t n, uint8_t avatar, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        if (n < 1 || n > kMaxNumber || avatar > kMaxAvatar) return Err::Full;
        uint16_t holder = avatarHolder(avatar);
        if (avatar != kNoAvatar && holder != 0 && holder != n) return Err::Taken;
        uint32_t seen = n <= _maxNumber ? _devs[n].seenAt : 0;
        _noteNumber(n);
        _devs[n].seenAt = seen;  // set by the link, not heard on the radio
        Device& d = _devs[n];
        if (d.avatar == avatar) return Err::None;
        d.avatar = avatar;
        if (d.macKnown && d.hasStatus) _setDirtyDevice(n);
        if (_round.pick && d.at) _setDirtyPick(n);
        _markStateChanged(now);
        return Err::None;
    }

    // The roles of device n for the session (#573): operates and kid, -1
    // keeps one. Anonymous if it should operate and plays anonymously or is
    // the teacher device.
    Err setRole(uint16_t n, int8_t operates, int8_t kid) {
        if (!_active || _ending) return Err::NoSession;
        if (n < 1 || n > _maxNumber || !_devs[n].macKnown) return Err::Full;
        Device& d = _devs[n];
        if (operates == 1 && d.hasStatus && (!d.named || d.teacher)) return Err::Anonymous;
        bool op = operates < 0 ? d.operates : operates == 1;
        bool k = kid < 0 ? d.kid : kid == 1;
        if (op == d.operates && k == d.kid) return Err::None;
        d.operates = op;
        d.kid = k;
        if (d.hasStatus) _setDirtyDevice(n);
        return Err::None;
    }

    // A scene look for the targets while no round runs (count 0: back to
    // rest), repeated after every QuizState until the next round other than
    // idle. Each device shows the newest look that names it.
    Err scene(const Targets& t, const ShowLayer* layers, uint8_t count, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        if (_round.type != RoundType::Idle) return count == 0 ? Err::None : Err::BadPhase;
        Look* into = nullptr;
        if (t.all) {
            _clearLooks();
            into = &_looks[0];
        } else {
            // An explicit look with the same layers takes the targets, else a
            // free one, else one these targets empty.
            for (uint8_t i = 0; i < kSceneLooks && !into; i++) {
                Look& l = _looks[i];
                if (l.used && !l.all && l.count == count &&
                    memcmp(l.layers, layers, count * sizeof(ShowLayer)) == 0)
                    into = &l;
            }
            for (uint8_t i = 0; i < kSceneLooks && !into; i++) {
                Look& l = _looks[i];
                bool covered = !l.all;
                for (uint8_t b = 0; b < kTargetBytes && covered; b++)
                    covered = (l.map[b] & (uint8_t)~t.map[b]) == 0;
                if (!l.used || covered) into = &l;
            }
            if (!into) return Err::Full;
            for (uint8_t i = 0; i < kSceneLooks; i++) {
                Look& l = _looks[i];
                if (!l.used || l.all) continue;
                bool empty = true;
                for (uint8_t b = 0; b < kTargetBytes; b++) {
                    l.map[b] &= (uint8_t)~t.map[b];
                    if (l.map[b]) empty = false;
                }
                if (empty) l.used = false;
            }
        }
        if (!into->used) {
            *into = Look{};
            into->used = true;
            into->all = t.all;
            into->count = count;
            memcpy(into->layers, layers, count * sizeof(ShowLayer));
        }
        for (uint8_t b = 0; b < kTargetBytes; b++) into->map[b] |= t.map[b];
        into->gen = ++_sceneGen;
        _markStateChanged(now);
        return Err::None;
    }

    // The number that has avatar a, 0 = none.
    uint16_t avatarHolder(uint8_t a) const {
        if (!_devs || a == kNoAvatar) return 0;
        for (uint16_t n = 1; n <= _maxNumber; n++)
            if (_devs[n].avatar == a) return n;
        return 0;
    }

    // The look a device shows for avatar a (owner, 2026-12-08: colours and
    // pulsing of the figure), from the application; it stays until the
    // bridge restarts or the application sets it again. style carries the
    // Pattern and Tempo bits only.
    Err setLook(uint8_t a, const QuizLook& look) {
        if (a == kNoAvatar || a > kMaxAvatar) return Err::Full;
        if (!_avatarLooks) _avatarLooks = new (std::nothrow) QuizLook[kMaxAvatar + 1]();
        if (!_avatarLooks) return Err::NoMemory;
        _avatarLooks[a] = look;
        _avatarLooks[a].style = (uint8_t)(look.style & 0x3F);
        _avatarLookSet[a / 8] |= (uint8_t)(1u << (a % 8));
        _companionsDue = true;
        return Err::None;
    }
    void clearLook(uint8_t a) {
        if (a == kNoAvatar || a > kMaxAvatar) return;
        _avatarLookSet[a / 8] &= static_cast<uint8_t>(~(1u << (a % 8)));
        _companionsDue = true;
    }
    bool hasLook(uint8_t a) const {
        return _avatarLooks && a != kNoAvatar && a <= kMaxAvatar &&
               (_avatarLookSet[a / 8] & (1u << (a % 8)));
    }
    const QuizLook* lookOf(uint8_t a) const { return hasLook(a) ? &_avatarLooks[a] : nullptr; }

    // What device n shows now (QuizLooksMsg): in a pick round the look of the
    // avatar under its frame, its own (kLookOwn) or another (kLookPreview);
    // otherwise the look of its own avatar. Style 0: none.
    QuizLook lookFor(uint16_t n) const {
        QuizLook l{};
        if (!_devs || n < 1 || n > _maxNumber) return l;
        const Device& d = _devs[n];
        uint8_t a = _round.pick && d.at ? d.at : d.avatar;
        if (!hasLook(a)) return l;
        l = _avatarLooks[a];
        l.style = (uint8_t)(l.style | (a == d.avatar ? kLookOwn : kLookPreview));
        return l;
    }

    // A flash of rgb for ms over whatever the targets show, kEffectRepeats
    // times with one seq.
    Err effect(const Targets& t, const uint8_t* rgb, uint16_t ms, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        QuizEffectMsg& m = _effect;
        m = QuizEffectMsg{};
        _effectSeq = (uint8_t)(_effectSeq % 255 + 1);
        m.seq = _effectSeq;
        m.effect = kEffectFlash;
        memcpy(m.rgb, rgb, 3);
        m.flags = t.all ? kTargetAll : 0;
        m.mapBytes = t.all ? 0 : _mapBytes(t.map);
        memcpy(m.targets, t.map, m.mapBytes);
        _effectMs = ms;
        _effectAt = now;
        _effectNextAt = now;
        _effectLeft = kEffectRepeats;
        if (!_offChannel) _serviceEffect(now);
        return Err::None;
    }

    // Direct mode on or off for device n (Buzzer API level 3): only a device
    // that plays visibly, or the teacher device. Its round input stops
    // counting: a value it holds goes out as released. The table of devices
    // in direct mode takes its memory with the first one.
    Err direct(uint16_t n, bool on, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        Direct* d = _findDirect(n);
        if (on && !d) {
            if (selfAnonymous(n)) return Err::Anonymous;
            if (_directCount >= kDirectMax) return Err::Full;
            if (!_directs) _directs = new (std::nothrow) Direct[kDirectMax]();
            if (!_directs) return Err::NoMemory;
            d = &_directs[_directCount++];
            *d = Direct{};
            d->n = n;
            d->local.number = n;
            d->local.holdKey = kNoHoldKey;
            // A gateway that restarted counts beats and tilts anew; a random
            // start keeps a device from taking a new one for one it already ran.
            d->local.beatGen = (uint8_t)_random(1, 255);
            d->local.tiltGen = (uint8_t)_random(1, 255);
            if (n <= _maxNumber) {
                Device& dv = _devs[n];
                if (dv.hasValue && dv.value != kNoValue) {
                    dv.value = kNoValue;
                    dv.answerTaken = false;
                    _setDirtyValue(n);
                }
                dv.vseqReset = true;
                dv.keySeq = kNoKeySeq;
            }
        } else if (!on && d) {
            _removeDirect(n);
        }
        _directUsed = _directUsed || on;
        _markStateChanged(now);
        return Err::None;
    }

    // The picture of device n in direct mode, sent at once and after every
    // QuizState.
    Err leds(uint16_t n, const uint8_t (*rgb)[3]) {
        if (!_active || _ending) return Err::NoSession;
        Direct* d = _findDirect(n);
        if (!d) return Err::BadPhase;
        memcpy(d->leds.rgb, rgb, sizeof(d->leds.rgb));
        d->hasPicture = true;
        d->pending = true;
        if (!_offChannel) _serviceLeds();
        return Err::None;
    }

    // The beat of device n in direct mode: sent at once, kLocalRepeats times,
    // and after every QuizState.
    Err beat(uint16_t n, const BeatCmd& b, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        Direct* d = _findDirect(n);
        if (!d) return Err::BadPhase;
        LocalEntry& e = d->local;
        e.beatGen = (uint8_t)(e.beatGen % 255 + 1);
        e.flags =
            (uint8_t)((e.flags & kTiltZero) | (b.restart ? kBeatRestart : 0) |
                      (b.center ? kBeatCenter : 0) |
                      (uint8_t)((b.base > kBeatBaseMax ? kBeatBaseMax : b.base) << kBeatBaseShift));
        e.period = b.period;
        e.perfect = b.perfect;
        e.good = b.good;
        memcpy(e.beatRgb, b.rgb, 3);
        e.beatKeys = b.keys;
        _localChanged(*d, now);
        return Err::None;
    }

    // The hold of device n in direct mode; key kNoHoldKey ends it.
    Err hold(uint16_t n, uint8_t key, uint16_t ms, const uint8_t* rgb, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        Direct* d = _findDirect(n);
        if (!d) return Err::BadPhase;
        LocalEntry& e = d->local;
        e.holdKey = key;
        e.holdMs = key == kNoHoldKey ? 0 : ms;
        if (rgb) memcpy(e.holdRgb, rgb, 3);
        _localChanged(*d, now);
        return Err::None;
    }

    // Counting of device n in direct mode: it counts the presses of its buzz
    // key after the first and reports their number every kCountReportMs.
    Err count(uint16_t n, bool on, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        Direct* d = _findDirect(n);
        if (!d) return Err::BadPhase;
        d->counting = on;
        _localChanged(*d, now);
        return Err::None;
    }

    // The tilt of device n in direct mode: hz kTiltHzMin-kTiltHzMax, 0 ends
    // it. The device zeroes when the tilt starts or with zero. Full: already
    // kTiltDevicesMax devices with tilt.
    Err tilt(uint16_t n, uint8_t hz, bool zero, uint32_t now) {
        if (!_active || _ending) return Err::NoSession;
        Direct* d = _findDirect(n);
        if (!d) return Err::BadPhase;
        LocalEntry& e = d->local;
        bool was = e.tiltHz != 0;
        if (hz && !was && _tiltCount() >= kTiltDevicesMax) return Err::Full;
        e.tiltGen = (uint8_t)(e.tiltGen % 255 + 1);
        e.flags = (uint8_t)((e.flags & ~kTiltZero) | (hz && (zero || !was) ? kTiltZero : 0));
        e.tiltHz = hz;
        if (!hz) d->tiltPending = false;
        _localChanged(*d, now);
        return Err::None;
    }

    // ── Radio ────────────────────────────────────────────────────────────────
    void onFrame(const uint8_t* d, size_t len, int8_t rssi, uint32_t now) {
        if (!quizFrameLenOk(d, len)) return;
        _rxFrames++;
        if (!_active || _ending) return;
        _rxNow = now;
        QuizHeader h;
        memcpy(&h, d, sizeof(h));
        if (h.origin == 0) return;  // another bridge
        uint16_t session;
        memcpy(&session, d + sizeof(QuizHeader), 2);
        if (session != _session) return;
        // A person at a shared buzzer sends answers only.
        if (_share != share::Mode::Off && h.origin > share::kPersonBase && h.origin != kNoNumber &&
            h.type != kMsgQuizReport)
            return;
        if (h.type == kMsgQuizReport && h.proto == kProto) {
            QuizReportMsg m;
            decodeFrame(d, len, kMsgQuizReport, m);
            _onReport(m, rssi);
        } else if (h.type == kMsgQuizStatus) {
            QuizStatusMsg m;
            decodeFrame(d, len, kMsgQuizStatus, m);
            _onStatus(m, rssi);
        } else if (h.type == kMsgQuizKeys && h.proto == kProto) {
            QuizKeysMsg m;
            decodeFrame(d, len, kMsgQuizKeys, m);
            _onKeys(m);
        } else if (h.type == kMsgQuizTeacher && h.proto == kProto) {
            QuizTeacherMsg m;
            decodeFrame(d, len, kMsgQuizTeacher, m);
            _onTeacher(m);
        } else if (h.type == kMsgQuizLive && h.proto == kProto) {
            QuizLiveMsg m;
            decodeFrame(d, len, kMsgQuizLive, m);
            _onLive(m);
        } else if (h.type == kMsgQuizRaw && h.proto == kProto) {
            QuizRawMsg m;
            decodeFrame(d, len, kMsgQuizRaw, m);
            _onRaw(m);
        } else if (h.type == kMsgQuizTilt && h.proto == kProto) {
            QuizTiltMsg m;
            decodeFrame(d, len, kMsgQuizTilt, m);
            _onTilt(m);
        }
    }

    void tick(uint32_t now) {
        if (!_active) return;
        if (_offChannel) {
            if ((int32_t)(now - _hopReturnAt) < 0) return;
            _offChannel = false;
            _tune(_channel);
        }
        if (_ending) {
            if ((int32_t)(now - _endUntil) >= 0) {
                _active = false;
                _ending = false;
                _clearTable();
                _round = RoundModel{};
                _directCount = 0;
                _tiltPending = false;
                if (_quiet) {
                    _quiet = false;
                    if (_io.leaveQuiet) _io.leaveQuiet();
                }
                if (_listener) _listener->onSessionEnded(_endId);
                return;
            }
            if ((int32_t)(now - _nextEndReleaseAt) >= 0) {
                _sendRelease(kBroadcastMac);
                _nextEndReleaseAt = now + kBurstRepeatMs;
            }
            return;
        }
        if (_pendingChannel) {
            if ((int32_t)(now - _announceUntil) >= 0) {
                _channel = _pendingChannel;
                _pendingChannel = 0;
                _tune(_channel);
                _markStateChanged(now);
            } else if ((int32_t)(now - _nextAnnounceAt) >= 0) {
                QuizChannelMsg m{};
                _fillHeader(m.h, kMsgQuizChannel);
                m.session = _session;
                m.channel = _pendingChannel;
                m.switchInMs = (uint16_t)(_announceUntil - now);
                _send(&m, sizeof(m));
                _nextAnnounceAt = now + kBurstRepeatMs;
            }
        }
        if ((int32_t)(now - _nextStateAt) >= 0) _sendState(now);
        _serviceEffect(now);
        _serviceSound(now);
        _serviceLeds();
        _serviceLocal(now);
        _serviceAdmits(now);
        _serviceReleases(now);
        if (_login && !_pendingChannel) {
            if ((int32_t)(now - _nextInviteAt) >= 0) {
                _sendInvite();
                _nextInviteAt = now + kInviteSessionPeriodMs;
            }
            if ((int32_t)(now - _nextHopAt) >= 0 &&
                !(_hopBusy() && now - _lastHopAt < kInviteHopBusyPeriodMs)) {
                // Proposal 13: visit the next foreign channel, invite twice, return.
                _hopIdx = (uint8_t)(_hopIdx % kMaxChannel + 1);
                if (_hopIdx == _channel) _hopIdx = (uint8_t)(_hopIdx % kMaxChannel + 1);
                _tune(_hopIdx);
                for (uint8_t i = 0; i < kInvitesPerHop; i++) _sendInvite();
                _offChannel = true;
                _hopReturnAt = now + kInviteHopDwellMs;
                _nextHopAt = now + kInviteHopPeriodMs;
                _lastHopAt = now;
            }
        }
    }

    // ── State for the link ───────────────────────────────────────────────────
    bool active() const { return _active; }
    bool ending() const { return _ending; }
    bool quiet() const { return _quiet; }
    uint16_t sessionId() const { return _session; }
    // The room colour and tag the invites carry (src/game/RoomColor.h).
    void setRoom(uint8_t color, uint16_t tag) {
        _roomColor = color;
        _roomTag = tag;
    }
    uint8_t roomColor() const { return _roomColor; }
    uint16_t roomTag() const { return _roomTag; }
    // The answer keys' LED colours the members show (the hub's design,
    // stil.json "tasten"), in the order up, right, down, left, enter; the
    // companions of each QuizState carry them (QuizKeyColors). nullptr: no
    // frame, the devices keep their built-in colours. They stay for every
    // later session, as the room colour does.
    void setKeyColors(const uint8_t (*rgb)[3]) {
        bool on = rgb != nullptr;
        if (on == _keyColorsOn && (!on || memcmp(_keyColors, rgb, sizeof(_keyColors)) == 0)) return;
        _keyColorsOn = on;
        if (on) memcpy(_keyColors, rgb, sizeof(_keyColors));
        _companionsDue = true;
    }
    bool keyColorsSet() const { return _keyColorsOn; }
    uint8_t channel() const { return _pendingChannel ? _pendingChannel : _channel; }
    uint16_t fleet() const { return _fleet; }
    bool login() const { return _login; }
    bool offChannel() const { return _offChannel; }
    uint16_t maxNumber() const { return _maxNumber; }
    // The player numbers one after the other: nextNumber(0) is the first,
    // after the last buzzer (maxNumber()) come the persons 2-4 at shared
    // buzzers, 0 = no more.
    uint16_t nextNumber(uint16_t n) const {
        if (n < _maxNumber) return (uint16_t)(n + 1);
        if (n < share::kPersonBase) n = share::kPersonBase;
        while (++n <= _maxPerson)
            if (_devs[n].person) return n;
        return 0;
    }
    uint32_t rxFrames() const { return _rxFrames; }
    uint32_t txFrames() const { return _txFrames; }
    uint32_t dirtyCount() const { return _dirtyCount; }
    uint32_t dirtyValueCount() const { return _dirtyValues; }
    const Device* device(uint16_t n) const {
        return (_devs && n >= 1 && n <= kMaxNumber) ? &_devs[n] : nullptr;
    }

    // A status's flags: the device plays visibly (owner, 2026-12-04: visible
    // is the default) unless its player chose anonymous.
    static bool playsVisibly(uint8_t flags) { return !(flags & kStatusAnonymous); }
    static bool choseNaming(uint8_t flags) {
        return (flags & (kStatusNamed | kStatusAnonymous)) != 0;
    }

    // The console asks every player to choose name or anonymous (link
    // `game session` field ask); the invites carry it while login is open.
    void setAsk(bool on) { _ask = on; }
    bool asking() const { return _ask; }
    // The hub asks the devices that play anonymously whether they play with
    // their name (kInviteAskAnon); the invites carry it while login is open.
    void setAskAnon(bool on) { _askAnon = on; }
    bool askingAnon() const { return _askAnon; }
    // Töne of the session (owner, 2026-12-16): which game sounds the members
    // play; every QuizState carries it (kState2Tones). A new session starts
    // with all.
    void setTones(Tones t, uint32_t now) {
        if (t == _tones || (uint8_t)t >= kTonesCount) return;
        _tones = t;
        if (!_active) return;
        _round.seq++;
        _markStateChanged(now);
    }
    Tones tones() const { return _tones; }

    // Plays anonymously by its own choice. The teacher device and a device
    // that plays visibly do not; a device without a status yet does.
    bool selfAnonymous(uint16_t n) const {
        const Device& d = _devs[n];
        return !(d.hasStatus && (d.named || d.teacher));
    }

    // Admitted devices that play anonymously by their own choice.
    uint16_t selfAnonymousCount() const {
        uint16_t count = 0;
        for (uint16_t n = nextNumber(0); n; n = nextNumber(n))
            if (_devs[n].macKnown && selfAnonymous(n)) count++;
        return count;
    }

    // The number device n goes by in this round's lines (owner, 2026-12-04):
    // drawn at random from kPseudonymMin-kPseudonymMax on first use, unique
    // in the round, gone with the next round.
    uint16_t pseudonym(uint16_t n) {
        Device& d = _devs[n];
        while (d.pseudonym == 0) {
            uint16_t p = (uint16_t)_random(kPseudonymMin, kPseudonymMax);
            if (numberOfPseudonym(p) == 0) d.pseudonym = p;
        }
        return d.pseudonym;
    }

    // A device that goes by a colour mark in the running round (owner,
    // 2026-12-07): in a move round each device that plays under a pseudonym,
    // that is every device but the teacher device in an anonymous move round
    // and each device that plays anonymously by its own choice in any other.
    // In a pick round every device has one, its frame on the screen takes it.
    bool wantsMark(uint16_t n) const {
        if (_round.type != RoundType::Move) return false;
        if (_round.pick) return true;
        const Device& d = _devs[n];
        if (d.hasStatus && d.teacher) return false;
        return _round.anonymous || selfAnonymous(n);
    }

    // The colour mark of device n in this round, kNoMark if it goes without
    // one: given on first use, unique while the marks last, gone with the
    // next round (_assignMarks).
    uint8_t markOf(uint16_t n) {
        if (!_devs || n < 1 || n > kMaxNumber || !wantsMark(n)) return kNoMark;
        if (_devs[n].mark == kNoMark) _assignMarks();
        return _devs[n].mark;
    }

    // The device behind a pseudonym of this round, 0 = none.
    uint16_t numberOfPseudonym(uint16_t p) const {
        if (!_devs || p < kPseudonymMin) return 0;
        for (uint16_t n = 1; n <= _maxNumber; n++)
            if (_devs[n].pseudonym == p) return n;
        return 0;
    }

    // The running round as the bridge repeats it (hub display).
    struct RoundModel {
        uint16_t id = 0;
        uint16_t seq = 1;
        RoundType type = RoundType::Idle;
        Phase phase = Phase::Closed;
        uint16_t keyMask = 0;
        uint8_t keyColor[5] = {};
        uint8_t min = 0, max = 0;
        uint8_t look = 0;                        // QuizState scaleLook
        uint8_t colors[kScaleMaxSteps][3] = {};  // with kScaleOwnColors
        uint16_t winner = 0;
        uint8_t correct = 0;
        bool multi = false;  // correct is a mask (RoundCmd::multi)
        Hold hold = Hold::Frei;
        uint8_t allow = 0;
        bool firstOnly = false;
        bool winnerWrong = false;
        bool rainbow = false;
        bool anonymous = false;
        bool ended = false;
        bool hasInput = false;
        QuizRulesMsg rules{};  // its frame, header filled at send
        bool tilt = false;
        bool hasStart = false;
        uint8_t start = 0;
        bool hasShow = false;
        QuizShowMsg show{};      // its frame, header filled at send
        uint16_t answering = 0;  // race: the number answering now
        uint16_t answerMs = 0;
        uint32_t answerAt = 0;  // bridge time its answer time began
        bool opened = false;
        uint32_t openAt = 0;  // bridge time of the round start (open + openInMs)
        bool closedValid = false;
        int32_t closedAtMs = 0;
        bool pick = false;  // a move round where each frame picks an avatar
        uint8_t pickCount = 0;
        uint8_t pickCols = 0;
        bool raise = false;  // Melden (kState2Raise)
    };
    const RoundModel& roundModel() const { return _round; }

    // Melden: device n's place in line, 1 = next; 0 = its hand is down.
    uint16_t raisePlace(uint16_t n) const {
        if (!_round.raise || n < 1 || n > _maxNumber) return 0;
        const Device& d = _devs[n];
        if (!_raised(d)) return 0;
        uint16_t place = 1;
        for (uint16_t k = 1; k <= _maxNumber; k++)
            if (k != n && _raised(_devs[k]) && _devs[k].arr < d.arr) place++;
        return place;
    }

    StateInfo stateInfo(uint32_t now) const {
        StateInfo s{};
        s.round = _round.id;
        s.seq = _round.seq;
        s.type = _round.type;
        s.phase = _round.phase;
        s.sinceOpenValid = _round.opened;
        s.sinceOpenMs = _round.opened ? (int32_t)(roundClock(now) - _round.openAt) : 0;
        s.closedValid = _round.closedValid;
        s.closedAtMs = _round.closedAtMs;
        return s;
    }

    // Key presses waiting for their USB line, oldest first.
    uint8_t liveCount() const { return _liveCount; }
    const LiveEvent& liveFront() const { return _live[_liveHead]; }
    void popLive() {
        _liveHead = (uint8_t)((_liveHead + 1) % kLiveQueueBridge);
        _liveCount--;
    }
    // Devices with tilt whose report came since clearTilts(): f(n, x, y)
    // for each, newest report only.
    bool tiltPending() const { return _tiltPending; }
    template <typename F>
    void forEachTilt(F f) const {
        for (uint8_t i = 0; i < _directCount; i++)
            if (_directs[i].tiltPending) f(_directs[i].n, _directs[i].tiltX, _directs[i].tiltY);
    }
    void clearTilts() {
        for (uint8_t i = 0; i < _directCount; i++) _directs[i].tiltPending = false;
        _tiltPending = false;
    }
    // Raw events of devices in direct mode waiting for their USB line, oldest first.
    uint8_t rawCount() const { return _rawCount; }
    const RawEvent& rawFront() const { return _raw[_rawHead]; }
    void popRaw() {
        _rawHead = (uint8_t)((_rawHead + 1) % kRawQueueBridge);
        _rawCount--;
    }
    uint8_t keyCount() const { return _keyCount; }
    const KeyEvent& keyFront() const { return _keys[_keyHead]; }
    void popKey() {
        _keyHead = (uint8_t)((_keyHead + 1) % kKeyQueueBridge);
        _keyCount--;
    }

    void clearDirtyValue(uint16_t n) {
        if (_devs[n].dirtyValue) {
            _devs[n].dirtyValue = false;
            _dirtyValues--;
            _dirtyCount--;
        }
    }
    void clearDirtyDevice(uint16_t n) {
        if (_devs[n].dirtyDevice) {
            _devs[n].dirtyDevice = false;
            _dirtyCount--;
        }
    }
    void clearDirtyPick(uint16_t n) {
        if (_devs[n].dirtyPick) {
            _devs[n].dirtyPick = false;
            _dirtyCount--;
        }
    }

    // Link (re)connected: report every participant and every value again.
    void markAllDirty() {
        if (!_devs) return;
        for (uint16_t n = nextNumber(0); n; n = nextNumber(n)) {
            if (_devs[n].macKnown && _devs[n].hasStatus && !_devs[n].person) _setDirtyDevice(n);
            if (_devs[n].hasValue) _setDirtyValue(n);
            if (_round.pick && _devs[n].at) _setDirtyPick(n);
        }
    }

   private:
    struct PendingAdmit {
        uint8_t mac[6];
        uint16_t n;
        ReqId id;
        uint32_t startedAt;
        uint32_t nextAt;
    };
    struct PendingRelease {
        uint8_t mac[6];
        uint32_t until;
        uint32_t nextAt;
    };

    Io _io;
    uint32_t _rxNow = 0;  // time of the frame in onFrame
    Listener* _listener = nullptr;
    PowerFn _powerFn;
    LatencyFn _latencyFn;
    SettingsFn _settingsFn;
    Device* _devs = nullptr;  // index = number, 1..kMaxNumber
    bool _quiet = false;
    bool _active = false;
    bool _ending = false;
    uint16_t _session = 0;
    uint8_t _channel = 0;
    uint16_t _fleet = 0;
    bool _login = false;
    bool _review = false;  // the answer review is released (kStateReview)
    bool _paused = false;  // the session pauses (kState2Pause)
    PauseBy _pauseBy = PauseBy::None;
    Hold _pauseHold = Hold::Frei;
    uint32_t _pausedAt = 0;    // bridge time the pause began
    bool _resumeHeld = false;  // the Presenter-Buzzer's press that ended it may become a hold
    bool _ask = false;         // the console asks for the choice (kInviteAskChoice)
    bool _askAnon = false;     // the hub asks the anonymous devices (kInviteAskAnon)
    Tones _tones = Tones::All;
    share::Mode _share = share::Mode::Off;
    uint16_t _maxPerson = 0;  // the highest person number in use, 0 = none
    uint16_t _msgId = 0;
    uint8_t _roomColor = 0;
    uint16_t _roomTag = 0;
    bool _keyColorsOn = false;
    uint8_t _keyColors[kKeyColorCount][3] = {};
    QuizSoundMsg _sound{};  // the sound going out (kSoundRepeats times)
    uint8_t _soundSeq = 0;
    uint8_t _soundLeft = 0;
    uint32_t _soundNextAt = 0;
    uint16_t _maxNumber = 0;
    uint16_t _arrivals = 0;
    uint32_t _rxFrames = 0;
    uint32_t _txFrames = 0;
    uint32_t _dirtyCount = 0;
    uint32_t _dirtyValues = 0;
    RoundModel _round;

    // State broadcast schedule.
    uint32_t _nextStateAt = 0;
    uint32_t _lastStateAt = 0;
    bool _stateSentOnce = false;
    uint8_t _burstStep = 0;
    uint32_t _burstAnchor = 0;
    uint32_t _companionsAt = 0;   // the last state sent with its companions
    bool _companionsDue = false;  // an avatar look changed: the next state carries them

    // Invites and channel hops.
    uint32_t _nextInviteAt = 0;
    uint32_t _lastHopAt = 0;
    uint32_t _nextHopAt = 0;
    uint8_t _hopIdx = 0;
    bool _offChannel = false;
    uint32_t _hopReturnAt = 0;

    // Channel change announcement.
    uint8_t _pendingChannel = 0;
    uint32_t _announceUntil = 0;
    uint32_t _nextAnnounceAt = 0;

    // Session end.
    ReqId _endId;
    uint32_t _endUntil = 0;
    uint32_t _nextEndReleaseAt = 0;

    PendingAdmit* _admits = nullptr;  // kMaxPendingAdmits, allocated with the device table
    uint16_t _admitCount = 0;
    KeyEvent* _keys = nullptr;   // kKeyQueueBridge, allocated with the device table
    LiveEvent* _live = nullptr;  // kLiveQueueBridge, allocated with the device table
    uint8_t _liveHead = 0;
    uint8_t _liveCount = 0;
    uint8_t _keyHead = 0;
    uint8_t _keyCount = 0;
    PendingRelease _releases[kMaxPendingReleases];
    uint8_t _releaseCount = 0;
    uint32_t _seed = 1;
    QuizLook* _avatarLooks = nullptr;  // per avatar, kMaxAvatar + 1, allocated on the first setLook
    uint8_t _avatarLookSet[kMaxAvatar / 8 + 1] = {};

    // A scene look and the devices it is for (kTargetAll: every device but
    // the teacher device).
    struct Look {
        bool used;
        bool all;
        uint16_t gen;
        uint8_t count;
        ShowLayer layers[kShowLayersMax];
        uint8_t map[kTargetBytes];
    };
    Look* _looks = nullptr;  // kSceneLooks, allocated with the device table
    uint16_t _sceneGen = 0;

    // A device in direct mode, its picture, beat and hold.
    struct Direct {
        uint16_t n;
        uint8_t rawSeq;        // last QuizRaw seq passed on, 0 = none
        bool hasPicture;       // a `game leds` came
        bool pending;          // its picture waits to go out at once
        QuizLedsMsg leds;      // header filled at send
        LocalEntry local;      // its beat, hold and tilt
        bool counting;         // it counts its buzz presses (QuizLocal list)
        uint8_t localLeft;     // sends of a new beat, hold or tilt still to go
        uint32_t localNextAt;  // the next of them
        int8_t tiltX, tiltY;   // its newest tilt report
        bool tiltPending;      // waiting for its USB line
    };
    Direct* _directs = nullptr;  // kDirectMax, allocated with the first device in direct mode
    uint8_t _directCount = 0;
    bool _tiltPending = false;  // a Direct has tiltPending
    uint8_t _ledsNext = 0;      // the picture to repeat first after the next QuizState
    bool _directUsed = false;   // QuizDirect goes out after every QuizState
    RawEvent* _raw = nullptr;   // kRawQueueBridge, allocated with the device table
    uint8_t _rawHead = 0;
    uint8_t _rawCount = 0;

    // The flash going out (kEffectRepeats times).
    QuizEffectMsg _effect{};
    uint8_t _effectSeq = 0;
    uint8_t _effectLeft = 0;
    uint16_t _effectMs = 0;
    uint32_t _effectAt = 0;
    uint32_t _effectNextAt = 0;

    void _tune(uint8_t ch) {
        if (_io.setChannel) _io.setChannel(ch);
    }

    uint32_t _random(uint32_t lo, uint32_t hi) {
        if (_io.randomRange) return _io.randomRange(lo, hi);
        _seed = _seed * 1103515245u + 12345u;  // host builds without a random source
        return lo + (_seed >> 8) % (hi - lo + 1);
    }

    void _enterPhase(Phase phase, const RoundCmd& c, uint32_t now) {
        RoundModel& r = _round;
        if (phase == Phase::Open && !r.opened) {
            // The clock "since round start" starts at open + openInMs, once.
            r.opened = true;
            r.openAt = roundClock(now) + (c.hasOpenIn ? c.openInMs : 0);
        }
        if (phase == Phase::Closed && r.opened && !r.closedValid) {
            r.closedValid = true;
            r.closedAtMs = (int32_t)(roundClock(now) - r.openAt);
        }
    }

    static bool _sameShow(const RoundCmd& c, const RoundModel& r) {
        if (c.hasShow != r.hasShow) return false;
        size_t from = offsetof(QuizShowMsg, count);
        return !c.hasShow || memcmp((const uint8_t*)&c.show + from, (const uint8_t*)&r.show + from,
                                    sizeof(QuizShowMsg) - from) == 0;
    }

    void _clearLooks() {
        if (_looks)
            for (uint8_t i = 0; i < kSceneLooks; i++) _looks[i].used = false;
    }

    // Bytes of a target map up to its highest number.
    static uint8_t _mapBytes(const uint8_t* map) {
        uint8_t n = kTargetBytes;
        while (n > 0 && map[n - 1] == 0) n--;
        return n;
    }

    Direct* _findDirect(uint16_t n) const {
        for (uint8_t i = 0; i < _directCount; i++)
            if (_directs[i].n == n) return &_directs[i];
        return nullptr;
    }

    void _removeDirect(uint16_t n) {
        Direct* d = _findDirect(n);
        if (d) *d = _directs[--_directCount];
    }

    void _serviceEffect(uint32_t now) {
        if (_effectLeft == 0 || (int32_t)(now - _effectNextAt) < 0) return;
        uint32_t used = now - _effectAt;
        if (used >= _effectMs) {
            _effectLeft = 0;
            return;
        }
        _fillHeader(_effect.h, kMsgQuizEffect);
        _effect.session = _session;
        _effect.ms = (uint16_t)(_effectMs - used);
        _send(&_effect, kQuizEffectHeadLen + _effect.mapBytes);
        _effectLeft--;
        _effectNextAt = now + kEffectRepeatMs;
    }

    void _serviceSound(uint32_t now) {
        if (_soundLeft == 0 || (int32_t)(now - _soundNextAt) < 0) return;
        _fillHeader(_sound.h, kMsgQuizSound);
        _sound.session = _session;
        _send(&_sound, soundFrameLen(_sound.mapBytes, _sound.count));
        _soundLeft--;
        _soundNextAt = now + kSoundRepeatMs;
    }

    void _sendLeds(Direct& d) {
        _fillHeader(d.leds.h, kMsgQuizLeds);
        d.leds.session = _session;
        d.leds.number = d.n;
        _send(&d.leds, sizeof(d.leds));
        d.pending = false;
    }

    // Pictures of devices in direct mode: the new ones.
    void _serviceLeds() {
        for (uint8_t i = 0; i < _directCount; i++)
            if (_directs[i].hasPicture && _directs[i].pending) _sendLeds(_directs[i]);
    }

    // After a QuizState: up to kLedsPerState pictures, in turn.
    void _repeatLeds() {
        uint8_t sent = 0;
        for (uint8_t k = 0; k < _directCount && sent < kLedsPerState; k++) {
            Direct& d = _directs[(_ledsNext + k) % _directCount];
            if (!d.hasPicture) continue;
            _sendLeds(d);
            sent++;
        }
        if (_directCount) _ledsNext = (uint8_t)((_ledsNext + kLedsPerState) % _directCount);
    }

    static bool _hasLocal(const Direct& d) {
        const LocalEntry& e = d.local;
        return e.period != 0 || e.holdKey != kNoHoldKey || e.tiltHz != 0 || d.counting;
    }

    uint8_t _tiltCount() const {
        uint8_t c = 0;
        for (uint8_t i = 0; i < _directCount; i++)
            if (_directs[i].local.tiltHz != 0) c++;
        return c;
    }

    // Only a device in direct mode with tilt; the newest report waits for
    // the next `tilt` line.
    void _onTilt(const QuizTiltMsg& m) {
        Direct* d = _findDirect(m.h.origin);
        if (!d || d->local.tiltHz == 0) return;
        d->tiltX = m.x;
        d->tiltY = m.y;
        d->tiltPending = true;
        _tiltPending = true;
    }

    void _localChanged(Direct& d, uint32_t now) {
        d.localLeft = kLocalRepeats;
        d.localNextAt = now;
        if (!_offChannel) _serviceLocal(now);
    }

    // Beats, holds, tilts and counting in frames of kLocalPerFrame entries:
    // the new ones that are due (all: every one that runs, after a
    // QuizState).
    void _serviceLocal(uint32_t now, bool all = false) {
        QuizLocalMsg m{};
        uint16_t counting = 0;  // bit i: entries[i] counts
        for (uint8_t i = 0; i <= _directCount; i++) {
            if (i < _directCount) {
                Direct& d = _directs[i];
                bool due = d.localLeft > 0 && (int32_t)(now - d.localNextAt) >= 0;
                if (!due && !(all && _hasLocal(d))) continue;
                if (due) {
                    d.localLeft--;
                    d.localNextAt = now + kLocalRepeatMs;
                }
                if (d.counting) counting |= (uint16_t)(1u << m.count);
                m.entries[m.count++] = d.local;
            }
            if (m.count == kLocalPerFrame || (i == _directCount && m.count > 0)) {
                _fillHeader(m.h, kMsgQuizLocal);
                m.session = _session;
                _send(&m, localFrameWithCounting(m, counting));
                m.count = 0;
                counting = 0;
            }
        }
    }

    // The colours of a scale with colours of its own, one per value.
    void _sendPalette() {
        QuizPaletteMsg pm{};
        _fillHeader(pm.h, kMsgQuizPalette);
        pm.session = _session;
        pm.roundId = _round.id;
        uint8_t n = _round.max >= _round.min ? (uint8_t)(_round.max - _round.min + 1) : 0;
        pm.count = n <= kScaleMaxSteps ? n : kScaleMaxSteps;
        memcpy(pm.rgb, _round.colors, (size_t)pm.count * 3);
        _send(&pm, paletteFrameLen(pm));
    }

    // The answer keys' colours (setKeyColors()).
    void _sendKeyColors() {
        QuizKeyColorsMsg km{};
        _fillHeader(km.h, kMsgQuizKeyColors);
        km.session = _session;
        memcpy(km.rgb, _keyColors, sizeof(km.rgb));
        _send(&km, sizeof(km));
    }

    // After each QuizState: the devices in direct mode, a share of their
    // pictures, every beat and hold; with companions also the round's
    // display rules and every scene look.
    void _sendScenes(uint32_t now, bool companions) {
        if (_round.hasShow && companions) {
            QuizShowMsg& sm = _round.show;
            _fillHeader(sm.h, kMsgQuizShow);
            sm.session = _session;
            sm.roundId = _round.id;
            _send(&sm, showFrameLen(sm));
        }
        for (uint8_t i = 0; i < kSceneLooks && companions; i++) {
            const Look& l = _looks[i];
            if (!l.used) continue;
            QuizSceneMsg m{};
            _fillHeader(m.h, kMsgQuizScene);
            m.session = _session;
            m.roundId = _round.id;
            m.gen = l.gen;
            m.flags = l.all ? kTargetAll : 0;
            m.count = l.count;
            memcpy(m.layers, l.layers, sizeof(m.layers));
            m.mapBytes = _mapBytes(l.map);
            memcpy(m.targets, l.map, m.mapBytes);
            _send(&m, kQuizSceneHeadLen + m.mapBytes);
        }
        if (!_directUsed) return;
        QuizDirectMsg dm{};
        _fillHeader(dm.h, kMsgQuizDirect);
        dm.session = _session;
        for (uint8_t i = 0; i < _directCount; i++)
            dm.targets[_directs[i].n / 8] |= (uint8_t)(1 << (_directs[i].n % 8));
        dm.mapBytes = _mapBytes(dm.targets);
        _send(&dm, kQuizDirectHeadLen + dm.mapBytes);
        _serviceLeds();
        _repeatLeds();
        _serviceLocal(now, /*all=*/true);
    }

    static bool _sameInput(const RoundCmd& c, const RoundModel& r) {
        if (c.hasInput != r.hasInput) return false;
        if (!c.hasInput) return true;
        QuizRulesMsg m{};
        ruleToFrame(c.input, m);
        size_t from = offsetof(QuizRulesMsg, mode);
        return memcmp((const uint8_t*)&m + from, (const uint8_t*)&r.rules + from,
                      sizeof(m) - from) == 0;
    }

    // The marks of the numbers first to first + count - 1, once any of them
    // has one.
    void _sendMarks(uint16_t first, uint8_t count) {
        QuizMarksMsg mm{};
        bool any = false;
        for (uint8_t i = 0; i < count; i++) {
            mm.mark[i] = markOf((uint16_t)(first + i));
            if (mm.mark[i] != kNoMark) any = true;
        }
        if (!any) return;
        _fillHeader(mm.h, kMsgQuizMarks);
        mm.session = _session;
        mm.roundId = _round.id;
        mm.first = first;
        mm.count = count;
        _send(&mm, kQuizMarksHeadLen + count);
    }

    // The looks of the numbers first to first + count - 1, kLooksPerFrame to
    // a frame, each frame only once any of its numbers has one.
    void _sendLooks(uint16_t first, uint16_t count) {
        if (!_avatarLooks) return;
        for (uint16_t from = 0; from < count; from = (uint16_t)(from + kLooksPerFrame)) {
            QuizLooksMsg lm{};
            uint8_t k = (uint8_t)(count - from > kLooksPerFrame ? kLooksPerFrame : count - from);
            bool any = false;
            for (uint8_t i = 0; i < k; i++) {
                lm.look[i] = lookFor((uint16_t)(first + from + i));
                if (lm.look[i].style) any = true;
            }
            if (!any) continue;
            _fillHeader(lm.h, kMsgQuizLooks);
            lm.session = _session;
            lm.roundId = _round.id;
            lm.first = (uint16_t)(first + from);
            lm.count = k;
            _send(&lm, kQuizLooksHeadLen + (size_t)k * sizeof(QuizLook));
        }
    }

    // Gives every device that wants a mark and has none a free one: the marks
    // of one colour first, then those of two, each group drawn at random and
    // handed out in random order, so a mark says nothing about the number.
    // Once all are given, any mark again.
    void _assignMarks() {
        constexpr uint8_t kN = sizeof(kMarkColors);
        constexpr uint8_t kAll = kN + kN * (kN - 1) / 2;
        uint16_t need = 0;
        for (uint16_t n = 1; n <= _maxNumber; n++)
            if (_devs[n].mark == kNoMark && wantsMark(n)) need++;
        if (need == 0) return;
        uint8_t pool[kAll];
        uint8_t count = 0, alone = 0;
        for (uint8_t i = 0; i < kAll; i++) {
            uint8_t m = _markAt(i);
            if (_markTaken(m)) continue;
            pool[count++] = m;
            if (i < kN) alone = count;
        }
        _shuffle(pool, alone);
        _shuffle(pool + alone, (uint8_t)(count - alone));
        uint8_t give = count < need ? count : (uint8_t)need;
        for (uint16_t n = 1; n <= _maxNumber; n++) {
            Device& d = _devs[n];
            if (d.mark != kNoMark || !wantsMark(n)) continue;
            if (give == 0) {
                d.mark = _markAt((uint8_t)_random(0, kAll - 1));
                continue;
            }
            uint8_t i = (uint8_t)_random(0, give - 1);
            d.mark = pool[i];
            pool[i] = pool[--give];
        }
    }

    // Mark i of all: first each colour alone, then each pair of colours.
    static uint8_t _markAt(uint8_t i) {
        constexpr uint8_t kN = sizeof(kMarkColors);
        if (i < kN) return kMarkColors[i];
        i = (uint8_t)(i - kN);
        for (uint8_t a = 0; a < kN; a++)
            for (uint8_t b = (uint8_t)(a + 1); b < kN; b++)
                if (i-- == 0) return (uint8_t)(kMarkColors[a] | (kMarkColors[b] << 4));
        return kMarkColors[0];
    }

    void _shuffle(uint8_t* a, uint8_t count) {
        for (uint8_t i = count; i > 1; i--) {
            uint8_t j = (uint8_t)_random(0, i - 1);
            uint8_t t = a[i - 1];
            a[i - 1] = a[j];
            a[j] = t;
        }
    }

    bool _markTaken(uint8_t m) const {
        for (uint16_t n = 1; n <= _maxNumber; n++)
            if (_devs[n].mark == m) return true;
        return false;
    }

    void _markStateChanged(uint32_t now) {
        _burstStep = 0;
        _nextStateAt = now;
        if (_stateSentOnce && (int32_t)(_lastStateAt + kStateMinGapMs - now) > 0)
            _nextStateAt = _lastStateAt + kStateMinGapMs;
    }

    void _sendState(uint32_t now) {
        QuizStateMsg m{};
        _fillHeader(m.h, kMsgQuizState);
        m.h.flags = (uint8_t)((_round.firstOnly ? kStateFirstOnly : 0) |
                              (_round.winnerWrong ? kStateWinnerWrong : 0) |
                              (_round.rainbow ? kStateRainbow : 0) |
                              (_round.anonymous ? kStateAnonymous : 0) |
                              (_round.ended ? kStateEnded : 0) | (_review ? kStateReview : 0) |
                              (_round.tilt ? kStateTilt : 0) | (_round.hasStart ? kStateStart : 0));
        m.session = _session;
        m.roundId = _round.id;
        m.stateSeq = _round.seq;
        m.roundType = (uint8_t)_round.type;
        m.phase = (uint8_t)_round.phase;
        m.keyMask = _round.keyMask;
        memcpy(m.keyColor, _round.keyColor, sizeof(m.keyColor));
        m.scaleMin = _round.min;
        m.scaleMax = _round.max;
        m.scaleLook = _round.look;
        m.flags2 = (uint8_t)((_round.raise ? kState2Raise : 0) | tonesBits(_tones) |
                             (_round.multi && !_round.hasStart ? kState2Multi : 0) |
                             (_paused ? kState2Pause : 0) |
                             (_share != share::Mode::Off ? kState2Share : 0) |
                             (_share == share::Mode::Ask ? kState2ShareAsk : 0));
        m.winner = _round.winner;
        m.correct = _round.hasStart ? _round.start : _round.correct;
        m.hold = holdByte(_round.hold, _round.allow);
        m.turn = _round.answering;
        m.turnMs = _round.answerMs;
        bool move = _round.type == RoundType::Move;
        // A burst after a change carries everything; afterwards the parts
        // that change only with the round go along every kCompanionRefreshMs.
        bool companions = _burstStep < 3 || _companionsDue ||
                          (int32_t)(now - _companionsAt) >= (int32_t)kCompanionRefreshMs;
        if (companions) {
            _companionsAt = now;
            _companionsDue = false;
        }
        uint16_t first = 1;
        do {
            uint16_t remaining = _maxNumber >= first ? (uint16_t)(_maxNumber - first + 1) : 0;
            uint8_t count = remaining > kEchoPageSize ? kEchoPageSize : (uint8_t)remaining;
            m.echoFirst = first;
            m.echoCount = count;
            for (uint8_t i = 0; i < count; i++) {
                const Device& dv = _devs[first + i];
                if (move)
                    m.echo[i] = dv.keySeq;
                else if (_round.raise)
                    m.echo[i] = _raiseEcho((uint16_t)(first + i));
                else
                    m.echo[i] = !dv.hasValue     ? kNoValue
                                : dv.answerTaken ? (uint8_t)(kEchoAnswer | dv.value)
                                                 : dv.value;
            }
            // Written as late as possible before sending (gateway protocol v0).
            const uint32_t clock = roundClock(now);
            m.openOffsetMs = _round.opened ? (int32_t)(clock - _round.openAt) : 0;
            uint32_t used = clock - _round.answerAt;
            m.turnLeftMs = used < _round.answerMs ? (uint16_t)(_round.answerMs - used) : 0;
            _send(&m, stateFrameLen(m));
            if (move && companions) _sendMarks(first, count);
            // In a pick round the looks follow every move of a frame.
            if (_round.pick || (_round.type == RoundType::Idle && companions))
                _sendLooks(first, count);
            first = (uint16_t)(first + kEchoPageSize);
        } while (first <= _maxNumber);
        // The persons 2-4 at shared buzzers: the same state with their echo.
        if (share::perPerson(_round.type, _round.tilt))
            for (first = share::kPersonBase + 1; first <= _maxPerson;
                 first = (uint16_t)(first + kEchoPageSize)) {
                const uint16_t left = (uint16_t)(_maxPerson - first + 1);
                m.echoFirst = first;
                m.echoCount = left > kEchoPageSize ? kEchoPageSize : (uint8_t)left;
                for (uint8_t i = 0; i < m.echoCount; i++) {
                    const Device& dv = _devs[first + i];
                    m.echo[i] = dv.person && dv.hasValue ? dv.value : kNoValue;
                }
                _send(&m, stateFrameLen(m));
            }
        if (_round.hasInput && companions) {
            QuizRulesMsg& rm = _round.rules;
            _fillHeader(rm.h, kMsgQuizRules);
            rm.session = _session;
            rm.roundId = _round.id;
            _send(&rm, sizeof(rm));
        }
        if ((_round.look & kScaleOwnColors) && companions) _sendPalette();
        if (_keyColorsOn && companions) _sendKeyColors();
        _sendScenes(now, companions);

        _lastStateAt = now;
        _stateSentOnce = true;
        uint32_t period = (_round.type != RoundType::Idle && _round.phase == Phase::Open)
                              ? kStatePeriodOpenMs
                              : kStatePeriodIdleMs;
        switch (_burstStep) {
            case 0:
                _burstAnchor = now;
                _nextStateAt = now + kStateRepeat1Ms;
                _burstStep = 1;
                break;
            case 1:
                _nextStateAt = _burstAnchor + kStateRepeat2Ms;
                _burstStep = 2;
                break;
            default:
                _nextStateAt = now + period;
                _burstStep = 3;
                break;
        }
    }

    void _sendInvite() {
        QuizInviteMsg m{};
        _fillHeader(m.h, kMsgQuizInvite);
        m.session = _session;
        m.channel = _channel;
        m.inviteFlags = (uint8_t)((_ask ? kInviteAskChoice : 0) | (_askAnon ? kInviteAskAnon : 0));
        m.color = _roomColor;
        m.room = _roomTag;
        _send(&m, sizeof(m));
    }

    void _sendRelease(const uint8_t* mac) {
        QuizReleaseMsg m{};
        _fillHeader(m.h, kMsgQuizRelease);
        m.session = _session;
        memcpy(m.mac, mac, 6);
        _send(&m, sizeof(m));
    }

    void _serviceAdmits(uint32_t now) {
        for (uint16_t i = 0; i < _admitCount; i++) {
            PendingAdmit& a = _admits[i];
            if (now - a.startedAt >= kAdmitTimeoutMs) {
                PendingAdmit gone = a;
                _removeAdmit(i--);
                if (_listener) _listener->onAdmitTimeout(gone.id, gone.mac, gone.n);
                continue;
            }
            if (_offChannel || (int32_t)(now - a.nextAt) < 0) continue;
            QuizAdmitMsg m{};
            _fillHeader(m.h, kMsgQuizAdmit);
            m.session = _session;
            memcpy(m.mac, a.mac, 6);
            m.number = a.n;
            m.color = _roomColor;
            _send(&m, sizeof(m));
            a.nextAt = now + kAdmitRepeatMs;
        }
    }

    void _serviceReleases(uint32_t now) {
        for (uint8_t i = 0; i < _releaseCount; i++) {
            PendingRelease& r = _releases[i];
            if ((int32_t)(now - r.until) >= 0) {
                _releases[i--] = _releases[--_releaseCount];
                continue;
            }
            if (_offChannel || (int32_t)(now - r.nextAt) < 0) continue;
            _sendRelease(r.mac);
            r.nextAt = now + kBurstRepeatMs;
        }
    }

    void _removeAdmit(uint16_t i) { _admits[i] = _admits[--_admitCount]; }

    void _onReport(const QuizReportMsg& m, int8_t rssi) {
        uint16_t n = m.h.origin;
        if (n < 1 || n > kMaxNumber) return;
        if (m.roundId != _round.id || _round.type == RoundType::Idle ||
            _round.type == RoundType::Move || _findDirect(n))
            return;
        // Pause: only what was pressed before it still counts.
        if (_paused && m.pressOffsetMs > (int32_t)(_pausedAt - _round.openAt)) return;
        if (_share != share::Mode::Off && n > share::kPersonBase) {
            // A person at a shared buzzer.
            if (!share::isPerson(n) || !_devs[n].person || _findDirect(share::deviceOf(n)) ||
                !share::perPerson(_round.type, _round.tilt))
                return;
            _noteNumber(share::deviceOf(n));
        } else {
            _noteNumber(n);
        }
        Device& dv = _devs[n];
        // The answering race device's answer key (1-5): its first answer,
        // late after its answer time.
        if (_round.type == RoundType::Race && n == _round.answering && dv.hasValue) {
            if (dv.answerTaken || m.value < 1 || m.value > 5) return;
            if (!dv.vseqReset && !seq8Newer(m.valueSeq, dv.vseq)) return;
            dv.answerTaken = true;
            dv.vseqReset = false;
            dv.value = m.value;
            dv.vseq = m.valueSeq;
            dv.t = m.pressOffsetMs;
            dv.late =
                _round.opened && _round.answerMs != 0 &&
                m.pressOffsetMs > (int32_t)(_round.answerAt + _round.answerMs - _round.openAt);
            dv.valueRssi = rssi;
            dv.valueBattery = m.battery;
            dv.valueLage = m.lage < kLageCount ? m.lage : 0;
            _setDirtyValue(n);
            _noteLatency(dv, m);
            return;
        }
        // firstOnly: the first value stays, with its time.
        if (_round.firstOnly && dv.hasValue) return;
        // Votes: at most the round's votes, on its answer keys.
        if (_round.type == RoundType::Votes && !votes::valid(m.value, _round.max, _round.keyMask))
            return;
        if (dv.hasValue && !dv.vseqReset && !seq8Newer(m.valueSeq, dv.vseq)) return;
        // Melden: the device called on raises no hand while it has the turn.
        if (_round.raise && n == _round.answering && m.value != kNoValue) return;
        // The teacher device answers to show the round; it takes no place in
        // the arrival order (owner, 2026-12-07). Melden: a hand raised again
        // goes to the end of the line, a hand down has no place.
        if (!dv.hasValue || (_round.raise && dv.value == kNoValue))
            dv.arr = dv.teacher || (_round.raise && m.value == kNoValue) ? 0 : ++_arrivals;
        else if (_round.raise && m.value == kNoValue)
            dv.arr = 0;
        dv.hasValue = true;
        dv.vseqReset = false;
        dv.value = m.value;
        dv.vseq = m.valueSeq;
        dv.t = m.pressOffsetMs;
        // Late: the input lay after the moment of closing (gateway protocol v0).
        dv.late = _round.closedValid && m.pressOffsetMs > _round.closedAtMs;
        dv.valueRssi = rssi;
        dv.valueBattery = m.battery;
        dv.valueLage = m.lage < kLageCount ? m.lage : 0;
        _setDirtyValue(n);
        _noteLatency(dv, m);
    }

    void _noteLatency(const Device& dv, const QuizReportMsg& m) {
        if (!_latencyFn || !_round.opened) return;
        int32_t ms = (int32_t)(_rxNow - _round.openAt) - m.pressOffsetMs;
        if (ms >= 0 && ms < 60000) _latencyFn(dv.mac, (uint32_t)ms);
    }

    // Passes on each press newer than the last one passed on, in order, while
    // the queue has room; the rest come again with the device's next repeat.
    void _onKeys(const QuizKeysMsg& m) {
        uint16_t n = m.h.origin;
        if (n < 1 || n > kMaxNumber) return;
        if (m.roundId != _round.id || _round.type != RoundType::Move || _findDirect(n)) return;
        for (uint8_t i = 0; i < m.count; i++)
            if (m.keys[i].kseq == kNoKeySeq || m.keys[i].key >= kKeySlots ||
                !(_round.keyMask & (1u << m.keys[i].key)) || m.keys[i].lage >= kLageCount)
                return;
        _noteNumber(n);
        Device& dv = _devs[n];
        for (uint8_t i = 0; i < m.count; i++) {
            const QuizKey& p = m.keys[i];
            if (dv.keySeq != kNoKeySeq && !seq8Newer(p.kseq, dv.keySeq)) continue;
            if (_round.pick) {
                // Taken here, not passed on; only an admitted device's.
                if (dv.macKnown && _round.phase == Phase::Open) _pickKey(n, (Key)p.key);
                dv.keySeq = p.kseq;
                continue;
            }
            if (_keyCount >= kKeyQueueBridge) return;
            _keys[(_keyHead + _keyCount) % kKeyQueueBridge] =
                KeyEvent{n,     _round.id, p.kseq,
                         p.key, p.lage,    _round.anonymous && !(dv.hasStatus && dv.teacher)};
            _keyCount++;
            dv.keySeq = p.kseq;
        }
    }

    // Only an admitted device, only while no round runs (owner, 2026-11-28:
    // nothing of a round's presses goes out this way) or while the session
    // pauses, when no key answers; the newest when full.
    void _onLive(const QuizLiveMsg& m) {
        uint16_t n = m.h.origin;
        if (n < 1 || n > _maxNumber || !_devs[n].macKnown ||
            (_round.type != RoundType::Idle && !_paused))
            return;
        if (m.lage >= kLageCount || m.pose >= kLageCount) return;
        if (_liveCount >= kLiveQueueBridge) popLive();
        _live[(_liveHead + _liveCount) % kLiveQueueBridge] = LiveEvent{n, m.keys, m.lage, m.pose};
        _liveCount++;
    }

    // Only a device in direct mode; each event once, in order, while the
    // queue has room (the device repeats the rest).
    void _onRaw(const QuizRawMsg& m) {
        Direct* d = _findDirect(m.h.origin);
        if (!d) return;
        for (uint8_t i = 0; i < m.count; i++) {
            const QuizRawEvent& e = m.events[i];
            bool ok = false;
            switch ((RawKind)e.kind) {
                case RawKind::Key:
                    ok = e.key < (uint8_t)Key::Power && e.value <= 1;
                    break;
                case RawKind::Lage:
                    ok = e.value != 0 && e.value < kLageCount;
                    break;
                case RawKind::Beat:
                    ok = e.key < (uint8_t)Key::Power && e.value < kBeatRatings && e.beat != 0;
                    break;
                case RawKind::Count:
                    ok = e.key < (uint8_t)Key::Power && e.value != 0;
                    break;
                default:
                    break;
            }
            if (e.seq == 0 || !ok) return;
        }
        for (uint8_t i = 0; i < m.count; i++) {
            const QuizRawEvent& e = m.events[i];
            if (d->rawSeq != 0 && !seq8Newer(e.seq, d->rawSeq)) continue;
            if (_rawCount >= kRawQueueBridge) return;
            _raw[(_rawHead + _rawCount) % kRawQueueBridge] =
                RawEvent{d->n, (RawKind)e.kind, e.key, e.value, e.offset, e.beat, e.period};
            _rawCount++;
            d->rawSeq = e.seq;
        }
    }

    // Pause from the Presenter-Buzzer (owner, 2026-12-21): the centre key held
    // starts and ends it, a press of the buzz key ends it, every other key
    // rests meanwhile. True when the key is used up here; the hold of the
    // press that ended the pause belongs to it.
    bool _pauseKey(Key k, bool hold) {
        if (hold && k == Key::Enter) {
            pause(!_paused, PauseBy::Presenter, _rxNow);
            return true;
        }
        if (_paused) {
            if (k == Key::Buzz) {
                pause(false, PauseBy::Presenter, _rxNow);
                _resumeHeld = true;
            }
            return true;
        }
        const bool rest = _resumeHeld && hold && k == Key::Buzz;
        _resumeHeld = false;
        return rest;
    }

    // Only an admitted teacher device, only held keys (since 2026-12-07 a
    // short press is an answer); each seq once.
    void _onTeacher(const QuizTeacherMsg& m) {
        uint16_t n = m.h.origin;
        if (n < 1 || n > _maxNumber || m.seq == 0 || m.key >= kKeySlots || m.hold > 1) return;
        Device& dv = _devs[n];
        if (!dv.macKnown || !dv.teacher || m.seq == dv.teacherSeq) return;
        dv.teacherSeq = m.seq;
        if (_pauseKey((Key)m.key, m.hold != 0)) return;
        if (_listener) _listener->onTeacher(n, dv.mac, m.key, m.hold != 0);
    }

    void _onStatus(const QuizStatusMsg& m, int8_t rssi) {
        if (m.power.seq && _powerFn) _powerFn(m.mac, m.power, m.battery);
        if (m.settings.flags && _settingsFn) _settingsFn(m.mac, m.settings, m.diag);
        if (m.h.flags & (kByeOff | kByeLeave)) {
            _onBye(m);
            return;
        }
        uint16_t n = m.h.origin;
        bool hasNumber = n >= 1 && n <= kMaxNumber;
        // Low nibble: the orientation it stands in; high nibble: its key
        // mapping.
        uint8_t lage = (m.lage & 0x0F) < kLageCount ? (m.lage & 0x0F) : 0;
        uint8_t keymap = (m.lage >> 4) < kLageCount ? (m.lage >> 4) : 0;
        if (m.flags & kStatusJoin) {
            if (hasNumber && n <= _maxNumber && _devs[n].macKnown &&
                memcmp(_devs[n].mac, m.mac, 6) == 0) {
                // A device rejoining after a reboot restarts its valueSeq
                // and its raw events.
                if (m.flags & kStatusRejoin) {
                    _devs[n].vseqReset = true;
                    _persons(n, [](Device& p) { p.vseqReset = true; });
                    if (Direct* d = _findDirect(n)) d->rawSeq = 0;
                }
                // A joining device (it holds no round) restarts its press
                // counter; a member's own report during login does not.
                if (m.lastRoundId != _round.id) _devs[n].keySeq = kNoKeySeq;
            }
            if (!_listener) return;
            JoinInfo j{};
            memcpy(j.mac, m.mac, 6);
            j.n = hasNumber ? n : 0;
            j.fw = m.fwBuild;
            j.proto = m.h.proto;
            j.fleet = m.h.fleet;
            j.battery = m.battery;
            j.charging = (m.flags & kStatusCharging) != 0;
            j.rssi = rssi;
            j.pressed = (m.flags & kStatusPressed) != 0;
            j.rejoin = (m.flags & kStatusRejoin) != 0;
            j.named = playsVisibly(m.flags);
            j.chosen = choseNaming(m.flags);
            j.teacher = (m.flags & kStatusTeacher) != 0;
            j.lage = lage;
            j.keymap = keymap;
            j.ident = m.ident;
            _listener->onJoin(j);
            return;
        }
        if (!hasNumber) return;
        _noteNumber(n);
        // The MAC owns only this number now (renumbered or replaced device);
        // a renumbered device keeps its avatar.
        uint8_t carry = kNoAvatar;
        bool carryOp = false, carryKid = false;  // its roles too (#573)
        for (uint16_t k = 1; k <= _maxNumber; k++)
            if (k != n && _devs[k].macKnown && memcmp(_devs[k].mac, m.mac, 6) == 0) {
                if (_devs[k].avatar) carry = _devs[k].avatar;
                carryOp = carryOp || _devs[k].operates;
                carryKid = carryKid || _devs[k].kid;
                _clearDevice(k);
            }
        Device& dv = _devs[n];
        if (dv.macKnown && memcmp(dv.mac, m.mac, 6) != 0) _clearDevice(n);  // another device
        if (carry && !dv.avatar) dv.avatar = carry;
        dv.operates = dv.operates || carryOp;
        dv.kid = dv.kid || carryKid;
        memcpy(dv.mac, m.mac, 6);
        dv.macKnown = true;
        dv.hasStatus = true;
        dv.seenAt = _rxNow;
        dv.fw = m.fwBuild;
        dv.ident = m.ident;
        dv.proto = m.h.proto;
        dv.battery = m.battery;
        dv.charging = (m.flags & kStatusCharging) != 0;
        dv.rssi = rssi;
        dv.lastRound = m.lastRoundId;
        dv.lastSeq = m.lastStateSeq;
        dv.lage = lage;
        dv.keymap = keymap;
        dv.rest = fleet::diagRest(m.diag);
        dv.named = playsVisibly(m.flags);
        dv.chosen = choseNaming(m.flags);
        dv.teacher = (m.flags & kStatusTeacher) != 0;
        // Only a device that plays visibly operates, the teacher device anyway.
        if (dv.operates && (!dv.named || dv.teacher)) dv.operates = false;
        if (_share != share::Mode::Off) {
            const uint8_t people = share::peopleOf(m.h.flags);
            if (dv.teacher || !share::canShare(n))
                _setPeople(n, 0);
            else if (people)
                _setPeople(n, people);
            _persons(n, [&](Device& p) { _personStatus(p, dv); });
        }
        _setDirtyDevice(n);
        // A help mark (#603): each running number once.
        if (m.help != 0 && m.help != dv.help) {
            dv.help = m.help;
            if (_listener) _listener->onHelp(n, m.mac, m.help);
        }
        if (_round.pick && !dv.at) {
            _placeFrame(n);
            _markStateChanged(_rxNow);
        }
        for (uint16_t i = 0; i < _admitCount; i++) {
            PendingAdmit& a = _admits[i];
            if (memcmp(a.mac, m.mac, 6) != 0 || a.n != n) continue;
            PendingAdmit done = a;
            _removeAdmit(i);
            if (_listener) _listener->onAdmitted(done.id, done.mac, done.n);
            break;
        }
    }

    void _noteNumber(uint16_t n) {
        if (n > _maxNumber) {
            for (uint16_t k = (uint16_t)(_maxNumber + 1); k <= n; k++) _devs[k] = Device{};
            _devs[n].value = kNoValue;
            _maxNumber = n;
        }
        _devs[n].seenAt = _rxNow;
        _devs[n].off = false;
        _persons(n, [&](Device& p) {
            p.seenAt = _rxNow;
            p.off = false;
        });
    }

    // ── Buzzer teilen (Share.h) ──────────────────────────────────────────────
    // f(entry) for each of the persons 2-4 at buzzer n.
    template <typename F>
    void _persons(uint16_t n, F f) {
        if (!share::canShare(n)) return;
        for (uint8_t k = 2; k <= _devs[n].people; k++) f(_devs[share::personNumber(n, k)]);
    }

    // What a person has from the status of its buzzer.
    static void _personStatus(Device& p, const Device& dv) {
        memcpy(p.mac, dv.mac, 6);
        p.macKnown = true;
        p.hasStatus = true;
        p.fw = dv.fw;
        p.ident = dv.ident;
        p.proto = dv.proto;
        p.battery = dv.battery;
        p.charging = dv.charging;
        p.rssi = dv.rssi;
        p.lage = dv.lage;
        p.keymap = dv.keymap;
        p.named = dv.named;
        p.chosen = dv.chosen;
        p.avatar = dv.avatar;
        p.kid = dv.kid;
        p.seenAt = dv.seenAt;
    }

    // people at buzzer n (0 = not said): entries for the new persons, the
    // ones who are gone lose theirs with their answer.
    void _setPeople(uint16_t n, uint8_t people) {
        Device& dv = _devs[n];
        if (dv.people == people) return;
        const uint8_t had = dv.people;
        for (uint8_t k = 2; k <= share::kMaxPeople; k++) {
            const uint16_t p = share::personNumber(n, k);
            if (k <= people && k > had) {
                _devs[p] = Device{};
                _devs[p].value = kNoValue;
                _devs[p].person = k;
                if (p > _maxPerson) _maxPerson = p;
            } else if (k > people && k <= had) {
                _clearDevice(p);
            }
        }
        dv.people = people;
        while (_maxPerson && !_devs[_maxPerson].person)
            if (--_maxPerson <= share::kPersonBase) _maxPerson = 0;
        _setDirtyDevice(n);
    }

    // A member says goodbye (owner, 2026-12-10). Switched off, it keeps its
    // number and place and counts as away until it is heard again; left at
    // the device, it is gone as after a release. Only from the device that
    // holds the number; the copies after the first change nothing.
    void _onBye(const QuizStatusMsg& m) {
        uint16_t n = m.h.origin;
        if (n < 1 || n > _maxNumber || !_devs[n].macKnown || memcmp(_devs[n].mac, m.mac, 6) != 0)
            return;
        bool off = (m.h.flags & kByeOff) != 0;
        if (off) {
            if (_devs[n].off) return;
            _devs[n].off = true;
            _persons(n, [](Device& p) { p.off = true; });
        } else {
            _clearDevice(n);
            _removeDirect(n);
        }
        if (_listener) _listener->onBye(n, m.mac, off);
    }

    // A round announced or open, or a device in direct mode: the bridge
    // leaves its channel for invites only every kInviteHopBusyPeriodMs.
    bool _hopBusy() const {
        return _directCount > 0 ||
               (_round.type != RoundType::Idle && _round.phase != Phase::Closed);
    }

    void _setDirtyValue(uint16_t n) {
        if (_devs[n].dirtyValue) return;
        _devs[n].dirtyValue = true;
        _dirtyValues++;
        _dirtyCount++;
    }
    void _setDirtyDevice(uint16_t n) {
        if (_devs[n].dirtyDevice) return;
        _devs[n].dirtyDevice = true;
        _dirtyCount++;
    }
    void _setDirtyPick(uint16_t n) {
        if (_devs[n].dirtyPick) return;
        _devs[n].dirtyPick = true;
        _dirtyCount++;
    }

    // Puts device n's frame on its own avatar, or else on the first avatar
    // that is neither taken nor under another frame, so every player starts
    // apart from the others (owner, 2026-12-08).
    void _placeFrame(uint16_t n) {
        const RoundModel& r = _round;
        Device& d = _devs[n];
        uint8_t at = 0;
        if (d.avatar >= 1 && d.avatar <= r.pickCount) at = d.avatar;
        for (uint8_t a = 1; a <= r.pickCount && !at; a++) {
            bool busy = avatarHolder(a) != 0;
            for (uint16_t k = 1; k <= _maxNumber && !busy; k++)
                if (k != n && _devs[k].at == a) busy = true;
            if (!busy) at = a;
        }
        for (uint8_t a = 1; a <= r.pickCount && !at; a++)
            if (avatarHolder(a) == 0) at = a;
        if (!at) at = 1;
        d.at = at;
        _setDirtyPick(n);
    }

    // A press in an open pick round: a direction moves the frame one place
    // on the grid and stops at its edges, Enter takes the avatar under it if
    // no other device has it (the first one wins).
    void _pickKey(uint16_t n, Key k) {
        const RoundModel& r = _round;
        Device& d = _devs[n];
        if (!d.at) _placeFrame(n);
        uint8_t i = (uint8_t)(d.at - 1);
        uint8_t cols = r.pickCols ? r.pickCols : 1;
        switch (k) {
            case Key::Up:
                if (i >= cols) i = (uint8_t)(i - cols);
                break;
            case Key::Down:
                if (i + cols < r.pickCount) i = (uint8_t)(i + cols);
                break;
            case Key::Left:
                if (i % cols) i--;
                break;
            case Key::Right:
                if (i % cols < cols - 1 && i + 1 < r.pickCount) i++;
                break;
            case Key::Enter: {
                uint16_t holder = avatarHolder(d.at);
                if (holder != 0) return;  // its own already, or another's
                d.avatar = d.at;
                _setDirtyPick(n);
                if (d.hasStatus) _setDirtyDevice(n);
                _markStateChanged(_rxNow);
                return;
            }
            default:
                return;
        }
        if ((uint8_t)(i + 1) == d.at) return;
        d.at = (uint8_t)(i + 1);
        _setDirtyPick(n);
        _markStateChanged(_rxNow);
    }

    void _clearValue(uint16_t n) {
        clearDirtyValue(n);
        Device& dv = _devs[n];
        dv.hasValue = false;
        dv.vseqReset = false;
        dv.late = false;
        dv.value = kNoValue;
        dv.vseq = 0;
        dv.arr = 0;
        dv.t = 0;
        dv.valueLage = 0;
        dv.keySeq = kNoKeySeq;
        dv.answerTaken = false;
        dv.pseudonym = 0;
        dv.mark = kNoMark;
        dv.at = 0;
        clearDirtyPick(n);
    }

    // Melden: a hand up (not the teacher device, which takes no place).
    static bool _raised(const Device& d) { return d.hasValue && d.value != kNoValue && d.arr != 0; }

    // Melden: the echo of device n: its place in line (1 = next, at most
    // kRaisePlaceMax), the value of the teacher device, kNoValue for a hand
    // down.
    uint8_t _raiseEcho(uint16_t n) const {
        const Device& d = _devs[n];
        if (!d.hasValue || d.value == kNoValue) return kNoValue;
        if (!_raised(d)) return d.value;
        uint16_t p = raisePlace(n);
        return (uint8_t)(p > kRaisePlaceMax ? kRaisePlaceMax : p);
    }

    void _clearDevice(uint16_t n) {
        if (_devs[n].people > 1) _setPeople(n, 0);
        _clearValue(n);
        clearDirtyDevice(n);
        _devs[n] = Device{};
        _devs[n].value = kNoValue;
    }

    void _clearTable() {
        for (uint16_t n = share::kPersonBase + 1; n <= _maxPerson; n++) _devs[n] = Device{};
        _maxPerson = 0;
        _maxNumber = 0;
        _dirtyCount = 0;
        _dirtyValues = 0;
        _arrivals = 0;
    }

    void _fillHeader(QuizHeader& h, uint8_t type) {
        h.type = type;
        h.proto = kProto;
        h.fleet = _fleet;
        h.origin = 0;
        h.msgId = 0;  // stamped per transmission in _send
        h.ttl = 0;
        h.hops = 0;
        h.dist = 0;
        h.flags = 0;
    }

    void _send(void* m, size_t len) {
        ((QuizHeader*)m)->msgId = _msgId++;
        _txFrames++;
        if (_io.send) _io.send((const uint8_t*)m, len);
    }
};

}  // namespace game
