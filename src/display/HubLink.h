#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

#include "../game/Link.h"
#include "HubGroups.h"
#include "HubQuiz.h"
#include "HubView.h"

namespace display {

// The hub's own link namespace `hub` (owner, 2026-12-07): the console tells
// the hub which catalog question a round asks, so the hub logs it with the
// session and counts it as played in the group picked at the hub (the same
// list the hub's quiz mode draws from). `group` tells the console that group.
// See docs/usb-link.md, "The hub namespace".
class HubLink : public game::Link::Extension {
   public:
    using Link = game::Link;
    using ReqId = game::ReqId;
    static constexpr uint8_t kVersion = 0;

    void begin(HubQuiz* quiz, const HubGroups* groups) {
        _quiz = quiz;
        _groups = groups;
    }

    Scope scope(const char* ns) const override {
        return strcmp(ns, "hub") == 0 ? Scope::Bridge : Scope::None;
    }
    const char* names() const override { return "hub"; }
    void addSpaces(JsonObject spaces) override { spaces["hub"] = kVersion; }
    void onHello() override { _groupSent = false; }

    // The `hub group` line after hello and whenever the group changes.
    void flushTable(Link& link, uint32_t now) override {
        (void)now;
        uint16_t gen = _groups ? _groups->generation() : 0;
        if (_groupSent && gen == _sentGen) return;
        char line[96];
        int len = _groupLine(line, sizeof(line), ReqId{});
        if (len <= 0 || len >= (int)sizeof(line) || !link.writeNow(line, (size_t)len)) return;
        _groupSent = true;
        _sentGen = gen;
    }

    void command(Link& link, const char* ns, const char* cmd, JsonObjectConst o, const ReqId& id,
                 uint32_t now) override {
        (void)ns;
        (void)now;
        if (strcmp(cmd, "question") == 0) return _question(link, o, id);
        if (strcmp(cmd, "group") == 0) {
            char line[112];
            int len = _groupLine(line, sizeof(line), id);
            if (len > 0 && len < (int)sizeof(line)) link.emitLine(line, len);
            return;
        }
        link.error(id, "unknown_cmd", "hub", cmd, nullptr, "question or group");
    }

    // The question the console sent for round `round`, nullptr = none.
    const QuizQuestion* question(uint16_t round) const {
        return round && round == _round ? &_q : nullptr;
    }

   private:
    HubQuiz* _quiz = nullptr;
    const HubGroups* _groups = nullptr;
    bool _groupSent = false;
    uint16_t _sentGen = 0;
    uint16_t _round = 0;
    QuizQuestion _q = {};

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
};

}  // namespace display
