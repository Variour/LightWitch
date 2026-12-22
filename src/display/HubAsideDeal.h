#pragma once
#include <stdint.h>
#include <string.h>

#include "../fleet/AsideRender.h"

// Finde deine Gruppe and Farben-Crash at the hub (docs/room-games.md): who
// gets which group or colour, and which two buzzers bumped into each other.
// Pure: no radio, no clock.
namespace display {

using DealRandomFn = uint32_t (*)(uint32_t lo, uint32_t hi);

// ── Finde deine Gruppe ───────────────────────────────────────────────────────
static constexpr uint8_t kDealGroupsMin = 2, kDealGroupsMax = fleet::kAsideGroupsMax;

// n buzzers shuffled into groups 1 to `groups` whose sizes differ by one at
// most. With fewer than two for each group there are fewer groups; returns
// how many.
inline uint8_t dealGroupCount(uint8_t n, uint8_t groups) {
    if (groups > kDealGroupsMax) groups = kDealGroupsMax;
    if (groups > n / 2) groups = n / 2;
    return groups ? groups : 1;
}
inline uint8_t dealGroups(uint8_t n, uint8_t groups, DealRandomFn rnd, uint8_t* out) {
    groups = dealGroupCount(n, groups);
    for (uint8_t i = 0; i < n; i++) out[i] = (uint8_t)(1 + i % groups);
    for (uint8_t i = n; i > 1; i--) {
        const uint8_t j = (uint8_t)rnd(0, (uint32_t)(i - 1));
        const uint8_t t = out[i - 1];
        out[i - 1] = out[j];
        out[j] = t;
    }
    return groups;
}

// ── Farben-Crash: the colours ────────────────────────────────────────────────
// Every colour in play has at least two holders, so everyone has a partner.
class CrashDeal {
   public:
    static constexpr uint8_t kMax = 64;
    static constexpr uint8_t kColors = sizeof(game::kMarkColors);
    // One colour stays free for the pair that scored.
    static constexpr uint8_t kUsedMax = kColors - 1;

    static uint8_t colorsFor(uint8_t n) {
        const uint8_t k = n / 2;
        return k < 1 ? 1 : k > kUsedMax ? kUsedMax : k;
    }

    void deal(uint8_t n, DealRandomFn rnd) {
        _n = n > kMax ? kMax : n;
        const uint8_t k = colorsFor(_n), first = (uint8_t)rnd(0, kColors - 1);
        dealGroups(_n, k, rnd, _c);
        for (uint8_t i = 0; i < _n; i++) _c[i] = (uint8_t)((_c[i] - 1 + first) % kColors);
        _recount();
    }

    uint8_t count() const { return _n; }
    uint8_t color(uint8_t i) const { return _c[i]; }
    uint8_t holders(uint8_t c) const { return _count[c]; }

    // a and b scored: new colours. changed[]: everyone whose colour is another
    // now or who scored (a and b first), at most kMax; returns how many.
    uint8_t scored(uint8_t a, uint8_t b, DealRandomFn rnd, uint8_t* changed) {
        uint8_t m = 0;
        changed[m++] = a;
        changed[m++] = b;
        const uint8_t old = _c[a];
        if (_n < 4) {
            // Everyone needs everyone: one new colour for all.
            const uint8_t c = (uint8_t)((old + rnd(1, kColors - 1)) % kColors);
            for (uint8_t i = 0; i < _n; i++) {
                _c[i] = c;
                if (i != a && i != b) changed[m++] = i;
            }
            _recount();
            return m;
        }
        if (rnd(0, 1)) {
            const uint8_t t = a;
            a = b;
            b = t;
        }
        _count[old] = (uint8_t)(_count[old] - 2);
        const uint8_t used = _used(), want = colorsFor(_n);
        if (_count[old] == 1) {
            // Somebody still looks for this colour: a stays with it.
            _take(a, old);
            _take(b, _least(old, old, rnd));
        } else if (used < want) {
            // The colour is gone: b opens another one with a third buzzer.
            const uint8_t big = _most();
            _take(a, big);
            uint8_t d = (uint8_t)rnd(0, (uint32_t)(_n - 1));
            for (uint8_t i = 0; i < _n && (d == a || d == b || _c[d] != big); i++)
                d = (uint8_t)((d + 1) % _n);
            const uint8_t fresh = _free(old, rnd);
            _count[big]--;
            _take(d, fresh);
            _take(b, fresh);
            changed[m++] = d;
        } else {
            const uint8_t c = _least(old, old, rnd);
            _take(a, c);
            const uint8_t e = _least(old, c, rnd);
            _take(b, e == kNoColor ? old : e);
        }
        return m;
    }

   private:
    static constexpr uint8_t kNoColor = 0xFF;
    uint8_t _n = 0;
    uint8_t _c[kMax] = {};
    uint8_t _count[kColors] = {};

    void _recount() {
        memset(_count, 0, sizeof(_count));
        for (uint8_t i = 0; i < _n; i++) _count[_c[i]]++;
    }
    void _take(uint8_t i, uint8_t c) {
        _c[i] = c;
        _count[c]++;
    }
    uint8_t _used() const {
        uint8_t n = 0;
        for (const uint8_t c : _count) n += c ? 1 : 0;
        return n;
    }
    uint8_t _most() const {
        uint8_t best = 0;
        for (uint8_t c = 1; c < kColors; c++)
            if (_count[c] > _count[best]) best = c;
        return best;
    }
    // The colour in play with the fewest holders, neither x nor y; equal
    // ones by chance.
    uint8_t _least(uint8_t x, uint8_t y, DealRandomFn rnd) const {
        const uint8_t from = (uint8_t)rnd(0, kColors - 1);
        uint8_t best = kNoColor;
        for (uint8_t i = 0; i < kColors; i++) {
            const uint8_t c = (uint8_t)((from + i) % kColors);
            if (c == x || c == y || !_count[c]) continue;
            if (best == kNoColor || _count[c] < _count[best]) best = c;
        }
        return best;
    }
    // A colour nobody has, not the old one while there is another.
    uint8_t _free(uint8_t old, DealRandomFn rnd) const {
        const uint8_t from = (uint8_t)rnd(0, kColors - 1);
        for (uint8_t i = 0; i < kColors; i++) {
            const uint8_t c = (uint8_t)((from + i) % kColors);
            if (c != old && !_count[c]) return c;
        }
        return old;
    }
};

// ── Farben-Crash: the bumps ──────────────────────────────────────────────────
// PROVISIONAL, to be measured with real buzzers (docs/room-games.md):
// The two shocks of one bump are at most this far apart. Each buzzer sends
// the age of its shock, so no clock is shared; what is left is the poll of
// the sensor and the time a frame waits for the air.
static constexpr uint32_t kBumpWindowMs = 150;
// The other buzzer heard at least this strong: about a hand's width.
static constexpr int8_t kBumpNearDbm = -40;
// Both heard each other: worth this much against a third one beside them.
static constexpr int8_t kBumpMutualDb = 6;
// After the second shock, until the repeats with the RSSI are in.
static constexpr uint32_t kBumpSettleMs = 220;
static constexpr uint32_t kBumpForgetMs = 1200;

class BumpMatcher {
   public:
    static constexpr uint8_t kMax = 16;
    struct Bump {
        uint8_t who = 0;  // index of the player
        uint8_t seq = 0;
        uint8_t color = 0;
        uint32_t at = 0;    // of the shock, by the hub's clock
        int16_t peer = -1;  // index of the player it heard, -1 = none
        int8_t rssi = -127;
        bool used = false;  // counted
    };

    void clear() { _n = 0; }

    // One frame of a shock; the later ones of the same shock add whom the
    // buzzer heard.
    void add(uint8_t who, uint8_t seq, uint8_t color, uint32_t at, int16_t peer, int8_t rssi) {
        for (uint8_t i = 0; i < _n; i++) {
            Bump& b = _b[i];
            if (b.who != who || b.seq != seq) continue;
            // The frame that waited least tells the time best.
            if ((int32_t)(at - b.at) < 0) b.at = at;
            if (peer >= 0 && (b.peer < 0 || rssi > b.rssi)) b.peer = peer, b.rssi = rssi;
            return;
        }
        if (_n == kMax) _drop(0);
        Bump& b = _b[_n++];
        b = Bump{};
        b.who = who;
        b.seq = seq;
        b.color = color;
        b.at = at;
        b.peer = peer;
        b.rssi = peer >= 0 ? rssi : (int8_t)-127;
    }

    // The next bump that counts: the two players. Of several possible pairs
    // the one with the strongest signal first; a third person stays out.
    bool next(uint32_t now, uint8_t& a, uint8_t& b) {
        for (uint8_t i = 0; i < _n;)
            if (now - _b[i].at >= kBumpForgetMs && (int32_t)(now - _b[i].at) > 0)
                _drop(i);
            else
                i++;
        int16_t best = -1000;
        uint8_t bi = 0, bj = 0;
        for (uint8_t i = 0; i < _n; i++)
            for (uint8_t j = (uint8_t)(i + 1); j < _n; j++) {
                const int16_t s = _score(_b[i], _b[j]);
                if (s <= best) continue;
                best = s;
                bi = i, bj = j;
            }
        if (best == -1000) return false;
        const uint32_t later = (int32_t)(_b[bi].at - _b[bj].at) > 0 ? _b[bi].at : _b[bj].at;
        if ((int32_t)(now - later) < (int32_t)kBumpSettleMs) return false;
        a = _b[bi].who;
        b = _b[bj].who;
        _b[bi].used = _b[bj].used = true;
        return true;
    }

   private:
    Bump _b[kMax];
    uint8_t _n = 0;

    void _drop(uint8_t i) {
        for (; i + 1 < _n; i++) _b[i] = _b[i + 1];
        _n--;
    }
    // How strong the evidence for a pair is, -1000 = none.
    static int16_t _score(const Bump& x, const Bump& y) {
        if (x.used || y.used || x.who == y.who || x.color != y.color) return -1000;
        const int32_t apart = (int32_t)(x.at - y.at);
        if (apart > (int32_t)kBumpWindowMs || apart < -(int32_t)kBumpWindowMs) return -1000;
        const bool xy = x.peer == y.who && x.rssi >= kBumpNearDbm;
        const bool yx = y.peer == x.who && y.rssi >= kBumpNearDbm;
        if (!xy && !yx) return -1000;
        const int8_t s = !yx || (xy && x.rssi > y.rssi) ? x.rssi : y.rssi;
        return (int16_t)(s + (xy && yx ? kBumpMutualDb : 0));
    }
};

}  // namespace display
