#pragma once
#include <math.h>
#include <stdint.h>

#include "../game/GameConfig.h"
#include "../game/GameTypes.h"
#include "../game/LedEffects.h"
#include "../led/Dither.h"
#include "../led/TemporalDither.h"
#include "BrightKey.h"
#include "FleetConfig.h"
#include "FleetTypes.h"

// The fleet package's frames on the Buzzerboard's LEDs (owner's display
// sketch "Was zeigt ein Buzzer im Lademodus?"): charging, full, fault and
// update. Plain C++, no driver access. USB-C is on the top edge and the
// column runs from LED1 at the bottom to the top (Buzzerboard
// hardware/README.md, GameConfig.h "LEDs"). Owner (2026-11-09): every level
// on the score column fills from LED1 upwards.
//
// Fades (the idle breath of the own colours, the charging glow, the gateway
// pulse) run at a fine level with 8 fractional bits and are dithered by
// chain index (led/Dither.h), so at low brightness they glide instead of
// stepping (owner, 2026-11-10). The battery level carries fractions of an LED
// step on the output grid of the temporal dithering (dither::onGrid), so it
// runs as one even gradient from LED1 at every brightness (columnFine()).
namespace fleet {

using game::Rgb;

inline Rgb level(Rgb c, uint8_t lvl) { return game::scaleRgb(c, lvl); }

inline void clearFrame(Rgb* px) {
    for (uint16_t i = 0; i < game::kLedCount; i++) px[i] = Rgb{};
}

// Column LED n (0 = the USB-C end) -> chain index.
inline uint8_t columnLed(uint8_t n) {
    return (uint8_t)(game::kScoreFirst + game::kScoreCount - 1 - n);
}

// Column LED n counted from LED1 (0 = the end away from USB-C) -> chain index.
inline uint8_t columnLedFromLed1(uint8_t n) { return (uint8_t)(game::kScoreFirst + n); }

// The first count column LEDs from LED1 in c.
inline void fillColumn(Rgb* px, uint8_t count, Rgb c) {
    for (uint8_t n = 0; n < count && n < game::kScoreCount; n++) px[columnLedFromLed1(n)] = c;
}

// Column LEDs for a percentage: at least one while above 0.
inline uint8_t columnCount(uint8_t percent) {
    if (percent == 0) return 0;
    if (percent >= 100) return game::kScoreCount;
    uint8_t n = (uint8_t)(((uint16_t)percent * game::kScoreCount + 99) / 100);
    return n == 0 ? 1 : n;
}

// game::softPulse from top / 4 up to top, one cycle per period.
inline uint8_t slowPulse(uint32_t now, uint32_t period, uint8_t top) {
    return game::softPulse(now, period, (uint8_t)(top / 4), top);
}

struct ChargeView {
    Charge charge = Charge::None;
    uint8_t battery = kNoBattery;
    uint32_t fullForMs = 0;  // how long the charger has reported full
    int16_t ibatMa = 0;      // charge current, + = charging
};

// game::pulseWave from lo up to hi and back, one cycle per period, as a fine
// level (led/Dither.h).
inline uint16_t softPulse(uint32_t now, uint32_t period, uint16_t lo, uint16_t hi) {
    return (uint16_t)(lo + (uint16_t)lroundf((float)(hi - lo) * game::pulseWave(now, period)));
}

// c at the fine level lvl on chain LED led, dithered.
inline Rgb levelFine(Rgb c, uint16_t lvl, uint8_t led) {
    return {dither::channel(dither::scale(c.r, lvl), led),
            dither::channel(dither::scale(c.g, lvl), led),
            dither::channel(dither::scale(c.b, lvl), led)};
}

// A pixel with 8 fractional bits per channel (0-65280 for 0-255, Dither.h),
// for LedDriver::setPixelFine: the driver shows the fractions over time.
struct RgbFine {
    uint16_t r = 0, g = 0, b = 0;
};

// c with whole LED values as a fine pixel.
inline RgbFine whole(Rgb c) { return {dither::fine(c.r), dither::fine(c.g), dither::fine(c.b)}; }

inline void clearFrame(RgbFine* px) {
    for (uint16_t i = 0; i < game::kLedCount; i++) px[i] = RgbFine{};
}

// Level LED n (0 = the first LED of the level): red through yellow to green.
inline Rgb columnGradient(uint8_t n) {
    uint16_t t = (uint16_t)((uint32_t)n * 510 / (game::kScoreCount - 1));
    if (t <= 255) return Rgb{255, (uint8_t)t, 0};
    return Rgb{(uint8_t)(510 - t), 255, 0};
}

// Level LED n at the fine level lvl: columnGradient(n), each channel on the
// output grid (dither::onGrid), so every LED shows its colour as it is and
// along the level each channel changes in order (owner, 2026-12-08 and
// 2026-12-11).
inline RgbFine columnFine(uint8_t n, uint16_t lvl) {
    Rgb c = columnGradient(n);
    return {dither::onGrid(dither::scale(c.r, lvl)), dither::onGrid(dither::scale(c.g, lvl)), 0};
}

// From a at w = 0 to b at w = 256, each channel on the output grid.
inline RgbFine blendFine(RgbFine a, RgbFine b, uint16_t w) {
    auto ch = [&](uint16_t x, uint16_t y) {
        return dither::onGrid((uint16_t)((int32_t)x + (((int32_t)y - x) * w) / 256));
    };
    return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b)};
}

// A stage (led/Brightness.h, kBase/kActive/kHighlight) as a share of lvl,
// fine, at least min.
inline uint16_t stageLevel(uint8_t lvl, uint8_t stage, uint16_t min) {
    uint16_t v = (uint16_t)((uint32_t)dither::fine(lvl) * stage / 255);
    return v < min ? min : v;
}

// The fewest steps any view of the level shows (kLevelMinSteps), fine.
static constexpr uint16_t kLevelMin = (uint16_t)(kLevelMinSteps << 8);

// The level while not charging: kLevelBarStage of lvl, at least kLevelMin.
inline uint16_t barLevel(uint8_t lvl) { return stageLevel(lvl, kLevelBarStage, kLevelMin); }

// The charged LEDs while charging and when full: kChargeFillStage of lvl,
// at least kLevelMin.
inline uint16_t chargeFillLevel(uint8_t lvl) {
    return stageLevel(lvl, kChargeFillStage, kLevelMin);
}

// Peak of the glowing LEDs while charging: kChargeGlowStage of lvl, at
// least one step above the fill.
inline uint16_t chargeGlowLevel(uint8_t lvl) {
    return stageLevel(lvl, kChargeGlowStage, (uint16_t)(chargeFillLevel(lvl) + 256));
}

// The switched-off view: kOffLevel, at least kLevelMin.
inline uint16_t offLevel() {
    return dither::fine(kOffLevel) < kLevelMin ? kLevelMin : dither::fine(kOffLevel);
}

// Peak of its last LED while charging: kOffTipLevel, at least one step above.
inline uint16_t offTipLevel() {
    uint16_t min = (uint16_t)(offLevel() + 256);
    return dither::fine(kOffTipLevel) < min ? min : dither::fine(kOffTipLevel);
}

// Battery level on the column at barLevel(lvl), filling from LED1, red at
// LED1 to green at the USB-C end (columnFine), status dot at barLevel(lvl)
// in the colour of the level's last LED. While the battery charges
// (charging()), the level shows at chargeFillLevel(lvl) and its last
// kChargeGlowLeds LEDs glow up together to chargeGlowLevel(lvl) once per
// kTipGlowMs.
inline void renderLevel(uint8_t battery, int16_t ibatMa, uint32_t now, RgbFine* px, uint8_t lvl) {
    clearFrame(px);
    if (battery == kNoBattery) return;
    uint8_t n = columnCount(battery);
    if (n == 0) return;
    bool flows = charging(ibatMa);
    uint16_t fill = flows ? chargeFillLevel(lvl) : barLevel(lvl);
    for (uint8_t i = 0; i < n; i++) px[columnLedFromLed1(i)] = columnFine(i, fill);
    if (flows) {
        uint16_t w = softPulse(now, kTipGlowMs, 0, 256);
        uint16_t glow = chargeGlowLevel(lvl);
        uint8_t from = n > kChargeGlowLeds ? (uint8_t)(n - kChargeGlowLeds) : 0;
        for (uint8_t i = from; i < n; i++)
            px[columnLedFromLed1(i)] = blendFine(columnFine(i, fill), columnFine(i, glow), w);
    }
    px[game::kStatusDot] = columnFine(n - 1, barLevel(lvl));
}

// A running hold (owner, 2026-12-07: a hold shows at once how far it is;
// 2026-12-15: every hold): the column fills white from LED1 over needMs at
// lvl, one LED in steps of 1/256; full when heldMs reaches needMs. The rest
// stays dark.
inline void renderHold(uint32_t heldMs, uint32_t needMs, uint8_t lvl, RgbFine* px) {
    clearFrame(px);
    if (needMs == 0) return;
    if (heldMs > needMs) heldMs = needMs;
    uint32_t steps = (uint32_t)game::kScoreCount * 256u * heldMs / needMs;  // 1/256 LED
    uint16_t top = dither::fine(lvl);
    for (uint8_t i = 0; i < game::kScoreCount && steps > 0; i++) {
        uint32_t part = steps >= 256 ? 256 : steps;
        steps -= part;
        uint16_t v = (uint16_t)((uint32_t)top * part / 256u);
        px[columnLedFromLed1(i)] = {v, v, v};
    }
}

// Helligkeit stellen (owner, 2026-12-17, BrightKey.h): the column fills
// white from LED1 up to the brightness step, at the brightness itself; Hoch
// lights in its green at the step above, Runter in its red at the step below
// (the same at either end). The rest stays dark.
inline void renderBright(uint8_t level, RgbFine* px) {
    clearFrame(px);
    const uint8_t n = (uint8_t)((brightIndex(level) + 1) * game::kScoreCount / kBrightStepCount);
    const uint16_t v = dither::fine(level);
    for (uint8_t i = 0; i < n; i++) px[columnLedFromLed1(i)] = {v, v, v};
    auto key = [](game::Color c, uint8_t lvl) -> RgbFine {
        const Rgb k = game::colorRgb(c);
        const uint16_t f = dither::fine(lvl);
        return {dither::scale(k.r, f), dither::scale(k.g, f), dither::scale(k.b, f)};
    };
    px[game::kLedUp] = key(game::Color::Green, brightStep(level, 1));
    px[game::kLedDown] = key(game::Color::Red, brightStep(level, -1));
}

// The power key held toward switching off (owner, 2026-12-15: a strip that
// counts down from the outside to the middle): the whole column lights white
// at lvl and shrinks from both ends toward its middle over needMs, in steps of
// 1/256 LED; dark when heldMs reaches needMs. The rest stays dark.
inline void renderPowerOff(uint32_t heldMs, uint32_t needMs, uint8_t lvl, RgbFine* px) {
    clearFrame(px);
    if (needMs == 0 || heldMs >= needMs) return;
    const uint32_t mid = (uint32_t)game::kScoreCount * 128u;  // in 1/256 LED
    uint32_t half = mid * (needMs - heldMs) / needMs;
    uint32_t from = mid - half, to = mid + half;
    uint16_t top = dither::fine(lvl);
    for (uint8_t i = 0; i < game::kScoreCount; i++) {
        uint32_t lo = (uint32_t)i * 256u, hi = lo + 256u;
        uint32_t a = lo > from ? lo : from, b = hi < to ? hi : to;
        if (b <= a) continue;
        uint16_t v = (uint16_t)((uint32_t)top * (b - a) / 256u);
        px[columnLedFromLed1(i)] = {v, v, v};
    }
}

// LEDs switched off with a key, on USB: the level on the column at
// offLevel(), filling from LED1 towards USB-C, red at LED1 to green at the
// USB-C end (owner, 2026-11-09). While the battery charges (charging()), the
// last LED of the level pulses up to offTipLevel(). Ring and status dot stay
// dark.
inline void renderOffLevel(uint8_t battery, int16_t ibatMa, uint32_t now, RgbFine* px) {
    clearFrame(px);
    if (battery == kNoBattery) return;
    uint8_t n = columnCount(battery);
    for (uint8_t i = 0; i < n; i++) px[columnLedFromLed1(i)] = columnFine(i, offLevel());
    if (charging(ibatMa) && n > 0)
        px[columnLedFromLed1(n - 1)] =
            blendFine(columnFine(n - 1, offLevel()), columnFine(n - 1, offTipLevel()),
                      softPulse(now, kTipGlowMs, 0, 256));
}

// The own colour of column LED n (from LED1): look colour n where the
// column has kLookLeds LEDs, else the nearest in proportion (rev 2: 21).
inline Rgb lookAt(const Look& look, uint8_t n) {
    const uint8_t c = game::kScoreCount;
    uint8_t i = c >= kLookLeds ? n : (uint8_t)((n * (kLookLeds - 1) + (c - 1) / 2) / (c - 1));
    if (i >= kLookLeds) i = kLookLeds - 1;
    return Rgb{look.rgb[i][0], look.rgb[i][1], look.rgb[i][2]};
}

// A fine frame as whole LED values, dithered by chain index (Dither.h).
inline void wholeFrame(const RgbFine* f, Rgb* px) {
    for (uint16_t i = 0; i < game::kLedCount; i++)
        px[i] = {dither::channel(f[i].r, i), dither::channel(f[i].g, i),
                 dither::channel(f[i].b, i)};
}

// The calm idle breath (owner, 2026-12-09, FleetConfig.h kCalm*): a bar in
// the middle of the column, as wide as the brightness says, breathing with
// the battery's dynamics, its colours drifting at random between the
// device's own two colours. Ring, keys and status dot stay dark. It keeps
// its phase and drift between frames and follows a change of the battery
// over kCalmFollowMs, so the picture glides instead of jumping. The frame
// carries fractions of LED steps; the driver shows them over time.
class CalmBreath {
   public:
    // The first breath starts dark at now. seed: per device, so devices side
    // by side breathe and drift apart.
    void restart(uint32_t now, uint32_t seed) {
        _rng = _hash(seed ^ now) | 1u;
        _seed = _next();
        _last = now;
        _start = now;
        _off[0] = _off[1] = 0.0f;
        _begun = false;
    }

    // a: the device's colour at the column's ends, b: in its middle.
    // battery 0-100 or kNoBattery (counts as full), lvl: the brightness.
    void frame(Rgb a, Rgb b, uint8_t battery, uint8_t lvl, uint32_t now, RgbFine* px) {
        for (uint16_t i = 0; i < game::kLedCount; i++) px[i] = RgbFine{};
        float target = battery == kNoBattery ? 1.0f : (battery >= 100 ? 1.0f : battery / 100.0f);
        if (!_begun) _dyn = target;
        if (!_begun || (uint32_t)(now - _start) >= 2 * _period) {
            _begin(now);
        } else if ((uint32_t)(now - _start) >= _period) {
            _begin(_start + _period);
        }
        float dt = (float)(uint32_t)(now - _last) / 1000.0f;
        _last = now;
        if (dt > 0.1f) dt = 0.1f;
        _dyn += (target - _dyn) * dt * 1000.0f / kCalmFollowMs;

        // Drift: two layers of smooth noise, each moving at a speed whose
        // size and direction change at random about every kCalmTurnMs.
        float vmax =
            _lerp((float)kCalmDriftEmptyMilliLeds, (float)kCalmDriftFullMilliLeds, _dyn) / 1000.0f;
        float tt = (float)now / (float)kCalmTurnMs;
        for (uint8_t k = 0; k < 2; k++)
            _off[k] += vmax * (2.0f * _noise(tt, _seed + 101u * (k + 1)) - 1.0f) * dt;
        for (uint8_t k = 0; k < 2; k++)
            if (_off[k] > 1.0e4f || _off[k] < -1.0e4f) _off[k] = 0.0f;

        // Breath: raised cosine from the low point (dark at the start) up to
        // the peak and back, eased in the square root, so it fades evenly
        // to the eye.
        float x = (float)(uint32_t)(now - _start) / (float)_period;
        float s = 0.5f - 0.5f * cosf(6.2831853f * x);
        float full = (float)dither::fine(lvl);
        float hiLevel = full * _lerp(kCalmPeakEmptyPercent, kCalmPeakFullPercent, _dyn) / 100.0f;
        float loLevel = full * _lerp(kCalmLowEmptyPercent, kCalmLowFullPercent, _dyn) / 100.0f;
        float floorLevel = kCalmLowMinSteps * 256.0f;
        if (floorLevel > hiLevel) floorLevel = hiLevel;
        if (loLevel < floorLevel) loLevel = floorLevel;
        float lo = sqrtf(loLevel);
        float hi = sqrtf(hiLevel);
        float level = lo + (hi - lo) * s;
        level *= level;
        if (level < 256.0f) level = 256.0f;  // at least one LED step

        // Width: the brightness on a log scale from kCalmLevelMin to 255.
        float h = halfWidth(lvl) *
                  _lerp(kCalmSpreadEmptyPercent / 100.0f, kCalmSpreadFullPercent / 100.0f, _dyn);
        h += (halfWidth(lvl) - h) * s;

        const float mid = game::kScoreCount / 2.0f;
        for (uint8_t i = 0; i < game::kScoreCount; i++) {
            float d = fabsf((float)i + 0.5f - mid);
            float cover = (h - d + 1.0f) / 2.0f;  // soft edge over two LEDs
            if (cover <= 0.0f) continue;
            if (cover > 1.0f) cover = 1.0f;
            float m = 0.5f * (_noise(((float)i + _off[0]) / 7.0f, _seed) +
                              _noise(((float)i + _off[1]) / 5.0f, _seed ^ 0x9e3779b9u));
            m = 0.5f + 1.8f * (m - 0.5f);  // reach both colours
            if (m < 0.0f) m = 0.0f;
            if (m > 1.0f) m = 1.0f;
            // An edge LED lights with at least kCalmEdgeMinSteps (at most
            // the bar's level), so it never flickers in the lowest steps.
            float v = level * cover;
            float vmin = kCalmEdgeMinSteps * 256.0f;
            if (vmin > level) vmin = level;
            if (v < vmin) v = 2.0f * v >= vmin ? vmin : 0.0f;
            if (v <= 0.0f) continue;
            v /= 255.0f;
            uint8_t led = columnLedFromLed1(i);
            auto ch = [&](uint8_t ca, uint8_t cb) {
                return (uint16_t)lroundf(_lerp(ca, cb, m) * v);
            };
            px[led] = {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b)};
        }
    }

    // Half the bar's full width at brightness lvl, in LEDs.
    static float halfWidth(uint8_t lvl) {
        float w = 0.0f;
        if (lvl > kCalmLevelMin)
            w = logf((float)lvl / kCalmLevelMin) / logf(255.0f / kCalmLevelMin);
        if (w > 1.0f) w = 1.0f;
        return (kCalmWidthMinLeds + (game::kScoreCount - kCalmWidthMinLeds) * w) / 2.0f;
    }

    // The length of the running breath, for tests.
    uint32_t period() const { return _period; }

   private:
    // One breath from t, its length from the battery's dynamics and at random.
    void _begin(uint32_t t) {
        _begun = true;
        _start = t;
        float base = _lerp((float)kCalmPeriodEmptyMs, (float)kCalmPeriodFullMs, _dyn);
        float j = ((float)(_next() % 2001u) / 1000.0f - 1.0f) * kCalmJitterPercent / 100.0f;
        _period = (uint32_t)(base * (1.0f + j));
    }

    static float _lerp(float a, float b, float t) { return a + (b - a) * t; }

    static uint32_t _hash(uint32_t x) {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return x;
    }

    // Smooth value noise 0-1 along x, one random value per whole x.
    static float _noise(float x, uint32_t seed) {
        float f0 = floorf(x);
        int32_t k = (int32_t)f0;
        float f = x - f0;
        float u = f * f * (3.0f - 2.0f * f);
        float v0 = (float)(_hash((uint32_t)k * 0x27d4eb2du + seed) >> 8) / 16777216.0f;
        float v1 = (float)(_hash((uint32_t)(k + 1) * 0x27d4eb2du + seed) >> 8) / 16777216.0f;
        return v0 + (v1 - v0) * u;
    }

    uint32_t _next() {
        _rng ^= _rng << 13;
        _rng ^= _rng >> 17;
        _rng ^= _rng << 5;
        return _rng;
    }

    uint32_t _rng = 1;
    uint32_t _seed = 0;
    uint32_t _last = 0;
    uint32_t _start = 0;
    uint32_t _period = kCalmPeriodFullMs;
    float _dyn = 1.0f;
    float _off[2] = {0.0f, 0.0f};
    bool _begun = false;
};

// The gateway (the console's USB link): the device's own colours at lvl, or a
// blue column without them, and a soft white pulse that runs from the USB-C
// end down the column in the first 70 % of every kGatewayFlowMs.
inline void renderGateway(const Look& look, uint32_t now, uint8_t lvl, Rgb* px) {
    clearFrame(px);
    uint32_t ph = now % kGatewayFlowMs;
    uint32_t run = kGatewayFlowMs * 7 / 10;
    // Pulse centre from 2 LEDs above the top to 2 below LED1.
    const uint8_t n = game::kScoreCount;
    float pos = ph < run ? (float)(n + 1) - (float)ph * (n + 4) / (float)run : -100.0f;
    float k = (float)dither::fine(lvl) / 255.0f;  // full scale -> fine level
    for (uint8_t i = 0; i < n; i++) {
        Rgb c = look.count == kLookLeds ? lookAt(look, i) : game::colorRgb(game::Color::Blue);
        float d = fabsf((float)i - pos);
        float w = d < 2.5f ? 0.7f * (1.0f - d / 2.5f) : 0.0f;
        uint8_t led = columnLedFromLed1(i);
        px[led] = {dither::channel((uint16_t)((c.r + (255 - c.r) * w) * k), led),
                   dither::channel((uint16_t)((c.g + (255 - c.g) * w) * k), led),
                   dither::channel((uint16_t)((c.b + (255 - c.b) * w) * k), led)};
    }
}

// Charging mode at lvl. Charging: renderLevel(). Full: whole column in
// columnFine at chargeFillLevel(lvl), status dot green at lvl, after
// kFullColumnMs only the dot.
// Fault: ring blinks red, column off, status dot red.
inline void renderCharging(const ChargeView& v, uint32_t now, RgbFine* px, uint8_t lvl) {
    using game::Color;
    clearFrame(px);
    if (v.charge == Charge::Fault) {
        RgbFine red = whole(level(game::colorRgb(Color::Red), lvl));
        if (now % kFaultBlinkMs < kFaultBlinkMs / 2)
            for (uint8_t i : game::kRingLeds) px[i] = red;
        px[game::kStatusDot] = red;
        return;
    }
    if (v.charge == Charge::Full) {
        if (v.fullForMs < kFullColumnMs)
            for (uint8_t i = 0; i < game::kScoreCount; i++)
                px[columnLedFromLed1(i)] = columnFine(i, chargeFillLevel(lvl));
        px[game::kStatusDot] = whole(level(game::colorRgb(Color::Green), lvl));
        return;
    }
    if (v.battery == kNoBattery) {
        px[game::kStatusDot] =
            whole(level(game::colorRgb(Color::White), slowPulse(now, kTipPulseMs, lvl)));
        return;
    }
    renderLevel(v.battery, v.ibatMa, now, px, lvl);
}

// Update running at lvl: column blue = progress, a blue light runs around
// the ring clockwise, one turn per kRingPlaces * kRingChaseMs on every
// board, status dot blue.
inline void renderUpdate(uint8_t percent, uint32_t now, Rgb* px, uint8_t lvl) {
    using game::Color;
    clearFrame(px);
    Rgb blue = level(game::colorRgb(Color::Blue), lvl);
    fillColumn(px, columnCount(percent), blue);
    const uint32_t turn = game::kRingPlaces * kRingChaseMs;
    game::ringWave(game::kBuzzerboardZones, px, 360.0f * (float)(now % turn) / (float)turn, 1,
                   Rgb{}, blue);
    px[game::kStatusDot] = blue;
}

// Update result at lvl. Installed (restarted with a new firmware): ring,
// column and status dot green. Current (it ran the requested build
// already): ring and status dot green. Failed: ring blinks red, status dot
// red, and the first `code` column LEDs from LED1 red (the UpdateError
// number, FleetTypes.h).
inline void renderUpdateResult(UpdateResult r, uint8_t code, uint32_t now, Rgb* px, uint8_t lvl) {
    using game::Color;
    clearFrame(px);
    if (r == UpdateResult::Failed) {
        Rgb red = level(game::colorRgb(Color::Red), lvl);
        if (now % kFaultBlinkMs < kFaultBlinkMs / 2)
            for (uint8_t i : game::kRingLeds) px[i] = red;
        fillColumn(px, code, red);
        px[game::kStatusDot] = red;
        return;
    }
    Rgb green = level(game::colorRgb(Color::Green), lvl);
    for (uint8_t i : game::kRingLeds) px[i] = green;
    if (r == UpdateResult::Installed) fillColumn(px, game::kScoreCount, green);
    px[game::kStatusDot] = green;
}

// A buzzer on its way to another hub (MoveKey.h, src/core/CoreMove.h), after
// the hold that fills the column like every other.
enum class MoveLight : uint8_t { None, Check, Open, No, Done };
struct MoveView {
    MoveLight light = MoveLight::None;
    uint32_t leftMs = 0, ofMs = 1;  // Open: the time left of all of it
    uint32_t forMs = 0;             // No: since it began
};

// Check: a white light runs around the ring while it looks for its own hub.
// Open: the ring breathes white, the column shows the time left. No, it
// stays with its hub: the ring blinks red twice. Done: all green, as with
// new firmware.
inline void renderMove(const MoveView& v, uint32_t now, Rgb* px, uint8_t lvl) {
    using game::Color;
    clearFrame(px);
    const Rgb white = level(Rgb{255, 255, 255}, lvl);
    switch (v.light) {
        case MoveLight::Check: {
            const uint32_t turn = game::kRingPlaces * kRingChaseMs;
            game::ringWave(game::kBuzzerboardZones, px, 360.0f * (float)(now % turn) / (float)turn,
                           1, Rgb{}, white);
            return;
        }
        case MoveLight::Open: {
            game::fillRing(game::kBuzzerboardZones, px,
                           level(Rgb{255, 255, 255}, slowPulse(now, kMovePulseMs, lvl)));
            const uint32_t n = (v.leftMs * game::kScoreCount + v.ofMs - 1) / v.ofMs;
            fillColumn(px, (uint8_t)(n > game::kScoreCount ? game::kScoreCount : n), white);
            return;
        }
        case MoveLight::No:
            if (v.forMs % kMoveNoMs < kMoveNoMs / 2)
                game::fillRing(game::kBuzzerboardZones, px, level(game::colorRgb(Color::Red), lvl));
            return;
        case MoveLight::Done:
            return renderUpdateResult(UpdateResult::Installed, 0, now, px, lvl);
        default:
            return;
    }
}

}  // namespace fleet
