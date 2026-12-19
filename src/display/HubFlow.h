// Regie's flow (HubView::plan): the steps in order with each card's own
// Zeit, Anonym and Auflösung (owner, 2026-12-19). A field a card leaves at
// "wie vorher" takes what the settings line has when the card starts; a
// field set on the card becomes the settings line's value at its start.
//
// Host-testable: no Arduino, no display (test/host/hub_flow_test.cpp).
#pragma once

#include <stdint.h>
#include <string.h>

namespace display {

// A card's settings in one byte; 0 in a field = wie vorher.
//   bits 0-1 Anonym:    1 Sichtbar, 2 Anonym, 3 Hardware-anonym (anonLevel + 1)
//   bits 2-4 Zeit:      timeIdx + 1 (1 ohne, 2 15 s, 3 30 s, 4 60 s)
//   bits 5-6 Auflösung: 1 An alle, 2 Nur am Hub
struct PlanSet {
    static constexpr uint8_t kAnon = 1, kTime = 2, kReveal = 4;  // fields, as bits

    static uint8_t anon(uint8_t s) { return (uint8_t)(s & 0x03); }
    static uint8_t time(uint8_t s) { return (uint8_t)((s >> 2) & 0x07); }
    static uint8_t reveal(uint8_t s) { return (uint8_t)((s >> 5) & 0x03); }
    static uint8_t make(uint8_t anon, uint8_t time, uint8_t reveal) {
        return (uint8_t)((anon & 0x03) | ((time & 0x07) << 2) | ((reveal & 0x03) << 5));
    }
    // The fields set on the card, as kAnon | kTime | kReveal.
    static uint8_t fields(uint8_t s) {
        return (uint8_t)((anon(s) ? kAnon : 0) | (time(s) ? kTime : 0) | (reveal(s) ? kReveal : 0));
    }
    // Whether the byte names only values the settings line has (timeIdx
    // below `times`).
    static bool valid(uint8_t s, uint8_t times) {
        return (s & 0x80) == 0 && time(s) <= times && reveal(s) <= 2;
    }
    // The card starts: its set fields become the settings line's values.
    // Returns the fields whose value changed (for the highlight).
    static uint8_t apply(uint8_t s, uint8_t& anonLevel, uint8_t& timeIdx, bool& share) {
        uint8_t changed = 0;
        if (anon(s) && anonLevel != anon(s) - 1) {
            anonLevel = (uint8_t)(anon(s) - 1);
            changed |= kAnon;
        }
        if (time(s) && timeIdx != time(s) - 1) {
            timeIdx = (uint8_t)(time(s) - 1);
            changed |= kTime;
        }
        if (reveal(s) && share != (reveal(s) == 1)) {
            share = reveal(s) == 1;
            changed |= kReveal;
        }
        return changed;
    }
};

// HubCmd PlanAdd's b: bit 0 as the next step, bits 1-4 one more than the
// place to put the step at (Rückgängig after Entfernen, owner, 2026-12-19),
// bits 8-15 the card's settings.
struct PlanAddArg {
    static uint16_t make(uint8_t set, bool front, uint8_t at = 0xFF) {
        return (uint16_t)((uint16_t)set << 8 | (at < 15 ? (at + 1) << 1 : 0) | (front ? 1 : 0));
    }
    static uint8_t set(uint16_t b) { return (uint8_t)(b >> 8); }
    static bool front(uint16_t b) { return (b & 1) != 0; }
    // The place, 0xFF: none (the end, or the front).
    static uint8_t at(uint16_t b) {
        const uint8_t a = (uint8_t)((b >> 1) & 0x0F);
        return a ? (uint8_t)(a - 1) : 0xFF;
    }
};

// The steps of the flow and their settings.
template <uint8_t N>
struct Flow {
    uint8_t step[N] = {};
    uint8_t set[N] = {};
    uint8_t count = 0;

    // Into the flow: at the end, or as the next step (front).
    bool add(uint8_t s, uint8_t st, bool front) { return insert(front ? 0 : count, s, st); }
    // Into the flow at place i (at most the end).
    bool insert(uint8_t i, uint8_t s, uint8_t st) {
        if (count >= N) return false;
        if (i > count) i = count;
        memmove(step + i + 1, step + i, count - i);
        memmove(set + i + 1, set + i, count - i);
        step[i] = s;
        set[i] = st;
        count++;
        return true;
    }
    // HubCmd PlanAdd (PlanAddArg).
    bool add(uint8_t s, uint16_t b) {
        const uint8_t at = PlanAddArg::at(b);
        return at != 0xFF ? insert(at, s, PlanAddArg::set(b))
                          : add(s, PlanAddArg::set(b), PlanAddArg::front(b));
    }
    // how: 0 earlier, 1 later, 2 out of the flow, 3 to the front (Als
    // Nächstes). Returns where the step stands now (N when out or refused).
    uint8_t move(uint8_t i, uint8_t how) {
        if (i >= count) return N;
        if (how == 2) {
            memmove(step + i, step + i + 1, count - i - 1);
            memmove(set + i, set + i + 1, count - i - 1);
            count--;
            return N;
        }
        if (how == 3) {
            const uint8_t s = step[i], st = set[i];
            memmove(step + 1, step, i);
            memmove(set + 1, set, i);
            step[0] = s;
            set[0] = st;
            return 0;
        }
        if (how > 3) return N;
        const uint8_t j = how == 0 ? (uint8_t)(i - 1) : (uint8_t)(i + 1);
        if ((how == 0 && i == 0) || j >= count) return i;
        _swap(i, j);
        return j;
    }
    // Ändern: the card takes another step and settings in its place.
    bool edit(uint8_t i, uint8_t s, uint8_t st) {
        if (i >= count) return false;
        step[i] = s;
        set[i] = st;
        return true;
    }
    // The first step leaves the flow.
    bool pop(uint8_t& s, uint8_t& st) {
        if (!count) return false;
        s = step[0];
        st = set[0];
        move(0, 2);
        return true;
    }
    // Presenter Right: the next step to the end; Left: the last to the front.
    void turn(bool skip) {
        if (count < 2) return;
        if (skip) {
            const uint8_t s = step[0], st = set[0];
            move(0, 2);
            add(s, st, false);
        } else {
            move((uint8_t)(count - 1), 3);
        }
    }

   private:
    void _swap(uint8_t i, uint8_t j) {
        uint8_t t = step[i];
        step[i] = step[j];
        step[j] = t;
        t = set[i];
        set[i] = set[j];
        set[j] = t;
    }
};

}  // namespace display
