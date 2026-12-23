#pragma once
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

#include "../game/Link.h"
#include "HubCards.h"

namespace display {

// The lines of the client's Ablauf on the USB link (#593, docs/usb-link.md
// "The client's Ablauf"): `hub flow`, `hub choices`, `hub card` and `hub text`
// into the desk, the taps out of it as `hub flow` without an id. A line with
// a field out of its limits changes nothing.
//
// Host-testable (test/host/hub_cards_test.cpp).
class HubCardsLink {
   public:
    using Link = game::Link;
    using ReqId = game::ReqId;

    CardsDesk& desk() { return _desk; }
    const CardsDesk& desk() const { return _desk; }

    // Takes a command of the namespace `hub`; false: it is none of these.
    bool command(Link& link, const char* cmd, JsonObjectConst o, const ReqId& id, uint32_t now) {
        const char* field = nullptr;
        if (strcmp(cmd, "flow") == 0)
            field = _flow(o, now);
        else if (strcmp(cmd, "choices") == 0)
            field = _choices(o, now);
        else if (strcmp(cmd, "card") == 0)
            field = _card(o, now);
        else if (strcmp(cmd, "text") == 0)
            field = _text(o);
        else
            return false;
        if (field == kUnknown) {
            link.error(id, "unknown_card", "hub", cmd, "key", "no card with this key in hub flow");
            return true;
        }
        if (field) {
            char msg[48];
            snprintf(msg, sizeof(msg), "%s is missing or out of its limits", field);
            link.error(id, "bad_field", "hub", cmd, field, msg);
            return true;
        }
        JsonDocument d;
        Link::head(d, "hub", cmd, id);
        if (!o["key"].isUnbound()) d["key"] = o["key"];
        link.emit(d);
        return true;
    }

    // The taps made since the last call, one line each, while they fit.
    void flush(Link& link) {
        while (const CardsDesk::Tap* t = _desk.next()) {
            JsonDocument d;
            d["ns"] = "hub";
            d["ev"] = "flow";
            d["seq"] = t->seq;
            d["do"] = kCardDoName[(uint8_t)t->tap.act];
            if (t->tap.key) d["key"] = t->tap.key;
            if (t->tap.act == CardDo::Add) d["what"] = kCardAddName[(uint8_t)t->tap.what];
            if (t->tap.value != CardTap::kNoValue) d["value"] = t->tap.value;
            if (t->tap.placed) d["after"] = t->tap.after;
            d["src"] = t->from ? "tutor" : "hub";
            d["name"] = (const char*)t->name;
            char line[192];
            size_t len = serializeJson(d, line, sizeof(line) - 1);
            if (!len || len >= sizeof(line) - 1) return _desk.told(t->seq);
            line[len++] = '\n';
            if (!link.writeNow(line, len)) return;
            _desk.told(t->seq);
        }
    }

   private:
    CardsDesk _desk;
    // In place of the name of a field: `card` for a key that is not in the list.
    static constexpr const char* kUnknown = "";

    // A text of lo to size-1 bytes into out; a control character becomes a
    // space.
    static bool _str(JsonVariantConst v, char* out, size_t size, size_t lo) {
        const char* t = v.as<const char*>();
        if (!v.is<const char*>() || !t) return false;
        const size_t n = strlen(t);
        if (n < lo || n >= size) return false;
        memset(out, 0, size);
        for (size_t i = 0; i < n; i++) out[i] = (uint8_t)t[i] < 0x20 ? ' ' : t[i];
        return true;
    }
    // The same for a field that may be missing.
    static bool _opt(JsonVariantConst v, char* out, size_t size, size_t lo) {
        out[0] = 0;
        return v.isUnbound() || _str(v, out, size, lo);
    }
    static bool _flag(JsonVariantConst v, bool& out) {
        out = false;
        if (v.isUnbound()) return true;
        if (!v.is<bool>()) return false;
        out = v.as<bool>();
        return true;
    }
    static bool _int(JsonVariantConst v, int lo, int hi, uint8_t& out) {
        if (v.is<bool>() || !v.is<int>()) return false;
        const int n = v.as<int>();
        if (n < lo || n > hi) return false;
        out = (uint8_t)n;
        return true;
    }

    const char* _flow(JsonObjectConst o, uint32_t now) {
        long long seq = 0;
        const Link::Field sf = Link::intField(o, "seq", 1, 65535, seq);
        if (sf == Link::Field::Bad || sf == Link::Field::Null) return "seq";
        char note[HubCards::kNote];
        if (!_opt(o["note"], note, sizeof(note), 1)) return "note";
        const JsonVariantConst t = o["title"];
        if (t.isUnbound()) return "title";
        if (t.isNull()) {
            _desk.on(false, now);
            return nullptr;
        }
        char title[HubCards::kTitle], undo[HubCards::kUndo], why[HubCards::kNote];
        if (!_str(t, title, sizeof(title), 1)) return "title";
        const JsonArrayConst a = o["keys"].as<JsonArrayConst>();
        if (a.isNull() || a.size() > HubCards::kMax) return "keys";
        uint8_t keys[HubCards::kMax], n = 0;
        for (JsonVariantConst v : a) {
            if (!_int(v, 1, 255, keys[n]) || memchr(keys, keys[n], n)) return "keys";
            n++;
        }
        uint8_t more = 0;
        if (!o["more"].isUnbound() && !_int(o["more"], 0, 255, more)) return "more";
        bool add, free;
        if (!_flag(o["add"], add)) return "add";
        if (!_flag(o["free"], free)) return "free";
        if (!_opt(o["undo"], undo, sizeof(undo), 1)) return "undo";
        if (!_opt(o["why"], why, sizeof(why), 1)) return "why";
        _desk.on(true, now);
        HubCards& l = _desk.edit();
        memcpy(l.title, title, sizeof(title));
        memcpy(l.undo, undo, sizeof(undo));
        memcpy(l.why, why, sizeof(why));
        l.order(keys, n);
        l.more = more;
        l.add = add;
        l.free = free;
        if (seq) _desk.answer((uint16_t)seq, note, now);
        return nullptr;
    }

    const char* _choices(JsonObjectConst o, uint32_t now) {
        const char* of = o["of"].as<const char*>();
        uint8_t l = 0;
        while (of && l < kCardLists && strcmp(of, kCardListName[l]) != 0) l++;
        if (!of || l >= kCardLists) return "of";
        uint8_t from, n;
        if (!_int(o["n"], 0, CardChoices::kMax, n)) return "n";
        CardChoices& c = _desk.edit().list[l];
        // A part follows the one before; with 0 the list starts anew.
        if (!_int(o["from"], 0, CardChoices::kMax, from) || (from && from != c.have)) return "from";
        const JsonArrayConst a = o["labels"].as<JsonArrayConst>();
        if (a.isNull() || from + a.size() > n) return "labels";
        char label[CardChoices::kLabel];
        for (JsonVariantConst v : a)
            if (!_str(v, label, sizeof(label), 1)) return "labels";
        c.n = n;
        c.have = from;
        for (JsonVariantConst v : a) _str(v, c.label[c.have++], CardChoices::kLabel, 1);
        _desk.changed(now);
        return nullptr;
    }

    const char* _card(JsonObjectConst o, uint32_t now) {
        HubCard c;
        if (!_int(o["key"], 1, 255, c.key)) return "key";
        const uint8_t at = _desk.edit().find(c.key);
        if (at >= HubCards::kMax) return kUnknown;
        const char* kind = o["kind"].as<const char*>();
        if (!kind) return "kind";
        static const char* const kKind[HubCard::kKinds] = {"question", "game", "standings", "break",
                                                           "step"};
        // One of a later client shows as a step.
        for (uint8_t i = 0; i < HubCard::kKinds; i++)
            if (strcmp(kind, kKind[i]) == 0) c.kind = (HubCard::Kind)i;
        if (!_str(o["title"], c.title, sizeof(c.title), 1)) return "title";
        if (!_opt(o["line"], c.line, sizeof(c.line), 0)) return "line";
        bool now1, locked, after;
        if (!_flag(o["now"], now1)) return "now";
        if (!_flag(o["locked"], locked)) return "locked";
        if (!_flag(o["after"], after)) return "after";
        c.flags = (uint8_t)((now1 ? HubCard::kNow : 0) | (locked ? HubCard::kLocked : 0) |
                            (after ? HubCard::kAfter : 0));
        if (!o["can"].isUnbound()) {
            const JsonArrayConst a = o["can"].as<JsonArrayConst>();
            if (a.isNull()) return "can";
            for (JsonVariantConst v : a) {
                const char* w = v.as<const char*>();
                if (!w) return "can";
                for (uint8_t i = 0; i < kCardCans; i++)
                    if (strcmp(w, kCardDoName[i]) == 0) c.can |= (uint8_t)(1u << i);
            }
        }
        const int last = CardChoices::kMax - 1;
        if (!o["category"].isUnbound() && !_int(o["category"], 0, last, c.category))
            return "category";
        if (!o["style"].isUnbound() && !_int(o["style"], 0, last, c.style)) return "style";
        if (!o["styles"].isUnbound()) {
            const JsonArrayConst a = o["styles"].as<JsonArrayConst>();
            if (a.isNull()) return "styles";
            for (JsonVariantConst v : a) {
                uint8_t k;
                if (!_int(v, 0, last, k)) return "styles";
                c.styles |= 1u << k;
            }
        }
        c.here = true;
        _desk.edit().card[at] = c;
        _desk.cardChanged(c.key, now);
        return nullptr;
    }

    const char* _text(JsonObjectConst o) {
        CardText& t = _in;
        t = CardText{};
        if (!_int(o["key"], 1, 255, t.key)) return "key";
        if (!_str(o["question"], t.question, sizeof(t.question), 0)) return "question";
        const JsonArrayConst a = o["answers"].as<JsonArrayConst>();
        if (a.isNull() || a.size() > CardText::kAnswers) return "answers";
        for (JsonVariantConst v : a)
            if (!_str(v, t.answers[t.count++], CardText::kAnswer, 0)) return "answers";
        _desk.text(t);
        return nullptr;
    }
    CardText _in;  // the text line being read
};

}  // namespace display
