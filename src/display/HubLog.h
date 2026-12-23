#pragma once
#include <Arduino.h>
#include <FS.h>
#include <Preferences.h>
#include <time.h>

#include "../logging/Logger.h"
#include "../timesync/TimeSync.h"
#include "HubEnd.h"
#include "HubGroups.h"
#include "HubLogBook.h"
#include "HubStore.h"
#include "HubView.h"

namespace display {

// The session log on the SD card (owner, 2026-12-07): every session gets its
// own folder in sitzungen of its group level (HubGroups; /sitzungen without a
// group) with protokoll.csv, one row per round with the result and, for a
// question from the catalog, the question, its answers and the solution, and
// gespielt.txt, the questions it asked (HubQuiz). The folder is named by date
// and content, for example
// "2026-12-06 1432 Direkt, 8 Teilnehmende, 29 min, 12 Runden" (the mode,
// docs/glossary.md "Modes"), and renamed as the session grows. Without a clock (no WLAN, no peer
// with the time) the name starts with "Ohne Datum" and a running number. Anonymous devices appear
// as "anonym"; the log holds sums, never who answered what.
class HubLog {
   public:
    using FsFn = fs::FS* (*)();

    void begin(FsFn fs, const HubGroups* groups, HubLogBook* book) {
        _fs = fs;
        _groups = groups;
        _book = book;
        Preferences p;
        if (!p.begin(kNvs, true)) return;
        _seq = p.getUShort("seq", 0);
        _storedSession = p.getUShort("sess", 0);
        if (_storedSession) {
            _startEpoch = p.getUInt("epoch", 0);
            _baseS = p.getUInt("dur", 0);
            _members = p.getUShort("memb", 0);
            _rounds = p.getUShort("rnds", 0);
            _console = p.getBool("cons", false);
            // Logs from before the mode: a console's session was Showtime.
            _mode = p.getUChar("mode", (uint8_t)(_console ? HubMode::Showtime : HubMode::Direct));
            _no = p.getUShort("no", 0);
            _lastId = p.getUShort("last", 0);
            _lastSig = p.getUInt("lsig", 0);
            p.getString("name", _name, sizeof(_name));
            p.getString("dir", _dir, sizeof(_dir));
        }
        p.end();
    }

    // Every loop, after the view is filled.
    void tick(const HubView& v, uint32_t now) {
        if (!v.session) {
            if (_on) _endSession(now);
            return;
        }
        if (!_on || v.sessionId != _sessionId) {
            if (_on) _endSession(now);
            _startSession(v, now);
        }
        if (_groups && _groups->generation() != _groupGen) {
            _groupGen = _groups->generation();
            _followGroup(now);
        }
        if (v.members > _members) _members = v.members;
        if (v.console) _console = true;
        // A program that led the session names its mode (owner, 2026-12-12).
        if (v.mode != (uint8_t)HubMode::Direct && v.mode != _mode) {
            _mode = v.mode;
            _rename();
            _save(now);
        }
        if (!_startEpoch && now - _clockCheckAt >= 1000) {
            _clockCheckAt = now;
            if (_clockKnown()) {
                _startEpoch = (uint32_t)time(nullptr) - _elapsedS(now);
                _rename();
                _save(now);
            }
        }
        _trackRound(v, now);
        _writeFixes(now, false);
    }

    // An earlier round of the session was corrected (HubGame, #589): a row
    // of its own, from the round's last one. v names the players.
    void correct(const PastRound& r, LogFix::What what, HubSrc src, const HubView& v) {
        if (!_on || !_book) return;
        if (_fixCount == kFixes) {
            Logger::w("[log] correction of round %u not written", _fixes[0].no);
            _dropFix();
        }
        Fix& f = _fixes[_fixCount++];
        f = {};
        f.no = r.no;
        f.what = what;
        f.rights = r.rights;
        f.src = _srcName((uint8_t)src, v.mode);
        _clock(f.changed, sizeof(f.changed), millis());
        if (what != LogFix::What::Result) return;
        Race race = {};
        for (uint8_t i = 0; i < r.orderCount; i++)
            _addRace(race, v.byNumber(r.order[i]), r.order[i], r.verdict[i]);
        _decide(race);
        _raceResult(race, f.result, sizeof(f.result));
    }

    // A row of the session could not be written (no card, card full or
    // pulled): true until the next row is written (owner, 2026-12-08).
    bool failed() const { return _failed; }
    // True once after a write failed on a card the hub had: the card may be
    // gone, so mount it again (SdCardManager::remount).
    bool takeRemount() {
        bool r = _remount;
        _remount = false;
        return r;
    }
    // The card was mounted again: the next row tries at once.
    void retryNow() { _failedAt = millis() - kRetryMs; }

    // The running session's gespielt.txt (its folder is made), false
    // without a session or card.
    bool playedPath(char* out, size_t len) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!_on || !fs) return false;
        if (!_name[0]) {
            _newName(*fs, millis());
            _save(millis());
        }
        store::sessionFile(_dir, _name, store::kPlayed, out, len);
        HubGroups::makeDirs(*fs, out);
        return true;
    }

    // The running session's protokoll.csv, false while it has none.
    bool logPath(char* out, size_t len) const {
        if (!_on || !_name[0]) return false;
        store::sessionFile(_dir, _name, store::kLog, out, len);
        return true;
    }

    // The counts of the Feedback-Buzzers (docs/room-games.md) as an entry of
    // their own among the sessions of the picked group: "2026-12-06 1432
    // Feedback, 14 Rückmeldungen", also beside a running session. start: UTC,
    // 0 = unknown. False: not on the card.
    bool feedback(uint32_t start, const uint16_t counts[3], uint8_t colors) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs) return false;
        char head[24], name[80], dir[sizeof(_dir)], path[sizeof(dir) + sizeof(name) + 16];
        const uint32_t sum = (uint32_t)counts[0] + counts[1] + counts[2];
        const bool clock = _clockKnown();
        const uint32_t end = clock ? (uint32_t)time(nullptr) : 0;
        if (!start) start = end;
        if (start) {
            const time_t t = (time_t)start;
            struct tm tm;
            localtime_r(&t, &tm);
            strftime(head, sizeof(head), "%Y-%m-%d %H%M", &tm);
        } else {
            snprintf(head, sizeof(head), "Ohne Datum %04u", ++_seq);
            Preferences p;
            if (p.begin(kNvs, false)) {
                p.putUShort("seq", _seq);
                p.end();
            }
        }
        const size_t len =
            (size_t)snprintf(name, sizeof(name), "%s Feedback, %lu %s", head, (unsigned long)sum,
                             sum == 1 ? "Rückmeldung" : "Rückmeldungen");
        HubGroups::dirOf(_groups ? _groups->current() : "", dir, sizeof(dir));
        strlcat(dir, "/sitzungen", sizeof(dir));
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        for (uint8_t n = 2; fs->exists(path) && n < 100; n++) {
            snprintf(name + len, sizeof(name) - len, " (%u)", n);
            snprintf(path, sizeof(path), "%s/%s", dir, name);
        }
        store::sessionFile(dir, name, store::kLog, path, sizeof(path));
        HubGroups::makeDirs(*fs, path);
        char buf[16] = "";
        if (clock) {
            struct tm t;
            TimeSync::getLocalTime(t);
            strftime(buf, sizeof(buf), "%H:%M:%S", &t);
        }
        _len = 0;
        _line[0] = 0;
        _raw("\xEF\xBB\xBF");
        _raw(kLogHead);
        _len += feedbackRow(_line + _len, sizeof(_line) - _len, buf, end > start ? end - start : 0,
                            counts, colors);
        File f = fs->open(path, FILE_WRITE);
        if (!f) {
            Logger::w("[log] %s not writable", path);
            return false;
        }
        const size_t wrote = f.write((const uint8_t*)_line, _len);
        f.close();
        if (wrote != _len) {
            // Nothing half written stays: the next try makes it anew.
            fs->remove(path);
            Logger::w("[log] %s: short write", path);
            return false;
        }
        Logger::i("[log] feedback saved: %s", name);
        return true;
    }

    // The session that ended last, for "Sitzung beendet" (HubEnd).
    const LogEnd& ended() const { return _ended; }

   private:
    static constexpr const char* kNvs = "hublog";
    static constexpr uint32_t kSettleMs = 60000;  // closed without a result: write
    static constexpr uint8_t kRace = HubView::kOrder;
    static constexpr uint8_t kNames = 4;        // Melden: the players called on in a row
    static constexpr uint32_t kRetryMs = 5000;  // after a failed write

    // Players of a race, the fastest first, with their Verdict.
    struct Race {
        char name[kRace][28];
        uint16_t no[kRace];
        uint8_t verdict[kRace];
        uint8_t count;
        bool decided;  // somebody was right, everybody wrong, or nobody pressed
    };

    struct Rec {
        uint16_t id;  // round id, 0 = none
        uint16_t no;
        game::RoundType type;
        uint16_t keyMask;
        bool anonymous;
        uint8_t min, max;
        uint16_t present, answered;
        uint16_t counts[HubView::kMaxValue + 1];
        uint32_t valueSum;
        uint16_t valueCount;
        uint8_t correct;
        uint8_t rights;  // a choice's right answers as a mask (HubView::rights)
        bool closed;
        uint32_t closedAt;
        uint32_t atS;   // seconds into the session when it opened
        char clock[9];  // "HH:MM:SS" when it opened, "" = no clock
        // Schnellrunde: the arrivals; Melden (owner, 2026-12-15): hands
        // raised, the ones called on in race with how long they waited, and
        // the line last seen.
        Race race;
        bool raise;
        uint16_t hands;
        uint16_t callWaitS[kNames];
        uint16_t calls;
        uint16_t lastCalled;
        uint16_t line[HubView::kOrder];
        uint16_t lineWaitS[HubView::kOrder];
        uint8_t lineCount;
        bool written;
        uint32_t writtenSig;
        bool hasQ;
        QuizQuestion q;
        uint8_t src;   // HubSrc of the result as it stands
        uint8_t mode;  // HubMode of the session
    };

    // A correction of an earlier round, until its row is on the card.
    struct Fix {
        uint16_t no;
        LogFix::What what;
        uint8_t rights;
        const char* src;
        char changed[9];
        char result[300];
    };
    static constexpr uint8_t kFixes = 6;

    FsFn _fs = nullptr;
    const HubGroups* _groups = nullptr;
    HubLogBook* _book = nullptr;
    Fix _fixes[kFixes] = {};
    uint8_t _fixCount = 0;
    char _dir[96] = "/sitzungen";  // the level's session folders
    uint16_t _groupGen = 0;        // HubGroups::generation() _dir follows
    bool _on = false;
    uint16_t _sessionId = 0;
    uint16_t _storedSession = 0;
    uint16_t _seq = 0;  // running number for names without a date
    uint16_t _no = 0;   // this session's running number
    uint32_t _startEpoch = 0;
    uint32_t _baseS = 0;  // seconds before this boot (resumed session)
    uint32_t _startMs = 0;
    uint32_t _clockCheckAt = 0;
    uint16_t _members = 0;
    uint16_t _rounds = 0;
    bool _console = false;
    uint8_t _mode = 0;     // HubMode of the session
    uint16_t _lastId = 0;  // last written round, with its signature
    uint32_t _lastSig = 0;
    char _name[128] = "";   // the session's folder in _dir, "" = none yet
    bool _failed = false;   // failed()
    bool _remount = false;  // takeRemount()
    uint32_t _failedAt = 0;
    bool _resumed = false;  // the hub restarted in the session
    LogEnd _ended;
    Rec _rec = {};
    char _line[2400];
    // Ergebnis and Richtig of the row being written, and of the round's
    // last row for the next row's Vorher (#589); _wroteKnown: of _rec.
    char _curResult[400], _wroteResult[400];
    char _curRight[200], _wroteRight[200];
    bool _wroteKnown = false;

    static bool _clockKnown() {
        struct tm t;
        return TimeSync::getLocalTime(t);
    }

    uint32_t _elapsedS(uint32_t now) const { return _baseS + (now - _startMs) / 1000; }

    void _startSession(const HubView& v, uint32_t now) {
        _on = true;
        _sessionId = v.sessionId;
        _startMs = now;
        _clockCheckAt = now;
        _rec = {};
        _fixCount = 0;
        _failed = false;
        _groupGen = _groups ? _groups->generation() : 0;
        _resumed = v.sessionId == _storedSession;
        if (_resumed) {
            // The same session after a restart: same file, counts go on.
            Logger::i("[log] session %u continues in %s", v.sessionId, _name);
            return;
        }
        _baseS = 0;
        _members = v.members;
        _rounds = 0;
        _console = v.console;
        _mode = v.mode;
        _name[0] = 0;
        HubGroups::dirOf(_groups ? _groups->current() : "", _dir, sizeof(_dir));
        strlcat(_dir, "/sitzungen", sizeof(_dir));
        _lastId = 0;
        _lastSig = 0;
        _no = ++_seq;
        _startEpoch = _clockKnown() ? (uint32_t)time(nullptr) : 0;
        _storedSession = v.sessionId;
        _save(now);
    }

    void _endSession(uint32_t now) {
        _finishRound(now);
        _writeFixes(now, true);
        _rename();
        _ended = LogEnd{};
        _ended.seconds = _elapsedS(now);
        _ended.members = _members;
        _ended.rounds = _rounds;
        _ended.failed = _failed;
        _ended.resumed = _resumed;
        HubGroups::levelOf(_dir, _ended.level, sizeof(_ended.level));
        strlcpy(_ended.name, _name, sizeof(_ended.name));
        _on = false;
        _storedSession = 0;
        Preferences p;
        if (p.begin(kNvs, false)) {
            p.remove("sess");
            p.end();
        }
        Logger::i("[log] session %u ended: %s", _sessionId, _name[0] ? _name : "no rounds");
    }

    void _save(uint32_t now) {
        Preferences p;
        if (!p.begin(kNvs, false)) return;
        p.putUShort("seq", _seq);
        p.putUShort("sess", _storedSession);
        p.putUInt("epoch", _startEpoch);
        p.putUInt("dur", _elapsedS(now));
        p.putUShort("memb", _members);
        p.putUShort("rnds", _rounds);
        p.putBool("cons", _console);
        p.putUChar("mode", _mode);
        p.putUShort("no", _no);
        p.putUShort("last", _lastId);
        p.putUInt("lsig", _lastSig);
        p.putString("name", _name);
        p.putString("dir", _dir);
        p.end();
    }

    // ── Rounds ───────────────────────────────────────────────────────────────
    void _trackRound(const HubView& v, uint32_t now) {
        // The Proberunde counts nowhere.
        bool live = v.type != game::RoundType::Idle && v.round != 0 && !v.practice;
        if (!live || v.round != _rec.id) {
            // A round taken back while open counts nowhere.
            if (_rec.id && _rec.id == v.withdrawn) _rec = {};
            _finishRound(now);
            if (!live) return;
            _openRound(v, now);
        }
        Rec& r = _rec;
        r.present = v.inRound();
        r.answered = v.answered;
        memcpy(r.counts, v.counts, sizeof(r.counts));
        r.valueSum = v.valueSum;
        r.valueCount = v.valueCount;
        r.correct = v.correct;
        r.rights = v.rights;
        r.keyMask = v.keyMask;
        r.src = v.resultSrc;
        r.mode = v.mode;
        r.anonymous = r.anonymous || v.anonymous;
        if (!r.hasQ && v.roundQ) {
            r.q = *v.roundQ;
            r.hasQ = true;
        }
        bool closed = v.phase == game::Phase::Closed;
        if (closed && !r.closed) {
            r.closed = true;
            r.closedAt = now;
        }
        if (r.raise) _trackRaise(v);
        if (!closed) return;
        if (r.type == game::RoundType::Race && !r.raise) _trackRace(v);
        bool result = (r.type == game::RoundType::Choice && r.rights) ||
                      (r.type == game::RoundType::Race && r.race.decided) ||
                      r.type == game::RoundType::Scale || r.type == game::RoundType::Votes;
        if (result || (!r.written && now - r.closedAt >= kSettleMs)) _writeIfChanged(now);
    }

    void _openRound(const HubView& v, uint32_t now) {
        _rec = {};
        _wroteKnown = false;
        Rec& r = _rec;
        r.id = v.round;
        r.no = v.roundNo;
        r.type = v.type;
        r.min = v.min;
        r.max = v.max;
        r.raise = v.raise;
        r.atS = _elapsedS(now);
        struct tm t;
        if (TimeSync::getLocalTime(t)) strftime(r.clock, sizeof(r.clock), "%H:%M:%S", &t);
        if (r.id == _lastId) {
            // Written before a restart: only a change writes it again.
            r.written = true;
            r.writtenSig = _lastSig;
        }
    }

    // The round is over (next round, pause or end): write what it has.
    void _finishRound(uint32_t now) {
        if (_rec.id && (_rec.answered || _rec.closed || _rec.hands)) _writeIfChanged(now);
        _rec = {};
    }

    static void _who(const HubDev* d, uint16_t n, char* out, size_t len) {
        if (d && d->anonymous)
            snprintf(out, len, "anonym");
        else if (d && d->name[0])
            snprintf(out, len, "%s (%u)", d->name, n);
        else
            snprintf(out, len, "Gerät %u", n);
    }

    static void _addRace(Race& r, const HubDev* d, uint16_t n, uint8_t verdict) {
        if (r.count == kRace) return;
        r.no[r.count] = n;
        r.verdict[r.count] = verdict;
        _who(d, n, r.name[r.count++], sizeof(r.name[0]));
    }

    static void _decide(Race& r) {
        uint8_t open = 0;
        r.decided = false;
        for (uint8_t i = 0; i < r.count; i++) {
            if (r.verdict[i] == (uint8_t)Verdict::Right) r.decided = true;
            if (r.verdict[i] == (uint8_t)Verdict::Open) open++;
        }
        if (!open) r.decided = true;
    }

    void _trackRace(const HubView& v) {
        const Race was = _rec.race;
        Race& r = _rec.race;
        r.count = 0;
        for (uint8_t i = 0; i < v.orderCount; i++) {
            const HubDev* d = v.byNumber(v.order[i]);
            _addRace(r, d, v.order[i], v.verdicts[i]);
            // A device that left the session keeps the name it had.
            for (uint8_t k = 0; !d && k < was.count; k++)
                if (was.no[k] == v.order[i]) memcpy(r.name[i], was.name[k], sizeof(r.name[0]));
        }
        _decide(r);
    }

    // Melden: a hand new in the line counts, a device called on goes in the
    // list with the time it waited.
    void _trackRaise(const HubView& v) {
        Rec& r = _rec;
        for (uint8_t i = 0; i < v.orderCount; i++) {
            bool known = false;
            for (uint8_t k = 0; k < r.lineCount && !known; k++) known = r.line[k] == v.order[i];
            if (!known) r.hands++;
        }
        if (v.answering && v.answering != r.lastCalled) {
            r.calls++;
            if (r.race.count < kNames) {
                uint8_t k = r.race.count;
                _addRace(r.race, v.byNumber(v.answering), v.answering, 0);
                r.callWaitS[k] = 0;
                for (uint8_t j = 0; j < r.lineCount; j++)
                    if (r.line[j] == v.answering) r.callWaitS[k] = r.lineWaitS[j];
            }
        }
        r.lastCalled = v.answering;
        r.lineCount = v.orderCount;
        memcpy(r.line, v.order, sizeof(r.line));
        memcpy(r.lineWaitS, v.orderWaitS, sizeof(r.lineWaitS));
    }

    uint32_t _sig() const {
        const Rec& r = _rec;
        // An Auswahl's result is its rights: whether the buzzers show it
        // changes nothing in the row.
        const uint8_t correct = r.type == game::RoundType::Choice ? 0 : r.correct;
        uint32_t s = correct | (uint32_t)r.answered << 8 | (uint32_t)r.race.decided << 24;
        s = s * 31 + r.rights;
        s = s * 31 + r.hands;
        s = s * 31 + r.calls;
        for (uint8_t i = 0; i < r.race.count; i++) s = s * 31 + r.race.verdict[i] + 1;
        return s;
    }

    void _writeIfChanged(uint32_t now) {
        if (_rec.written && _rec.writtenSig == _sig()) return;
        if (_failed && now - _failedAt < kRetryMs) return;
        bool first = !_rec.written;
        bool card = _fs && _fs();
        if (!_writeRow(now)) {
            if (card && !_failed) _remount = true;
            _failed = true;
            _failedAt = now;
            return;
        }
        _failed = false;
        _rec.written = true;
        _rec.writtenSig = _sig();
        _wroteKnown = true;
        memcpy(_wroteResult, _curResult, sizeof(_curResult));
        memcpy(_wroteRight, _curRight, sizeof(_curRight));
        _lastId = _rec.id;
        _lastSig = _rec.writtenSig;
        if (first) _rounds++;
        _rename();
        _save(now);
    }

    // ── CSV ──────────────────────────────────────────────────────────────────
    size_t _len = 0;

    void _raw(const char* s) {
        size_t n = strlen(s);
        if (_len + n >= sizeof(_line)) n = sizeof(_line) - 1 - _len;
        memcpy(_line + _len, s, n);
        _len += n;
        _line[_len] = 0;
    }

    void _field(const char* s, bool last = false) {
        _len = logField(_line, sizeof(_line), _len, s, last);
    }

    static uint8_t _keys(uint16_t keyMask, uint8_t* values) {
        static const game::Key kKeys[5] = {game::Key::Up, game::Key::Right, game::Key::Down,
                                           game::Key::Left, game::Key::Enter};
        uint8_t n = 0;
        for (uint8_t i = 0; i < 5; i++)
            if (keyMask & (1u << (uint8_t)kKeys[i])) values[n++] = (uint8_t)(i + 1);
        return n;
    }

    void _kind(char* out, size_t len) const {
        const Rec& r = _rec;
        uint8_t values[5];
        uint8_t n = _keys(r.keyMask, values);
        switch (r.type) {
            case game::RoundType::Race:
                snprintf(out, len, "%s", r.raise ? "Melden" : "Schnellrunde");
                return;
            case game::RoundType::Scale:
                snprintf(out, len, "Skala %u-%u", r.min, r.max);
                return;
            case game::RoundType::Choice:
                if (n == 2 && values[0] == 1 && values[1] == 3)
                    snprintf(out, len, "%s", r.hasQ ? "Auswahl (2)" : "Ja / Nein");
                else
                    snprintf(out, len, "Auswahl (%u)", n);
                return;
            case game::RoundType::Letgo:
                snprintf(out, len, "Loslassen");
                return;
            case game::RoundType::Votes:
                // Stimmen verteilen: the answers and the votes each.
                if (n == 2 && values[0] == 1 && values[1] == 3)
                    snprintf(out, len, "Ja / Nein, %u Stimmen", r.max);
                else
                    snprintf(out, len, "Abstimmung (%u), %u Stimmen", n, r.max);
                return;
            default:
                snprintf(out, len, "Runde");
                return;
        }
    }

    void _result(char* out, size_t len) const {
        const Rec& r = _rec;
        size_t at = 0;
        out[0] = 0;
        auto add = [&](const char* fmt, auto... a) {
            if (at < len) at += snprintf(out + at, len - at, fmt, a...);
        };
        switch (r.type) {
            case game::RoundType::Choice:
            case game::RoundType::Votes: {
                uint8_t values[5];
                uint8_t n = _keys(r.keyMask, values);
                uint32_t cast = 0;
                for (uint8_t i = 0; i < n; i++) {
                    add("%s%s %u", i ? " | " : "", logAnswer(values[i]), r.counts[values[i]]);
                    cast += r.counts[values[i]];
                }
                // Stimmen verteilen: the votes cast of all there were.
                if (r.type == game::RoundType::Votes)
                    add(" (%lu von %lu Stimmen)", (unsigned long)cast,
                        (unsigned long)r.present * r.max);
                return;
            }
            case game::RoundType::Scale: {
                if (r.valueCount) {
                    uint32_t avg10 = (r.valueSum * 10 + r.valueCount / 2) / r.valueCount;
                    add("Ø %lu,%lu", (unsigned long)(avg10 / 10), (unsigned long)(avg10 % 10));
                }
                bool any = false;
                for (uint8_t k = r.min; k <= r.max && k <= HubView::kMaxValue; k++) {
                    if (!r.counts[k]) continue;
                    add("%s%u: %u", any ? " | " : " (", k, r.counts[k]);
                    any = true;
                }
                if (any) add("%s", ")");
                return;
            }
            case game::RoundType::Race: {
                if (r.raise) {
                    if (!r.hands) {
                        add("%s", "keine Meldung");
                        return;
                    }
                    add(r.hands == 1 ? "%u Meldung" : "%u Meldungen", r.hands);
                    for (uint8_t i = 0; i < r.race.count; i++)
                        add("%s%s nach %u s", i ? ", " : ", drangenommen: ", r.race.name[i],
                            r.callWaitS[i]);
                    if (r.calls > r.race.count) add(" und %u weitere", r.calls - r.race.count);
                    return;
                }
                _raceResult(r.race, out, len);
                return;
            }
            default:
                add("%u abgegeben", r.answered);
                return;
        }
    }

    // "Wal (3) falsch, Löwe (2) richtig", without verdicts the fastest.
    static void _raceResult(const Race& r, char* out, size_t len) {
        size_t at = 0;
        out[0] = 0;
        auto add = [&](const char* fmt, auto... a) {
            if (at < len) at += snprintf(out + at, len - at, fmt, a...);
        };
        if (!r.count) {
            add("%s", "niemand gedrückt");
            return;
        }
        uint8_t rated = 0;
        bool right = false;
        for (uint8_t i = 0; i < r.count; i++) {
            if (r.verdict[i] == (uint8_t)Verdict::Open) continue;
            const bool ok = r.verdict[i] == (uint8_t)Verdict::Right;
            right = right || ok;
            add("%s%s %s", rated ? ", " : "", r.name[i], ok ? "richtig" : "falsch");
            rated++;
        }
        if (rated) {
            if (r.decided && !right) add("%s", ", niemand richtig");
            return;
        }
        add("Schnellste: %s", r.name[0]);
        for (uint8_t i = 1; i < r.count && i < 3; i++)
            add("%s%s", i == 1 ? ", dann " : ", ", r.name[i]);
    }

    // The time as the column Geändert has it: the clock, else the minute of
    // the session.
    void _clock(char* out, size_t len, uint32_t now) const {
        struct tm t;
        const uint32_t s = _elapsedS(now);
        if (TimeSync::getLocalTime(t))
            strftime(out, len, "%H:%M:%S", &t);
        else
            snprintf(out, len, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    }

    // Writes the corrections waiting; last: the session ends, no other try.
    void _writeFixes(uint32_t now, bool last) {
        while (_fixCount) {
            if (_failed && !last && now - _failedAt < kRetryMs) return;
            fs::FS* fs = _fs ? _fs() : nullptr;
            HubLogBook::Done done = HubLogBook::Done::Failed;
            const Fix& f = _fixes[0];
            if (fs && _name[0]) {
                char path[sizeof(_name) + sizeof(_dir) + 16];
                snprintf(path, sizeof(path), "%s/%s/protokoll.csv", _dir, _name);
                done = _book->fix(*fs, path, f.no,
                                  LogFix{f.what, f.rights, f.result, f.changed, f.src});
            } else if (!_name[0]) {
                done = HubLogBook::Done::No;  // no round of the session is on the card
            }
            if (done == HubLogBook::Done::Failed) {
                if (fs && !_failed) _remount = true;
                _failed = true;
                _failedAt = now;
                if (!last) return;
            } else if (done == HubLogBook::Done::Written) {
                _failed = false;
            }
            _dropFix();
        }
    }
    void _dropFix() {
        _fixCount--;
        for (uint8_t i = 0; i < _fixCount; i++) _fixes[i] = _fixes[i + 1];
    }

    // Eintrag, Geändert, Vorher, Quelle (#589, docs/glossary.md
    // "Corrections"): the first row of a round is "Runde", every later one a
    // "Korrektur" with its time and the value it replaces.
    void _correction(uint32_t now) {
        const Rec& r = _rec;
        char buf[24] = "";
        _field(r.written ? kLogFixed : kLogRound);
        if (r.written) _clock(buf, sizeof(buf), now);
        _field(buf);
        const char* was = "";
        if (r.written && _wroteKnown) {
            was = strcmp(_curRight, _wroteRight) != 0 ? _wroteRight : _wroteResult;
            if (!was[0]) was = "keine";
        }
        _field(was);
        _field(_srcName(r.src, r.mode), true);
    }

    static const char* _srcName(uint8_t src, uint8_t mode) {
        switch ((HubSrc)src) {
            case HubSrc::Hub:
                return "hub";
            case HubSrc::Teacher:
                return "teacher";
            case HubSrc::Tutor:
                return "tutor";
            default:
                break;
        }
        if (mode == (uint8_t)HubMode::Direct) return "hub";
        return mode == (uint8_t)HubMode::Api ? "api" : "console";
    }

    bool _writeRow(uint32_t now) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs) return false;
        if (!_name[0]) _newName(*fs, now);
        char path[sizeof(_name) + sizeof(_dir) + 16];
        store::sessionFile(_dir, _name, store::kLog, path, sizeof(path));
        HubGroups::makeDirs(*fs, path);
        bool fresh = !fs->exists(path);
        File f = fs->open(path, FILE_APPEND);
        if (!f) {
            Logger::w("[log] %s not writable", path);
            return false;
        }
        _len = 0;
        _line[0] = 0;
        if (fresh) {
            _raw("\xEF\xBB\xBF");  // UTF-8 mark for spreadsheet programs
            _raw(kLogHead);
        }
        const Rec& r = _rec;
        char buf[400];
        _field(r.clock);
        snprintf(buf, sizeof(buf), "%lu:%02lu", (unsigned long)(r.atS / 60),
                 (unsigned long)(r.atS % 60));
        _field(buf);
        snprintf(buf, sizeof(buf), "%u", r.no);
        _field(buf);
        _kind(buf, sizeof(buf));
        _field(buf);
        _field(r.anonymous ? "ja" : "");
        snprintf(buf, sizeof(buf), "%u", r.present);
        _field(buf);
        snprintf(buf, sizeof(buf), "%u", r.answered);
        _field(buf);
        _result(_curResult, sizeof(_curResult));
        _field(_curResult);
        // Right answer: the direction, with the catalog's text; several
        // (mehrere richtige) joined with "+", their counts added up.
        const uint8_t rights = r.type == game::RoundType::Choice ? r.rights : 0;
        _curRight[0] = 0;
        uint16_t rightCount = 0;
        size_t rat = 0;
        for (uint8_t value = 1; value <= 5; value++) {
            if (!(rights & (1u << (value - 1)))) continue;
            rightCount += r.counts[value];
            rat += snprintf(_curRight + rat, rat < sizeof(_curRight) ? sizeof(_curRight) - rat : 0,
                            "%s%s", rat ? "+" : "", logAnswer(value));
        }
        if (game::maskCount(rights) == 1 && r.hasQ) {
            bool multi = false;
            const uint8_t value = game::correctOfMask(rights, multi);
            for (uint8_t k = 1; k <= r.q.count; k++)
                if (quizSlot(r.q.count, k) == value)
                    snprintf(_curRight, sizeof(_curRight), "%s: %s", logAnswer(value),
                             r.q.answers[k - 1]);
        }
        _field(_curRight);
        if (rights)
            snprintf(buf, sizeof(buf), "%u", rightCount);
        else
            buf[0] = 0;
        _field(buf);
        if (r.hasQ) {
            _field(r.q.id);
            _field(r.q.category);
            _field(r.q.question);
            size_t at = 0;
            buf[0] = 0;
            // A Kennenlernfrage on a Skala: its poles.
            if (r.type == game::RoundType::Scale && r.q.count == 2)
                snprintf(buf, sizeof(buf), "%u: %s | %u: %s", r.min, r.q.answers[0], r.max,
                         r.q.answers[1]);
            else
                for (uint8_t k = 1; k <= r.q.count && at < sizeof(buf); k++)
                    at += snprintf(buf + at, sizeof(buf) - at, "%s%s: %s", k > 1 ? " | " : "",
                                   logAnswer(quizSlot(r.q.count, k)), r.q.answers[k - 1]);
            _field(buf);
            _field(r.q.solution);
        } else {
            _raw(";;;;;");
        }
        _correction(now);
        size_t wrote = f.write((const uint8_t*)_line, _len);
        f.close();
        if (wrote != _len) {
            Logger::w("[log] %s: short write", path);
            return false;
        }
        return true;
    }

    // "2026-12-06 1432 Direkt, 8 Teilnehmende, 29 min, 12 Runden"
    void _makeName(uint32_t now, char* out, size_t len) const {
        char head[40];
        if (_startEpoch) {
            time_t t = (time_t)_startEpoch;
            struct tm tm;
            localtime_r(&t, &tm);
            strftime(head, sizeof(head), "%Y-%m-%d %H%M", &tm);
        } else {
            snprintf(head, sizeof(head), "Ohne Datum %04u", _no);
        }
        char people[24];
        if (_members == 1)
            snprintf(people, sizeof(people), "1 Person");
        else
            snprintf(people, sizeof(people), "%u Teilnehmende", _members);
        uint32_t min = (_elapsedS(now) + 30) / 60;
        snprintf(out, len, "%s %s, %s, %lu min, %u %s", head, hubModeName(_mode), people,
                 (unsigned long)min, _rounds, _rounds == 1 ? "Runde" : "Runden");
    }

    // The first name of the session's folder; " (2)" and on when a session
    // of the same minute and size has it (short test sessions).
    void _newName(fs::FS& fs, uint32_t now) {
        _makeName(now, _name, sizeof(_name));
        char path[sizeof(_name) + sizeof(_dir) + 8];
        snprintf(path, sizeof(path), "%s/%s", _dir, _name);
        size_t len = strlen(_name);
        for (uint8_t n = 2; fs.exists(path) && n < 100; n++) {
            snprintf(_name + len, sizeof(_name) - len, " (%u)", n);
            snprintf(path, sizeof(path), "%s/%s", _dir, _name);
        }
    }

    // The group was picked anew in the session (owner, 2026-12-15): the
    // session's folder moves to the group's sessions, its played list with
    // it. A folder of the same name there gets a number behind it.
    void _followGroup(uint32_t now) {
        char dir[sizeof(_dir)];
        HubGroups::dirOf(_groups ? _groups->current() : "", dir, sizeof(dir));
        strlcat(dir, "/sitzungen", sizeof(dir));
        if (strcmp(dir, _dir) == 0) return;
        fs::FS* fs = _fs ? _fs() : nullptr;
        char from[sizeof(_name) + sizeof(_dir) + 2], to[sizeof(_name) + sizeof(_dir) + 8];
        snprintf(from, sizeof(from), "%s/%s", _dir, _name);
        if (_name[0] && fs && fs->exists(from)) {
            char name[sizeof(_name)];
            strlcpy(name, _name, sizeof(name));
            const size_t len = strlen(name);
            snprintf(to, sizeof(to), "%s/%s", dir, name);
            for (uint8_t n = 2; fs->exists(to) && n < 100; n++) {
                snprintf(name + len, sizeof(name) - len, " (%u)", n);
                snprintf(to, sizeof(to), "%s/%s", dir, name);
            }
            HubGroups::makeDirs(*fs, to);
            if (!fs->rename(from, to)) {
                Logger::w("[log] %s not moved to %s", from, dir);
                return;
            }
            strlcpy(_name, name, sizeof(_name));
        }
        strlcpy(_dir, dir, sizeof(_dir));
        _save(now);
        Logger::i("[log] session %u now in %s", _sessionId, _dir);
    }

    // The folder's name follows the session: date, people, length, rounds.
    void _rename() {
        if (!_name[0]) return;
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs) return;
        char name[sizeof(_name)];
        _makeName(millis(), name, sizeof(name));
        if (strcmp(name, _name) == 0) return;
        char from[sizeof(_name) + sizeof(_dir) + 2], to[sizeof(_name) + sizeof(_dir) + 2];
        snprintf(from, sizeof(from), "%s/%s", _dir, _name);
        snprintf(to, sizeof(to), "%s/%s", _dir, name);
        if (fs->exists(to) || !fs->exists(from) || !fs->rename(from, to)) return;
        strlcpy(_name, name, sizeof(_name));
    }
};

}  // namespace display
