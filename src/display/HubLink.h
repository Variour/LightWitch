#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

#include "../game/Link.h"
#include "HubCardsLink.h"
#include "HubGroups.h"
#include "HubQuiz.h"
#include "HubRounds.h"
#include "HubSettings.h"
#include "HubView.h"

namespace display {

// The hub's own link namespace `hub` (owner, 2026-12-07): the console tells
// the hub which catalog question a round asks, so the hub logs it with the
// session and counts it as played in the group picked at the hub (the same
// list the hub's quiz mode draws from). `group` tells the console that group.
// `settings` and `setting` (owner, 2026-12-10) put the client's settings on
// the hub's screen (HubSettings); a change there goes back as `setting`.
// `correct` and `strike` (#589) correct an earlier round of the session.
// `mark` (LightWitch #604) puts the client's problem marker into the
// technical log.
// `flow`, `choices`, `card` and `text` (LightWitch #593) put the client's
// Ablauf on the hub's screen (HubCardsLink); a tap on it goes back as `flow`.
// See docs/usb-link.md, "`hub` (hub as bridge)".
class HubLink : public game::Link::Extension {
   public:
    using Link = game::Link;
    using ReqId = game::ReqId;
    static constexpr uint8_t kVersion = 0;
    static constexpr uint8_t kMarkLabel = 24;
    // A marker for the technical log: its number and its label ("" = none).
    using MarkFn = void (*)(uint8_t seq, const char* label);

    void begin(HubQuiz* quiz, const HubGroups* groups, MarkFn mark) {
        _quiz = quiz;
        _groups = groups;
        _mark = mark;
    }

    // Corrections of an earlier round (HubGame); false: the hub has no such
    // round or it does not take them.
    struct Corrections {
        bool (*rights)(uint16_t round, uint8_t mask, uint32_t now);
        bool (*verdict)(uint16_t round, uint16_t n, Verdict verdict, uint32_t now);
        bool (*strike)(uint16_t round, bool on, uint32_t now);
    };
    void setCorrections(const Corrections& c) { _corr = c; }

    Scope scope(const char* ns) const override {
        return strcmp(ns, "hub") == 0 ? Scope::Bridge : Scope::None;
    }
    const char* names() const override { return "hub"; }
    void addSpaces(JsonObject spaces) override { spaces["hub"] = kVersion; }
    // "settings": `hub settings` and `hub setting` (2026-12-10); "poll":
    // `hub round` (2026-12-17); "corrections": `hub correct` and `hub
    // strike`; "mark": `hub mark` (2026-12-21); "flow": the client's Ablauf
    // (2026-12-22).
    void addCaps(JsonArray caps) override {
        caps.add("settings");
        caps.add("poll");
        caps.add("corrections");
        caps.add("mark");
        caps.add("fit");
        caps.add("flow");
    }
    // A new client publishes its own settings.
    void onHello() override {
        _groupSent = false;
        _pollRound = 0;
        _clearSettings();
        _cards.desk().reset();
    }

    // From the loop: the link's state (a closed link takes the client's
    // settings and its Ablauf off the screen) and what the client did not
    // answer.
    void tick(bool linkUp, uint32_t now) {
        if (_linkUp && !linkUp) {
            _clearSettings();
            _cards.desk().reset();
        }
        _linkUp = linkUp;
        _set.expire(now);
        _cards.desk().tick(now);
    }

    // The client's Ablauf, and the taps on it.
    CardsDesk& cards() { return _cards.desk(); }

    // The settings for the screen; nullptr while no client published any.
    const HubSettings* settings() const { return _set.on ? &_set : nullptr; }

    // A value picked at the hub (HubCmd Setting) for setting i of the list
    // of generation gen; goes to the client with the next flush.
    void pickSetting(uint8_t i, uint16_t gen, int16_t value, uint32_t now) {
        if (!_set.on || gen != _set.gen || !_set.pick(i, value, now)) return;
        _tell |= (uint16_t)(1u << i);
    }

    // The `hub group` line after hello and whenever the group changes; a
    // `hub setting` line for each value picked at the hub.
    void flushTable(Link& link, uint32_t now) override {
        (void)now;
        uint16_t gen = _groups ? _groups->generation() : 0;
        if (!_groupSent || gen != _sentGen) {
            char line[96];
            int len = _groupLine(line, sizeof(line), ReqId{});
            if (len <= 0 || len >= (int)sizeof(line) || !link.writeNow(line, (size_t)len)) return;
            _groupSent = true;
            _sentGen = gen;
        }
        for (uint8_t i = 0; i < _set.count && _tell; i++) {
            if (!(_tell & (1u << i))) continue;
            char line[96];
            int len = snprintf(line, sizeof(line),
                               "{\"ns\":\"hub\",\"ev\":\"setting\",\"key\":\"%s\",\"value\":%d}\n",
                               _set.item[i].key, _set.shown(i));
            if (len <= 0 || len >= (int)sizeof(line) || !link.writeNow(line, (size_t)len)) return;
            _tell = (uint16_t)(_tell & ~(1u << i));
        }
        _cards.flush(link);
    }

    void command(Link& link, const char* ns, const char* cmd, JsonObjectConst o, const ReqId& id,
                 uint32_t now) override {
        (void)ns;
        if (strcmp(cmd, "question") == 0) return _question(link, o, id);
        if (strcmp(cmd, "correct") == 0) return _correct(link, o, id, now);
        if (strcmp(cmd, "strike") == 0) return _strike(link, o, id, now);
        if (strcmp(cmd, "round") == 0) return _roundCmd(link, o, id);
        if (strcmp(cmd, "settings") == 0) return _settings(link, o, id);
        if (strcmp(cmd, "setting") == 0) return _setting(link, o, id);
        if (strcmp(cmd, "mark") == 0) return _markCmd(link, o, id);
        if (_cards.command(link, cmd, o, id, now)) return;
        if (strcmp(cmd, "group") == 0) {
            char line[112];
            int len = _groupLine(line, sizeof(line), id);
            if (len > 0 && len < (int)sizeof(line)) link.emitLine(line, len);
            return;
        }
        link.error(id, "unknown_cmd", "hub", cmd, nullptr,
                   "question, round, group, settings, setting, flow, choices, card, text, "
                   "correct, strike or mark");
    }

    // The question the console sent for round `round`, nullptr = none.
    const QuizQuestion* question(uint16_t round) const {
        return round && round == _round ? &_q : nullptr;
    }

    // The console said round `round` is an Abstimmung (`hub round`).
    bool poll(uint16_t round) const { return round && round == _pollRound; }

   private:
    HubQuiz* _quiz = nullptr;
    const HubGroups* _groups = nullptr;
    MarkFn _mark = nullptr;
    bool _groupSent = false;
    uint16_t _sentGen = 0;
    uint16_t _round = 0;
    QuizQuestion _q = {};
    uint16_t _pollRound = 0;  // the round the console called an Abstimmung
    HubSettings _set;
    HubCardsLink _cards;
    uint16_t _tell = 0;  // settings picked at the hub, bit i = item i
    bool _linkUp = false;
    Corrections _corr = {};

    void _clearSettings() {
        _set.clear();
        _tell = 0;
    }

    int _groupLine(char* out, size_t size, const ReqId& id) const {
        char idPart[32] = "";
        if (id.kind == ReqId::Kind::Num)
            snprintf(idPart, sizeof(idPart), ",\"id\":%lld", (long long)id.num);
        else if (id.kind == ReqId::Kind::Str)
            snprintf(idPart, sizeof(idPart), ",\"id\":\"%s\"", id.str);
        const char* g = _groups ? _groups->current() : "";
        if (!g[0])
            return snprintf(out, size, "{\"ns\":\"hub\",\"ev\":\"group\"%s,\"name\":null}\n",
                            idPart);
        // Folder names carry no quote or backslash on FAT; skip any such group.
        if (strpbrk(g, "\"\\")) return 0;
        return snprintf(out, size, "{\"ns\":\"hub\",\"ev\":\"group\"%s,\"name\":\"%s\"}\n", idPart,
                        g);
    }

    // s into out, cut at a character boundary when it is longer.
    static void _cut(const char* s, char* out, size_t size) {
        size_t n = strlen(s);
        if (n >= size) {
            n = size - 1;
            while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
        }
        memcpy(out, s, n);
        out[n] = 0;
    }

    // A text field into out, cut to fit (the hub only logs it); the qid
    // must fit as it is (cut = false).
    static bool _text(JsonObjectConst o, const char* key, char* out, size_t size, bool required,
                      bool cut = true) {
        JsonVariantConst v = o[key];
        out[0] = 0;
        if (v.isUnbound() || v.isNull()) return !required;
        const char* s = v.as<const char*>();
        if (!v.is<const char*>() || !s || (required && !s[0])) return false;
        if (!cut && strlen(s) >= size) return false;
        _cut(s, out, size);
        return true;
    }

    void _question(Link& link, JsonObjectConst o, const ReqId& id) {
        long long round;
        if (Link::intField(o, "round", 1, 65535, round) != Link::Field::Ok)
            return link.error(id, "bad_field", "hub", "question", "round",
                              "round must be an integer 1-65535");
        QuizQuestion q = {};
        if (!_text(o, "qid", q.id, sizeof(q.id), true, false))
            return link.error(id, "bad_field", "hub", "question", "qid",
                              "qid must be a string of 1-47 bytes");
        if (!_text(o, "question", q.question, sizeof(q.question), true))
            return link.error(id, "bad_field", "hub", "question", "question",
                              "question must be a non-empty string");
        if (!_text(o, "category", q.category, sizeof(q.category), false))
            return link.error(id, "bad_field", "hub", "question", "category",
                              "category must be a string");
        if (!_text(o, "solution", q.solution, sizeof(q.solution), false))
            return link.error(id, "bad_field", "hub", "question", "solution",
                              "solution must be a string");
        // Without answers: a question without options, for example an
        // estimate on a scale.
        JsonVariantConst av = o["answers"];
        JsonArrayConst a = av.as<JsonArrayConst>();
        if (!av.isUnbound() && !av.isNull() && (a.isNull() || a.size() < 2 || a.size() > 4))
            return link.error(id, "bad_field", "hub", "question", "answers",
                              "answers must be an array of 2-4 strings");
        q.count = (uint8_t)a.size();
        for (uint8_t i = 0; i < q.count; i++) {
            JsonVariantConst v = a[i];
            if (!v.is<const char*>())
                return link.error(id, "bad_field", "hub", "question", "answers",
                                  "each answer must be a string");
            _cut(v.as<const char*>(), q.answers[i], sizeof(q.answers[0]));
        }
        long long correct = 0;
        Link::Field cf = Link::intField(o, "correct", 1, q.count, correct);
        if (cf == Link::Field::Bad)
            return link.error(id, "bad_field", "hub", "question", "correct",
                              "correct must be an integer 1 to the number of answers");
        q.correct = cf == Link::Field::Ok ? (uint8_t)correct : 0;
        q.cat = 0xFF;
        uint32_t h = HubQuiz::hashId(q.id);
        bool known = _quiz && _quiz->known(h);
        if (_quiz) _quiz->markPlayed(h);
        _q = q;
        _round = (uint16_t)round;
        JsonDocument d;
        Link::head(d, "hub", "question", id);
        d["round"] = _round;
        d["known"] = known;
        link.emit(d);
    }

    // What the console's round is for the screen: poll true for an
    // Abstimmung (a choice without a right answer).
    void _roundCmd(Link& link, JsonObjectConst o, const ReqId& id) {
        long long round;
        if (Link::intField(o, "round", 1, 65535, round) != Link::Field::Ok)
            return link.error(id, "bad_field", "hub", "round", "round",
                              "round must be an integer 1-65535");
        JsonVariantConst p = o["poll"];
        if (!p.is<bool>())
            return link.error(id, "bad_field", "hub", "round", "poll",
                              "poll must be true or false");
        if (p.as<bool>())
            _pollRound = (uint16_t)round;
        else if (_pollRound == round)
            _pollRound = 0;
        JsonDocument d;
        Link::head(d, "hub", "round", id);
        d["round"] = (uint16_t)round;
        d["poll"] = p.as<bool>();
        link.emit(d);
    }

    // ── Corrections of an earlier round (#589) ───────────────────────────────
    // `correct`: its right answers (a value 1-5, a list, null for none), or
    // with n the verdict on that number in a Schnellrunde ("right", "wrong",
    // null for none).
    void _correct(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long round, n;
        if (Link::intField(o, "round", 1, 65535, round) != Link::Field::Ok)
            return link.error(id, "bad_field", "hub", "correct", "round",
                              "round must be an integer 1-65535");
        JsonDocument d;
        Link::head(d, "hub", "correct", id);
        d["round"] = (uint16_t)round;
        bool ok = false;
        const Link::Field nf = Link::intField(o, "n", 1, game::kMaxNumber, n);
        if (nf != Link::Field::Missing) {
            const JsonVariantConst v = o["verdict"];
            const char* t = v.as<const char*>();
            const bool right = t && strcmp(t, "right") == 0;
            if (nf != Link::Field::Ok)
                return link.error(id, "bad_field", "hub", "correct", "n",
                                  "n must be an integer 1-999");
            if (v.isUnbound() || (!v.isNull() && !right && (!t || strcmp(t, "wrong") != 0)))
                return link.error(id, "bad_field", "hub", "correct", "verdict",
                                  "verdict must be right, wrong or null");
            ok = _corr.verdict && _corr.verdict((uint16_t)round, (uint16_t)n,
                                                right ? Verdict::Right
                                                : t   ? Verdict::Wrong
                                                      : Verdict::Open,
                                                now);
            d["n"] = (uint16_t)n;
            d["verdict"] = v;
        } else {
            const JsonVariantConst c = o["correct"];
            const JsonArrayConst a = c.as<JsonArrayConst>();
            uint8_t mask = 0;
            bool good = !c.isUnbound();
            auto add = [&](JsonVariantConst v) {
                const int value = v.is<int>() ? v.as<int>() : 0;
                if (value < 1 || value > 5)
                    good = false;
                else
                    mask |= (uint8_t)(1u << (value - 1));
            };
            if (!a.isNull())
                for (JsonVariantConst v : a) add(v);
            else if (!c.isNull())
                add(c);
            if (!good)
                return link.error(id, "bad_field", "hub", "correct", "correct",
                                  "correct must be 1-5, a list of them or null");
            ok = _corr.rights && _corr.rights((uint16_t)round, mask, now);
            d["correct"] = c;
        }
        if (!ok) return _noRound(link, id, "correct");
        link.emit(d);
    }

    // `strike`: the round counts nowhere (on true), or counts again.
    void _strike(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        long long round;
        if (Link::intField(o, "round", 1, 65535, round) != Link::Field::Ok)
            return link.error(id, "bad_field", "hub", "strike", "round",
                              "round must be an integer 1-65535");
        const JsonVariantConst on = o["on"];
        if (!on.is<bool>())
            return link.error(id, "bad_field", "hub", "strike", "on", "on must be true or false");
        if (!_corr.strike || !_corr.strike((uint16_t)round, on.as<bool>(), now))
            return _noRound(link, id, "strike");
        JsonDocument d;
        Link::head(d, "hub", "strike", id);
        d["round"] = (uint16_t)round;
        d["on"] = on.as<bool>();
        link.emit(d);
    }

    static void _noRound(Link& link, const ReqId& id, const char* cmd) {
        link.error(id, "unknown_round", "hub", cmd, "round",
                   "the hub has no earlier round of this kind with this number, or it is struck");
    }

    // `mark`: the client's marker, by the number that its own file carries.
    void _markCmd(Link& link, JsonObjectConst o, const ReqId& id) {
        long long seq;
        if (Link::intField(o, "seq", 1, 255, seq) != Link::Field::Ok)
            return link.error(id, "bad_field", "hub", "mark", "seq",
                              "seq must be an integer 1-255");
        JsonVariantConst l = o["label"];
        char label[kMarkLabel] = "";
        if (!l.isUnbound() && (!_plain(l, label, sizeof(label)) || !_keyOk(label)))
            return link.error(id, "bad_field", "hub", "mark", "label",
                              "label must be 1-23 letters, digits, '.', '_' or '-'");
        if (_mark) _mark((uint8_t)seq, label);
        JsonDocument d;
        Link::head(d, "hub", "mark", id);
        d["seq"] = (uint8_t)seq;
        link.emit(d);
    }

    // ── Settings of the client ───────────────────────────────────────────────
    // A text of 1 to size-1 bytes, or false.
    static bool _plain(JsonVariantConst v, char* out, size_t size, bool empty = false) {
        const char* t = v.as<const char*>();
        if (!v.is<const char*>() || !t || (!empty && !t[0]) || strlen(t) >= size) return false;
        strlcpy(out, t, size);
        return true;
    }

    // A key: letters, digits, '.', '_' and '-', so it needs no escaping.
    static bool _keyOk(const char* k) {
        if (!k[0]) return false;
        for (const char* p = k; *p; p++)
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '-') return false;
        return true;
    }

    void _settingReply(Link& link, const ReqId& id, uint8_t i) {
        JsonDocument d;
        Link::head(d, "hub", "setting", id);
        d["key"] = _set.item[i].key;
        d["value"] = _set.item[i].value;
        link.emit(d);
    }

    // `settings`: a new list with this title (1-31 bytes), or none (null).
    void _settings(Link& link, JsonObjectConst o, const ReqId& id) {
        JsonVariantConst t = o["title"];
        char title[HubSettings::kTitle];
        if (t.isUnbound() || (!t.isNull() && !_plain(t, title, sizeof(title))))
            return link.error(id, "bad_field", "hub", "settings", "title",
                              "title must be a string of 1-31 bytes, or null");
        _clearSettings();
        if (!t.isNull()) {
            strlcpy(_set.title, title, sizeof(_set.title));
            _set.on = true;
        }
        JsonDocument d;
        Link::head(d, "hub", "settings", id);
        link.emit(d);
    }

    // `setting`: one setting of the list, new or changed; with only `key`
    // and `value` the value of a known one.
    void _setting(Link& link, JsonObjectConst o, const ReqId& id) {
        auto bad = [&](const char* field, const char* msg) {
            link.error(id, "bad_field", "hub", "setting", field, msg);
        };
        char key[HubSetting::kKey];
        if (!_plain(o["key"], key, sizeof(key)) || !_keyOk(key))
            return bad("key", "key must be 1-23 letters, digits, '.', '_' or '-'");
        if (!_set.on)
            return link.error(id, "no_settings", "hub", "setting", nullptr,
                              "send hub settings with a title first");
        int16_t at = _set.indexOf(key);
        long long value;
        if (o["label"].isUnbound()) {
            if (at < 0) return bad("label", "a new key needs label, type and value");
            HubSetting& s = _set.item[at];
            if (Link::intField(o, "value", -32768, 32767, value) != Link::Field::Ok ||
                HubSettings::clamp(s, value) != value)
                return bad("value", "value must be within the setting's range");
            _set.confirm((uint8_t)at, (int16_t)value);
            return _settingReply(link, id, (uint8_t)at);
        }
        if (at < 0 && _set.count >= HubSettings::kMax) return bad("key", "16 settings at most");
        HubSetting s = {};
        strlcpy(s.key, key, sizeof(s.key));
        if (!_plain(o["label"], s.label, sizeof(s.label)))
            return bad("label", "label must be a string of 1-31 bytes");
        JsonVariantConst help = o["help"];
        if (!help.isUnbound() && !_plain(help, s.help, sizeof(s.help), true))
            return bad("help", "help must be a string of 0-191 bytes");
        JsonVariantConst pin = o["pin"];
        if (!pin.isUnbound() && !pin.is<bool>()) return bad("pin", "pin must be true or false");
        s.pin = pin.is<bool>() && pin.as<bool>();
        const char* type = o["type"].as<const char*>();
        if (!type) return bad("type", "type must be switch, number or choice");
        if (strcmp(type, "switch") == 0) {
            s.type = HubSetting::Type::Switch;
        } else if (strcmp(type, "number") == 0) {
            s.type = HubSetting::Type::Number;
            long long lo, hi, step = 1;
            if (Link::intField(o, "min", -32768, 32767, lo) != Link::Field::Ok ||
                Link::intField(o, "max", -32768, 32767, hi) != Link::Field::Ok || lo >= hi)
                return bad("max", "min and max must be integers with min < max");
            Link::Field sf = Link::intField(o, "step", 1, hi - lo, step);
            if (sf == Link::Field::Bad || sf == Link::Field::Null)
                return bad("step", "step must be 1 to max - min");
            s.min = (int16_t)lo;
            s.max = (int16_t)hi;
            s.step = (int16_t)step;
            JsonVariantConst u = o["unit"];
            if (!u.isUnbound() && !_plain(u, s.unit, sizeof(s.unit), true))
                return bad("unit", "unit must be a string of 0-7 bytes");
        } else if (strcmp(type, "choice") == 0) {
            s.type = HubSetting::Type::Choice;
            JsonArrayConst a = o["options"].as<JsonArrayConst>();
            if (a.isNull() || a.size() < 2 || a.size() > HubSetting::kOptions)
                return bad("options", "options must list 2-16 strings");
            for (JsonVariantConst v : a)
                if (!_plain(v, s.options[s.optCount++], HubSetting::kOption))
                    return bad("options", "each option must be a string of 1-15 bytes");
        } else {
            return bad("type", "type must be switch, number or choice");
        }
        if (Link::intField(o, "value", -32768, 32767, value) != Link::Field::Ok ||
            HubSettings::clamp(s, value) != value)
            return bad("value", "value must be within the setting's range");
        s.value = (int16_t)value;
        if (at < 0) at = _set.count++;
        _set.item[at] = s;
        _tell = (uint16_t)(_tell & ~(1u << at));
        _set.gen++;
        _settingReply(link, id, (uint8_t)at);
    }
};

}  // namespace display
