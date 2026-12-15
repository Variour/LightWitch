#pragma once
#include <math.h>
#include <stdint.h>

#include "GameConfig.h"
#include "Lage.h"
#include "LedEffects.h"
#include "LedZones.h"
#include "Participant.h"

// Turns the participant's state into the Buzzerboard's LEDs (round format
// v0, "Verhalten am Gerät"): 34 on rev 1, 36 on rev 2 (GameConfig.h "LEDs").
// Plain C++, no driver access.
//
// Orientation (firmware spec "Lage v0"): colours belong to logical keys;
// each lights the physical key that gives that input in the orientation
// whose mapping applies (Participant::inputLage()). Answer keys show their
// direction colour (owner, 2026-11-28: up green, right blue, down red, left
// yellow), so right and wrong show on the ring and the column, never on a
// key. The column fills in reading direction. Nothing blinks faster than
// 3 Hz, pulses are soft, nothing blinks red; a wrong answer shows in kWrongRgb.
namespace game {

// The zones this module draws on.
static constexpr const LedZones& kZones = kBuzzerboardZones;

// LED of a logical key (round key slot) in orientation l.
inline uint8_t logicalLed(Lage l, Key logical) {
    return kZones.keyLed(physicalKey(l, inputOf(logical)));
}

// Direction colours, by logical direction (owner, 2026-11-28), for the
// answer keys and the change animation: up green and down red (plus and
// minus), right blue, left yellow; enter (answer 5) rose. At full level the
// four draw about 60 mA together (12 mA per channel at 255, Buzzerboard
// hardware/README.md current budget), well inside the 300 mA LED cap.
inline Rgb directionRgb(Key logical) {
    switch (logical) {
        case Key::Up:
            return {0, 255, 0};
        case Key::Right:
            return {0, 40, 255};
        case Key::Down:
            return {255, 0, 0};
        case Key::Left:
            return {255, 170, 0};
        case Key::Enter:  // owner (2026-11-10): the centre key as answer 5, rose
            return {255, 40, 150};
        default:
            return {0, 0, 0};
    }
}

// A key that takes input in an open round, without an answer colour.
inline Rgb freeKeyRgb() { return scaleRgb(colorRgb(Color::White), kLevelFree); }

// An answer key that takes its answer: its direction colour at kLevelFree.
inline Rgb freeAnswerRgb(Key logical) { return scaleRgb(directionRgb(logical), kLevelFree); }

// The chosen answer's key: steady white until the bridge confirms it, then
// a pulse between white and c, starting at white.
inline Rgb chosenKeyRgb(const Participant& p, Rgb c, uint32_t now) {
    Rgb white = colorRgb(Color::White);
    if (!p.confirmed()) return white;
    return blendRgb(white, c, softPulse(now - p.confirmedMs(), kPulsePeriodMs, 0, 255));
}

// Ring overlay over the normal light pattern while an invite is visible, in
// the colour of the room a buzz press joins (owner, 2026-12-10; blue for an
// invite without one). ring takes kZones.ringCount colours in kZones.ring
// order. Returns false (and leaves ring untouched) when there is nothing to
// show.
inline bool renderInviteOverlay(const Participant& p, uint32_t now, Rgb* ring) {
    if (p.state() != Participant::State::Normal || !p.inviteVisible(now)) return false;
    Rgb c = scaleRgb(colorRgb(room::shown(p.inviteColor(now))), pulseLevel(now));
    for (uint8_t i = 0; i < kZones.ringCount; i++) ring[i] = c;
    return true;
}

// Change animation: the direction colours run once around the key circle and
// on to their keys in the new orientation, then one LED runs through the
// column in its new reading direction.
inline void renderLageAnim(const Participant::LageAnim& a, uint32_t now, Rgb* px) {
    uint32_t t = now - a.start;
    LageAnimPlan plan = lageAnimPlan(a.from, a.to);
    uint32_t step = t / kLageAnimStepMs;
    if (step > plan.steps) step = plan.steps;
    int rot = (int)lageRotation(a.from) + plan.dir * (int)step;
    const Key dirs[4] = {Key::Up, Key::Right, Key::Down, Key::Left};
    for (int j = 0; j < 4; j++)
        px[kZones.keyLed(kKeyCircle[((j + rot) % 4 + 4) % 4])] = directionRgb(dirs[j]);
    uint32_t keysMs = lageAnimKeysMs(a.from, a.to);
    if (t < keysMs) return;
    uint32_t n = (t - keysMs) * kZones.columnCount / kLageAnimColumnMs;
    if (n < kZones.columnCount)
        px[kZones.columnLed((uint8_t)n, columnReversed(a.to))] = colorRgb(Color::White);
}

// A right answer or a race win (kCelebrateMs, owner 2026-11-10), t = time
// since the result came: a bright head runs up the column in reading
// direction once per kCelebrateRunMs and leaves it green, the ring pulses
// softly between green and white. Each LED lights up once per run.
inline void renderCelebration(uint32_t t, bool rev, Rgb* px) {
    Rgb green = colorRgb(Color::Green);
    Rgb white = colorRgb(Color::White);
    columnRun(kZones, px, t, kCelebrateRunMs, green, white, rev);
    fillRing(kZones, px, blendRgb(green, white, softPulse(t, kCelebrateRunMs, 0, 255)));
}

// The console's countdown on a device without an answer (link `game
// countdown`): the column runs down evenly in reading direction, white at
// kLevelFree.
inline void renderCountdown(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    int32_t left = (int32_t)(r.deadline - now);
    if (left <= 0 || r.answerMs == 0) return;
    float lit = (float)left * kZones.columnCount / (float)r.answerMs;
    columnLevel(kZones, px, lit, freeKeyRgb(), columnReversed(p.inputLage()));
}

// The race device that answers now (kAnswerOverMs, owner 2026-11-10): for
// the first half of its answer time the full column and the ring glow green
// and pulse softly once per kPulsePeriodMs; in the second half the column
// runs down evenly in reading direction and turns from green to kWrongRgb,
// the ring in the same colour. Once it answered, the display stays where it
// was (without the pulse). In a race with answer keys its
// free answer keys glow white at kLevelFree, the given answer shows like a
// chosen answer. Time over without an answer: ring and column in kWrongRgb,
// after kAnswerOverMs the column alone.
inline void renderAnswering(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    uint32_t at = p.answerGiven() ? p.inputMs() : now;
    int32_t left = r.deadlineKnown ? (int32_t)(r.deadline - at) : (int32_t)r.answerMs;
    const Key answers[5] = {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter};
    auto inMask = [&](Key k) { return (r.keyMask & (1u << (uint8_t)k)) != 0; };
    bool unlimited = r.answerMs == 0;  // no time limit: the pulse only
    if (left <= 0 && !unlimited) {
        fillColumn(kZones, px, kZones.columnCount, kWrongRgb, rev);
        if ((uint32_t)-left < kAnswerOverMs) fillRing(kZones, px, kWrongRgb);
        return;
    }
    // left in units of half the answer time: above 1 in the first half.
    float halves = unlimited ? 2.0f : 2.0f * (float)left / (float)r.answerMs;
    if (halves > 1.0f) {
        // Full column and ring green, pulsing softly (steady once answered).
        uint32_t used = unlimited                     ? now - r.turnSeenMs
                        : r.answerMs > (uint32_t)left ? r.answerMs - (uint32_t)left
                                                      : 0;
        uint8_t dip = p.answerGiven() ? 0 : softPulse(used, kPulsePeriodMs, 0, 255 - kLevelTurnLow);
        Rgb g = scaleRgb(colorRgb(Color::Green), (uint8_t)(255 - dip));
        fillColumn(kZones, px, kZones.columnCount, g, rev);
        fillRing(kZones, px, g);
    } else {
        // The column runs down and turns from green to kWrongRgb.
        Rgb c = blendRgb(colorRgb(Color::Green), kWrongRgb, (uint8_t)(255.0f * (1.0f - halves)));
        columnLevel(kZones, px, halves * kZones.columnCount, c, rev);
        fillRing(kZones, px, c);
    }
    uint8_t val = p.value();
    for (uint8_t i = 0; i < 5; i++) {
        Key k = answers[i];
        if (!inMask(k)) continue;
        if (p.answerGiven() && val == i + 1)
            px[logicalLed(l, k)] = chosenKeyRgb(p, directionRgb(k), now);
        else if (!p.answerGiven())
            px[logicalLed(l, k)] = freeAnswerRgb(k);
    }
}

// Column LED of rainbow step s (0 = step 1): step s on a column of
// kRainbowSteps LEDs, else the nearest LED in proportion.
inline uint8_t rainbowLed(uint8_t s) {
    const uint8_t n = kZones.columnCount;
    if (n >= kRainbowSteps) return s;
    return (uint8_t)((s * (n - 1) + (kRainbowSteps - 1) / 2) / (kRainbowSteps - 1));
}

// The rainbow colour of column LED n: step n on a column of kRainbowSteps
// LEDs, else the nearest step in proportion.
inline Rgb rainbowAt(uint8_t n) {
    const uint8_t c = kZones.columnCount;
    if (c >= kRainbowSteps) return kRainbow[n < kRainbowSteps ? n : kRainbowSteps - 1];
    return kRainbow[(n * (kRainbowSteps - 1) + (c - 1) / 2) / (c - 1)];
}

// Column LEDs that show step k (1 = the first) of a scale with steps steps:
// the same number of LEDs for every step, the rest stays dark (proposal 3).
// With more steps than column LEDs (22-24 on rev 2) in proportion, at least
// one.
inline uint8_t scaleFill(uint8_t k, uint8_t steps) {
    uint8_t per = (uint8_t)(kZones.columnCount / steps);
    if (per) return (uint8_t)(per * k);
    return (uint8_t)(((uint16_t)k * kZones.columnCount + steps - 1) / steps);
}

// A scale of 24 steps in the rainbow colours (owner, 2026-11-10; step 1
// where the column starts in reading direction). Open: the whole column
// shows the rainbow at kLevelDimmed and the chosen step shows like a chosen
// answer, white until confirmed, then pulsing toward its colour, with the
// ring in its colour. Result (`correct`): the right step pulses between
// white and its colour. On the right step the device celebrates, then the
// ring stays green; one step off the own step shows in its colour and the
// ring pulses once; further off the own step shows in kWrongRgb. Rev 2 shows
// the 24 steps on its 21 column LEDs (rainbowLed()).
inline void renderRainbow(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    uint8_t val = p.value();
    int own = val != kNoValue && val >= 1 && val <= kRainbowSteps ? val - 1 : -1;
    for (uint8_t n = 0; n < kZones.columnCount; n++)
        px[kZones.columnLed(n, rev)] = scaleRgb(rainbowAt(n), kLevelDimmed);
    if (r.phase == Phase::Closed && r.correct >= 1 && r.correct <= kRainbowSteps) {
        int right = r.correct - 1;
        int off = own < 0 ? 0xFF : (own > right ? own - right : right - own);
        uint32_t t = now - r.resultMs;
        if (off == 0 && t < kCelebrateMs) return renderCelebration(t, rev, px);
        // The right step over the own one where both share an LED (rev 2).
        if (own >= 0 && off > 0)
            px[kZones.columnLed(rainbowLed((uint8_t)own), rev)] =
                off == 1 ? kRainbow[own] : kWrongRgb;
        px[kZones.columnLed(rainbowLed((uint8_t)right), rev)] =
            blendRgb(colorRgb(Color::White), kRainbow[right], softPulse(t, kPulsePeriodMs, 0, 255));
        if (off == 0)
            fillRing(kZones, px, colorRgb(Color::Green));
        else if (off == 1 && t < kCelebrateRunMs)
            fillRing(kZones, px,
                     blendRgb(colorRgb(Color::Green), colorRgb(Color::White),
                              softPulse(t, kCelebrateRunMs, 0, 255)));
        return;
    }
    if (r.phase == Phase::Open && !p.answerLocked()) {
        px[logicalLed(l, Key::Up)] = freeAnswerRgb(Key::Up);
        px[logicalLed(l, Key::Down)] = freeAnswerRgb(Key::Down);
        if (p.confirmEnter() && own >= 0) px[logicalLed(l, Key::Enter)] = freeKeyRgb();
    }
    if (own < 0) return;
    px[kZones.columnLed(rainbowLed((uint8_t)own), rev)] = chosenKeyRgb(p, kRainbow[own], now);
    if (p.confirmed()) fillRing(kZones, px, kRainbow[own]);
}

// A block of the quiz ended (owner, 2026-11-28; idle with kStateEnded): the
// column fills once in white in reading direction over kEndedFillMs, then
// goes dark; the ring glows steady white at kLevelDimmed until the next state.
inline void renderEnded(const Participant& p, uint32_t now, Rgb* px) {
    uint32_t t = now - p.round().endedMs;
    if (t < kEndedFillMs)
        columnLevel(kZones, px, (float)t * kZones.columnCount / (float)kEndedFillMs, freeKeyRgb(),
                    columnReversed(p.inputLage()));
    fillRing(kZones, px, scaleRgb(colorRgb(Color::White), kLevelDimmed));
}

// Proposal 4: the zone colour of scale value v.
inline Color zoneColor(const Participant::Round& r, uint8_t v) {
    return v <= r.redMax ? Color::Red : v >= r.greenMin ? Color::Green : Color::Yellow;
}

// A scale with tilt as the source, open (owner, 2026-11-10): the whole
// column glows dimmed in the colour of the own value (its rainbow step, or
// its zone colour), a white pointer marks the value's place, and the ring
// takes the colour once the bridge confirmed the value. Dark until the
// first reading.
inline void renderTilt(const Participant& p, Rgb* px) {
    const Participant::Round& r = p.round();
    uint8_t val = p.value();
    if (val == kNoValue || r.max < r.min || val < r.min || val > r.max) return;
    bool rev = columnReversed(p.inputLage());
    Rgb c;
    uint8_t at;
    if (r.rainbow && val >= 1 && val <= kRainbowSteps) {
        c = kRainbow[val - 1];
        at = rainbowLed((uint8_t)(val - 1));
    } else {
        c = colorRgb(zoneColor(r, val));
        at = (uint8_t)(scaleFill((uint8_t)(val - r.min + 1), (uint8_t)(r.max - r.min + 1)) - 1);
    }
    fillColumn(kZones, px, kZones.columnCount, scaleRgb(c, kLevelDimmed), rev);
    px[kZones.columnLed(at, rev)] = colorRgb(Color::White);
    if (p.confirmed()) fillRing(kZones, px, c);
}

// A letgo round (owner, 2026-11-10): before the start the ring glows white
// at kLevelFree, held steady white; after the start a held buzzer pulses
// white once per kPulsePeriodMs (still in), and once let go the ring and
// the dimmed column show blue (secured). A device that does not hold at the
// start stays dark.
inline void renderLetgo(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    bool started = p.started(now);
    Rgb white = colorRgb(Color::White);
    Rgb blue = colorRgb(Color::Blue);
    if (p.value() == kLetgoReleased) {
        fillRing(kZones, px, blue);
        fillColumn(kZones, px, kZones.columnCount, scaleRgb(blue, kLevelDimmed));
    } else if (p.value() == kLetgoHolding) {
        fillRing(kZones, px,
                 started && r.phase == Phase::Open ? scaleRgb(white, pulseLevel(now)) : white);
    } else if (!started) {
        fillRing(kZones, px, freeKeyRgb());
    }
}

// Named or anonymous, while the console asks for it (owner, 2026-11-10 and
// 2026-12-04): Up (with the animal name) and Down (anonymous) glow white at
// kLevelFree; the chosen one pulses like a chosen answer, Up toward green,
// Down toward dimmed white, and the ring glows green (named) or white at
// kLevelFree (anonymous). Without a choice the ring stays dark and the
// device plays visibly.
inline void renderNaming(const Participant& p, uint32_t now, Rgb* px) {
    using N = Participant::Naming;
    Lage l = p.inputLage();
    px[logicalLed(l, Key::Up)] = freeKeyRgb();
    px[logicalLed(l, Key::Down)] = freeKeyRgb();
    if (p.naming() == N::None) return;
    bool named = p.naming() == N::Named;
    Rgb c = named ? colorRgb(Color::Green) : scaleRgb(colorRgb(Color::White), kLevelDimmed);
    px[logicalLed(l, named ? Key::Up : Key::Down)] =
        blendRgb(colorRgb(Color::White), c, softPulse(now - p.namingMs(), kPulsePeriodMs, 0, 255));
    fillRing(kZones, px, named ? colorRgb(Color::Green) : freeKeyRgb());
}

// The answer review (owner, 2026-11-10): the column shows one LED per
// question, the oldest where it starts in reading direction: green right,
// kWrongRgb wrong, white at kLevelFaint not answered; the rest stays dark.
inline void renderReview(const Participant& p, Rgb* px) {
    bool rev = columnReversed(p.inputLage());
    for (uint8_t n = 0; n < kZones.columnCount; n++) px[kZones.columnLed(n, rev)] = Rgb{};
    for (uint8_t i = 0; i < p.reviewCount() && i < kZones.columnCount; i++) {
        Participant::Outcome o = p.reviewOutcome(i);
        Rgb c = scaleRgb(colorRgb(Color::White), kLevelFaint);
        if (o == Participant::Outcome::Right) c = colorRgb(Color::Green);
        if (o == Participant::Outcome::Wrong) c = kWrongRgb;
        px[kZones.columnLed(i, rev)] = c;
    }
}

// A colour mark on the ring (QuizMarksMsg): colours A and B take turns
// around the ring from A on the lower left. Rev 1: A on the lower left and
// upper right corner, B on the other two.
inline void renderMark(uint8_t mark, uint8_t level, Rgb* px) {
    Rgb a = scaleRgb(colorRgb(markColorA(mark)), level);
    Rgb b = scaleRgb(colorRgb(markColorB(mark)), level);
    for (uint8_t i = 0; i < kZones.ringCount; i++) px[kZones.ring[i]] = i % 2 ? b : a;
}

// An avatar's look on the column (owner, 2026-12-08: the figure's colours
// and pulsing): colour a at both ends of the column, b in its middle, moved
// by the pattern at the tempo; level is the brightest it gets.
inline uint32_t lookHash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

inline void renderLookColumn(const QuizLook& look, uint32_t now, uint8_t level, bool rev, Rgb* px) {
    const uint8_t n = kZones.columnCount;
    static constexpr float kTempo[kTempoCount] = {1.6f, 1.0f, 0.55f};
    const float tempo = kTempo[(uint8_t)lookTempo(look.style)];
    const Pattern pat = lookPattern(look.style);
    const float kTwoPi = 6.2831853f;
    auto period = [&](uint32_t base) { return (uint32_t)((float)base * tempo); };
    for (uint8_t i = 0; i < n; i++) {
        float x = n > 1 ? (float)i / (float)(n - 1) : 0.0f;
        float mix = 1.0f - fabsf(2.0f * x - 1.0f);  // a at the ends, b in the middle
        float b = 1.0f;                             // share of level
        switch (pat) {
            case Pattern::Breathe: {
                uint32_t p = period(4000);
                b = 0.25f + 0.75f * (0.5f - 0.5f * cosf(kTwoPi * (float)(now % p) / (float)p));
                break;
            }
            case Pattern::Wave: {
                uint32_t p = period(2000);
                float c = 0.5f + 0.5f * cosf(kTwoPi * (x - (float)(now % p) / (float)p));
                b = 0.3f + 0.7f * c * c;
                break;
            }
            case Pattern::Sparkle: {
                uint32_t p = period(1600);
                uint32_t local = (now + lookHash(i) % p) % p;
                uint32_t on = p / 4;
                b = 0.25f + (local < on ? 0.75f * (1.0f - (float)local / (float)on) : 0.0f);
                break;
            }
            case Pattern::Flicker: {
                uint32_t step = period(80);
                uint32_t k = now / step;
                float f = (float)(now % step) / (float)step;
                float a0 = (float)(lookHash(i * 977u + k) & 255) / 255.0f;
                float a1 = (float)(lookHash(i * 977u + k + 1) & 255) / 255.0f;
                float v = a0 + (a1 - a0) * f;
                b = 0.45f + 0.55f * v;
                mix = mix * 0.6f + 0.4f * v;
                break;
            }
            case Pattern::Hop: {
                uint32_t p = period(1800);
                uint32_t hop = p / 4;
                uint32_t k = now / hop;
                float f = (float)(now % hop) / (float)hop;
                float jump = f < 0.3f ? f / 0.3f : 1.0f;
                float pos = (float)((k * 6) % (n + 6)) + 6.0f * jump - 3.0f;
                float d = fabsf((float)i - pos);
                b = 0.15f + (d < 2.0f ? 0.85f * (1.0f - d / 2.0f) : 0.0f);
                break;
            }
            case Pattern::Beat: {
                uint32_t p = period(1400);
                int32_t t = (int32_t)(now % p);
                auto env = [&](int32_t d) {
                    int32_t w = (int32_t)period(220);
                    return d >= 0 && d < w ? 1.0f - (float)d / (float)w : 0.0f;
                };
                float e = env(t);
                float e2 = env(t - (int32_t)period(260));
                b = 0.25f + 0.75f * (e > e2 ? e : e2);
                break;
            }
            case Pattern::Shimmer: {
                uint32_t p = period(5000);
                mix = 0.5f + 0.5f * sinf(kTwoPi * ((float)(now % p) / (float)p + x * 2.0f));
                b = 0.8f;
                break;
            }
            case Pattern::Dash: {
                uint32_t p = period(1500);
                float head = (float)(now % p) / (float)(p * 2 / 5) * (float)(n + 4);
                float d = head - (float)i;
                b = 0.2f + (d >= 0.0f && d < 4.0f ? 0.8f * (1.0f - d / 4.0f) : 0.0f);
                break;
            }
            default:
                break;
        }
        Rgb c{(uint8_t)(look.a[0] + (look.b[0] - look.a[0]) * mix),
              (uint8_t)(look.a[1] + (look.b[1] - look.a[1]) * mix),
              (uint8_t)(look.a[2] + (look.b[2] - look.a[2]) * mix)};
        uint16_t lvl = (uint16_t)((float)level * b);
        if (lvl > 0 && lvl < kLevelShowMin) lvl = kLevelShowMin;
        px[kZones.columnLed(i, rev)] = scaleRgb(c, (uint8_t)lvl);
    }
}

// Move round (provisional display): the direction keys glow dimmed in the
// round's colour while open; each unacknowledged press pulses its key. A
// device with a colour mark (owner, 2026-12-07) shows it on the ring for the
// whole round; a press of the buzzer pulses the mark.
// In a pick round the column shows the look of the avatar under the frame
// (owner, 2026-12-08), brighter once it is the device's own, and at full
// brightness for kLookTakenShowMs after the frame took it.
inline void renderMove(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    uint8_t mark = p.mark();
    if (mark != kNoMark) renderMark(mark, kLevelBright, px);
    if (const QuizLook* look = p.avatarLook()) {
        bool own = look->style & kLookOwn;
        bool taken = p.avatarTakenMs() != 0 && now - p.avatarTakenMs() < kLookTakenShowMs;
        uint8_t level = taken ? kLevelBright : own ? kLevelGiven : kLevelFree;
        renderLookColumn(*look, now, level, columnReversed(p.inputLage()), px);
    }
    if (r.phase != Phase::Open) return;
    Lage l = p.inputLage();
    auto keyRgb = [&](Key k, uint8_t level) {
        return scaleRgb(colorRgb((Color)getKeyColor(r.keyColor, (uint8_t)k)), level);
    };
    for (Key k : {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter}) {
        if (!(r.keyMask & (1u << (uint8_t)k))) continue;
        px[logicalLed(l, k)] = keyRgb(k, kLevelDimmed);
    }
    // The buzzer shows on the ring, unless the mark has it.
    if ((r.keyMask & (1u << (uint8_t)Key::Buzz)) && mark == kNoMark)
        fillRing(kZones, px, keyRgb(Key::Buzz, kLevelDimmed));
    for (uint8_t i = 0; i < p.pressCount(); i++) {
        const Participant::Press& pr = p.press(i);
        if (pr.physical == Key::Buzz) {
            if (mark != kNoMark)
                renderMark(mark, pulseLevel(now), px);
            else
                fillRing(kZones, px, keyRgb(pr.key, pulseLevel(now)));
            continue;
        }
        uint8_t led = kZones.keyLed(pr.physical);
        if (led == kNoLed) continue;
        px[led] = keyRgb(pr.key, pulseLevel(now));
    }
}

// The round's clock on the ring (SYSTEM.md v7): while the console's countdown
// runs, ceil(ringCount * left / duration) ring LEDs clockwise from the top
// (rev 1: corners from the upper right), else the whole ring, in c.
inline void renderRingClock(const Participant& p, uint32_t now, Rgb c, Rgb* px) {
    const Participant::Round& r = p.round();
    const uint8_t n = kZones.ringCount;
    uint8_t lit = n;
    if (r.answering == 0 && r.answerMs != 0 && r.deadlineKnown) {
        int32_t left = (int32_t)(r.deadline - now);
        lit = left <= 0 ? 0 : (uint8_t)((n * (uint32_t)left + r.answerMs - 1) / r.answerMs);
    }
    ringClockwise(kZones, px, lit, c);
}

// One ring LED after the other, clockwise, once around per kWrongWaveMs.
inline void renderRingWave(uint32_t t, Rgb c, Rgb* px) {
    px[kZones.ringClockwise((uint8_t)((t % kWrongWaveMs) * kZones.ringCount / kWrongWaveMs))] = c;
}

// Choice round (owner, 2026-11-18, SYSTEM.md "Entscheidungen v7"; colours
// owner 2026-11-28; levels in GameConfig.h): one press gives the answer,
// Enter releases it. Every answer key in its direction colour; right and
// wrong on the ring and the column.
inline void renderChoice(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    const auto& answers = kAnswerKeys;
    auto inMask = [&](Key k) { return (r.keyMask & (1u << (uint8_t)k)) != 0; };
    uint8_t val = p.value();
    bool given = val >= 1 && val <= 4;
    Rgb own = given ? directionRgb(answers[val - 1]) : Rgb{};
    Rgb enterLed{};
    if (r.phase == Phase::Closed && r.correct >= 1 && r.correct <= 4) {
        bool peek = p.peeking(now);
        if (r.anonymous && !peek) {
            if (given) px[logicalLed(l, answers[val - 1])] = scaleRgb(own, kLevelDimmed);
            fillRing(kZones, px, scaleRgb(kWarmWhiteRgb, kLevelFaint));
            px[logicalLed(l, Key::Enter)] = scaleRgb(
                colorRgb(Color::White), softPulse(now, kBreathMs, kLevelShowMin, kLevelRelease));
            return;
        }
        uint32_t t = now - (peek ? p.peekMs() : r.resultMs);
        bool right = given && val == r.correct;
        if (right && t < kCelebrateMs)
            renderCelebration(t, rev, px);
        else if (right)
            fillRing(kZones, px, colorRgb(Color::Green));
        else if (!given)
            fillRing(kZones, px, kNotGivenRgb);
        else if (t < kWrongWaveMs)
            renderRingWave(t, kWrongRgb, px);
        else
            fillRing(kZones, px, kWrongRgb);
        Key ck = answers[r.correct - 1];
        px[logicalLed(l, ck)] = scaleRgb(directionRgb(ck), kLevelRight);
        if (given)
            px[logicalLed(l, answers[val - 1])] =
                scaleRgb(own, softPulse(t, kPulsePeriodMs, kLevelDimmed, kLevelBright));
        return;
    }
    if (r.phase == Phase::Closed) {
        if (given) px[logicalLed(l, answers[val - 1])] = scaleRgb(own, kLevelDimmed);
        uint32_t t = now - r.closedMs;
        if (t < kClosedShowMs)
            fillRing(kZones, px,
                     scaleRgb(kWarmWhiteRgb,
                              softPulse(t, kClosedShowMs / 2, kLevelDimmed, kLevelBright)));
        return;
    }
    if (!given) {
        for (Key k : answers)
            if (inMask(k)) px[logicalLed(l, k)] = freeAnswerRgb(k);
        renderRingClock(p, now, freeKeyRgb(), px);
        return;
    }
    // Given: its colour, pulsing until the bridge confirms it.
    uint8_t lvl = p.confirmed() ? kLevelGiven : pulseLevel(now);
    px[logicalLed(l, answers[val - 1])] = scaleRgb(own, lvl);
    // The centre key can take it back: white at kLevelRelease, brightening
    // while it is held toward kReleaseHoldMs.
    if (p.rule().release) {
        uint32_t held = p.enterHeldMs(now);
        if (held > kReleaseHoldMs) held = kReleaseHoldMs;
        uint8_t lvl =
            (uint8_t)(kLevelRelease + (kLevelBright - kLevelRelease) * held / kReleaseHoldMs);
        enterLed = scaleRgb(colorRgb(Color::White), lvl);
    }
    px[logicalLed(l, Key::Enter)] = enterLed;
    renderRingClock(p, now, scaleRgb(own, kLevelGiven), px);
}

// An orientation that waits for Enter (owner, 2026-11-28; hold waehlen): one
// white light runs around the ring toward the turn the change animation
// will take, once per kLageOfferRunMs; Enter pulses white.
inline void renderLageOffer(const Participant& p, Lage offer, uint32_t now, Rgb* px) {
    LageAnimPlan plan = lageAnimPlan(p.inputLage(), offer);
    const uint8_t n = kZones.ringCount;
    uint8_t step = (uint8_t)((now % kLageOfferRunMs) * n / kLageOfferRunMs);
    uint8_t i = plan.dir > 0 ? step : (uint8_t)(n - 1 - step);
    fillRing(kZones, px, Rgb{});
    px[kZones.ringClockwise(i)] = colorRgb(Color::White);
    px[kZones.keyLed(Key::Enter)] =
        scaleRgb(colorRgb(Color::White), softPulse(now, kPulsePeriodMs, kLevelFaint, kLevelBright));
}

// A running hold (owner, 2026-12-07: a hold shows at once how far it is):
// the column fills white in reading direction over the hold time; when the
// hold goes off, the whole column flashes white for kHoldDoneMs.
inline void renderHold(const Participant& p, uint32_t now, Rgb* px) {
    bool rev = columnReversed(p.inputLage());
    uint32_t done = p.holdDoneMs();
    if (done != 0 && now - done < kHoldDoneMs) {
        fillColumn(kZones, px, kZones.columnCount, colorRgb(Color::White), rev);
        return;
    }
    Participant::HoldView h = p.holdView(now);
    if (h.needMs == 0) return;
    fillColumn(kZones, px, kZones.columnCount, Rgb{}, rev);
    columnLevel(kZones, px, (float)h.heldMs * kZones.columnCount / (float)h.needMs,
                colorRgb(Color::White), rev);
}

// Teacher device (owner, 2026-12-07): it stays easy to spot. The status dot
// flashes twice every kTeacherMarkMs (warnings first); between rounds every
// fourth column LED that is off glows faintly. A key whose hold went out is
// white.
inline void renderTeacherMark(const Participant& p, uint32_t now, Rgb* px) {
    bool warn =
        p.gatewayAgeMs(now) >= kNoGatewayWarnMs || (p.lageRequested() && !p.lageFulfilled());
    uint32_t t = now % kTeacherMarkMs;
    if (!warn && (t < kTeacherFlashMs || (t >= 2 * kTeacherFlashMs && t < 3 * kTeacherFlashMs)))
        px[kZones.dot] = colorRgb(Color::White);
    const Participant::Round& r = p.round();
    if (!(r.known && r.type != RoundType::Idle) && !p.lageAnim().on && !p.reviewShown())
        for (uint8_t i = 0; i < kZones.columnCount; i += 4) {
            Rgb& c = px[kZones.columnLed(i, false)];
            if (c.r == 0 && c.g == 0 && c.b == 0) c = scaleRgb(colorRgb(Color::White), kLevelFaint);
        }
    Key held = p.teacherHeldKey();
    if (held != Key::None && kZones.keyLed(held) != kNoLed)
        px[kZones.keyLed(held)] = colorRgb(Color::White);
}

// Teacher device as the hub's remote (owner, 2026-12-08, variant A): it shows
// no round. The keys that act at the hub light white: Buzz, and Left and
// Right between rounds (another question), the centre key in a round (one
// stage back); in a closed choice without its answer the answer keys too, in
// their colours. Each press flashes the column for kTeacherPressShowMs.
inline void renderTeacherKeys(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    auto lit = [&](Key k, Rgb c) {
        if (kZones.keyLed(k) != kNoLed) px[kZones.keyLed(k)] = c;
    };
    bool ready = !r.known || r.type == RoundType::Idle;
    lit(Key::Buzz, freeKeyRgb());
    if (ready) {
        lit(Key::Left, freeKeyRgb());
        lit(Key::Right, freeKeyRgb());
    } else {
        lit(Key::Enter, freeKeyRgb());
    }
    if (!ready && r.type == RoundType::Choice && r.phase == Phase::Closed && !r.correct)
        for (Key k : {Key::Up, Key::Right, Key::Down, Key::Left})
            if (r.keyMask & (1u << (uint8_t)k))
                lit(k, scaleRgb(colorRgb((Color)getKeyColor(r.keyColor, (uint8_t)k)), kLevelFree));
    uint32_t t = p.teacherPressMs();
    if (t != 0 && now - t < kTeacherPressShowMs)
        fillColumn(kZones, px, kZones.columnCount, freeKeyRgb(), false);
}

// ── Scenes and direct mode (Buzzer API levels 2 and 3) ──────────────────────

// The share of the round's clock still left, for the pattern timer: the
// console's countdown, or the answer time of this device in a race; 1
// without one.
inline float clockLeft(const Participant& p, uint32_t now) {
    const Participant::Round& r = p.round();
    if (r.answerMs == 0 || !r.deadlineKnown || (r.answering != 0 && !p.answeringMe())) return 1.0f;
    int32_t left = (int32_t)(r.deadline - now);
    return left <= 0 ? 0.0f : (float)left / (float)r.answerMs;
}

// One layer of the round's display rules (inRound) or of a scene look, over
// what px shows. Keys light in the orientation whose mapping applies, the
// column fills in reading direction. Zone keys lights the round's keys of
// kLitKeys in a round, all five in a look. A layer in $choice without an own
// choice, a bar of $value without a value and blink in its dark half draw
// nothing.
inline void renderLayer(const Participant& p, const ShowLayer& y, bool inRound, uint32_t now,
                        Rgb* px) {
    const Participant::Round& r = p.round();
    ShowZone zone = (ShowZone)y.zone;
    ShowPattern pat = (ShowPattern)y.pattern;
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    Rgb c = {y.rgb[0], y.rgb[1], y.rgb[2]};
    if ((ShowInk)y.ink == ShowInk::Choice) {
        if (p.ownKey() == Key::None) return;
        c = directionRgb(p.ownKey());
    }
    switch (pat) {
        case ShowPattern::Bar: {
            float f = (float)y.level / 254.0f;
            if (y.level == kShowOwnValue) {
                uint8_t v = p.value() != kNoValue ? p.value() : p.scaleStart();
                if (v == kNoValue || r.max < r.min || v < r.min || v > r.max) return;
                f = (float)(v - r.min + 1) / (float)(r.max - r.min + 1);
            }
            return columnLevel(kZones, px, f * kZones.columnCount, c, rev);
        }
        case ShowPattern::Run:
            return columnHead(kZones, px, now, kShowRunMs, c, rev);
        case ShowPattern::Timer: {
            float f = clockLeft(p, now);
            if (zone == ShowZone::Ring)
                return ringClockwise(kZones, px, (uint8_t)ceilf(kZones.ringCount * f), c);
            return columnLevel(kZones, px, f * kZones.columnCount, c, rev);
        }
        case ShowPattern::Blink:
            if (!blinkOn(now)) return;
            break;
        default:
            break;
    }
    uint8_t lvl = pat == ShowPattern::Off     ? 0
                  : pat == ShowPattern::Pulse ? pulseLevel(now)
                                              : kLevelBright;
    c = scaleRgb(c, lvl);
    bool all = zone == ShowZone::All;
    if (all || zone == ShowZone::Column) fillColumn(kZones, px, kZones.columnCount, c);
    if (all || zone == ShowZone::Ring) fillRing(kZones, px, c);
    if (all || zone == ShowZone::Dot) px[kZones.dot] = c;
    if (!all && zone != ShowZone::Keys) return;
    for (Key k : kLitKeys) {
        if (inRound && !(r.keyMask & (1u << (uint8_t)k))) continue;
        px[logicalLed(l, k)] = (ShowInk)y.ink == ShowInk::Key ? scaleRgb(directionRgb(k), lvl) : c;
    }
}

inline void renderLayers(const Participant& p, const ShowLayer* layers, uint8_t count, bool inRound,
                         uint32_t now, Rgb* px) {
    for (uint8_t i = 0; i < count; i++) renderLayer(p, layers[i], inRound, now, px);
}

// The column of direct mode lit from LED1 up to fill (1/256 LED) in c, the
// LED at the top at its share, the rest dark.
inline void renderColumnFill(uint16_t fill, Rgb c, Rgb* px) {
    uint8_t full = (uint8_t)(fill >> 8);
    for (uint8_t n = 0; n < kZones.columnCount; n++) {
        Rgb v{};
        if (n < full)
            v = c;
        else if (n == full)
            v = scaleRgb(c, (uint8_t)(fill & 0xFF));
        px[kZones.columnLed(n, false)] = v;
    }
}

// The column of direct mode lit from both ends toward the middle, each half
// up to fill (1/256 LED of the half) in c. The middle LED of each half shows
// white as the target until the fill reaches it.
inline void renderColumnCenter(uint16_t fill, Rgb c, Rgb* px) {
    const uint8_t half = (uint8_t)((kZones.columnCount + 1) / 2);
    uint8_t full = (uint8_t)(fill >> 8);
    for (uint8_t n = 0; n < half; n++) {
        Rgb v{};
        if (n < full)
            v = c;
        else if (n == full)
            v = scaleRgb(c, (uint8_t)(fill & 0xFF));
        if (n == half - 1 && fill < (uint16_t)(n * 256u + 128u)) v = colorRgb(Color::White);
        px[kZones.columnLed(n, false)] = v;
        px[kZones.columnLed(n, true)] = v;
    }
}

// The ring after a press of the beat: green, yellow, or the orange red of a
// wrong answer (never red).
inline Rgb beatRatingRgb(BeatRating r) {
    switch (r) {
        case BeatRating::Perfect:
            return colorRgb(Color::Green);
        case BeatRating::Good:
            return colorRgb(Color::Yellow);
        default:
            return kWrongRgb;
    }
}

// The direct column's kDirectColumn pixels (from LED1) on the column: each
// LED the mean of the pixels it covers.
inline void renderDirectColumn(const uint8_t* d, Rgb* px) {
    const uint32_t n = kZones.columnCount;
    for (uint32_t j = 0; j < n; j++) {
        // In 1/n of a pixel: LED j covers [lo, hi), pixel i [i * n, (i + 1) * n).
        uint32_t lo = j * kDirectColumn, hi = (j + 1) * kDirectColumn;
        uint32_t sum[3] = {0, 0, 0};
        for (uint32_t i = lo / n; i < kDirectColumn && i * n < hi; i++) {
            uint32_t a = lo > i * n ? lo : i * n;
            uint32_t b = hi < (i + 1) * n ? hi : (i + 1) * n;
            for (uint8_t c = 0; c < 3; c++) sum[c] += (b - a) * d[3 * i + c];
        }
        px[kZones.columnLed((uint8_t)j, false)] = {
            (uint8_t)((sum[0] + kDirectColumn / 2) / kDirectColumn),
            (uint8_t)((sum[1] + kDirectColumn / 2) / kDirectColumn),
            (uint8_t)((sum[2] + kDirectColumn / 2) / kDirectColumn)};
    }
}

// The direct ring's kDirectRing corners (from the lower left, clockwise) on
// the ring: a corner on its own LED, an LED between two corners (rev 2) their
// mean.
inline void renderDirectRing(const uint8_t* d, Rgb* px) {
    const uint32_t n = kZones.ringCount;
    for (uint32_t j = 0; j < n; j++) {
        uint32_t pos = j * kDirectRing;  // in 1/n of a corner
        uint32_t c0 = pos / n, f = pos % n, c1 = (c0 + 1) % kDirectRing;
        auto mix = [&](uint8_t ch) {
            return (uint8_t)((d[3 * c0 + ch] * (n - f) + d[3 * c1 + ch] * f + n / 2) / n);
        };
        px[kZones.ring[j]] = {mix(0), mix(1), mix(2)};
    }
}

// Direct mode: the pixels of QuizLeds in the device's own frame; over them
// the beat (column and ring) and over that the hold (column). While the beat
// fills upward the upper ring LEDs light white as the target the column
// fills toward (owner, 2026-12-08: no flash of the whole ring at the full
// moment); filling to the middle, the middle of the column is the target
// and the ring keeps the picture. A press shows its rating on the whole ring.
// QuizLeds keeps the rev 1 layout; rev 2 spreads its column and ring over
// its own LEDs (renderDirectColumn(), renderDirectRing()).
inline void renderDirect(const Participant& p, uint32_t now, Rgb* px) {
    static_assert(kDirectPixels == kDirectColumn + kDirectRing + 1 + 5, "QuizLeds pixel order");
    const uint8_t* d = p.directPixels();
    auto set = [&](uint8_t led, uint8_t i) { px[led] = {d[3 * i], d[3 * i + 1], d[3 * i + 2]}; };
    renderDirectColumn(d, px);
    renderDirectRing(d + 3 * kDirectColumn, px);
    uint8_t i = kDirectColumn + kDirectRing;
    set(kZones.dot, i++);
    for (Key k : kLitKeys) set(kZones.keyLed(k), i++);

    const Beat& b = p.beat();
    if (b.on()) {
        const uint8_t* c = b.rgb();
        if (b.center())
            renderColumnCenter(b.fill(now, (uint8_t)((kZones.columnCount + 1) / 2)),
                               Rgb{c[0], c[1], c[2]}, px);
        else
            renderColumnFill(b.fill(now, kZones.columnCount), Rgb{c[0], c[1], c[2]}, px);
        BeatRating r;
        if (b.ringRating(now, r))
            fillRing(kZones, px, beatRatingRgb(r));
        else if (!b.center())
            for (uint8_t c = 0; c < kZones.ringUpperCount; c++)
                px[kZones.ring[kZones.ringUpperFirst + c]] = colorRgb(Color::White);
    }
    uint16_t hold = p.holdFill(now, kZones.columnCount);
    if (hold == Participant::kHoldDone)
        fillColumn(kZones, px, kZones.columnCount, colorRgb(Color::White));
    else if (hold != Participant::kHoldNone)
        renderColumnFill(hold, p.holdRgb(), px);
}

// Full frame while the device is in a session. px has kLedCount entries.
inline void renderParticipantState(const Participant& p, uint32_t now, Rgb* px) {
    allOff(kZones, px);
    using S = Participant::State;
    if (p.state() == S::Joining) {
        if (blinkOn(now)) fillRing(kZones, px, colorRgb(Color::White));
        return;
    }
    if (p.state() != S::Member) return;

    // Status dot; while the device does not meet a required hold (owner,
    // 2026-12-07: also between rounds) it pulses slowly white. These two
    // signals stay over scene layers, the flash and direct mode.
    bool locked = p.locked();
    bool missing = p.lageRequested() && !p.lageFulfilled();
    bool reserved = true;
    Rgb dot{};
    if (p.gatewayAgeMs(now) >= kNoGatewayWarnMs) {
        if (blinkOn(now)) dot = scaleRgb(colorRgb(Color::Orange), kLevelDimmed);
    } else if (missing) {
        dot = scaleRgb(colorRgb(Color::White),
                       softPulse(now, kLockPulseMs, kLevelFaint, kLevelBright));
    } else {
        dot = scaleRgb(colorRgb(Color::White), kLevelFaint);
        reserved = false;
    }
    if (p.direct()) {
        renderDirect(p, now, px);
        if (p.flashOn(now)) {
            Rgb f = p.flashRgb();
            for (uint16_t i = 0; i < kZones.count; i++) px[i] = f;
        }
        if (reserved) px[kZones.dot] = dot;
        return;
    }
    px[kZones.dot] = dot;

    const Participant::Round& r = p.round();
    const Participant::LageAnim& anim = p.lageAnim();
    if (p.teacher()) {
        // A look the console sends to the teacher device by its number
        // still shows.
        if (anim.on)
            renderLageAnim(anim, now, px);
        else if (p.lookShown())
            renderLayers(p, p.look(), p.lookCount(), false, now, px);
        else
            renderTeacherKeys(p, now, px);
        renderHold(p, now, px);
        renderTeacherMark(p, now, px);
        return;
    }
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    uint8_t val = p.value();
    uint8_t inputLevel = (kPulseUntilConfirmed && val != kNoValue && !p.confirmed())
                             ? pulseLevel(now)
                             : kLevelBright;
    auto inMask = [&](Key k) { return (r.keyMask & (1u << (uint8_t)k)) != 0; };
    // The round's display rules for the device's state; an anonymous round
    // with its resolution keeps the house style.
    uint8_t showCount = 0;
    const ShowLayer* show = p.showLayers(showCount);
    bool painted = false;  // scene layers or the flash drew

    if (anim.on) {
        renderLageAnim(anim, now, px);
    } else if (locked) {
        // Provisional (owner to confirm): key LEDs and column off.
    } else if (p.namingOpen(now)) {
        renderNaming(p, now, px);
    } else if (p.lookShown()) {
        renderLayers(p, p.look(), p.lookCount(), false, now, px);
        painted = true;
    } else if (show && !p.anonymousResolved()) {
        renderLayers(p, show, showCount, true, now, px);
        painted = true;
    } else if (r.known && r.type == RoundType::Idle && r.ended) {
        renderEnded(p, now, px);
    } else if (r.known && r.type == RoundType::Idle && p.avatarLook()) {
        // Owner, 2026-12-08: between rounds the column breathes softly in
        // the look of the device's avatar.
        renderLookColumn(*p.avatarLook(), now, kLevelDimmed, rev, px);
    } else if (r.known && r.type == RoundType::Letgo) {
        renderLetgo(p, now, px);
    } else if (r.known && r.type != RoundType::Idle && r.phase != Phase::Announced) {
        if (p.countdownMe() && r.type != RoundType::Choice) renderCountdown(p, now, px);
        switch (r.type) {
            case RoundType::Scale: {
                if (r.tilt && r.phase == Phase::Open) {
                    renderTilt(p, px);
                    break;
                }
                if (r.rainbow) {
                    renderRainbow(p, now, px);
                    break;
                }
                if (r.phase == Phase::Open && !p.answerLocked()) {
                    for (Key k : {Key::Up, Key::Down})
                        if (inMask(k)) px[logicalLed(l, k)] = freeAnswerRgb(k);
                    // Enter logs a value in (confirm).
                    if (p.confirmEnter() && (val != kNoValue || p.scaleStart() != kNoValue))
                        px[logicalLed(l, Key::Enter)] = freeKeyRgb();
                }
                // Before the first tap a start value shows steadily (link `start`).
                uint8_t shown = val != kNoValue ? val : p.scaleStart();
                if (shown != kNoValue && r.max >= r.min && shown >= r.min) {
                    uint8_t steps = (uint8_t)(r.max - r.min + 1);
                    Color zone = zoneColor(r, shown);  // proposal 4
                    fillColumn(
                        kZones, px, scaleFill((uint8_t)(shown - r.min + 1), steps),
                        scaleRgb(colorRgb(zone), val != kNoValue ? inputLevel : kLevelBright), rev);
                    if (p.confirmed()) fillRing(kZones, px, colorRgb(zone));
                }
                break;
            }
            case RoundType::Race: {
                bool winner = r.winner != 0 && r.winner == p.number();
                if (winner && r.winnerWrong) {
                    fillColumn(kZones, px, kZones.columnCount, kWrongRgb);
                } else if (winner && now - r.resultMs < kCelebrateMs) {
                    renderCelebration(now - r.resultMs, rev, px);
                } else if (winner) {
                    fillRing(kZones, px, colorRgb(Color::Green));
                    fillColumn(kZones, px, kZones.columnCount, colorRgb(Color::Green));
                } else if (p.answeringMe()) {
                    renderAnswering(p, now, px);
                } else if ((r.winner == 0 || r.winnerWrong) && val != kNoValue) {
                    // Pressed: white until confirmed, then the ring glows blue;
                    // also while the winner so far was rated wrong.
                    fillRing(kZones, px, colorRgb(p.confirmed() ? Color::Blue : Color::White));
                } else if (r.phase == Phase::Open && inMask(Key::Buzz) && r.startKnown &&
                           !p.beforeStart(now)) {
                    // Owner (2026-11-10): no countdown; the ring lights at the start.
                    fillRing(kZones, px, freeKeyRgb());
                }
                break;
            }
            case RoundType::Choice:
                renderChoice(p, now, px);
                break;
            case RoundType::Move:
                renderMove(p, now, px);
                break;
            default:
                break;
        }
    }

    // A flash over the whole device, not during the change animation.
    if (p.flashOn(now) && !anim.on) {
        Rgb f = p.flashRgb();
        for (uint16_t i = 0; i < kZones.count; i++) px[i] = f;
        painted = true;
    }
    if (painted && reserved) px[kZones.dot] = dot;

    if (!anim.on && !locked) {
        Lage offer = p.lageOffer();
        if (offer != Lage::Unknown) renderLageOffer(p, offer, now, px);
    }

    // Held centre key: the column shows the answer review instead.
    if (p.reviewShown()) renderReview(p, px);

    // Admitted: ring for 2 s in the room colour (owner, 2026-12-10; green
    // without one). A required hold met: green for kLageFulfilledShowMs.
    bool admitted = p.admittedAgeMs(now) < kAdmittedShowMs;
    if (admitted && room::valid(p.roomColor()))
        fillRing(kZones, px, colorRgb((Color)p.roomColor()));
    else if (admitted ||
             (p.fulfilledSeen() && p.lageFulfilled() &&
              now - p.fulfilledMs() < kLageFulfilledShowMs) ||
             (p.avatarTakenMs() != 0 && now - p.avatarTakenMs() < kLookTakenRingMs))
        fillRing(kZones, px, colorRgb(Color::Green));

    renderHold(p, now, px);
}

// A member's light; the centre key between rounds shows the room colour on
// the ring for kRoomFlashMs (owner, 2026-12-10), outside direct mode.
inline void renderParticipant(const Participant& p, uint32_t now, Rgb* px) {
    renderParticipantState(p, now, px);
    if (p.roomFlashOn(now) && !p.direct()) fillRing(kZones, px, colorRgb((Color)p.roomColor()));
    showTwin(kZones, px);
}

}  // namespace game
