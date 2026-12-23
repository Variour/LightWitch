#pragma once
#include <stdint.h>
#include <string.h>

#include "../fleet/FleetFrames.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#endif

// The buzzers' event memory as the hub gets it (LightWitch #602): puts the
// FleetTrace parts of an answer together, for the technical log (each answer
// once, HubTechLog) and the sheet Ereignisse of a device. It keeps the
// answers of the last kAnswers devices; about 11 KB, PSRAM (makeLarge()).
// Plain C++ besides the lock: the loop task writes, the UI task reads.
namespace display {

class HubTrace {
   public:
    static constexpr uint8_t kAnswers = 6;
    static constexpr uint8_t kParts = 8;           // more than kTraceEntries need
    static constexpr uint32_t kPartWaitMs = 4000;  // no new part for this long: the answer is over
    static constexpr uint32_t kAskWaitMs = 8000;   // no answer after this
    static constexpr uint32_t kSameMs = 15000;     // the parts of one answer lie closer together

    struct Answer {
        bool used;
        bool logged;
        uint8_t mac[6];
        uint16_t number;
        uint8_t id;
        uint8_t mark;  // running number of its help mark, 0 = fetched
        uint8_t parts;
        uint8_t got;  // bit per part
        uint32_t firstAt, lastAt;
        // Now in the entries' time, and the hub's millis() at that moment.
        uint32_t devNow, devNowAt;
        uint8_t count[kParts];
        fleet::TraceEntry e[kParts][fleet::kTracePartEntries];
        bool crash;
        uint32_t crashAt, crashPc;
        char reason[48];
        uint8_t depth;
        uint32_t bt[fleet::kTraceCrashDepth];

        bool complete() const { return got == (uint8_t)((1u << parts) - 1); }
        bool over(uint32_t now) const { return complete() || now - lastAt >= kPartWaitMs; }
        // How long ago an entry was, in 0.1 s.
        uint32_t ageDs(uint32_t at, uint32_t now) const {
            return fleet::traceAge(devNow, at) + (now - devNowAt) / 100;
        }
        uint16_t entries() const {
            uint16_t n = 0;
            for (uint8_t p = 0; p < parts; p++) n += count[p];
            return n;
        }
        // Entry i, oldest first; nullptr past the end.
        const fleet::TraceEntry* entry(uint16_t i) const {
            for (uint8_t p = 0; p < parts; p++) {
                if (i < count[p]) return &e[p][i];
                i -= count[p];
            }
            return nullptr;
        }
    };

    // The user asked for the events of this device (HubDevOp::Trace).
    void ask(const uint8_t* mac, uint32_t now) {
        Guard g(*this);
        memcpy(_askMac, mac, 6);
        _askAt = now;
        _asked = true;
    }

    void onPart(const uint8_t* mac, const fleet::FleetTraceMsg& m, uint32_t now) {
        if (m.parts == 0 || m.parts > kParts || m.part >= m.parts) return;
        Guard g(*this);
        Answer* a = nullptr;
        for (Answer& x : _a)
            if (x.used && memcmp(x.mac, mac, 6) == 0 && x.id == m.id && x.parts == m.parts &&
                x.mark == m.mark && now - x.lastAt < kSameMs)
                a = &x;
        if (!a) {
            a = &_slot(mac, now);
            memset(a, 0, sizeof(*a));
            a->used = true;
            memcpy(a->mac, mac, 6);
            a->number = m.number;
            a->id = m.id;
            a->mark = m.mark;
            a->parts = m.parts;
            a->firstAt = now;
        }
        a->lastAt = now;
        a->devNow = m.now;
        a->devNowAt = now;
        if (a->got & 1u << m.part) return;  // the second pass
        a->got |= (uint8_t)(1u << m.part);
        if (m.flags & fleet::kTraceCrash) {
            a->crash = true;
            a->crashAt = m.crash.at;
            a->crashPc = m.crash.pc;
            memcpy(a->reason, m.crash.reason, sizeof(a->reason));
            a->reason[sizeof(a->reason) - 1] = 0;
            a->depth = m.count;
            memcpy(a->bt, m.crash.bt, sizeof(a->bt));
        } else {
            a->count[m.part] = m.count;
            memcpy(a->e[m.part], m.e, m.count * sizeof(fleet::TraceEntry));
        }
    }

    // ── For the technical log (loop task) ───────────────────────────────────
    // The next answer to write, nullptr when there is none; logged() when it
    // is written. Its slot stays until then.
    const Answer* toLog(uint32_t now) const {
        const Answer* best = nullptr;
        for (const Answer& x : _a)
            if (x.used && !x.logged && x.over(now) &&
                (!best || (int32_t)(x.firstAt - best->firstAt) < 0))
                best = &x;
        return best;
    }
    void logged(const Answer* a) {
        Guard g(*this);
        _a[a - _a].logged = true;
    }

    // Answer i, i < kAnswers, for Diagnose speichern (loop task); nullptr
    // when there is none.
    const Answer* answer(uint8_t i) const { return i < kAnswers && _a[i].used ? &_a[i] : nullptr; }

    // ── For the sheet Ereignisse (UI task) ──────────────────────────────────
    enum class State : uint8_t {
        None,    // not asked yet
        Asked,   // waits for the first part
        Coming,  // parts arrive
        Here,    // all of it
        Partly,  // over with parts missing
        Silent,  // no answer
    };
    struct Line {
        fleet::TraceEntry e;
        uint32_t ageDs;
    };
    struct Page {
        State state = State::None;
        uint16_t total = 0;    // entries there
        uint32_t ageDs = 0;    // how old the answer is
        uint8_t count = 0;     // lines filled
        char reason[48] = "";  // of the last panic, "" without one
        uint32_t crashAt = 0;
    };
    // The entries of a device from its newest answer, newest first, from
    // line `from` on.
    Page page(const uint8_t* mac, uint16_t from, Line* out, uint8_t max, uint32_t now) const {
        Guard g(*this);
        Page p;
        const Answer* a = nullptr;
        for (const Answer& x : _a)
            if (x.used && memcmp(x.mac, mac, 6) == 0 &&
                (!a || (int32_t)(x.firstAt - a->firstAt) > 0))
                a = &x;
        const bool asked = _asked && memcmp(_askMac, mac, 6) == 0;
        if (asked && (!a || (int32_t)(a->lastAt - _askAt) < 0))
            p.state = now - _askAt < kAskWaitMs ? State::Asked : State::Silent;
        else if (a)
            p.state = a->complete() ? State::Here : a->over(now) ? State::Partly : State::Coming;
        if (!a) return p;
        p.total = a->entries();
        p.ageDs = (now - a->firstAt) / 100;
        if (a->crash) {
            memcpy(p.reason, a->reason, sizeof(p.reason));
            p.crashAt = a->crashAt;
        }
        for (uint16_t i = from; i < p.total && p.count < max; i++) {
            const fleet::TraceEntry* e = a->entry((uint16_t)(p.total - 1 - i));
            out[p.count++] = Line{*e, a->ageDs(e->at(), now)};
        }
        return p;
    }

   private:
    Answer _a[kAnswers] = {};
    bool _asked = false;
    uint8_t _askMac[6] = {};
    uint32_t _askAt = 0;

    // The slot for a new answer: the device's last one or the oldest, those
    // not logged yet last.
    Answer& _slot(const uint8_t* mac, uint32_t now) {
        Answer* best = nullptr;
        uint32_t bestScore = 0;
        for (Answer& x : _a) {
            uint32_t age = now - x.lastAt;
            if (age > 0x0FFFFFFF) age = 0x0FFFFFFF;
            uint32_t score = !x.used ? 0xFFFFFFFF
                                     : (x.logged ? 0x40000000 : 0) +
                                           (memcmp(x.mac, mac, 6) == 0 ? 0x20000000 : 0) + age;
            if (!best || score > bestScore) {
                best = &x;
                bestScore = score;
            }
        }
        return *best;
    }

#if defined(ESP_PLATFORM)
    mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    struct Guard {
        const HubTrace& t;
        explicit Guard(const HubTrace& h) : t(h) { portENTER_CRITICAL(&t._mux); }
        ~Guard() { portEXIT_CRITICAL(&t._mux); }
    };
#else
    struct Guard {
        explicit Guard(const HubTrace&) {}
    };
#endif
};

}  // namespace display
