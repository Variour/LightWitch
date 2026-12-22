#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <functional>
#include <new>

#include "Bridge.h"
#include "GameConfig.h"
#include "GameTypes.h"
#include "InputRule.h"
#include "Lage.h"
#include "LinkFit.h"
#include "RoomColor.h"
#include "Votes.h"

namespace game {

// USB link of the bridge (gateway protocol v0): NDJSON lines with the
// namespaces `link` and `game`. Parses commands, drives Bridge, and writes
// events without ever blocking: queued events (at most kEventQueueLines)
// first, then the bridge's `key` lines (move rounds, one per press), then
// per-device `device`/`value` lines straight from the bridge's table, each
// only once a whole line fits the writer's free space.
//
// No line ties a value or a press to the number of a device that plays
// anonymously (owner, 2026-11-22 and 2026-12-04): in choice and scale its
// values go out only as sums (`answered`, `tally`), in race and move under a
// pseudonym drawn anew for every round. That is the anonymity mode secret
// (`"anonymity":"secret"`); in the mode hidden (the default) their lines carry
// the number and `"hidden":true`: the console keeps them and shows them only
// once the device plays with its name.
//
// Scenes and direct mode (Buzzer API levels 2 and 3, link hello `caps`):
// `show` in `game round`, `game scene`, `game effect`, `game direct` and
// `game leds`; devices in direct mode report `raw` and `sensor` lines. Cap
// `beat`: `game beat` and `game hold`, and `timing` lines of rated presses.
//
// More namespaces come from an Extension (src/fleet/: `config`, `fleet`,
// `test`, see docs/usb-link.md). A device-scope namespace opens the link
// without `link hello`, so a device answers on USB without becoming the
// bridge; `game` and bridge-scope namespaces need the hello.
//
// Plain C++ plus ArduinoJson; the serial port comes in as a Writer.
class Link : public Bridge::Listener {
   public:
    struct Writer {
        virtual ~Writer() = default;
        virtual int availableForWrite() = 0;
        virtual void write(const char* data, size_t len) = 0;
    };

    struct Extension {
        enum class Scope : uint8_t {
            None,    // not this extension's namespace
            Device,  // any device on USB; opens the link without hello
            Bridge,  // needs `link hello` first
        };
        virtual ~Extension() = default;
        virtual Scope scope(const char* ns) const = 0;
        // Its namespaces for the `unknown_ns` message, e.g. "config, fleet, test".
        virtual const char* names() const = 0;
        // Adds its namespace versions to the `hello` reply.
        virtual void addSpaces(JsonObject spaces) = 0;
        // Adds its features to the `caps` of the `hello` reply.
        virtual void addCaps(JsonArray caps) { (void)caps; }
        virtual void command(Link& link, const char* ns, const char* cmd, JsonObjectConst o,
                             const ReqId& id, uint32_t now) = 0;
        // After a successful hello: replay its tables.
        virtual void onHello() = 0;
        // Writes its table lines with writeNow() while they fit, after the
        // queue and the bridge's table.
        virtual void flushTable(Link& link, uint32_t now) = 0;
    };

    enum class Field : uint8_t { Missing, Null, Ok, Bad };

    struct Io {
        std::function<uint32_t()> fwBuild;
        std::function<const caps::Ident&()> ident;  // the gateway's version, board, capabilities
        std::function<uint16_t()> loadNumber;       // 0 = none
        std::function<void(uint16_t)> storeNumber;
        std::function<bool()> participantBusy;  // in a session as participant
        std::function<bool()> updating;         // the device's own update runs
        std::function<void()> becameBridge;     // first `link hello` since boot
        std::function<uint32_t()> rxOverflow;
        // The hub asked this device to join (`"hub":true` on its join line).
        std::function<bool(const uint8_t* mac)> hubJoin;
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
        // Hub: why it takes no console session now, nullptr = it takes one.
        std::function<const char*()> sessionRefusal;
        // Hub: the laptop's clock, seconds since 1970 (UTC), with each hello.
        std::function<void(uint32_t epoch)> wallTime;
#endif
    };

    ~Link() override { delete[] _queue; }

    void begin(Bridge* bridge, Writer* writer, const Io& io, const uint8_t* mac) {
        _bridge = bridge;
        _writer = writer;
        _io = io;
        memcpy(_mac, mac, 6);
    }

    void setExtension(Extension* ext) { _ext = ext; }

    // A look as `game looks` and the hub's figures file carry it:
    // {"a":"#rrggbb","b":"#rrggbb","pattern":…,"tempo":…}, tempo medium when
    // absent.
    static bool parseHex(JsonVariantConst v, uint8_t* rgb) {
        const char* s = v.is<const char*>() ? v.as<const char*>() : nullptr;
        if (!s || strlen(s) != 7 || s[0] != '#') return false;
        for (uint8_t i = 0; i < 3; i++) {
            int hi = hexNibble(s[1 + 2 * i]), lo = hexNibble(s[2 + 2 * i]);
            if (hi < 0 || lo < 0) return false;
            rgb[i] = (uint8_t)(hi << 4 | lo);
        }
        return true;
    }

    static bool parseLook(JsonVariantConst e, QuizLook& l) {
        if (!e.is<JsonObjectConst>()) return false;
        JsonObjectConst o = e.as<JsonObjectConst>();
        if (!parseHex(o["a"], l.a) || !parseHex(o["b"], l.b)) return false;
        int p =
            indexOfName(o["pattern"].is<const char*>() ? o["pattern"].as<const char*>() : nullptr,
                        kPatternNames, kPatternCount);
        int t =
            o["tempo"].isUnbound()
                ? (int)Tempo::Medium
                : indexOfName(o["tempo"].is<const char*>() ? o["tempo"].as<const char*>() : nullptr,
                              kTempoNames, kTempoCount);
        if (p < 0 || t < 0) return false;
        l.style = (uint8_t)(p | t << 4);
        return true;
    }

    // Once at boot: a host that kept the port open across the restart says
    // `link hello` again on this line. It starts on a line of its own.
    void announceBoot() {
        static const char kLine[] = "\n{\"ns\":\"link\",\"ev\":\"boot\"}\n";
        _write(kLine, sizeof(kLine) - 1);
    }

    // Log output stays off the port while a link session is open.
    bool active() const { return _active; }
    // A `link hello` succeeded since the link opened.
    bool helloDone() const { return _helloDone; }
    // False while a new round waits for the old round's values to go out.
    bool readyForInput() const { return !_deferred; }
    uint32_t dropped() const { return _dropped; }

    void feedByte(uint8_t c, uint32_t now) {
        if (c == '\n') {
            size_t len = _len;
            bool tooLong = _discard;
            _len = 0;
            _discard = false;
            if (len > 0 && _buf[len - 1] == '\r') len--;
            if (tooLong || len > kLineMax) {
                if (_active) {
                    _lastRx = now;
                    _error(ReqId{}, "line_too_long", nullptr, nullptr, nullptr,
                           "line longer than 2048 bytes");
                }
                return;
            }
            _processLine(_buf, len, now);
            return;
        }
        if (_discard) return;
        if (_len >= sizeof(_buf)) {
            _discard = true;
            return;
        }
        _buf[_len++] = (char)c;
    }

    void tick(uint32_t now) {
        _now = now;
        if (_active && !_closing && now - _lastRx >= kLinkTimeoutMs) _close();
        // A pause started or ended at the hub, at the Presenter-Buzzer or by a round.
        if (_gameOpen() && _bridge->paused() != _pauseSent) _sendPause(ReqId{});
        // Buzzer teilen changed at the hub or by a round.
        if (_gameOpen() && _bridge->shareMode() != _shareSent) _sendShare(ReqId{});
        _flush();
        if (_closing && _qCount == 0) _close();
        if (_deferred && (_bridge->dirtyValueCount() == 0 || !_active ||
                          now - _deferredSince >= kRoundFlushMaxMs)) {
            _deferred = false;
            _applyRound(_deferredCmd, _deferredId, now);
            _flush();
        }
    }

    // ── For the hub (src/display/HubGame.h) ─────────────────────────────────
    // A hub build: hello lists the capability "hub" (`game hub` lines).
    void setHub(bool on) { _hub = on; }
    // The session's anonymity mode (`anonymity`), from the next round on.
    void setSecret(bool secret) {
        _hiddenMode();  // the running round keeps its mode
        _hiddenWanted = !secret;
    }
    bool secret() const { return !_hiddenWanted; }
    // A `game session` line without id, after the hub changed the session.
    void sendSession() { _sendSession(ReqId{}, false); }
    // The room colour changed (at the hub): the session line names it.
    void roomChanged() {
        if (_helloDone) _sendSession(ReqId{}, false);
    }
    // The hub runs a session it started itself (owner, 2026-12-08): the
    // console waits until it ends at the hub. Game commands answer
    // `hub_local`, game lines stay off the port, and a `game hub` line with
    // `local` tells the console when this starts and ends.
    void setHubLocal(bool on) {
        if (on == _hubLocal) return;
        _hubLocal = on;
        if (!on) {
            // Presses of the hub's session do not go to the console.
            while (_bridge->keyCount()) _bridge->popKey();
            while (_bridge->liveCount()) _bridge->popLive();
            while (_bridge->rawCount()) _bridge->popRaw();
        }
        _sendHubLocal();
        if (!on) _sendSession(ReqId{}, false);
    }
    bool hubLocal() const { return _hubLocal; }
    // A session of the console's that ended at the hub (owner, 2026-12-08),
    // 0 = none: after every `link hello` its `did end` comes before the
    // session line, so a console that comes back ends it too.
    void setEndedSession(uint16_t id) { _endedSession = id; }
    // `game session` commands taken since boot: a console that sends one
    // still runs the session.
    uint32_t sessionCmds() const { return _sessionCmds; }
    // The program on the cable, as its `link hello` names it (`client`);
    // "" when it names none.
    const char* client() const { return _client; }
    // How the program uses the buzzers, as its `link hello` names it
    // (`mode`, owner 2026-12-12, docs/glossary.md "Modes"): the hub shows it
    // in its header and the session log writes it.
    enum class Mode : uint8_t { None, Presentation, Showtime, Api };
    Mode mode() const { return _mode; }
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
    // The hub and the program do not fit: which one is older. A program that
    // stops on it says bye, the hub names it for kFitKeepMs more.
    LinkFit fit(uint32_t now) const {
        return _active || now - _lastRx < kFitKeepMs || now - _fitAt < kFitKeepMs ? _fit
                                                                                  : LinkFit::Ok;
    }
#endif
    // "Laptop trennen" at the hub (owner, 2026-12-08): the link closes now
    // and `link hello` gets `link_closed` for ms.
    void closeFor(uint32_t ms, uint32_t now) {
        _closedUntil = now + ms;
        if (!_closedUntil) _closedUntil = 1;
        if (_active) _close();
    }
    // ms until the link takes `link hello` again, 0 = it takes it now.
    uint32_t closedMs(uint32_t now) const {
        if (!_closedUntil || (int32_t)(_closedUntil - now) <= 0) return 0;
        return _closedUntil - now;
    }

    // ── For extensions ───────────────────────────────────────────────────────
    void emit(JsonDocument& d) { _enqueue(d); }
    void emitLine(const char* line, int len) { _enqueueRaw(line, len); }
    void error(const ReqId& id, const char* code, const char* refNs, const char* refCmd,
               const char* field, const char* msg) {
        _error(id, code, refNs, refCmd, field, msg);
    }
    // Writes a whole line now if it fits the writer, else false.
    bool writeNow(const char* line, size_t len) { return _write(line, len); }
    bool queueEmpty() const { return _qCount == 0; }

    static void head(JsonDocument& d, const char* ns, const char* ev, const ReqId& id) {
        d["ns"] = ns;
        d["ev"] = ev;
        if (id.kind == ReqId::Kind::Num)
            d["id"] = id.num;
        else if (id.kind == ReqId::Kind::Str)
            d["id"] = (const char*)id.str;
    }

    static Field intField(JsonObjectConst o, const char* key, long long lo, long long hi,
                          long long& out) {
        JsonVariantConst v = o[key];
        if (v.isUnbound()) return Field::Missing;
        if (v.isNull()) return Field::Null;
        if (v.is<bool>() || !v.is<long long>()) return Field::Bad;
        out = v.as<long long>();
        return (out < lo || out > hi) ? Field::Bad : Field::Ok;
    }

    // ── Bridge::Listener ─────────────────────────────────────────────────────
    void onJoin(const Bridge::JoinInfo& j) override {
        if (!_gameOpen()) return;
        char mac[18], n[8], bat[8], lage[24], keymap[32], ident[kIdentPartMax];
        formatMac(j.mac, mac);
        _numOrNull(n, j.n != 0, j.n);
        _numOrNull(bat, j.battery != kNoBattery, j.battery);
        _lagePart(lage, j.lage);
        _keymapPart(keymap, j.keymap);
        _identPart(ident, j.ident);
        char line[kEventLineMax];
        int len =
            snprintf(line, sizeof(line),
                     "{\"ns\":\"game\",\"ev\":\"join\",\"mac\":\"%s\",\"n\":%s,\"fw\":\"%08lx\","
                     "\"proto\":%u,\"fleet\":%u,\"bat\":%s,\"chg\":%s,\"rssi\":%d,"
                     "\"pressed\":%s,\"rejoin\":%s,\"named\":%s,\"chosen\":%s%s%s%s%s%s}\n",
                     mac, n, (unsigned long)j.fw, j.proto, j.fleet, bat, _b(j.charging), j.rssi,
                     _b(j.pressed), _b(j.rejoin), _b(j.named), _b(j.chosen), lage, keymap,
                     j.teacher ? ",\"teacher\":true" : "",
                     _io.hubJoin && _io.hubJoin(j.mac) ? ",\"hub\":true" : "", ident);
        _enqueueRaw(line, len);
    }

    // The console gets the holds only; a short press is the hub's (variant A).
    void onTeacher(uint16_t n, const uint8_t* mac, uint8_t key, bool hold) override {
        if (!hold || !_gameOpen()) return;
        JsonDocument d;
        _head(d, "game", "teacher", ReqId{});
        char m[18];
        formatMac(mac, m);
        d["n"] = n;
        d["mac"] = m;
        d["key"] = key < sizeof(kKeyNames) / sizeof(kKeyNames[0]) ? kKeyNames[key] : "?";
        d["hold"] = hold;
        _enqueue(d);
    }

    // A member said goodbye (owner, 2026-12-10): off = switched off, it
    // keeps its number; else it left the session at the device.
    void onBye(uint16_t n, const uint8_t* mac, bool off) override {
        if (!_gameOpen()) return;
        JsonDocument d;
        _head(d, "game", "bye", ReqId{});
        char m[18];
        formatMac(mac, m);
        d["n"] = n;
        d["mac"] = m;
        d["off"] = off;
        _enqueue(d);
    }

    // A member's help mark (owner, 2026-12-15, #603): once per running number.
    void onHelp(uint16_t n, const uint8_t* mac, uint8_t seq) override {
        if (!_gameOpen()) return;
        JsonDocument d;
        _head(d, "game", "help", ReqId{});
        char m[18];
        formatMac(mac, m);
        d["n"] = n;
        d["mac"] = m;
        d["seq"] = seq;
        _enqueue(d);
    }

    void onAdmitted(const ReqId& id, const uint8_t* mac, uint16_t n) override {
        if (!_gameOpen()) return;
        JsonDocument d;
        _head(d, "game", "admitted", id);
        char m[18];
        formatMac(mac, m);
        d["mac"] = m;
        d["n"] = n;
        _enqueue(d);
    }

    void onAdmitTimeout(const ReqId& id, const uint8_t*, uint16_t) override {
        if (!_gameOpen()) return;
        _error(id, "admit_timeout", "game", "admit", nullptr,
               "device did not confirm the admission within 5 s");
    }

    void onSessionEnded(const ReqId& id) override { _sendSession(id, /*forceInactive=*/true); }

   private:
    struct Slot {
        uint16_t len;
        char data[kEventLineMax];
    };

    Bridge* _bridge = nullptr;
    Writer* _writer = nullptr;
    Extension* _ext = nullptr;
    Io _io;
    uint8_t _mac[6] = {};
    char _buf[kLineMax + 1];  // + a trailing '\r'
    size_t _len = 0;
    bool _discard = false;
    bool _active = false;
    bool _closing = false;
    bool _helloDone = false;
    bool _everBridge = false;
    bool _hub = false;
    bool _hubLocal = false;      // setHubLocal
    uint16_t _endedSession = 0;  // setEndedSession
    uint32_t _sessionCmds = 0;   // sessionCmds()
    uint32_t _closedUntil = 0;   // closeFor(), 0 = open
    char _client[24] = "";       // client()
    Mode _mode = Mode::None;     // mode()
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
    static constexpr uint32_t kFitKeepMs = 120000;
    LinkFit _fit = LinkFit::Ok;  // fit(), from the last hello
    uint32_t _fitAt = 0;
#endif
    uint32_t _lastRx = 0;
    uint32_t _now = 0;
    uint32_t _tiltLineAt = 0;                   // the last `tilt` line
    bool _pauseSent = false;                    // the pause as the console knows it
    share::Mode _shareSent = share::Mode::Off;  // the same for Buzzer teilen
    uint32_t _dropped = 0;

    Slot* _queue = nullptr;  // kEventQueueLines, allocated on the first hello
    uint8_t _qHead = 0;
    uint8_t _qCount = 0;
    uint16_t _cursor = 1;
    // Sums of a choice or scale: the counts the console has (kTallyUnsent:
    // not yet sent).
    static constexpr uint8_t kTallyValues = 100;  // scale values 0-99, choice slots 1-5
    static constexpr uint16_t kTallyUnsent = 0xFFFF;
    uint16_t _tallySent[kTallyValues] = {};
    uint16_t _answeredSent = kTallyUnsent;
    uint16_t _tallyRound = 0;
    Phase _tallyPhase = Phase::Announced;
    bool _tallyPending = false;
    // Anonymity mode: as the session asks (`anonymity`), and as the running
    // round has it.
    bool _hiddenWanted = true;
    bool _hidden = true;
    uint16_t _modeRound = 0;

    bool _deferred = false;
    uint32_t _deferredSince = 0;
    Bridge::RoundCmd _deferredCmd;
    ReqId _deferredId;

    static const char* _b(bool v) { return v ? "true" : "false"; }

    static void _numOrNull(char* out, bool present, long v) {
        if (present)
            snprintf(out, 8, "%ld", v);
        else
            strcpy(out, "null");
    }

    // The votes of byte v per answer, `[2,1,0,0]`, or null for none
    // (Votes.h). out: 24 bytes.
    static void _votesPart(char* out, uint8_t v) {
        uint8_t c[votes::kAnswers];
        if (!votes::decode(v, c)) {
            strcpy(out, "null");
            return;
        }
        snprintf(out, 24, "[%u,%u,%u,%u]", c[0], c[1], c[2], c[3]);
    }

    // `,"ver":"1.0.0","board":"buzzerboard-rev1","hw":2291` when the device
    // reported its identity, else empty. `hw`: the capability bits of
    // docs/compatibility.md. out: kIdentPartMax bytes.
    static constexpr size_t kIdentPartMax = 96;
    static void _identPart(char* out, const caps::Ident& id) {
        out[0] = 0;
        if (!caps::known(id)) return;
        char ver[40];
        fwver::format(id.fw, ver, sizeof(ver));
        snprintf(out, kIdentPartMax, ",\"ver\":\"%s\",\"board\":\"%s\",\"hw\":%lu", ver,
                 caps::boardName(id.board), (unsigned long)id.caps);
    }

    // `,"belegung":"quer-links"`: the key mapping a device reports, else
    // empty. out: 32 bytes.
    static void _keymapPart(char* out, uint8_t keymap) {
        const char* name = lageName(keymap);
        if (name)
            snprintf(out, 32, ",\"belegung\":\"%s\"", name);
        else
            out[0] = 0;
    }

    // `,"lage":"quer-links"` when the orientation is known, else empty. out: 24 bytes.
    static void _lagePart(char* out, uint8_t lage) {
        const char* name = lageName(lage);
        if (name)
            snprintf(out, 24, ",\"lage\":\"%s\"", name);
        else
            out[0] = 0;
    }

    // `,"rest":"held"` when the device reports a rest state (provisional),
    // else empty. out: 24 bytes.
    static void _restPart(char* out, uint8_t rest) {
        const char* name = fleet::restName(rest);
        if (name)
            snprintf(out, 24, ",\"rest\":\"%s\"", name);
        else
            out[0] = 0;
    }

    // `,"mark":["red"]` or, for two colours, `,"mark":["red","blue"]`; empty
    // for kNoMark.
    static void _markPart(char* out, uint8_t m) {
        uint8_t a = (uint8_t)markColorA(m), b = (uint8_t)markColorB(m);
        if (m == kNoMark || a >= kColorCount || b >= kColorCount)
            out[0] = 0;
        else if (a == b)
            snprintf(out, 40, ",\"mark\":[\"%s\"]", kColorNames[a]);
        else
            snprintf(out, 40, ",\"mark\":[\"%s\",\"%s\"]", kColorNames[a], kColorNames[b]);
    }

    // ── Output ───────────────────────────────────────────────────────────────
    // Game lines go to the console: after its hello, unless the hub runs a
    // session of its own.
    bool _gameOpen() const { return _helloDone && !_hubLocal; }

    void _sendHubLocal() {
        if (!_helloDone) return;
        JsonDocument d;
        _head(d, "game", "hub", ReqId{});
        d["local"] = _hubLocal;
        _enqueue(d);
    }

    // The session's pause (owner, 2026-12-21): `by` names who started or
    // ended it, left out when a new round did.
    void _sendPause(const ReqId& id) {
        static constexpr const char* kBy[] = {nullptr, "program", "hub", "presenter"};
        _pauseSent = _bridge->paused();
        JsonDocument d;
        _head(d, "game", "pause", id);
        d["on"] = _pauseSent;
        if (const char* by = kBy[(uint8_t)_bridge->pauseBy()]) d["by"] = by;
        _enqueue(d);
    }

    static constexpr const char* kShareNames[share::kModeCount] = {"off", "on", "ask"};
    // Buzzer teilen (Share.h).
    void _sendShare(const ReqId& id) {
        _shareSent = _bridge->shareMode();
        JsonDocument d;
        _head(d, "game", "share", id);
        d["mode"] = kShareNames[(uint8_t)_shareSent];
        _enqueue(d);
    }

    void _sendEnded() {
        JsonDocument d;
        _head(d, "game", "hub", ReqId{});
        d["did"] = "end";
        d["session"] = _endedSession;
        _enqueue(d);
    }

    void _close() {
        _active = false;
        _closing = false;
        _helloDone = false;
        _qCount = 0;
        _qHead = 0;
    }

    void _enqueueRaw(const char* line, int len) {
        if (!_queue || len <= 0 || len >= (int)kEventLineMax || _qCount >= kEventQueueLines) {
            _dropped++;
            return;
        }
        Slot& s = _queue[(_qHead + _qCount) % kEventQueueLines];
        memcpy(s.data, line, len);
        s.len = (uint16_t)len;
        _qCount++;
    }

    void _enqueue(JsonDocument& d) {
        char line[kEventLineMax];
        size_t n = serializeJson(d, line, sizeof(line) - 1);
        if (n == 0 || n >= sizeof(line) - 1) {
            _dropped++;
            return;
        }
        line[n++] = '\n';
        _enqueueRaw(line, (int)n);
    }

    bool _write(const char* line, size_t len) {
        if (!_writer || _writer->availableForWrite() < (int)len) return false;
        _writer->write(line, len);
        return true;
    }

    void _flush() {
        if (!_active) return;
        while (_qCount > 0) {
            Slot& s = _queue[_qHead];
            if (!_write(s.data, s.len)) return;
            _qHead = (uint8_t)((_qHead + 1) % kEventQueueLines);
            _qCount--;
        }
        if (_closing || !_helloDone) return;
        if (!_hubLocal) {
            if (!_flushKeys()) return;
            if (!_flushLive()) return;
            if (!_flushRaw()) return;
            if (!_flushTilt()) return;
            if (!_flushBridgeTable()) return;
        }
        if (_ext) _ext->flushTable(*this, _now);
    }

    // One `key` line per press the bridge passed on; false while the writer
    // is full. In an anonymous round every device but the teacher device, in
    // any other a device that plays anonymously by its own choice, appears
    // under its pseudonym, without `lage`; its presses of an earlier round
    // stay out. A device with a colour mark carries it as `mark`.
    bool _flushKeys() {
        char line[kEventLineMax], lage[24], mark[40];
        while (_bridge->keyCount() > 0) {
            const Bridge::KeyEvent& e = _bridge->keyFront();
            int len = 0;
            bool self = _bridge->selfAnonymous(e.n);
            bool current = e.round == _bridge->roundModel().id;
            _markPart(mark, current ? _bridge->markOf(e.n) : kNoMark);
            if (!e.anon && (!self || _hiddenMode())) {
                _lagePart(lage, e.lage);
                len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"key\",\"n\":%u,\"round\":%u,"
                               "\"key\":\"%s\",\"kseq\":%u%s%s%s}\n",
                               e.n, e.round, kKeyNames[e.key], e.kseq, lage,
                               self ? ",\"hidden\":true" : "", mark);
            } else if (current) {
                len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"key\",\"n\":%u,\"anon\":true,"
                               "\"round\":%u,\"key\":\"%s\",\"kseq\":%u%s}\n",
                               _bridge->pseudonym(e.n), e.round, kKeyNames[e.key], e.kseq, mark);
            }
            if (len > 0 && !_write(line, len)) return false;
            _bridge->popKey();
        }
        return true;
    }

    // One `live` line per QuizLive the bridge passed on (owner, 2026-11-28):
    // the physical keys a device holds now, the orientation of its key
    // mapping (`lage`, absent = hochkant) and the one it stands in (`pose`,
    // absent = none); only while no round runs.
    bool _flushLive() {
        char line[kEventLineMax], keys[96], lage[24], pose[24];
        while (_bridge->liveCount() > 0) {
            const Bridge::LiveEvent& e = _bridge->liveFront();
            size_t k = 0;
            keys[k++] = '[';
            for (uint8_t i = 0; i < (uint8_t)Key::Power; i++) {
                if (!(e.keys & (1u << i))) continue;
                k += (size_t)snprintf(keys + k, sizeof(keys) - k, "%s\"%s\"", k > 1 ? "," : "",
                                      kKeyNames[i]);
            }
            snprintf(keys + k, sizeof(keys) - k, "]");
            _lagePart(lage, e.lage);
            const char* p = lageName(e.pose);
            if (p)
                snprintf(pose, sizeof(pose), ",\"pose\":\"%s\"", p);
            else
                pose[0] = 0;
            int len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"live\",\"n\":%u,\"keys\":%s%s%s}\n", e.n,
                               keys, lage, pose);
            if (!_write(line, len)) return false;
            _bridge->popLive();
        }
        return true;
    }

    // One `raw` line per key edge, one `sensor` line per orientation change,
    // one `timing` line per rated press and one `count` line per report of
    // counted presses of a device in direct mode, in order.
    bool _flushRaw() {
        static constexpr const char* kRatingNames[] = {"perfect", "good", "miss", "double"};
        char line[kEventLineMax];
        while (_bridge->rawCount() > 0) {
            const Bridge::RawEvent& e = _bridge->rawFront();
            int len;
            if (e.kind == RawKind::Lage)
                len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"sensor\",\"n\":%u,\"lage\":\"%s\"}\n",
                               e.n, lageName(e.value));
            else if (e.kind == RawKind::Beat)
                len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"timing\",\"n\":%u,\"key\":\"%s\","
                               "\"offset\":%d,\"period\":%u,\"rating\":\"%s\",\"beat\":%u}\n",
                               e.n, kKeyNames[e.key], (int)e.offset, e.period,
                               kRatingNames[e.value], e.beat);
            else if (e.kind == RawKind::Count)
                len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"count\",\"n\":%u,\"key\":\"%s\","
                               "\"presses\":%u}\n",
                               e.n, kKeyNames[e.key], e.value);
            else
                len = snprintf(line, sizeof(line),
                               "{\"ns\":\"game\",\"ev\":\"raw\",\"n\":%u,\"key\":\"%s\","
                               "\"edge\":\"%s\"}\n",
                               e.n, kKeyNames[e.key], e.value ? "down" : "up");
            if (!_write(line, len)) return false;
            _bridge->popRaw();
        }
        return true;
    }

    // One `tilt` line per kTiltLineMs with the newest report of each device
    // whose report came since the last line.
    bool _flushTilt() {
        if (!_bridge->tiltPending() || _now - _tiltLineAt < kTiltLineMs) return true;
        char line[kEventLineMax];
        int len = snprintf(line, sizeof(line), "{\"ns\":\"game\",\"ev\":\"tilt\",\"t\":[");
        uint8_t count = 0;
        _bridge->forEachTilt([&](uint16_t n, int8_t x, int8_t y) {
            if (len > (int)sizeof(line) - 24) return;  // kTiltDevicesMax entries fit
            len += snprintf(line + len, sizeof(line) - len, "%s[%u,%d,%d]", count ? "," : "", n,
                            (int)x, (int)y);
            count++;
        });
        len += snprintf(line + len, sizeof(line) - len, "]}\n");
        if (count && !_write(line, len)) return false;
        _bridge->clearTilts();
        _tiltLineAt = _now;
        return true;
    }

    static bool _summedType(RoundType t) {
        return t == RoundType::Choice || t == RoundType::Scale || t == RoundType::Votes;
    }

    // Hidden anonymity in the running round (owner, 2026-12-04). A change of
    // the session's mode applies from the next round, so no round shows a
    // device both under a pseudonym and under its number.
    bool _hiddenMode() {
        const Bridge::RoundModel& r = _bridge->roundModel();
        if (r.id != _modeRound || r.type == RoundType::Idle) {
            _modeRound = r.id;
            _hidden = _hiddenWanted;
        }
        return _hidden;
    }

    // A device whose values of this round go out only as sums: in an
    // anonymous choice or scale every device (owner, 2026-11-22), in any
    // other choice or scale each device that plays anonymously by its own
    // choice (owner, 2026-12-04), unless the anonymity is hidden.
    bool _summed(uint16_t n) {
        const Bridge::RoundModel& r = _bridge->roundModel();
        return _summedType(r.type) &&
               (r.anonymous || (!_hiddenMode() && _bridge->selfAnonymous(n)));
    }

    // The sums of the summed devices: an `answered` line whenever their
    // number of answers changes, and once the round is closed one `tally`
    // line per value whose count changed. The devices that play anonymously
    // by their own choice get sums only while at least kSelfAnonMin of them
    // take part. False while the writer is full; then no value line of a
    // summed device is due.
    bool _flushTally() {
        const Bridge::RoundModel& r = _bridge->roundModel();
        if (r.id != _tallyRound) {
            _tallyRound = r.id;
            _tallyPending = true;
        }
        if (_tallyPending) {
            for (uint8_t v = 0; v < kTallyValues; v++) _tallySent[v] = kTallyUnsent;
            _answeredSent = kTallyUnsent;
            _tallyPending = false;
        }
        if (r.anonymous || (!_hiddenMode() && _bridge->selfAnonymousCount() >= kSelfAnonMin)) {
            const char* scope = r.anonymous ? "round" : "self";
            // A votes round sums the votes per answer 1-4; answered counts
            // the devices with at least one vote.
            bool spread = r.type == RoundType::Votes;
            uint8_t lo = r.type == RoundType::Choice || spread ? 1 : r.min;
            uint8_t hi = r.type == RoundType::Choice ? 5 : spread ? votes::kAnswers : r.max;
            if (hi >= kTallyValues) hi = kTallyValues - 1;
            uint16_t counts[kTallyValues] = {};
            uint16_t answered = 0;
            for (uint16_t n = _bridge->nextNumber(0); n; n = _bridge->nextNumber(n)) {
                const Bridge::Device* dv = _bridge->device(n);
                if (!_summed(n) || !dv->hasValue || dv->late || dv->teacher ||
                    dv->value == kNoValue)
                    continue;
                if (spread) {
                    uint8_t c[votes::kAnswers];
                    if (!votes::decode(dv->value, c)) continue;
                    for (uint8_t i = 0; i < votes::kAnswers; i++)
                        counts[i + 1] = (uint16_t)(counts[i + 1] + c[i]);
                    answered++;
                    continue;
                }
                if (dv->value < lo || dv->value > hi) continue;
                counts[dv->value]++;
                answered++;
            }
            char line[kEventLineMax];
            if (answered != _answeredSent) {
                int len = snprintf(line, sizeof(line),
                                   "{\"ns\":\"game\",\"ev\":\"answered\",\"round\":%u,"
                                   "\"scope\":\"%s\",\"count\":%u}\n",
                                   r.id, scope, answered);
                if (!_write(line, len)) return false;
                _answeredSent = answered;
            }
            if (r.phase == Phase::Closed) {
                for (uint8_t v = lo; v <= hi; v++) {
                    if (counts[v] == _tallySent[v]) continue;
                    int len = snprintf(line, sizeof(line),
                                       "{\"ns\":\"game\",\"ev\":\"tally\",\"round\":%u,"
                                       "\"scope\":\"%s\",\"v\":%u,\"count\":%u,"
                                       "\"answered\":%u}\n",
                                       r.id, scope, v, counts[v], answered);
                    if (!_write(line, len)) return false;
                    _tallySent[v] = counts[v];
                }
            }
        }
        _tallyPhase = r.phase;
        for (uint16_t n = _bridge->nextNumber(0); n && _bridge->dirtyValueCount() > 0;
             n = _bridge->nextNumber(n))
            if (_summed(n)) _bridge->clearDirtyValue(n);
        return true;
    }

    // The bridge's per-device lines; false while the writer is full.
    bool _flushBridgeTable() {
        const Bridge::RoundModel& r = _bridge->roundModel();
        if (_summedType(r.type) && (_tallyPending || r.id != _tallyRound ||
                                    r.phase != _tallyPhase || _bridge->dirtyCount() > 0)) {
            if (!_flushTally()) return false;
        }
        // Round the table once, on from where the last call stopped.
        if (_cursor == 0 || _bridge->nextNumber((uint16_t)(_cursor - 1)) != _cursor)
            _cursor = _bridge->nextNumber(0);
        if (_bridge->dirtyCount() == 0 || _cursor == 0) return true;
        const uint16_t from = _cursor;
        char line[kEventLineMax];
        do {
            const uint16_t n = _cursor;
            const Bridge::Device* dv = _bridge->device(n);
            if (dv->dirtyDevice) {
                char mac[18], bat[8], lage[24], rest[24], keymap[32], avatar[16], people[14];
                char ident[kIdentPartMax];
                formatMac(dv->mac, mac);
                _numOrNull(bat, dv->battery != kNoBattery, dv->battery);
                _lagePart(lage, dv->lage);
                _restPart(rest, dv->rest);
                _keymapPart(keymap, dv->keymap);
                if (dv->avatar)
                    snprintf(avatar, sizeof(avatar), ",\"avatar\":%u", dv->avatar);
                else
                    avatar[0] = 0;
                if (dv->people)
                    snprintf(people, sizeof(people), ",\"people\":%u", dv->people);
                else
                    people[0] = 0;
                _identPart(ident, dv->ident);
                int len =
                    snprintf(line, sizeof(line),
                             "{\"ns\":\"game\",\"ev\":\"device\",\"n\":%u,\"mac\":\"%s\","
                             "\"fw\":\"%08lx\",\"proto\":%u,\"bat\":%s,\"chg\":%s,"
                             "\"rssi\":%d,\"round\":%u,\"seq\":%u,\"named\":%s,"
                             "\"chosen\":%s%s%s%s%s%s%s%s%s%s}\n",
                             n, mac, (unsigned long)dv->fw, dv->proto, bat, _b(dv->charging),
                             dv->rssi, dv->lastRound, dv->lastSeq, _b(dv->named), _b(dv->chosen),
                             lage, rest, keymap, dv->teacher ? ",\"teacher\":true" : "",
                             dv->operates ? ",\"operator\":true" : "",
                             dv->kid ? ",\"kid\":true" : "", avatar, people, ident);
                if (!_write(line, len)) return false;
                _bridge->clearDirtyDevice(n);
            }
            if (dv->dirtyPick) {
                // Pick round: where its frame stands and the avatar it has.
                char mark[40];
                _markPart(mark, _bridge->markOf(n));
                int len = snprintf(line, sizeof(line),
                                   "{\"ns\":\"game\",\"ev\":\"pick\",\"n\":%u,\"round\":%u,"
                                   "\"at\":%u,\"avatar\":%u%s}\n",
                                   n, r.id, dv->at, dv->avatar, mark);
                if (!_write(line, len)) return false;
                _bridge->clearDirtyPick(n);
            }
            if (dv->dirtyValue && _summed(n)) {
                _bridge->clearDirtyValue(n);  // goes out with the sums
            } else if (dv->dirtyValue) {
                char bat[8], lage[24], val[24];
                // null: the device released its answer (InputRule::release).
                // A votes round names its votes per answer instead of v.
                if (r.type == RoundType::Votes)
                    _votesPart(val, dv->value);
                else
                    _numOrNull(val, dv->value != kNoValue, dv->value);
                const char* vkey = r.type == RoundType::Votes ? "votes" : "v";
                int len;
                bool self = _bridge->selfAnonymous(n);
                if (self && !_hiddenMode()) {
                    // Race, letgo: under its pseudonym, without rssi, bat and lage.
                    len =
                        snprintf(line, sizeof(line),
                                 "{\"ns\":\"game\",\"ev\":\"value\",\"n\":%u,\"anon\":true,"
                                 "\"round\":%u,\"%s\":%s,\"vseq\":%u,\"t\":%ld,\"arr\":%u,"
                                 "\"late\":%s%s}\n",
                                 _bridge->pseudonym(n), r.id, vkey, val, dv->vseq, (long)dv->t,
                                 dv->arr, _b(dv->late), dv->answerTaken ? ",\"answer\":true" : "");
                } else {
                    _numOrNull(bat, dv->valueBattery != kNoBattery, dv->valueBattery);
                    _lagePart(lage, dv->valueLage);
                    len = snprintf(
                        line, sizeof(line),
                        "{\"ns\":\"game\",\"ev\":\"value\",\"n\":%u,\"round\":%u,"
                        "\"%s\":%s,\"vseq\":%u,\"t\":%ld,\"arr\":%u,\"late\":%s,"
                        "\"rssi\":%d,\"bat\":%s%s%s%s%s}\n",
                        n, r.id, vkey, val, dv->vseq, (long)dv->t, dv->arr, _b(dv->late),
                        dv->valueRssi, bat, lage, dv->answerTaken ? ",\"answer\":true" : "",
                        self ? ",\"hidden\":true" : "", dv->teacher ? ",\"teacher\":true" : "");
                }
                if (!_write(line, len)) return false;
                _bridge->clearDirtyValue(n);
            }
            _cursor = _bridge->nextNumber(n);
            if (_cursor == 0) _cursor = _bridge->nextNumber(0);
        } while (_cursor != from && _bridge->dirtyCount() > 0);
        return true;
    }

    static void _head(JsonDocument& d, const char* ns, const char* ev, const ReqId& id) {
        head(d, ns, ev, id);
    }

    void _error(const ReqId& id, const char* code, const char* refNs, const char* refCmd,
                const char* field, const char* msg) {
        if (!_active) return;
        JsonDocument d;
        _head(d, "link", "error", id);
        d["code"] = code;
        if (refNs) d["refNs"] = refNs;
        if (refCmd) d["refCmd"] = refCmd;
        if (field) d["field"] = field;
        if (msg) d["msg"] = msg;
        _enqueue(d);
    }

    void _sendSession(const ReqId& id, bool forceInactive) {
        // The end of the hub's own session: setHubLocal(false) reports it.
        if (!_helloDone || (_hubLocal && forceInactive)) return;
        JsonDocument d;
        _head(d, "game", "session", id);
        // The hub's own session is not the console's.
        bool active = _bridge->active() && !forceInactive && !_hubLocal;
        d["session"] = active || forceInactive ? _bridge->sessionId() : 0;
        d["channel"] = active || forceInactive ? _bridge->channel() : 0;
        d["fleet"] = active || forceInactive ? _bridge->fleet() : 0;
        d["login"] = active && _bridge->login();
        d["active"] = active;
        d["anonymity"] = _hiddenWanted ? "hidden" : "secret";
        d["ask"] = active && _bridge->asking();
        // The room colour (owner, 2026-12-10), as the devices show it.
        if (const char* c = room::apiName(_bridge->roomColor())) d["color"] = c;
        _enqueue(d);
    }

    void _sendState(const ReqId& id, bool changed, uint32_t now) {
        Bridge::StateInfo s = _bridge->stateInfo(now);
        JsonDocument d;
        _head(d, "game", "state", id);
        d["round"] = s.round;
        d["seq"] = s.seq;
        d["type"] = _bridge->roundModel().pick ? "pick" : kRoundTypeNames[(uint8_t)s.type];
        if (_bridge->roundModel().raise) d["raise"] = true;
        if (s.type == RoundType::Idle)
            d["phase"] = nullptr;
        else
            d["phase"] = kPhaseNames[(uint8_t)s.phase];
        d["changed"] = changed;
        if (s.sinceOpenValid)
            d["sinceOpenMs"] = s.sinceOpenMs;
        else
            d["sinceOpenMs"] = nullptr;
        if (s.closedValid)
            d["closedAtMs"] = s.closedAtMs;
        else
            d["closedAtMs"] = nullptr;
        _enqueue(d);
    }

    // ── Input ────────────────────────────────────────────────────────────────
    static Field _int(JsonObjectConst o, const char* key, long long lo, long long hi,
                      long long& out) {
        return intField(o, key, lo, hi, out);
    }

    static bool _parseId(JsonObjectConst o, ReqId& id) {
        JsonVariantConst v = o["id"];
        id = ReqId{};
        if (v.isUnbound()) return true;
        if (v.is<const char*>()) {
            const char* s = v.as<const char*>();
            if (strlen(s) > kIdMaxLen) return false;
            id.kind = ReqId::Kind::Str;
            strcpy(id.str, s);
            return true;
        }
        if (!v.is<bool>() && v.is<long long>()) {
            id.kind = ReqId::Kind::Num;
            id.num = v.as<long long>();
            return true;
        }
        return false;
    }

    void _processLine(const char* line, size_t len, uint32_t now) {
        if (_active) _lastRx = now;
        if (len == 0) return;
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, line, len);
        if (err || !doc.is<JsonObjectConst>()) {
            if (_active)
                _error(ReqId{}, "bad_json", nullptr, nullptr, nullptr, "not a JSON object");
            return;
        }
        JsonObjectConst o = doc.as<JsonObjectConst>();
        const char* ns = o["ns"].is<const char*>() ? o["ns"].as<const char*>() : nullptr;
        const char* cmd = o["cmd"].is<const char*>() ? o["cmd"].as<const char*>() : nullptr;
        bool isHello = ns && cmd && strcmp(ns, "link") == 0 && strcmp(cmd, "hello") == 0;
        Extension::Scope scope = ns && _ext ? _ext->scope(ns) : Extension::Scope::None;
        // A device becomes the bridge with `link hello`; a device-scope
        // namespace opens the link without that.
        bool opens = isHello || scope == Extension::Scope::Device;
        if (!_active && !opens) return;
        if (opens && !_queue) {
            _queue = new (std::nothrow) Slot[kEventQueueLines];
            if (!_queue) return;
        }
        if (!_active) {
            // A hello is provisional: an error reply still goes out, then the
            // link closes again unless the hello succeeds.
            _active = true;
            _closing = isHello;
            _lastRx = now;
        }
        ReqId id;
        if (!_parseId(o, id)) {
            _error(ReqId{}, "bad_field", ns, cmd, "id",
                   "id must be an integer or a string of 1-16 chars");
            return;
        }
        if (!ns) {
            _error(id, "bad_field", nullptr, nullptr, "ns", "ns must be a string");
            return;
        }
        bool isLink = strcmp(ns, "link") == 0;
        bool isGame = strcmp(ns, "game") == 0;
        if (!isLink && !isGame && scope == Extension::Scope::None) {
            // `scene` is reserved for later.
            char msg[96];
            snprintf(msg, sizeof(msg), "supported namespaces: link, game%s%s", _ext ? ", " : "",
                     _ext ? _ext->names() : "");
            _error(id, "unknown_ns", ns, cmd, nullptr, msg);
            return;
        }
        if (!cmd) {
            _error(id, "bad_field", ns, nullptr, "cmd", "cmd must be a string");
            return;
        }
        if (isLink) return _linkCmd(o, cmd, id, now);
        if ((isGame || scope == Extension::Scope::Bridge) && !_helloDone)
            return _error(id, "no_hello", ns, cmd, nullptr, "send link hello first");
        if (isGame) return _gameCmd(o, cmd, id, now);
        if (_hubLocal && strcmp(ns, "hub") == 0)
            return _error(id, "hub_local", ns, cmd, nullptr,
                          "the hub runs a session of its own; end it at the hub");
        _ext->command(*this, ns, cmd, o, id, now);
    }

    void _badField(const ReqId& id, const char* cmd, const char* field, const char* msg) {
        _error(id, "bad_field", "game", cmd, field, msg);
    }

    void _linkCmd(JsonObjectConst o, const char* cmd, const ReqId& id, uint32_t now) {
        if (strcmp(cmd, "hello") == 0) {
            long long v;
            Field f = _int(o, "link", 0, 0x7FFFFFFF, v);
            if (f != Field::Ok) {
                _error(id, "bad_field", "link", "hello", "link", "link must be an integer");
                return;
            }
            if (v != kLinkVersion) {
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
                _fit = v > kLinkVersion ? LinkFit::HubOld : LinkFit::ProgramOld;
                _fitAt = now;
#endif
                _error(id, "version", "link", "hello", nullptr, "supported link version: 0");
                return;
            }
            if (uint32_t left = closedMs(now)) {
                char msg[72];
                snprintf(msg, sizeof(msg), "the link was closed at the hub; it opens in %lu s",
                         (unsigned long)((left + 999) / 1000));
                _error(id, "link_closed", "link", "hello", nullptr, msg);
                return;
            }
            // The program on the cable names itself (owner, 2026-12-08).
            JsonVariantConst client = o["client"];
            const char* name = client.is<const char*>() ? client.as<const char*>() : "";
            size_t n = 0;
            for (; name[n] && n < sizeof(_client) - 1; n++)
                _client[n] = name[n] >= 0x20 && name[n] < 0x7F ? name[n] : '?';
            _client[n] = '\0';
            // How it uses the buzzers (owner, 2026-12-12).
            JsonVariantConst mode = o["mode"];
            const char* m = mode.is<const char*>() ? mode.as<const char*>() : "";
            _mode = strcmp(m, "presentation") == 0 ? Mode::Presentation
                    : strcmp(m, "showtime") == 0   ? Mode::Showtime
                    : strcmp(m, "api") == 0        ? Mode::Api
                                                   : Mode::None;
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
            JsonVariantConst time = o["time"];
            if (_io.wallTime && time.is<uint32_t>()) _io.wallTime(time.as<uint32_t>());
#endif
            // A participant in a session keeps its role: the link answers,
            // but the device does not become the bridge (a laptop it charges
            // on, say). Leaving the session restarts it.
            if (!_everBridge && !(_io.participantBusy && _io.participantBusy())) {
                _everBridge = true;
                if (_io.becameBridge) _io.becameBridge();
            }
            _active = true;
            _closing = false;
            _helloDone = true;
            _lastRx = now;
            JsonDocument d;
            _head(d, "link", "hello", id);
            d["link"] = kLinkVersion;
            JsonObject spaces = d["spaces"].to<JsonObject>();
            spaces["link"] = kLinkVersion;
            spaces["game"] = kGameVersion;
            if (_ext) _ext->addSpaces(spaces);
            // Features beyond the namespace versions: "lage2" = hold waehlen,
            // allow, hold with idle and belegung (2026-12-07).
            JsonArray caps = d["caps"].to<JsonArray>();
            caps.add("lage2");
            // "avatar": pick rounds, avatars and their looks (2026-12-08).
            caps.add("avatar");
            // "role": `game role` and the device line's operator and kid (#573).
            caps.add("role");
            // "hub": the hub's own actions as `game hub` lines (2026-12-07).
            if (_hub) caps.add("hub");
            // Scenes and direct mode (Buzzer API levels 2 and 3).
            caps.add("direct");
            caps.add("scene");
            caps.add("beat");
            caps.add("tilt");
            // "count": `game count`, the event `count` (2026-12-18).
            caps.add("count");
            // "votes": votes rounds, Stimmen verteilen (2026-12-19).
            caps.add("votes");
            // "sound": `game sound` for the devices with a piezo (2026-12-08).
            caps.add("sound");
            // "latejoin": login may stay open for the whole session; rounds
            // and direct mode keep the channel, goodbyes come as `game bye`
            // (2026-12-10).
            caps.add("latejoin");
            // "room": invites carry the room colour, the session line names it
            // (`color`), a buzz press joins the nearest room (2026-12-10).
            caps.add("room");
            // "raise": Melden rounds (`raise` in `game round`) and help marks
            // as `game help` lines (2026-12-15).
            caps.add("raise");
            // "multi": `correct` of a choice as a list of answers, several
            // right ones (2026-12-19).
            caps.add("multi");
            // "pause": `game pause` and its line (2026-12-21).
            caps.add("pause");
            // "share": `game share`, several people at one buzzer (2026-12-21).
            caps.add("share");
            if (_ext) _ext->addCaps(caps);
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
            _fit = linkFit(o["needs"], o["caps"], caps);
            _fitAt = now;
#endif
            char fw[9], mac[18];
            snprintf(fw, sizeof(fw), "%08lx", (unsigned long)(_io.fwBuild ? _io.fwBuild() : 0));
            formatMac(_mac, mac);
            d["fw"] = fw;
            d["mac"] = mac;
            d["proto"] = kProto;
            // The gateway's own version, board and capabilities (2026-12-08).
            if (_io.ident) {
                const caps::Ident& id = _io.ident();
                char ver[40];
                d["ver"] = fwver::format(id.fw, ver, sizeof(ver));
                d["board"] = caps::boardName(id.board);
                d["hw"] = id.caps;
            }
            d["uptimeMs"] = now;
            _enqueue(d);
            // The hub runs a session of its own: the console waits.
            if (_hubLocal) _sendHubLocal();
            // A session of the console's ended at the hub: before the session line.
            if (_endedSession) _sendEnded();
            // Replay: session, round state, participants, values.
            _sendSession(ReqId{}, false);
            if (_bridge->active() && !_hubLocal) _sendState(ReqId{}, false, now);
            _pauseSent = _bridge->active() && !_bridge->paused();  // both follow (tick)
            _shareSent = _bridge->active() ? (share::Mode)share::kModeCount : share::Mode::Off;
            _bridge->markAllDirty();
            _tallyPending = true;
            if (_ext) _ext->onHello();
            return;
        }
        if (strcmp(cmd, "ping") == 0) {
            JsonDocument d;
            _head(d, "link", "pong", id);
            d["uptimeMs"] = now;
            d["rxFrames"] = _bridge->rxFrames();
            d["txFrames"] = _bridge->txFrames();
            d["rxOverflow"] = _io.rxOverflow ? _io.rxOverflow() : 0;
            d["dropped"] = _dropped;
            _enqueue(d);
            return;
        }
        if (strcmp(cmd, "bye") == 0) {
            JsonDocument d;
            _head(d, "link", "bye", id);
            _enqueue(d);
            _closing = true;
            return;
        }
        _error(id, "unknown_cmd", "link", cmd, nullptr, "link commands: hello, ping, bye");
    }

    void _gameCmd(JsonObjectConst o, const char* cmd, const ReqId& id, uint32_t now) {
        if (_hubLocal)
            return _error(id, "hub_local", "game", cmd, nullptr,
                          "the hub runs a session of its own; end it at the hub");
        if (strcmp(cmd, "session") == 0) return _cmdSession(o, id, now);
        if (strcmp(cmd, "end") == 0) {
            if (_bridge->end(id, now) != Bridge::Err::None)
                _error(id, "no_session", "game", cmd, nullptr, "no active session");
            return;
        }
        if (strcmp(cmd, "admit") == 0) return _cmdAdmit(o, id, now);
        if (strcmp(cmd, "release") == 0) return _cmdRelease(o, id, now);
        if (strcmp(cmd, "round") == 0) return _cmdRound(o, id, now);
        if (strcmp(cmd, "number") == 0) return _cmdNumber(o, id);
        if (strcmp(cmd, "answering") == 0) return _cmdAnswering(o, id, now);
        if (strcmp(cmd, "countdown") == 0) return _cmdCountdown(o, id, now);
        if (strcmp(cmd, "review") == 0) return _cmdReview(o, id, now);
        if (strcmp(cmd, "pause") == 0) return _cmdPause(o, id, now);
        if (strcmp(cmd, "share") == 0) return _cmdShare(o, id, now);
        if (strcmp(cmd, "scene") == 0) return _cmdScene(o, id, now);
        if (strcmp(cmd, "effect") == 0) return _cmdEffect(o, id, now);
        if (strcmp(cmd, "direct") == 0) return _cmdDirect(o, id, now);
        if (strcmp(cmd, "leds") == 0) return _cmdLeds(o, id);
        if (strcmp(cmd, "beat") == 0) return _cmdBeat(o, id, now);
        if (strcmp(cmd, "hold") == 0) return _cmdHold(o, id, now);
        if (strcmp(cmd, "tilt") == 0) return _cmdTilt(o, id, now);
        if (strcmp(cmd, "count") == 0) return _cmdCount(o, id, now);
        if (strcmp(cmd, "sound") == 0) return _cmdSound(o, id, now);
        if (strcmp(cmd, "avatar") == 0) return _cmdAvatar(o, id, now);
        if (strcmp(cmd, "role") == 0) return _cmdRole(o, id);
        if (strcmp(cmd, "looks") == 0) return _cmdLooks(o, id);
        _error(id, "unknown_cmd", "game", cmd, nullptr,
               "game commands: session, end, admit, release, round, number, answering, countdown, "
               "review, pause, share, scene, effect, direct, leds, beat, hold, tilt, count, "
               "sound, avatar, looks");
    }

    void _cmdSession(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long session, channel, fleet = 0;
        if (_int(o, "session", 1, 65535, session) != Field::Ok)
            return _badField(id, "session", "session", "session must be 1-65535");
        if (_int(o, "channel", kMinChannel, kMaxChannel, channel) != Field::Ok)
            return _badField(id, "session", "channel", "channel must be 1-13");
        Field ff = _int(o, "fleet", 0, 65535, fleet);
        if (ff != Field::Ok && ff != Field::Missing)
            return _badField(id, "session", "fleet", "fleet must be 0-65535");
        JsonVariantConst login = o["login"];
        if (!login.is<bool>()) return _badField(id, "session", "login", "login must be a boolean");
        // anonymity (absent = hidden): hidden sends the values of devices
        // that play anonymously with their number and "hidden":true, secret
        // only as sums and pseudonyms.
        JsonVariantConst anonymity = o["anonymity"];
        bool hidden = true;
        if (!anonymity.isUnbound()) {
            const char* a = anonymity.is<const char*>() ? anonymity.as<const char*>() : "";
            hidden = strcmp(a, "hidden") == 0;
            if (!hidden && strcmp(a, "secret") != 0)
                return _badField(id, "session", "anonymity", "anonymity must be hidden or secret");
        }
        // ask (absent = false): every player chooses name or anonymous now.
        JsonVariantConst ask = o["ask"];
        if (!ask.isUnbound() && !ask.is<bool>())
            return _badField(id, "session", "ask", "ask must be a boolean");
        if (_io.participantBusy && _io.participantBusy())
            return _error(id, "session_active", "game", "session", nullptr,
                          "this device is a participant in a session");
        if (_io.updating && _io.updating() && !_bridge->active())
            return _error(id, "updating", "game", "session", nullptr,
                          "this device installs an update; start the session once it is back");
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
        if (const char* why = _io.sessionRefusal ? _io.sessionRefusal() : nullptr)
            return _error(id, "hub_role", "game", "session", nullptr, why);
#endif
        switch (_bridge->session((uint16_t)session, (uint8_t)channel, (uint16_t)fleet,
                                 login.as<bool>(), now)) {
            case Bridge::Err::None:
                _sessionCmds++;
                _hiddenMode();  // the running round keeps its mode
                _hiddenWanted = hidden;
                _bridge->setAsk(login.as<bool>() && ask.is<bool>() && ask.as<bool>());
                return _sendSession(id, false);
            case Bridge::Err::SessionActive:
                return _error(id, "session_active", "game", "session", nullptr,
                              "another session is running; end it first");
            case Bridge::Err::NoMemory:
                return _error(id, "no_session", "game", "session", nullptr,
                              "out of memory for the device table");
            default:
                return _error(id, "no_session", "game", "session", nullptr, "session is ending");
        }
    }

    bool _mac6(JsonObjectConst o, const ReqId& id, const char* cmd, uint8_t* mac) {
        JsonVariantConst v = o["mac"];
        if (!v.is<const char*>() || !parseMac(v.as<const char*>(), mac)) {
            _badField(id, cmd, "mac", "mac must look like 02:00:00:00:00:11");
            return false;
        }
        return true;
    }

    void _cmdAdmit(JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (!_bridge->active() || _bridge->ending())
            return _error(id, "no_session", "game", "admit", nullptr, "no active session");
        uint8_t mac[6];
        if (!_mac6(o, id, "admit", mac)) return;
        long long n;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "admit", "n", "n must be 1-999");
        if (_bridge->shareMode() != share::Mode::Off && n > share::kPersonBase)
            return _badField(id, "admit", "n", "n must be 1-500 while buzzers are shared");
        if (_bridge->admit(mac, (uint16_t)n, id, now) == Bridge::Err::Full)
            _error(id, "admit_timeout", "game", "admit", nullptr, "too many pending admits");
    }

    void _cmdRelease(JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (!_bridge->active() || _bridge->ending())
            return _error(id, "no_session", "game", "release", nullptr, "no active session");
        uint8_t mac[6];
        if (!_mac6(o, id, "release", mac)) return;
        _bridge->release(mac, now);
        JsonDocument d;
        _head(d, "game", "released", id);
        char m[18];
        formatMac(mac, m);
        d["mac"] = m;
        _enqueue(d);
    }

    void _cmdNumber(JsonObjectConst o, const ReqId& id) {
        long long n = 0;
        Field f = _int(o, "n", 1, kMaxNumber, n);
        if (f == Field::Bad) return _badField(id, "number", "n", "n must be 1-999 or null");
        if (f == Field::Ok || f == Field::Null) {
            if (_io.storeNumber) _io.storeNumber(f == Field::Ok ? (uint16_t)n : 0);
        }
        uint16_t cur = _io.loadNumber ? _io.loadNumber() : 0;
        JsonDocument d;
        _head(d, "game", "number", id);
        if (cur)
            d["n"] = cur;
        else
            d["n"] = nullptr;
        _enqueue(d);
    }

    // Parses and checks every field of `game round` (gateway protocol v0 and
    // the round format's field rules). On failure it has sent bad_field.
    bool _parseRound(JsonObjectConst o, const ReqId& id, Bridge::RoundCmd& c) {
        const char* cmd = "round";
        long long v;
        if (_int(o, "round", 1, 65535, v) != Field::Ok) {
            _badField(id, cmd, "round", "round must be 1-65535");
            return false;
        }
        c.round = (uint16_t)v;
        const char* ts = o["type"].is<const char*>() ? o["type"].as<const char*>() : nullptr;
        // pick (owner, 2026-12-08): a move round on the radio whose presses
        // the bridge takes itself (Bridge::RoundCmd::pick).
        c.pick = ts && strcmp(ts, "pick") == 0;
        int type =
            c.pick ? (int)RoundType::Move : indexOfName(ts, kRoundTypeNames, kRoundTypeCount);
        if (type < 0) {
            _badField(id, cmd, "type",
                      "type must be idle, race, scale, choice, move, letgo, votes or pick");
            return false;
        }
        c.type = (RoundType)type;
        bool idle = c.type == RoundType::Idle;

        // via (scale; absent = keys): "tilt" takes the value from the
        // device's tilt instead of Up and Down
        JsonVariantConst via = o["via"];
        if (!via.isUnbound()) {
            const char* vs = via.is<const char*>() ? via.as<const char*>() : nullptr;
            if (c.type != RoundType::Scale) {
                _badField(id, cmd, "via", "only for scale");
                return false;
            }
            if (!vs || (strcmp(vs, "keys") != 0 && strcmp(vs, "tilt") != 0)) {
                _badField(id, cmd, "via", "via must be keys or tilt");
                return false;
            }
            c.tilt = strcmp(vs, "tilt") == 0;
        }

        // phase
        JsonVariantConst ph = o["phase"];
        if (idle) {
            if (!ph.isUnbound()) {
                _badField(id, cmd, "phase", "omit phase for idle");
                return false;
            }
            c.phase = Phase::Closed;
        } else {
            int p = indexOfName(ph.is<const char*>() ? ph.as<const char*>() : nullptr, kPhaseNames,
                                kPhaseCount);
            if (p < 0) {
                _badField(id, cmd, "phase", "phase must be announced, open or closed");
                return false;
            }
            c.phase = (Phase)p;
        }

        // keys
        JsonVariantConst keys = o["keys"];
        if (c.pick) {
            if (!keys.isUnbound()) {
                _badField(id, cmd, "keys", "omit keys for pick");
                return false;
            }
            Bridge::pickKeys(c);
            // count: the avatars 1-count; cols: the grid's columns
            if (_int(o, "count", 1, kPickMaxCount, v) != Field::Ok) {
                _badField(id, cmd, "count", "count must be 1-100");
                return false;
            }
            c.pickCount = (uint8_t)v;
            if (_int(o, "cols", 1, kPickMaxCols, v) != Field::Ok) {
                _badField(id, cmd, "cols", "cols must be 1-20");
                return false;
            }
            c.pickCols = (uint8_t)v;
        } else if (idle) {
            if (!keys.isUnbound()) {
                _badField(id, cmd, "keys", "omit keys for idle");
                return false;
            }
        } else {
            if (!keys.is<JsonObjectConst>()) {
                _badField(id, cmd, "keys", "keys must be an object");
                return false;
            }
            for (JsonPairConst kv : keys.as<JsonObjectConst>()) {
                Key k = keyFromName(kv.key().c_str());
                if (k == Key::L1 || k == Key::L2 || k == Key::R1 || k == Key::R2) {
                    _badField(id, cmd, "keys", "l1, l2, r1, r2 are reserved in v0");
                    return false;
                }
                if ((uint8_t)k > (uint8_t)Key::Enter) {
                    _badField(id, cmd, "keys", "keys: buzz, up, down, left, right, enter");
                    return false;
                }
                int col = indexOfName(
                    kv.value().is<const char*>() ? kv.value().as<const char*>() : nullptr,
                    kColorNames, kColorCount);
                if (col <= 0) {  // "off" is not a key colour
                    _badField(id, cmd, "keys",
                              "colors: white, red, green, yellow, blue, magenta, cyan, orange");
                    return false;
                }
                c.keyMask |= (uint16_t)(1u << (uint8_t)k);
                setKeyColor(c.keyColor, (uint8_t)k, (uint8_t)col);
            }
            auto keyBit = [](Key k) { return (uint16_t)(1u << (uint8_t)k); };
            bool ok;
            const char* rule;
            // Answer keys: up 1, right 2, down 3, left 4, enter 5; any 2-5 of
            // them, e.g. up and down for true or false.
            uint16_t answerKeys = keyBit(Key::Up) | keyBit(Key::Right) | keyBit(Key::Down) |
                                  keyBit(Key::Left) | keyBit(Key::Enter);
            auto answerSet = [&](uint16_t m) {
                uint8_t count = 0;
                for (uint8_t b = 0; b < 16; b++)
                    if (m & (1u << b)) count++;
                return (m & (uint16_t)~answerKeys) == 0 && count >= 2;
            };
            if (c.type == RoundType::Race) {
                // Answer keys for the answering device, as in a choice.
                uint16_t answers = c.keyMask & (uint16_t)~keyBit(Key::Buzz);
                ok = (c.keyMask & keyBit(Key::Buzz)) && (answers == 0 || answerSet(answers));
                rule = "race takes buzz, optionally with 2-5 of up, right, down, left, enter";
            } else if (c.type == RoundType::Scale && c.tilt) {
                ok = c.keyMask == 0;
                rule = "scale with via tilt takes no keys";
            } else if (c.type == RoundType::Scale) {
                ok = c.keyMask == (keyBit(Key::Up) | keyBit(Key::Down));
                rule = "scale takes exactly up and down";
            } else if (c.type == RoundType::Letgo) {
                ok = c.keyMask == keyBit(Key::Buzz);
                rule = "letgo takes exactly buzz";
            } else if (c.type == RoundType::Votes) {
                // The answers: 2-4 of the directions, as in a choice
                // without enter.
                ok = answerSet(c.keyMask) && !(c.keyMask & keyBit(Key::Enter));
                rule = "votes takes 2-4 of up, right, down, left";
            } else if (c.type == RoundType::Move) {
                // The four directions, optionally with enter and buzz.
                uint16_t dirs =
                    keyBit(Key::Up) | keyBit(Key::Right) | keyBit(Key::Down) | keyBit(Key::Left);
                uint16_t allowed = dirs | keyBit(Key::Enter) | keyBit(Key::Buzz);
                ok = (c.keyMask & dirs) == dirs && (c.keyMask & (uint16_t)~allowed) == 0;
                rule = "move takes up, right, down and left, optionally with enter and buzz";
            } else {
                ok = answerSet(c.keyMask);
                rule = "choice takes 2-5 of up, right, down, left, enter";
            }
            // With `input` the rule names the keys' roles instead; a votes
            // round takes no input.
            if (!ok && (o["input"].isUnbound() || c.type == RoundType::Votes)) {
                _badField(id, cmd, "keys", rule);
                return false;
            }
        }

        // votes (votes, required): the votes per player, 2-6 (owner,
        // 2026-12-19, Stimmen verteilen); the devices take it as scaleMax
        Field fv = _int(o, "votes", votes::kMin, votes::kMax, v);
        if (c.type == RoundType::Votes) {
            if (fv != Field::Ok) {
                _badField(id, cmd, "votes", "votes must be 2-6");
                return false;
            }
            c.max = (uint8_t)v;
        } else if (fv != Field::Missing) {
            _badField(id, cmd, "votes", "only for votes");
            return false;
        }

        // display (scale; absent = zones): "rainbow" shows 21 steps in the
        // rainbow colours
        JsonVariantConst display = o["display"];
        if (!display.isUnbound()) {
            const char* ds = display.is<const char*>() ? display.as<const char*>() : nullptr;
            if (c.type != RoundType::Scale) {
                _badField(id, cmd, "display", "only for scale");
                return false;
            }
            if (!ds || (strcmp(ds, "zones") != 0 && strcmp(ds, "rainbow") != 0)) {
                _badField(id, cmd, "display", "display must be zones or rainbow");
                return false;
            }
            c.rainbow = strcmp(ds, "rainbow") == 0;
        }

        // scale
        const char* scaleKeys[5] = {"min", "max", "colors", "mark", "gaps"};
        if (c.type != RoundType::Scale) {
            for (const char* k : scaleKeys)
                if (!o[k].isUnbound()) {
                    _badField(id, cmd, k, "only for scale");
                    return false;
                }
        } else if (c.rainbow) {
            long long mn, mx;
            if (_int(o, "min", 1, 1, mn) != Field::Ok ||
                _int(o, "max", kRainbowSteps, kRainbowSteps, mx) != Field::Ok) {
                _badField(id, cmd, "max", "rainbow takes min 1 and max 21");
                return false;
            }
            if (!o["colors"].isUnbound()) {
                _badField(id, cmd, "colors", "rainbow takes its own colours");
                return false;
            }
            c.min = (uint8_t)mn;
            c.max = (uint8_t)mx;
        } else {
            long long mn, mx;
            if (_int(o, "min", 0, 98, mn) != Field::Ok) {
                _badField(id, cmd, "min", "min must be 0-98");
                return false;
            }
            if (_int(o, "max", mn + 1, 99, mx) != Field::Ok) {
                _badField(id, cmd, "max", "max must be > min and <= 99");
                return false;
            }
            if (mx - mn + 1 > kScaleMaxSteps) {
                _badField(id, cmd, "max", "max - min + 1 must be <= 41");
                return false;
            }
            c.min = (uint8_t)mn;
            c.max = (uint8_t)mx;
            JsonVariantConst colors = o["colors"];
            if (!colors.isUnbound()) {
                const char* e = _colors(colors, c.min, c.max, c.colors);
                if (e) {
                    _badField(id, cmd, "colors", e);
                    return false;
                }
                c.look |= kScaleOwnColors;
            }
        }
        // mark (scale; absent = true, false for a scale from 0): only the own
        // value lights, else every value up to it (owner, 2026-11-14).
        // gaps (scale; absent = false): the first LED of each group stays dark.
        if (c.type == RoundType::Scale) {
            bool mark = c.min != 0, gaps = false;
            for (const char* k : {"mark", "gaps"}) {
                JsonVariantConst b = o[k];
                if (b.isUnbound()) continue;
                if (!b.is<bool>()) {
                    _badField(id, cmd, k,
                              strcmp(k, "mark") == 0 ? "mark must be true or false"
                                                     : "gaps must be true or false");
                    return false;
                }
                (strcmp(k, "mark") == 0 ? mark : gaps) = b.as<bool>();
            }
            if (mark) c.look |= kScaleMark;
            if (gaps) c.look |= kScaleGaps;
        }

        // start (scale with keys and zones; absent = the first tap sets the
        // middle): the value before the first tap
        Field fs = _int(o, "start", 0, 99, v);
        if (fs != Field::Missing) {
            if (c.type != RoundType::Scale || c.tilt || c.rainbow) {
                _badField(id, cmd, "start", "only for scale with keys and zones");
                return false;
            }
            if (fs != Field::Ok || v < c.min || v > c.max) {
                _badField(id, cmd, "start", "start must be min-max");
                return false;
            }
            c.hasStart = true;
            c.start = (uint8_t)v;
        }

        // confirm (scale; absent = none): "enter" logs the value in with Enter
        JsonVariantConst confirm = o["confirm"];
        if (!confirm.isUnbound()) {
            const char* cs = confirm.is<const char*>() ? confirm.as<const char*>() : nullptr;
            if (c.type != RoundType::Scale || c.tilt) {
                _badField(id, cmd, "confirm", "only for scale with keys");
                return false;
            }
            if (!cs || strcmp(cs, "enter") != 0) {
                _badField(id, cmd, "confirm", "confirm must be enter");
                return false;
            }
            c.keyMask |= (uint16_t)(1u << (uint8_t)Key::Enter);
            setKeyColor(c.keyColor, (uint8_t)Key::Enter, (uint8_t)Color::White);
        }

        // hold (absent = frei); also for idle (owner, 2026-12-07: the console
        // asks between rounds, e.g. to choose at the start or to lay down)
        JsonVariantConst hold = o["hold"];
        if (!hold.isUnbound()) {
            int h = indexOfName(hold.is<const char*>() ? hold.as<const char*>() : nullptr,
                                kHoldNames, kHoldCount);
            if (h < 0) {
                _badField(id, cmd, "hold",
                          "hold must be frei, waehlen, auto, hochkant, quer, liegend or fest");
                return false;
            }
            if (idle && (Hold)h == Hold::Fest) {
                _badField(id, cmd, "hold", "fest is only for a round");
                return false;
            }
            c.hold = (Hold)h;
        }

        // allow (absent = all): the orientations hold waehlen offers, hold auto
        // follows and a required hold accepts
        JsonVariantConst allow = o["allow"];
        if (!allow.isUnbound()) {
            if (c.hold != Hold::Waehlen && c.hold != Hold::Auto &&
                requiredLage(c.hold) == Lage::Unknown) {
                _badField(id, cmd, "allow",
                          "only with hold waehlen, auto, hochkant, quer or liegend");
                return false;
            }
            JsonArrayConst list = allow.as<JsonArrayConst>();
            if (list.isNull() || list.size() == 0) {
                _badField(id, cmd, "allow", "allow must be a non-empty array");
                return false;
            }
            uint8_t mask = 0;
            for (JsonVariantConst e : list) {
                int l = indexOfName(e.is<const char*>() ? e.as<const char*>() : nullptr, kLageNames,
                                    kLageCount);
                if (l < 1) {
                    _badField(id, cmd, "allow",
                              "allow takes hochkant, quer, quer-links and liegend");
                    return false;
                }
                if (mask & lageBit((Lage)l)) {
                    _badField(id, cmd, "allow", "allow names an orientation twice");
                    return false;
                }
                mask |= lageBit((Lage)l);
            }
            Lage need = requiredLage(c.hold);
            if (need != Lage::Unknown &&
                !(mask & (lageBit(need) | (need == Lage::Quer ? lageBit(Lage::QuerLinks) : 0)))) {
                _badField(id, cmd, "allow", "allow must hold the orientation of hold");
                return false;
            }
            c.allow = mask == kLageAll ? 0 : mask;
        }

        // firstOnly (absent = false): only each device's first answer counts
        JsonVariantConst firstOnly = o["firstOnly"];
        if (!firstOnly.isUnbound()) {
            if (c.type != RoundType::Race && c.type != RoundType::Scale &&
                c.type != RoundType::Choice) {
                _badField(id, cmd, "firstOnly", "only for race, scale and choice");
                return false;
            }
            if (!firstOnly.is<bool>()) {
                _badField(id, cmd, "firstOnly", "firstOnly must be a boolean");
                return false;
            }
            c.firstOnly = firstOnly.as<bool>();
            if (c.firstOnly && c.tilt) {
                _badField(id, cmd, "firstOnly", "not with via tilt");
                return false;
            }
        }

        // anonymous (absent = false): no result colours on the devices
        JsonVariantConst anon = o["anonymous"];
        if (!anon.isUnbound()) {
            if ((c.type != RoundType::Scale && c.type != RoundType::Choice &&
                 c.type != RoundType::Move && c.type != RoundType::Votes) ||
                c.pick) {
                _badField(id, cmd, "anonymous", "only for scale, choice, votes and move");
                return false;
            }
            if (!anon.is<bool>()) {
                _badField(id, cmd, "anonymous", "anonymous must be a boolean");
                return false;
            }
            c.anonymous = anon.as<bool>();
        }

        // ended (absent = false): idle after a block of the quiz ended; the
        // devices show "Runde beendet"
        JsonVariantConst ended = o["ended"];
        if (!ended.isUnbound()) {
            if (!idle) {
                _badField(id, cmd, "ended", "only for idle");
                return false;
            }
            if (!ended.is<bool>()) {
                _badField(id, cmd, "ended", "ended must be a boolean");
                return false;
            }
            c.ended = ended.as<bool>();
        }

        // raise (absent = false, owner 2026-12-15): Melden, a race round
        // where the big button raises the hand and the centre key held takes
        // it down; `game answering` calls a device on. Only buzz, without
        // answer keys and firstOnly.
        JsonVariantConst raise = o["raise"];
        if (!raise.isUnbound()) {
            if (!raise.is<bool>()) {
                _badField(id, cmd, "raise", "raise must be a boolean");
                return false;
            }
            if (raise.as<bool>() &&
                (c.type != RoundType::Race || c.keyMask != (uint16_t)(1u << (uint8_t)Key::Buzz) ||
                 c.firstOnly || !o["input"].isUnbound())) {
                _badField(id, cmd, "raise", "only for race with keys buzz alone");
                return false;
            }
            c.raise = raise.as<bool>();
        }

        // openInMs
        Field f = _int(o, "openInMs", 0, 5000, v);
        if (f != Field::Missing) {
            if (f != Field::Ok) {
                _badField(id, cmd, "openInMs", "openInMs must be 0-5000");
                return false;
            }
            if (idle || c.phase != Phase::Open) {
                _badField(id, cmd, "openInMs", "only with phase open");
                return false;
            }
            c.hasOpenIn = true;
            c.openInMs = (uint16_t)v;
        }

        // winner: a number, or a pseudonym of this round
        f = _int(o, "winner", 0, kPseudonymMax, v);
        if (f != Field::Missing) {
            if (c.type != RoundType::Race) {
                _badField(id, cmd, "winner", "only for race");
                return false;
            }
            uint16_t n = f == Field::Ok ? _number(c.round, (uint16_t)v) : 0;
            if (f != Field::Ok || (v != 0 && n == 0)) {
                _badField(id, cmd, "winner", "winner must be 0-999 or a pseudonym of this round");
                return false;
            }
            c.winner = n;
        }

        // verdict (race with a winner): the quizmaster's rating of the
        // winner's answer; absent = right
        JsonVariantConst verdict = o["verdict"];
        if (!verdict.isUnbound()) {
            if (c.type != RoundType::Race || c.winner == 0) {
                _badField(id, cmd, "verdict", "only for race with a winner");
                return false;
            }
            const char* vs = verdict.is<const char*>() ? verdict.as<const char*>() : nullptr;
            if (!vs || (strcmp(vs, "right") != 0 && strcmp(vs, "wrong") != 0)) {
                _badField(id, cmd, "verdict", "verdict must be right or wrong");
                return false;
            }
            c.winnerWrong = strcmp(vs, "wrong") == 0;
        }

        // correct: the choice answer, or the right step of a rainbow scale.
        // A list of answers (feature "multi", owner 2026-12-19): a choice
        // with several right answers, each player still gives one.
        JsonArrayConst rights = o["correct"].as<JsonArrayConst>();
        if (!rights.isNull()) {
            if (c.type != RoundType::Choice || c.phase != Phase::Closed) {
                _badField(id, cmd, "correct", "a list only for choice in phase closed");
                return false;
            }
            const Key answerKey[6] = {Key::None, Key::Up,   Key::Right,
                                      Key::Down, Key::Left, Key::Enter};
            uint8_t mask = 0;
            for (JsonVariantConst e : rights) {
                const long long a = e.is<long long>() ? e.as<long long>() : 0;
                if (a < 1 || a > 5 || !(c.keyMask & (1u << (uint8_t)answerKey[a]))) {
                    _badField(id, cmd, "correct", "correct must list answers of the keys");
                    return false;
                }
                mask |= (uint8_t)(1u << (a - 1));
            }
            if (!mask) {
                _badField(id, cmd, "correct", "correct must list at least one answer");
                return false;
            }
            c.correct = correctOfMask(mask, c.multi);
            f = Field::Missing;
        } else {
            f = _int(o, "correct", 1, kRainbowSteps, v);
        }
        if (f != Field::Missing && c.rainbow) {
            if (c.phase != Phase::Closed || f != Field::Ok) {
                _badField(id, cmd, "correct", "correct must be 1-21, in phase closed");
                return false;
            }
            c.correct = (uint8_t)v;
        } else if (f != Field::Missing) {
            if (c.type != RoundType::Choice || c.phase != Phase::Closed) {
                _badField(id, cmd, "correct", "only for choice and rainbow scale in phase closed");
                return false;
            }
            // The answer's key must be one of the round's keys.
            const Key answerKey[6] = {Key::None, Key::Up,   Key::Right,
                                      Key::Down, Key::Left, Key::Enter};
            if (f != Field::Ok || v < 1 || v > 5 || !(c.keyMask & (1u << (uint8_t)answerKey[v]))) {
                _badField(id, cmd, "correct", "correct must be the answer of one of the keys");
                return false;
            }
            c.correct = (uint8_t)v;
        }

        // input (absent = the preset of type): the round's input rule
        JsonVariantConst input = o["input"];
        if (!input.isUnbound()) {
            if (idle || c.pick || c.type == RoundType::Votes) {
                _badField(id, cmd, "input",
                          idle     ? "omit input for idle"
                          : c.pick ? "omit input for pick"
                                   : "omit input for votes");
                return false;
            }
            if (!_parseInput(input, id, c)) return false;
        }

        // show (absent = the house style): display rules per device state
        JsonVariantConst show = o["show"];
        if (!show.isUnbound()) {
            if (idle) {
                _badField(id, cmd, "show", "omit show for idle");
                return false;
            }
            if (!_parseShow(show, id, c)) return false;
        }
        return true;
    }

    // Link field `input` of `game round` (docs/game-building-blocks.md).
    bool _parseInput(JsonVariantConst in, const ReqId& id, Bridge::RoundCmd& c) {
        const char* cmd = "round";
        if (!in.is<JsonObjectConst>()) {
            _badField(id, cmd, "input", "input must be an object");
            return false;
        }
        JsonObjectConst o = in.as<JsonObjectConst>();
        static constexpr const char* kModes[] = {"once", "pick", "counter", "log"};
        int mode = indexOfName(o["mode"].is<const char*>() ? o["mode"].as<const char*>() : nullptr,
                               kModes, 4);
        if (mode < 0) {
            _badField(id, cmd, "input", "mode must be once, pick, counter or log");
            return false;
        }
        InputRule r;
        r.mode = (InputMode)(mode + 1);
        // The bridge passes on key presses only in a move round, and values
        // only in the others.
        if ((r.mode == InputMode::Log) != (c.type == RoundType::Move)) {
            _badField(id, cmd, "input", "mode log goes with type move, and only with it");
            return false;
        }
        r.firstOnly = c.firstOnly;
        bool counter = r.mode == InputMode::Counter;
        JsonVariantConst values = o["values"];
        if (counter != values.isUnbound()) {
            _badField(id, cmd, "input", counter ? "omit values for counter" : "values missing");
            return false;
        }
        if (!counter) {
            if (!values.is<JsonObjectConst>()) {
                _badField(id, cmd, "input", "values must be an object");
                return false;
            }
            for (JsonPairConst kv : values.as<JsonObjectConst>()) {
                Key k = keyFromName(kv.key().c_str());
                if ((uint8_t)k >= kKeySlots || !kv.value().is<long long>() ||
                    kv.value().as<long long>() < 1 || kv.value().as<long long>() > 254) {
                    _badField(id, cmd, "input", "values: key name to 1-254");
                    return false;
                }
                r.keyValue[(uint8_t)k] = (uint8_t)kv.value().as<long long>();
            }
            for (const char* f :
                 {"up", "down", "confirm", "min", "max", "firstUp", "firstDown", "repeat"})
                if (!o[f].isUnbound()) {
                    _badField(id, cmd, "input",
                              "up, down, confirm, min, max, firstUp, firstDown "
                              "and repeat only for counter");
                    return false;
                }
        } else {
            auto keyOf = [&](const char* f) {
                JsonVariantConst v = o[f];
                return v.is<const char*>() ? keyFromName(v.as<const char*>()) : Key::None;
            };
            r.upKey = keyOf("up");
            r.downKey = keyOf("down");
            r.confirmKey = o["confirm"].isUnbound() ? Key::None : keyOf("confirm");
            if (!o["confirm"].isUnbound() && r.confirmKey == Key::None) {
                _badField(id, cmd, "input", "confirm must be a key name");
                return false;
            }
            long long mn, mx, fu, fd;
            if (_int(o, "min", 0, 254, mn) != Field::Ok ||
                _int(o, "max", mn, 254, mx) != Field::Ok ||
                _int(o, "firstDown", mn, mx, fd) != Field::Ok ||
                _int(o, "firstUp", fd, mx, fu) != Field::Ok) {
                _badField(id, cmd, "input", "min <= firstDown <= firstUp <= max, 0-254");
                return false;
            }
            r.min = (uint8_t)mn;
            r.max = (uint8_t)mx;
            r.firstUp = (uint8_t)fu;
            r.firstDown = (uint8_t)fd;
            JsonVariantConst rep = o["repeat"];
            if (!rep.isUnbound() && !rep.is<bool>()) {
                _badField(id, cmd, "input", "repeat must be a boolean");
                return false;
            }
            r.repeat = rep.is<bool>() && rep.as<bool>();
        }
        long long delay = 0;
        Field fdl = _int(o, "sendDelayMs", 0, kMaxSendDelayMs, delay);
        if (fdl != Field::Ok && fdl != Field::Missing) {
            _badField(id, cmd, "input", "sendDelayMs must be 0-5000");
            return false;
        }
        r.sendDelayMs = (uint16_t)delay;
        JsonVariantConst rel = o["release"];
        if (!rel.isUnbound() && !rel.is<bool>()) {
            _badField(id, cmd, "input", "release must be a boolean");
            return false;
        }
        r.release = rel.is<bool>() && rel.as<bool>();
        if (r.release &&
            (r.firstOnly || (r.mode != InputMode::Pick && r.mode != InputMode::Counter) ||
             (r.mode == InputMode::Pick && r.keyValue[(uint8_t)Key::Enter] != 0) ||
             (r.mode == InputMode::Counter && r.confirmKey != Key::Enter))) {
            _badField(id, cmd, "input",
                      "release: pick without a value on enter or counter with confirm enter, "
                      "not with firstOnly");
            return false;
        }
        if (!ruleValid(r, c.keyMask)) {
            _badField(id, cmd, "input", "every input key must be one of the round's keys");
            return false;
        }
        c.hasInput = true;
        c.input = r;
        return true;
    }

    // ── Scenes and direct mode ───────────────────────────────────────────────
    static constexpr const char* kShowStateNames[] = {"announced", "open",  "chosen", "closed",
                                                      "right",     "wrong", "turn"};
    static constexpr const char* kShowZoneNames[] = {"all", "column", "ring", "dot", "keys"};
    static constexpr const char* kShowPatternNames[] = {"off", "fill", "pulse", "blink",
                                                        "bar", "run",  "timer"};

    static const char* _str(JsonVariantConst v) {
        return v.is<const char*>() ? v.as<const char*>() : nullptr;
    }

    // A colour "#rrggbb" (either case) into rgb.
    static bool _rgb(JsonVariantConst v, uint8_t* rgb) {
        const char* s = _str(v);
        if (!s || strlen(s) != 7 || s[0] != '#') return false;
        for (uint8_t i = 0; i < 3; i++) {
            int hi = hexNibble(s[1 + 2 * i]), lo = hexNibble(s[2 + 2 * i]);
            if (hi < 0 || lo < 0) return false;
            rgb[i] = (uint8_t)(hi << 4 | lo);
        }
        return true;
    }

    // Link field `colors` of a scale min-max (owner, 2026-11-14): a list of
    // zones {from, to, color}, color one #rrggbb or a list of them spread
    // evenly from `from` to `to`. Zones do not overlap; a value outside every
    // zone keeps its default colour (scaleDefaultRgb()). Every colour is
    // raised to full strength (fullRgb()). out takes one colour per value,
    // min first. Returns what is wrong, or nullptr.
    static const char* _colors(JsonVariantConst v, uint8_t mn, uint8_t mx, uint8_t (*out)[3]) {
        uint8_t n = (uint8_t)(mx - mn + 1);
        if (!v.is<JsonArrayConst>()) return "colors must be a list of zones {from, to, color}";
        JsonArrayConst a = v.as<JsonArrayConst>();
        if (a.size() < 1 || a.size() > n) return "colors takes 1 zone up to one per value";
        bool set[kScaleMaxSteps] = {};
        for (uint8_t i = 0; i < n; i++) {
            Rgb d = scaleDefaultRgb(mn == 0, n, i);
            out[i][0] = d.r;
            out[i][1] = d.g;
            out[i][2] = d.b;
        }
        for (JsonVariantConst zv : a) {
            if (!zv.is<JsonObjectConst>()) return "a zone is {from, to, color}";
            JsonObjectConst z = zv.as<JsonObjectConst>();
            long long from, to;
            if (_int(z, "from", mn, mx, from) != Field::Ok ||
                _int(z, "to", from, mx, to) != Field::Ok)
                return "a zone runs from min-max to from-max";
            uint8_t stops[kScaleMaxSteps][3];
            uint8_t ns = 0;
            JsonVariantConst cv = z["color"];
            if (cv.is<JsonArrayConst>()) {
                JsonArrayConst ca = cv.as<JsonArrayConst>();
                if (ca.size() < 1 || ca.size() > kScaleMaxSteps) return "color lists 1-41 colours";
                for (JsonVariantConst e : ca)
                    if (!_rgb(e, stops[ns++])) return "color must be #rrggbb or a list of them";
            } else if (_rgb(cv, stops[0])) {
                ns = 1;
            } else {
                return "color must be #rrggbb or a list of them";
            }
            uint8_t span = (uint8_t)(to - from);
            for (uint8_t val = (uint8_t)from; val <= (uint8_t)to; val++) {
                uint8_t i = (uint8_t)(val - mn);
                if (set[i]) return "zones overlap";
                set[i] = true;
                Rgb c = {stops[0][0], stops[0][1], stops[0][2]};
                if (span && ns > 1) {
                    uint32_t k = (uint32_t)(val - from) * (ns - 1u);
                    uint8_t seg = (uint8_t)(k / span);
                    uint32_t rem = k % span;
                    const uint8_t* lo = stops[seg];
                    const uint8_t* hi = stops[seg + 1u < ns ? seg + 1u : seg];
                    uint8_t mix[3];
                    for (uint8_t j = 0; j < 3; j++)
                        mix[j] = (uint8_t)((lo[j] * (span - rem) + hi[j] * rem + span / 2u) / span);
                    c = {mix[0], mix[1], mix[2]};
                }
                c = fullRgb(c);
                out[i][0] = c.r;
                out[i][1] = c.g;
                out[i][2] = c.b;
            }
        }
        return nullptr;
    }

    // One list of layers, bottom to top: at most kShowLayersMax; [] is all
    // LEDs off. inRound: a round's show, which also takes $choice, $key and
    // $value. Returns what is wrong, or nullptr.
    static const char* _layers(JsonVariantConst v, bool inRound, ShowLayer* out, uint8_t& count) {
        count = 0;
        if (!v.is<JsonArrayConst>()) return "layers must be a list";
        JsonArrayConst a = v.as<JsonArrayConst>();
        if (a.size() > kShowLayersMax) return "at most 4 layers";
        if (a.size() == 0) {
            out[count++] = ShowLayer{(uint8_t)ShowZone::All, (uint8_t)ShowPattern::Off, 0, {}, 0};
            return nullptr;
        }
        for (JsonVariantConst lv : a) {
            ShowLayer l{};
            int z = indexOfName(_str(lv["zone"]), kShowZoneNames, kShowZones);
            int p = indexOfName(_str(lv["pattern"]), kShowPatternNames, kShowPatterns);
            if (z < 0) return "zone must be all, column, ring, dot or keys";
            if (p < 0) return "pattern must be off, fill, pulse, blink, bar, run or timer";
            l.zone = (uint8_t)z;
            l.pattern = (uint8_t)p;
            JsonVariantConst c = lv["color"];
            const char* cs = inRound ? _str(c) : nullptr;
            if (cs && strcmp(cs, "$choice") == 0)
                l.ink = (uint8_t)ShowInk::Choice;
            else if (cs && strcmp(cs, "$key") == 0)
                l.ink = (uint8_t)ShowInk::Key;
            else if (!(c.isUnbound() && p == (int)ShowPattern::Off) && !_rgb(c, l.rgb))
                return inRound ? "color must be #rrggbb, $choice or $key" : "color must be #rrggbb";
            JsonVariantConst lvl = lv["level"];
            if (p == (int)ShowPattern::Bar) {
                const char* ls = inRound ? _str(lvl) : nullptr;
                float f = lvl.is<float>() && !lvl.is<bool>() ? lvl.as<float>() : -1.0f;
                if (ls && strcmp(ls, "$value") == 0)
                    l.level = kShowOwnValue;
                else if (f >= 0.0f && f <= 1.0f)
                    l.level = (uint8_t)(f * 254.0f + 0.5f);
                else
                    return inRound ? "bar needs level 0-1 or $value" : "bar needs level 0-1";
            } else if (!lvl.isUnbound()) {
                return "level only for bar";
            }
            if (!showLayerOk(l, inRound))
                return "bar and run only on the column, timer on the column or the ring, $key only "
                       "on the keys";
            out[count++] = l;
        }
        return nullptr;
    }

    // Link field `show` of `game round`: state to layers.
    bool _parseShow(JsonVariantConst v, const ReqId& id, Bridge::RoundCmd& c) {
        ShowLayer layers[kShowStates][kShowLayersMax] = {};
        uint8_t counts[kShowStates] = {};
        char msg[128];
        const char* err = v.is<JsonObjectConst>() ? nullptr : "show must be an object";
        if (!err)
            for (JsonPairConst kv : v.as<JsonObjectConst>()) {
                int st = indexOfName(kv.key().c_str(), kShowStateNames, kShowStates);
                if (st < 0) {
                    err = "states: announced, open, chosen, closed, right, wrong, turn";
                    break;
                }
                const char* e = _layers(kv.value(), true, layers[st], counts[st]);
                if (e) {
                    snprintf(msg, sizeof(msg), "%s: %s", kShowStateNames[st], e);
                    err = msg;
                    break;
                }
            }
        if (err) {
            _badField(id, "round", "show", err);
            return false;
        }
        uint8_t at = 0;
        for (uint8_t st = 0; st < kShowStates; st++) {
            c.show.count[st] = counts[st];
            memcpy(&c.show.layers[at], layers[st], counts[st] * sizeof(ShowLayer));
            at = (uint8_t)(at + counts[st]);
        }
        c.hasShow = true;
        return true;
    }

    // `targets`: null (every device but the teacher device) or 1-kTargetsMax
    // numbers 1-999.
    bool _targets(JsonObjectConst o, const ReqId& id, const char* cmd, Bridge::Targets& t) {
        JsonVariantConst v = o["targets"];
        t = Bridge::Targets{};
        t.all = v.isNull() && !v.isUnbound();
        bool ok = t.all || (v.is<JsonArrayConst>() && v.size() >= 1 && v.size() <= kTargetsMax);
        if (ok && !t.all)
            for (JsonVariantConst e : v.as<JsonArrayConst>()) {
                long long n = e.is<long long>() && !e.is<bool>() ? e.as<long long>() : 0;
                if (n < 1 || n > kMaxNumber) {
                    ok = false;
                    break;
                }
                t.map[n / 8] |= (uint8_t)(1u << (n % 8));
            }
        if (!ok)
            _badField(id, cmd, "targets", "targets must be null or a list of 1-60 numbers 1-999");
        return ok;
    }

    // A look for the targets while no round runs; show null: back to rest.
    void _cmdScene(JsonObjectConst o, const ReqId& id, uint32_t now) {
        Bridge::Targets t;
        if (!_targets(o, id, "scene", t)) return;
        JsonVariantConst show = o["show"];
        ShowLayer layers[kShowLayersMax] = {};
        uint8_t count = 0;
        if (!show.isNull() || show.isUnbound()) {
            const char* e = _layers(show, false, layers, count);
            if (e) return _badField(id, "scene", "show", e);
        }
        switch (_bridge->scene(t, layers, count, now)) {
            case Bridge::Err::None: {
                JsonDocument d;
                _head(d, "game", "scene", id);
                d["targets"] = o["targets"];
                _enqueue(d);
                return;
            }
            case Bridge::Err::BadPhase:
                return _error(id, "bad_phase", "game", "scene", nullptr,
                              "scene only while no round runs (type idle)");
            case Bridge::Err::Full:
                return _error(id, "busy", "game", "scene", nullptr,
                              "at most 8 different scenes at once");
            default:
                return _error(id, "no_session", "game", "scene", nullptr, "no active session");
        }
    }

    // A flash over whatever the targets show.
    void _cmdEffect(JsonObjectConst o, const ReqId& id, uint32_t now) {
        Bridge::Targets t;
        if (!_targets(o, id, "effect", t)) return;
        const char* e = _str(o["effect"]);
        if (!e || strcmp(e, "flash") != 0)
            return _badField(id, "effect", "effect", "effect must be flash");
        uint8_t rgb[3];
        if (!_rgb(o["color"], rgb))
            return _badField(id, "effect", "color", "color must be #rrggbb");
        long long ms;
        if (_int(o, "ms", 100, 2000, ms) != Field::Ok)
            return _badField(id, "effect", "ms", "ms must be 100-2000");
        if (_bridge->effect(t, rgb, (uint16_t)ms, now) != Bridge::Err::None)
            return _error(id, "no_session", "game", "effect", nullptr, "no active session");
        // The reply echoes targets only, so kTargetsMax of them fit an event line.
        JsonDocument d;
        _head(d, "game", "effect", id);
        d["targets"] = o["targets"];
        _enqueue(d);
    }

    static void _directLayout(JsonDocument& d) {
        JsonObject l = d["layout"].to<JsonObject>();
        l["column"] = kDirectColumn;
        l["ring"] = kDirectRing;
        l["dot"] = 1;
        JsonArray keys = l["keys"].to<JsonArray>();
        for (Key k : kLitKeys) keys.add(kKeyNames[(uint8_t)k]);
    }

    static const char* _directCode(Bridge::Err e) {
        switch (e) {
            case Bridge::Err::Full:
            case Bridge::Err::NoMemory:
                return "busy";
            case Bridge::Err::Anonymous:
                return "anonymous";
            default:
                return "no_session";
        }
    }

    // Direct mode on or off for one device, or for a list of up to
    // kDirectMax at once; the reply carries the layout.
    void _cmdDirect(JsonObjectConst o, const ReqId& id, uint32_t now) {
        JsonVariantConst on = o["on"];
        if (o["n"].is<JsonArrayConst>()) {
            JsonArrayConst list = o["n"].as<JsonArrayConst>();
            if (list.size() < 1 || list.size() > kDirectMax)
                return _badField(id, "direct", "n", "n must list 1-60 devices");
            for (JsonVariantConst v : list)
                if (!v.is<long long>() || v.as<long long>() < 1 || v.as<long long>() > kMaxNumber)
                    return _badField(id, "direct", "n", "n must list devices 1-999");
            if (!on.is<bool>()) return _badField(id, "direct", "on", "on must be a boolean");
            return _directList(list, on.as<bool>(), id, now);
        }
        long long n;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "direct", "n", "n must be 1-999");
        if (!on.is<bool>()) return _badField(id, "direct", "on", "on must be a boolean");
        switch (_bridge->direct((uint16_t)n, on.as<bool>(), now)) {
            case Bridge::Err::None: {
                JsonDocument d;
                _head(d, "game", "direct", id);
                d["n"] = n;
                d["on"] = on.as<bool>();
                _directLayout(d);
                _enqueue(d);
                return;
            }
            case Bridge::Err::Full:
                return _error(id, "busy", "game", "direct", nullptr,
                              "at most 60 devices in direct mode at once");
            case Bridge::Err::NoMemory:
                return _error(id, "busy", "game", "direct", nullptr,
                              "out of memory for direct mode");
            case Bridge::Err::Anonymous:
                return _error(id, "anonymous", "game", "direct", nullptr,
                              "n plays anonymously and takes no part in direct mode");
            default:
                return _error(id, "no_session", "game", "direct", nullptr, "no active session");
        }
    }

    // The list form of `game direct`: every device in order. The reply
    // counts the devices switched and names the first kDirectFailedMax that
    // were not, with the code a single `game direct` would answer.
    void _directList(JsonArrayConst list, bool on, const ReqId& id, uint32_t now) {
        JsonDocument d;
        _head(d, "game", "direct", id);
        d["on"] = on;
        uint8_t count = 0, failed = 0;
        JsonArray fail = d["failed"].to<JsonArray>();
        for (JsonVariantConst v : list) {
            Bridge::Err e = _bridge->direct((uint16_t)v.as<long long>(), on, now);
            if (e == Bridge::Err::None) {
                count++;
                continue;
            }
            if (e == Bridge::Err::NoSession)
                return _error(id, "no_session", "game", "direct", nullptr, "no active session");
            if (failed++ >= kDirectFailedMax) continue;
            JsonObject f = fail.add<JsonObject>();
            f["n"] = v.as<long long>();
            f["code"] = _directCode(e);
        }
        d["count"] = count;
        _directLayout(d);
        _enqueue(d);
    }

    // A colour for every LED of a zone, or a list of 1-count colours from
    // its first LED on.
    static bool _zonePixels(JsonVariantConst v, uint8_t (*px)[3], uint8_t count) {
        uint8_t c[3];
        if (_rgb(v, c)) {
            for (uint8_t i = 0; i < count; i++) memcpy(px[i], c, 3);
            return true;
        }
        if (!v.is<JsonArrayConst>() || v.size() < 1 || v.size() > count) return false;
        uint8_t i = 0;
        for (JsonVariantConst e : v.as<JsonArrayConst>())
            if (!_rgb(e, px[i++])) return false;
        return true;
    }

    // The whole picture of a device in direct mode: off, then fill, then
    // the zones over it. Replies only to a line with an id.
    void _cmdLeds(JsonObjectConst o, const ReqId& id) {
        long long n;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "leds", "n", "n must be 1-999");
        uint8_t px[kDirectPixels][3] = {};
        JsonVariantConst fill = o["fill"];
        if (!fill.isUnbound()) {
            if (!_rgb(fill, px[0])) return _badField(id, "leds", "fill", "fill must be #rrggbb");
            for (uint8_t i = 1; i < kDirectPixels; i++) memcpy(px[i], px[0], 3);
        }
        static constexpr const char* kZoneNames[] = {"column", "ring", "dot"};
        static constexpr uint8_t kFirst[] = {0, kDirectColumn, kDirectColumn + kDirectRing};
        static constexpr uint8_t kCount[] = {kDirectColumn, kDirectRing, 1};
        for (uint8_t z = 0; z < 3; z++) {
            JsonVariantConst v = o[kZoneNames[z]];
            if (!v.isUnbound() && !_zonePixels(v, px + kFirst[z], kCount[z]))
                return _badField(id, "leds", kZoneNames[z],
                                 "a colour #rrggbb, or a list of them from the first LED");
        }
        JsonVariantConst keys = o["keys"];
        if (!keys.isUnbound()) {
            bool ok = keys.is<JsonObjectConst>();
            if (ok)
                for (JsonPairConst kv : keys.as<JsonObjectConst>()) {
                    int k = -1;
                    for (uint8_t i = 0; i < 5; i++)
                        if (strcmp(kv.key().c_str(), kKeyNames[(uint8_t)kLitKeys[i]]) == 0) k = i;
                    if (k < 0 || !_rgb(kv.value(), px[kDirectColumn + kDirectRing + 1 + k]))
                        ok = false;
                }
            if (!ok)
                return _badField(id, "leds", "keys",
                                 "keys: up, right, down, left, enter to #rrggbb");
        }
        switch (_bridge->leds((uint16_t)n, px)) {
            case Bridge::Err::None: {
                if (id.kind == ReqId::Kind::None) return;
                JsonDocument d;
                _head(d, "game", "leds", id);
                d["n"] = n;
                _enqueue(d);
                return;
            }
            case Bridge::Err::BadPhase:
                return _error(id, "bad_phase", "game", "leds", nullptr, "n is not in direct mode");
            default:
                return _error(id, "no_session", "game", "leds", nullptr, "no active session");
        }
    }

    // A physical key by name (not power) into k.
    static bool _key(JsonVariantConst v, uint8_t& k) {
        Key key = keyFromName(_str(v));
        if ((uint8_t)key >= (uint8_t)Key::Power) return false;
        k = (uint8_t)key;
        return true;
    }

    // The beat of a device in direct mode, timed and rated on the device;
    // period null ends it. Replies only to a line with an id.
    void _cmdBeat(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long n, period, perfect, good;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "beat", "n", "n must be 1-999");
        Bridge::BeatCmd b;
        Field fp = _int(o, "period", kBeatPeriodMinMs, kBeatPeriodMaxMs, period);
        if (fp != Field::Ok && fp != Field::Null)
            return _badField(id, "beat", "period", "period must be 333-2000 or null");
        if (fp == Field::Ok) {
            b.period = (uint16_t)period;
            if (!_rgb(o["color"], b.rgb))
                return _badField(id, "beat", "color", "color must be #rrggbb");
            if (_int(o, "perfect", 1, period / 2, perfect) != Field::Ok)
                return _badField(id, "beat", "perfect", "perfect must be 1 to half the period");
            if (_int(o, "good", perfect, period / 2, good) != Field::Ok)
                return _badField(id, "beat", "good", "good must be perfect to half the period");
            b.perfect = (uint16_t)perfect;
            b.good = (uint16_t)good;
            JsonVariantConst keys = o["keys"];
            if (keys.isUnbound()) {
                b.keys = 1u << (uint8_t)Key::Buzz;
            } else {
                bool ok = keys.is<JsonArrayConst>() && keys.size() >= 1;
                if (ok)
                    for (JsonVariantConst k : keys.as<JsonArrayConst>()) {
                        uint8_t key;
                        if (!_key(k, key) || (b.keys & (1u << key))) ok = false;
                        if (ok) b.keys |= (uint16_t)(1u << key);
                    }
                if (!ok)
                    return _badField(id, "beat", "keys",
                                     "keys must list physical keys (buzz, up, down, left, "
                                     "right, enter, l1, l2, r1, r2), each once");
            }
            JsonVariantConst restart = o["restart"];
            if (!restart.isUnbound() && !restart.is<bool>())
                return _badField(id, "beat", "restart", "restart must be a boolean");
            b.restart = restart.is<bool>() && restart.as<bool>();
            JsonVariantConst fill = o["fill"];
            if (!fill.isUnbound()) {
                const char* f = _str(fill);
                if (!f || (strcmp(f, "up") != 0 && strcmp(f, "center") != 0))
                    return _badField(id, "beat", "fill", "fill must be up or center");
                b.center = strcmp(f, "center") == 0;
            }
            long long base = 0;
            Field fb = _int(o, "base", 0, 100, base);
            if (fb != Field::Ok && fb != Field::Missing)
                return _badField(id, "beat", "base", "base must be 0-100");
            b.base = (uint8_t)((base * kBeatBaseMax + 50) / 100);
        }
        _localReply(_bridge->beat((uint16_t)n, b, now), id, "beat", n);
    }

    // The hold of a device in direct mode; ms null ends it. Replies only to
    // a line with an id.
    void _cmdHold(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long n, ms;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "hold", "n", "n must be 1-999");
        Field fm = _int(o, "ms", kHoldMinMs, kHoldMaxMs, ms);
        if (fm == Field::Null)
            return _localReply(_bridge->hold((uint16_t)n, kNoHoldKey, 0, nullptr, now), id, "hold",
                               n);
        if (fm != Field::Ok) return _badField(id, "hold", "ms", "ms must be 200-5000 or null");
        uint8_t key, rgb[3];
        if (!_key(o["key"], key))
            return _badField(id, "hold", "key",
                             "key must be a physical key: buzz, up, down, left, right, enter, l1, "
                             "l2, r1, r2");
        if (!_rgb(o["color"], rgb)) return _badField(id, "hold", "color", "color must be #rrggbb");
        _localReply(_bridge->hold((uint16_t)n, key, (uint16_t)ms, rgb, now), id, "hold", n);
    }

    // The tilt of a device in direct mode; hz null ends it. Replies only to
    // a line with an id.
    void _cmdTilt(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long n, hz;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "tilt", "n", "n must be 1-999");
        Field fh = _int(o, "hz", kTiltHzMin, kTiltHzMax, hz);
        if (fh == Field::Null)
            return _localReply(_bridge->tilt((uint16_t)n, 0, false, now), id, "tilt", n);
        if (fh != Field::Ok) return _badField(id, "tilt", "hz", "hz must be 5-20 or null");
        JsonVariantConst zero = o["zero"];
        if (!zero.isUnbound() && !zero.is<bool>())
            return _badField(id, "tilt", "zero", "zero must be a boolean");
        bool z = zero.is<bool>() && zero.as<bool>();
        _localReply(_bridge->tilt((uint16_t)n, (uint8_t)hz, z, now), id, "tilt", n);
    }

    // Counting of a device in direct mode on or off. Replies only to a line
    // with an id.
    void _cmdCount(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long n;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "count", "n", "n must be 1-999");
        JsonVariantConst on = o["on"];
        if (!on.is<bool>()) return _badField(id, "count", "on", "on must be a boolean");
        _localReply(_bridge->count((uint16_t)n, on.as<bool>(), now), id, "count", n);
    }

    void _localReply(Bridge::Err e, const ReqId& id, const char* cmd, long long n) {
        switch (e) {
            case Bridge::Err::None: {
                if (id.kind == ReqId::Kind::None) return;
                JsonDocument d;
                _head(d, "game", cmd, id);
                d["n"] = n;
                _enqueue(d);
                return;
            }
            case Bridge::Err::BadPhase:
                return _error(id, "bad_phase", "game", cmd, nullptr, "n is not in direct mode");
            case Bridge::Err::Full:
                return _error(id, "busy", "game", cmd, nullptr,
                              "at most 12 devices with tilt at once");
            default:
                return _error(id, "no_session", "game", cmd, nullptr, "no active session");
        }
    }

    // The device number behind `n` of round `round`: n itself up to
    // kMaxNumber, a pseudonym only for the running round; 0 = none.
    uint16_t _number(uint16_t round, uint16_t n) const {
        if (n <= kMaxNumber) return n;
        if (round != _bridge->roundModel().id) return 0;
        return _bridge->numberOfPseudonym(n);
    }

    // The race device that answers now and its answer time (owner,
    // 2026-11-10); n 0 or null: nobody; ms 0 or absent: no time limit.
    // n may be a pseudonym of the running round.
    void _cmdAnswering(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long n = 0, ms = 0;
        Field fn = _int(o, "n", 0, kPseudonymMax, n);
        if (fn == Field::Null) n = 0;
        uint16_t number = _number(_bridge->roundModel().id, (uint16_t)n);
        if ((fn != Field::Ok && fn != Field::Null) || (n != 0 && number == 0))
            return _badField(id, "answering", "n",
                             "n must be 0-999, a pseudonym of this round, or null");
        Field fm = _int(o, "ms", 0, 60000, ms);
        if (fm == Field::Missing) ms = 0;
        if (n != 0 && ((fm != Field::Ok && fm != Field::Missing) || (ms != 0 && ms < 1000)))
            return _badField(id, "answering", "ms", "ms must be 0 or 1000-60000");
        switch (_bridge->answering(number, (uint16_t)ms, now)) {
            case Bridge::Err::None: {
                JsonDocument d;
                _head(d, "game", "answering", id);
                d["n"] = n;
                d["ms"] = n != 0 ? ms : 0;
                _enqueue(d);
                return;
            }
            case Bridge::Err::BadPhase:
                return _error(id, "bad_phase", "game", "answering", nullptr,
                              "answering only in a race round");
            default:
                return _error(id, "no_session", "game", "answering", nullptr, "no active session");
        }
    }

    // A countdown for every device that has not answered (owner,
    // 2026-11-10); ms 0 ends it.
    void _cmdCountdown(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long ms = 0;
        if (_int(o, "ms", 0, 60000, ms) != Field::Ok || (ms != 0 && ms < 1000))
            return _badField(id, "countdown", "ms", "ms must be 0 or 1000-60000");
        switch (_bridge->countdown((uint16_t)ms, now)) {
            case Bridge::Err::None: {
                JsonDocument d;
                _head(d, "game", "countdown", id);
                d["ms"] = ms;
                _enqueue(d);
                return;
            }
            case Bridge::Err::BadPhase:
                return _error(id, "bad_phase", "game", "countdown", nullptr,
                              "countdown only in an open choice, votes, scale or race");
            default:
                return _error(id, "no_session", "game", "countdown", nullptr, "no active session");
        }
    }

    // The avatar of a device (owner, 2026-12-08): n 1-999, avatar 1-250 or 0
    // to take it away.
    void _cmdAvatar(JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long n = 0, a = 0;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "avatar", "n", "n must be 1-999");
        if (_int(o, "avatar", 0, kMaxAvatar, a) != Field::Ok)
            return _badField(id, "avatar", "avatar", "avatar must be 0-250");
        switch (_bridge->setAvatar((uint16_t)n, (uint8_t)a, now)) {
            case Bridge::Err::None: {
                JsonDocument d;
                _head(d, "game", "avatar", id);
                d["n"] = n;
                d["avatar"] = a;
                _enqueue(d);
                return;
            }
            case Bridge::Err::Taken:
                return _badField(id, "avatar", "avatar", "another device has this avatar");
            default:
                return _error(id, "no_session", "game", "avatar", nullptr, "no active session");
        }
    }

    // The roles of a device for the session (#573): n 1-999, operator and
    // kid true or false, each optional.
    void _cmdRole(JsonObjectConst o, const ReqId& id) {
        long long n = 0;
        if (_int(o, "n", 1, kMaxNumber, n) != Field::Ok)
            return _badField(id, "role", "n", "n must be 1-999");
        JsonVariantConst op = o["operator"], kid = o["kid"];
        if ((!op.isNull() && !op.is<bool>()) || (!kid.isNull() && !kid.is<bool>()))
            return _badField(id, "role", op.isNull() || op.is<bool>() ? "kid" : "operator",
                             "operator and kid must be true or false");
        int8_t o1 = op.isNull() ? -1 : (int8_t)op.as<bool>();
        int8_t k1 = kid.isNull() ? -1 : (int8_t)kid.as<bool>();
        switch (_bridge->setRole((uint16_t)n, o1, k1)) {
            case Bridge::Err::None: {
                JsonDocument d;
                _head(d, "game", "role", id);
                const Bridge::Device* dv = _bridge->device((uint16_t)n);
                d["n"] = n;
                d["operator"] = dv && dv->operates;
                d["kid"] = dv && dv->kid;
                _enqueue(d);
                return;
            }
            case Bridge::Err::Anonymous:
                return _badField(id, "role", "operator",
                                 "the device plays anonymously or is the teacher device");
            case Bridge::Err::Full:
                return _badField(id, "role", "n", "no device has this number");
            default:
                return _error(id, "no_session", "game", "role", nullptr, "no active session");
        }
    }

    // The looks of avatars first, first + 1, ... (owner, 2026-12-08): each
    // {"a":"#rrggbb","b":"#rrggbb","pattern":…,"tempo":…}, or null to drop
    // that avatar's look. They stay until the device restarts.
    void _cmdLooks(JsonObjectConst o, const ReqId& id) {
        const char* cmd = "looks";
        long long first = 0;
        if (_int(o, "first", 1, kMaxAvatar, first) != Field::Ok)
            return _badField(id, cmd, "first", "first must be 1-250");
        JsonVariantConst lv = o["looks"];
        if (!lv.is<JsonArrayConst>() || lv.as<JsonArrayConst>().size() == 0 ||
            first + (long long)lv.as<JsonArrayConst>().size() - 1 > kMaxAvatar)
            return _badField(id, cmd, "looks", "looks must be a non-empty array up to avatar 250");
        // Checked whole before anything is stored; six fill a 512-byte line.
        QuizLook looks[kLooksPerLine];
        bool set[kLooksPerLine];
        JsonArrayConst arr = lv.as<JsonArrayConst>();
        if (arr.size() > kLooksPerLine)
            return _badField(id, cmd, "looks", "at most 6 looks per line");
        uint8_t i = 0;
        for (JsonVariantConst e : arr) {
            set[i] = !e.isNull();
            looks[i] = QuizLook{};
            if (set[i] && !parseLook(e, looks[i]))
                return _badField(id, cmd, "looks",
                                 "a look is {a, b: #rrggbb, pattern: none, breathe, wave, "
                                 "sparkle, flicker, hop, beat, shimmer or dash, tempo: slow, "
                                 "medium or fast} or null");
            i++;
        }
        for (uint8_t k = 0; k < i; k++) {
            uint8_t a = (uint8_t)(first + k);
            if (!set[k]) {
                _bridge->clearLook(a);
            } else if (_bridge->setLook(a, looks[k]) != Bridge::Err::None) {
                return _error(id, "no_memory", "game", cmd, nullptr, "no memory for the looks");
            }
        }
        JsonDocument d;
        _head(d, "game", "looks", id);
        d["first"] = first;
        d["count"] = i;
        _enqueue(d);
    }

    // The answer review for every device (owner, 2026-11-10): on releases
    // it, off ends it.
    void _cmdReview(JsonObjectConst o, const ReqId& id, uint32_t now) {
        JsonVariantConst on = o["on"];
        if (!on.is<bool>()) return _badField(id, "review", "on", "on must be a boolean");
        if (_bridge->review(on.as<bool>(), now) != Bridge::Err::None)
            return _error(id, "no_session", "game", "review", nullptr, "no active session");
        JsonDocument d;
        _head(d, "game", "review", id);
        d["on"] = on.as<bool>();
        _enqueue(d);
    }

    // The pause of the session (owner, 2026-12-21); hold (absent = frei):
    // how the program's game is held, shown at the hub.
    void _cmdPause(JsonObjectConst o, const ReqId& id, uint32_t now) {
        JsonVariantConst on = o["on"], hold = o["hold"];
        if (!on.is<bool>()) return _badField(id, "pause", "on", "on must be a boolean");
        const int h =
            hold.isUnbound() ? 0 : indexOfName(hold.as<const char*>(), kHoldNames, kHoldCount);
        if (h < 0 || (Hold)h == Hold::Fest)
            return _badField(id, "pause", "hold",
                             "hold must be frei, waehlen, auto, hochkant, quer or liegend");
        if (_bridge->pause(on.as<bool>(), Bridge::PauseBy::Program, now, (Hold)h) !=
            Bridge::Err::None)
            return _error(id, "no_session", "game", "pause", nullptr, "no active session");
        _sendPause(id);
    }

    // Buzzer teilen (owner, 2026-12-21, Share.h): off, on, or ask: the
    // players set the number of people at their buzzer until the next round.
    void _cmdShare(JsonObjectConst o, const ReqId& id, uint32_t now) {
        JsonVariantConst mode = o["mode"];
        const int m = mode.is<const char*>()
                          ? indexOfName(mode.as<const char*>(), kShareNames, share::kModeCount)
                          : -1;
        if (m < 0) return _badField(id, "share", "mode", "mode must be off, on or ask");
        switch (_bridge->setShare((share::Mode)m, now)) {
            case Bridge::Err::None:
                return _sendShare(id);
            case Bridge::Err::Full:
                return _badField(id, "share", "mode",
                                 "a buzzer has a number above 500, those are the persons'");
            default:
                return _error(id, "no_session", "game", "share", nullptr, "no active session");
        }
    }

    // A sound on the devices with a piezo (docs/sound.md): targets (null =
    // all) and either sound (a built-in sound's name or number) or notes
    // (1-16 steps).
    void _cmdSound(JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (!_bridge->active() || _bridge->ending())
            return _error(id, "no_session", "game", "sound", nullptr, "no active session");
        Bridge::Targets t;
        if (!_targets(o, id, "sound", t)) return;
        JsonVariantConst cueV = o["sound"];
        JsonVariantConst notes = o["notes"];
        if (cueV.isUnbound() == notes.isUnbound())
            return _badField(id, "sound", "sound", "give either sound or notes");
        uint8_t cue = 0;
        sound::Step steps[sound::kMaxSteps];
        uint8_t stepCount = 0;
        if (!cueV.isUnbound()) {
            if (cueV.is<const char*>()) {
                const char* name = cueV.as<const char*>();
                cue = sound::cueByName(name);
            } else if (cueV.is<long long>() && cueV.as<long long>() >= 1 &&
                       cueV.as<long long>() < sound::kCueCount) {
                cue = (uint8_t)cueV.as<long long>();
            }
            if (cue == 0)
                return _badField(id, "sound", "sound",
                                 "sound must be a built-in sound's name or number");
        } else {
            if (!notes.is<JsonArrayConst>() || notes.size() < 1 || notes.size() > sound::kMaxSteps)
                return _badField(id, "sound", "notes", "notes must be an array of 1-16 notes");
            for (JsonVariantConst v : notes.as<JsonArrayConst>()) {
                if (!v.is<JsonObjectConst>())
                    return _badField(id, "sound", "notes", "each note must be an object");
                JsonObjectConst n = v.as<JsonObjectConst>();
                long long hz, to = 0, ms, level = 100, toLevel = sound::kSameLevel;
                if (_int(n, "hz", 0, sound::kMaxHz, hz) != Field::Ok ||
                    (hz != 0 && hz < sound::kMinHz))
                    return _badField(id, "sound", "hz", "hz must be 0 (rest) or 200-12000");
                Field f = _int(n, "to", sound::kMinHz, sound::kMaxHz, to);
                if ((f != Field::Ok && f != Field::Missing) || (f == Field::Ok && hz == 0))
                    return _badField(id, "sound", "to", "to must be 200-12000, not on a rest");
                if (_int(n, "ms", 1, sound::kMaxStepMs, ms) != Field::Ok)
                    return _badField(id, "sound", "ms", "ms must be 1-5000");
                f = _int(n, "level", 0, 100, level);
                if (f != Field::Ok && f != Field::Missing)
                    return _badField(id, "sound", "level", "level must be 0-100");
                f = _int(n, "toLevel", 0, 100, toLevel);
                if (f != Field::Ok && f != Field::Missing)
                    return _badField(id, "sound", "toLevel", "toLevel must be 0-100");
                JsonVariantConst noise = n["noise"];
                if (!noise.isUnbound() && !noise.is<bool>())
                    return _badField(id, "sound", "noise", "noise must be a boolean");
                sound::Step& st = steps[stepCount++];
                st.hz = (uint16_t)hz;
                st.toHz = (uint16_t)to;
                st.ms = (uint16_t)ms;
                st.level = (uint8_t)level;
                st.toLevel = (uint8_t)toLevel;
                st.kind = (uint8_t)(noise.is<bool>() && noise.as<bool>() ? sound::StepKind::Noise
                                                                         : sound::StepKind::Tone);
            }
        }
        switch (_bridge->sound(t, cue, steps, stepCount, now)) {
            case Bridge::Err::None:
                break;
            case Bridge::Err::Full:
                return _error(id, "too_long", "game", "sound", "notes",
                              "the targets and notes do not fit one radio frame");
            default:
                return _error(id, "no_session", "game", "sound", nullptr, "no active session");
        }
        // The reply echoes targets only, like `game effect`.
        JsonDocument d;
        _head(d, "game", "sound", id);
        d["targets"] = o["targets"];
        _enqueue(d);
    }

    void _cmdRound(JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (!_bridge->active() || _bridge->ending())
            return _error(id, "no_session", "game", "round", nullptr, "no active session");
        Bridge::RoundCmd c;
        if (!_parseRound(o, id, c)) return;
        // New round: the old round's values go out first (at most 200 ms).
        if (_bridge->isNewRound(c.round) && _bridge->dirtyValueCount() > 0) {
            _deferred = true;
            _deferredSince = now;
            _deferredCmd = c;
            _deferredId = id;
            return;
        }
        _applyRound(c, id, now);
    }

    void _applyRound(const Bridge::RoundCmd& c, const ReqId& id, uint32_t now) {
        bool changed = false;
        switch (_bridge->round(c, now, changed)) {
            case Bridge::Err::None:
                return _sendState(id, changed, now);
            case Bridge::Err::RoundFixed:
                return _error(id, "round_fixed", "game", "round", nullptr,
                              "type, keys, hold, allow, firstOnly, anonymous, ended, via, start, "
                              "input, show, scale, count and cols of a running round are fixed");
            case Bridge::Err::BadPhase:
                return _error(id, "bad_phase", "game", "round", nullptr,
                              "phases only move forward");
            default:
                return _error(id, "no_session", "game", "round", nullptr, "no active session");
        }
    }
};

}  // namespace game
