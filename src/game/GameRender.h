#pragma once
#include <math.h>
#include <stdint.h>

#include "GameConfig.h"
#include "Lage.h"
#include "LedEffects.h"
#include "LedZones.h"
#include "Participant.h"
#include "Votes.h"

// Turns the participant's state into the Buzzerboard's LEDs (round format
// v0, "Verhalten am Gerät"): 34 on rev 1, 36 on rev 2 (GameConfig.h "LEDs").
// Both boards show the same picture: the column counts kColumnValues places,
// the ring kRingPlaces places and moving light by angle. Plain C++, no
// driver access.
//
// Orientation (firmware spec "Lage v0"): colours belong to logical keys;
// each lights the physical key that gives that input in the orientation
// whose mapping applies (Participant::inputLage()). Answer keys show their
// direction colour (owner, 2026-11-28: up green, right blue, down red, left
// yellow) until the resolution; from then on a lit key shows the result
// (GameConfig.h): green is right, orange red is wrong. The column fills in
// reading direction. Nothing blinks faster than 3 Hz, pulses are soft,
// nothing blinks red; a wrong answer shows in kWrongRgb.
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
inline Rgb builtInDirectionRgb(Key logical) {
    switch (logical) {
        case Key::Up:
            return colorRgb(Color::Green);
        case Key::Right:
            return colorRgb(Color::Blue);
        case Key::Down:
            return colorRgb(Color::Red);
        case Key::Left:
            return colorRgb(Color::Yellow);
        case Key::Enter:  // owner (2026-11-10): the centre key as answer 5, rose
            return {255, 40, 150};
        default:
            return {0, 0, 0};
    }
}

// The key colours of the session the device draws (QuizKeyColors, the hub's
// design), copied from the participant at the start of each frame
// (renderParticipantState()). Five keys in white at full level stay inside
// the LED cap too (15 channels at 12 mA).
inline Participant::KeyColors& sessionKeyColors() {
    static Participant::KeyColors k;
    return k;
}

// Slot of a logical key in QuizKeyColors (up, right, down, left, enter), -1
// for any other key.
inline int8_t keyColorSlot(Key logical) {
    switch (logical) {
        case Key::Up:
            return 0;
        case Key::Right:
            return 1;
        case Key::Down:
            return 2;
        case Key::Left:
            return 3;
        case Key::Enter:
            return 4;
        default:
            return -1;
    }
}

// A direction's colour: the session's when it brought its own, else the
// built-in one.
inline Rgb directionRgb(Key logical) {
    const Participant::KeyColors& k = sessionKeyColors();
    int8_t i = keyColorSlot(logical);
    return k.set && i >= 0 ? k.rgb[i] : builtInDirectionRgb(logical);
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

// The result of a round on the ring (GameConfig.h, "Result on the ring"),
// the same on every board, t = time since the result came: a flash in the
// full colour, then a wave that stays, clockwise for right, counterclockwise
// for wrong and for no answer.
enum class RingResult : uint8_t { Right, Wrong, None };

inline void renderResultRing(RingResult res, uint32_t t, Rgb* px) {
    bool right = res == RingResult::Right;
    Rgb c = right ? colorRgb(Color::Green) : res == RingResult::Wrong ? kWrongRgb : kNotGivenRgb;
    if (t < kRingFlashMs) return fillRing(kZones, px, c);
    bool none = res == RingResult::None;
    uint32_t turn = right ? kRightWaveMs : none ? kNoneWaveMs : kWrongWaveMs;
    float a = 360.0f * (float)(t % turn) / (float)turn;
    Rgb full = res == RingResult::Wrong ? kWrongFullRgb : c;
    ringWave(kZones, px, right ? a : -a, right ? 2 : 1,
             scaleRgb(full, right ? kLevelWaveBase : kLevelLowWaveBase),
             scaleRgb(full, right ? kLevelWavePeak : kLevelLowWavePeak));
    if (right)
        for (uint8_t i = 0; i < kZones.ringCount; i++) {
            // Each LED sways by up to a tenth, out of step with its neighbours.
            float ph = 6.2831853f * ((float)(t % kRightSwayMs) / (float)kRightSwayMs + 0.38f * i);
            Rgb& v = px[kZones.ring[i]];
            v = scaleRgb(v, (uint8_t)(230.0f + 25.0f * sinf(ph)));
        }
    uint32_t fade = t - kRingFlashMs;
    if (fade < kRingFlashFadeMs)
        for (uint8_t i = 0; i < kZones.ringCount; i++) {
            Rgb& v = px[kZones.ring[i]];
            v = blendRgb(c, v, (uint8_t)(255u * fade / kRingFlashFadeMs));
        }
}

// A right answer or a race win (kCelebrateMs, owner 2026-11-10), t = time
// since the result came: a bright head runs up the column in reading
// direction once per kCelebrateRunMs and leaves it green; the ring shows the
// right result. Each LED lights up once per run.
inline void renderCelebration(uint32_t t, bool rev, Rgb* px) {
    columnRun(kZones, px, t, kCelebrateRunMs, colorRgb(Color::Green), colorRgb(Color::White), rev);
    renderResultRing(RingResult::Right, t, px);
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
// Melden (owner, 2026-12-15): while it is open the ring glows faint
// yellow (raise the hand with the big button). A raised hand lights the
// ring white until the bridge confirms it, then yellow; the hand next in
// line lights the column yellow too. Called on: ring and column green until
// the turn moves on. The centre key held takes the hand down.
inline void renderRaise(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    Rgb yellow = colorRgb(Color::Yellow);
    if (p.calledMe()) {
        Rgb green = colorRgb(Color::Green);
        fillRing(kZones, px, green);
        fillColumn(kZones, px, kZones.columnCount, green);
        return;
    }
    if (p.value() != kNoValue) {
        if (!p.confirmed()) {
            fillRing(kZones, px, colorRgb(Color::White));
            return;
        }
        fillRing(kZones, px, yellow);
        if (p.raisePlace() == 1) fillColumn(kZones, px, kZones.columnCount, yellow);
        return;
    }
    if (r.phase == Phase::Open && r.startKnown && !p.beforeStart(now))
        fillRing(kZones, px, scaleRgb(yellow, kLevelDimmed));
}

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

// Column LEDs of value v (0 = the first) of a scale with steps values; a
// scale from 0 gives the 0 its own LED (columnGroup()).
inline ColumnSpan scaleGroup(uint8_t steps, bool fromZero, uint8_t v) {
    return columnGroup(kZones.columnCount, steps, fromZero, v);
}

// Where value idx (0 = min) of a scale of steps values lights on the column
// (owner, 2026-11-14, "LED-Leiste: Werte verteilen"). Up to one value per
// LED: its group of LEDs (scaleGroup()), near none. With more values (up to
// kScaleMaxSteps) a value sits at idx * (LEDs - 1) / (steps - 1): at is the
// nearest LED, near the neighbour on the value's side while the value lies
// between two LEDs (kNoLed when it sits on one).
struct ScaleSpot {
    ColumnSpan at;
    uint8_t near;
};
inline ScaleSpot scaleSpot(uint8_t steps, bool fromZero, uint8_t idx) {
    uint8_t count = kZones.columnCount;
    if (steps <= count) return {scaleGroup(steps, fromZero, idx), kNoLed};
    uint32_t num = (uint32_t)idx * (count - 1u), den = steps - 1u;
    uint8_t lo = (uint8_t)(num / den);
    uint32_t rem = num % den;
    if (rem == 0) return {{lo, (uint8_t)(lo + 1)}, kNoLed};
    bool up = 2u * rem >= den;
    uint8_t at = up ? (uint8_t)(lo + 1) : lo;
    return {{at, (uint8_t)(at + 1)}, up ? lo : (uint8_t)(lo + 1)};
}

// The value (0 = min) column LED n shows in the dark scale: its group's, or
// with more values than LEDs the value nearest to the LED.
inline uint8_t scaleValueAt(uint8_t steps, bool fromZero, uint8_t n) {
    uint8_t count = kZones.columnCount;
    if (steps <= count) return columnValueAt(count, steps, fromZero, n);
    return (uint8_t)(((uint32_t)n * (steps - 1u) * 2u + (count - 1u)) / (2u * (count - 1u)));
}

// The marked middle (0 = min) of a scale (kScaleMiddle): the 5 of 0-9, 0-10
// and 1-10, the 3 of 1-5; kNoValue: fewer than 5 values, or more than LEDs.
inline uint8_t scaleMiddle(uint8_t min, uint8_t max) {
    const uint8_t steps = (uint8_t)(max - min + 1);
    if (steps < 5 || steps > kZones.columnCount) return kNoValue;
    return (uint8_t)(min ? (steps - 1) / 2 : steps / 2);
}

// The column of a scale (owner, 2026-11-14, "LED-Leiste: Darstellung"):
// every value glows very dark in its colour (kLevelScale, Participant::
// scaleColor()), the marked middle (scaleMiddle()) at kLevelBetween; with
// gaps the first LED of each group of two or more LEDs stays dark. Value
// shown (0 = min, kNoValue = none) lights at level in top: alone with mark,
// else with every value below it in its own colour, where the 0 of a scale
// from 0 lights only while it is the value. With more values than LEDs
// (scaleSpot()) the neighbour on the value's side lights at kLevelBetween of
// kLevelSelect; filling lights every LED up to the value. plain: the values
// below light in top as well (anonymous rounds).
inline void renderScaleColumn(const Participant& p, uint8_t shown, Rgb top, uint8_t level, bool rev,
                              Rgb* px, bool plain = false) {
    const Participant::Round& r = p.round();
    if (r.max < r.min) return;
    uint8_t steps = (uint8_t)(r.max - r.min + 1);
    uint8_t count = kZones.columnCount;
    bool zero = r.min == 0;
    bool grouped = steps <= count;
    bool gaps = grouped && (r.look & kScaleGaps) != 0;
    const uint8_t middle = r.look & kScaleMiddle ? scaleMiddle(r.min, r.max) : kNoValue;
    auto gap = [&](ColumnSpan g, uint8_t n) {
        return gaps && g.end - g.first >= 2 && n == g.first;
    };
    for (uint8_t n = 0; n < count; n++) {
        uint8_t v = scaleValueAt(steps, zero, n);
        bool dark = gaps && gap(scaleGroup(steps, zero, v), n);
        uint8_t led = kZones.columnLed(n, rev);
        px[led] =
            dark ? Rgb{} : scaleRgb(p.scaleColor(v), v == middle ? kLevelBetween : kLevelScale);
    }
    if (shown == kNoValue || shown >= steps) return;
    auto below = [&](uint8_t v) { return scaleRgb(plain ? top : p.scaleColor(v), level); };
    auto light = [&](ColumnSpan g, Rgb c) {
        for (uint8_t n = g.first; n < g.end && n < count; n++)
            if (!gap(g, n)) px[kZones.columnLed(n, rev)] = c;
    };
    ScaleSpot s = scaleSpot(steps, zero, shown);
    Rgb between = scaleRgb(top, (uint8_t)((uint16_t)level * kLevelBetween / kLevelSelect));
    if (r.look & kScaleMark) {
        light(s.at, scaleRgb(top, level));
        if (s.near != kNoLed) px[kZones.columnLed(s.near, rev)] = between;
        return;
    }
    if (grouped) {
        for (uint8_t v = zero ? 1 : 0; v < shown; v++) light(scaleGroup(steps, zero, v), below(v));
        light(s.at, scaleRgb(top, level));
        return;
    }
    // Filling with more values than LEDs: every LED up to the value lights,
    // the upper one of two around it at kLevelBetween.
    uint8_t lo = s.near != kNoLed && s.near < s.at.first ? s.near : s.at.first;
    for (uint8_t n = 0; n < lo; n++)
        px[kZones.columnLed(n, rev)] = below(scaleValueAt(steps, zero, n));
    px[kZones.columnLed(lo, rev)] = scaleRgb(top, level);
    if (s.near != kNoLed) px[kZones.columnLed((uint8_t)(lo + 1), rev)] = between;
}

// An anonymous round after the resolution, until Enter shows the result
// (GameConfig.h): the ring warm white, Enter breathes white.
inline void renderAnonymousResolved(const Participant& p, uint32_t now, Rgb* px) {
    fillRing(kZones, px, scaleRgb(kWarmWhiteRgb, kLevelFaint));
    px[logicalLed(p.inputLage(), Key::Enter)] =
        scaleRgb(colorRgb(Color::White), softPulse(now, kBreathMs, kLevelFaint, kLevelRelease));
}

// The level of a scale's own value: kLevelSelect, pulsing down to
// kLevelBetween until the bridge confirms it (proposal 11).
inline uint8_t scaleSelectLevel(const Participant& p, uint32_t now) {
    return kPulseUntilConfirmed && p.value() != kNoValue && !p.confirmed()
               ? softPulse(now, kPulsePeriodMs, kLevelBetween, kLevelSelect)
               : kLevelSelect;
}

// A scale of kRainbowSteps steps in the rainbow colours (owner, 2026-11-10;
// step 1 where the column starts in reading direction), each step on its
// group of LEDs (scaleGroup()), shown like every scale (renderScaleColumn(),
// marking unless the round fills). The chosen step shows like a chosen
// answer, white until confirmed, then pulsing toward its colour, with the
// ring in its colour. Result (`correct`): the right step pulses between
// white and its colour. On the right step the device celebrates and the
// ring shows the right result; one step off the own step shows in its colour
// and the ring pulses once; further off the own step shows in kWrongRgb. An
// anonymous round shows only the right step until Enter shows the result.
inline void renderRainbow(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    uint8_t val = p.value();
    int own = val != kNoValue && val >= 1 && val <= kRainbowSteps ? val - 1 : -1;
    auto group = [&](int v) { return scaleGroup(kRainbowSteps, false, (uint8_t)v); };
    renderScaleColumn(p, kNoValue, {}, 0, rev, px);
    if (r.phase == Phase::Closed && r.correct >= 1 && r.correct <= kRainbowSteps) {
        int right = r.correct - 1;
        bool hide = r.anonymous && !p.peeking(now);
        if (hide) own = -1;
        int off = own < 0 ? 0xFF : (own > right ? own - right : right - own);
        uint32_t t = now - (p.peeking(now) ? p.peekMs() : r.resultMs);
        if (off == 0 && t < kCelebrateMs) return renderCelebration(t, rev, px);
        if (own >= 0 && off > 0)
            fillGroup(kZones, px, group(own), off == 1 ? p.scaleColor((uint8_t)own) : kWrongRgb,
                      rev);
        fillGroup(kZones, px, group(right),
                  blendRgb(colorRgb(Color::White), p.scaleColor((uint8_t)right),
                           softPulse(t, kPulsePeriodMs, 0, 255)),
                  rev);
        if (off == 0)
            renderResultRing(RingResult::Right, t, px);
        else if (off == 1 && t < kCelebrateRunMs)
            fillRing(kZones, px,
                     blendRgb(colorRgb(Color::Green), colorRgb(Color::White),
                              softPulse(t, kCelebrateRunMs, 0, 255)));
        if (hide) renderAnonymousResolved(p, now, px);
        return;
    }
    if (r.phase == Phase::Open && !p.answerLocked()) {
        px[logicalLed(l, Key::Up)] = freeAnswerRgb(Key::Up);
        px[logicalLed(l, Key::Down)] = freeAnswerRgb(Key::Down);
        if (p.confirmEnter() && own >= 0) px[logicalLed(l, Key::Enter)] = freeKeyRgb();
    }
    if (own < 0) return;
    Rgb c = r.anonymous ? colorRgb(Color::White) : p.scaleColor((uint8_t)own);
    if (p.valueShown(now))
        renderScaleColumn(p, (uint8_t)own, chosenKeyRgb(p, c, now), kLevelSelect, rev, px,
                          r.anonymous);
    if (p.confirmed()) fillRing(kZones, px, c);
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

// A scale with tilt as the source, open (owner, 2026-11-10): the whole
// column glows dimmed in the colour of the own value
// (Participant::scaleColor()), the value's LEDs in white mark its place
// (scaleSpot()), and the ring takes the colour once the bridge confirmed the
// value. Dark until the first reading. White alone in an anonymous round.
inline void renderTilt(const Participant& p, Rgb* px) {
    const Participant::Round& r = p.round();
    uint8_t val = p.value();
    if (val == kNoValue || r.max < r.min || val < r.min || val > r.max) return;
    bool rev = columnReversed(p.inputLage());
    uint8_t idx = (uint8_t)(val - r.min);
    Rgb c = r.anonymous ? colorRgb(Color::White) : p.scaleColor(idx);
    ScaleSpot at = scaleSpot((uint8_t)(r.max - r.min + 1), r.min == 0, idx);
    fillColumn(kZones, px, kZones.columnCount, scaleRgb(c, kLevelDimmed), rev);
    fillGroup(kZones, px, at.at, colorRgb(Color::White), rev);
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

// The answer review (owner, 2026-11-10): the column shows one of its
// kColumnValues places per question (columnGroup()), the oldest where it
// starts in reading direction: green right, kWrongRgb wrong, white at
// kLevelFaint not answered; the rest stays dark.
inline void renderReview(const Participant& p, Rgb* px) {
    bool rev = columnReversed(p.inputLage());
    for (uint8_t n = 0; n < kZones.columnCount; n++) px[kZones.columnLed(n, rev)] = Rgb{};
    for (uint8_t i = 0; i < p.reviewCount() && i < kColumnValues; i++) {
        Participant::Outcome o = p.reviewOutcome(i);
        Rgb c = scaleRgb(colorRgb(Color::White), kLevelFaint);
        if (o == Participant::Outcome::Right) c = colorRgb(Color::Green);
        if (o == Participant::Outcome::Wrong) c = kWrongRgb;
        fillGroup(kZones, px, columnGroup(kZones.columnCount, kColumnValues, false, i), c, rev);
    }
}

// A colour mark on the ring (QuizMarksMsg), the same on every board: colour
// A on the upper right and the lower left quarter (places 0, 1, 4, 5), B on
// the other two. Rev 1: A on the upper right and lower left corner.
inline void renderMark(uint8_t mark, uint8_t level, Rgb* px) {
    ringPlaces(kZones, px, 0x33, scaleRgb(colorRgb(markColorA(mark)), level));
    ringPlaces(kZones, px, 0xCC, scaleRgb(colorRgb(markColorB(mark)), level));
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
// runs, ceil(8 * left / duration) places clockwise from the top (rev 1 thus
// ceil(4 * left / duration) corners from the upper right), else the whole
// ring, in c.
inline void renderRingClock(const Participant& p, uint32_t now, Rgb c, Rgb* px) {
    const Participant::Round& r = p.round();
    uint8_t lit = kRingPlaces;
    if (r.answering == 0 && r.answerMs != 0 && r.deadlineKnown)
        lit = ringClockPlaces((int32_t)(r.deadline - now), r.answerMs);
    ringClock(kZones, px, lit, c);
}

// Farbkarussell (owner, 2026-12-15; GameConfig.h kCarousel*): the answer
// keys of an open choice round the centre key cycles through, in answer
// order, and the time since the round's start. Off (count 0) while the device
// has an answer, before the round's start, and when the centre key is an
// answer itself.
struct Carousel {
    uint8_t count = 0;
    Key keys[4] = {};
    uint32_t t = 0;
    uint32_t step() const { return t / kCarouselStepMs; }
    // The key whose colour the centre shows, and the one before it.
    Key current() const { return keys[step() % count]; }
    Key before() const { return keys[(step() + count - 1) % count]; }
};

// The Farbkarussell over the answer keys of round r, from its start.
inline Carousel keyCarousel(const Participant::Round& r, uint32_t now) {
    Carousel c;
    if (!r.startKnown || (int32_t)(now - r.startMs) < 0) return c;
    for (Key k : kAnswerKeys)
        if (r.keyMask & (1u << (uint8_t)k)) c.keys[c.count++] = k;
    c.t = now - r.startMs;
    return c;
}

inline Carousel choiceCarousel(const Participant& p, uint32_t now) {
    const Participant::Round& r = p.round();
    if (!r.known || r.type != RoundType::Choice || r.phase != Phase::Open) return {};
    if (p.value() != kNoValue || (r.keyMask & (1u << (uint8_t)Key::Enter))) return {};
    return keyCarousel(r, now);
}

// The centre LEDs (LedZones centre, clockwise from the top) in the
// Farbkarussell: the colour fades from the key before to the current one
// over kCarouselFadeMs; a light raises the LEDs from kLevelCarouselBase to
// kLevelCarouselPeak, once around per step from the top LED, fading from
// one LED to the next. A single LED pulses once per step.
inline void carouselCentre(const Carousel& c, Rgb* out) {
    uint32_t in = c.t % kCarouselStepMs;
    Rgb col = directionRgb(c.current());
    if (c.step() > 0 && in < kCarouselFadeMs)
        col = blendRgb(directionRgb(c.before()), col, (uint8_t)(255u * in / kCarouselFadeMs));
    Rgb base = scaleRgb(col, kLevelCarouselBase), peak = scaleRgb(col, kLevelCarouselPeak);
    uint8_t n = kZones.centreCount;
    if (n == 1) {
        out[0] = blendRgb(base, peak, (uint8_t)lroundf(255.0f * pulseWave(c.t, kCarouselStepMs)));
        return;
    }
    float w[kMaxCentreLeds] = {};
    float pos = (float)n * (float)in / (float)kCarouselStepMs;
    uint8_t i = (uint8_t)pos;
    float f = pos - (float)i;
    w[i % n] += 1.0f - f;
    w[(i + 1) % n] += f;
    for (uint8_t j = 0; j < n; j++) out[j] = blendRgb(base, peak, (uint8_t)lroundf(255.0f * w[j]));
}

// The centre key's light in an open choice round, one colour per centre
// LED: the Farbkarussell while the device has no answer, the answer's colour
// at kLevelCarouselPeak once it has one, turning white and brightening while
// the centre key is held toward a release; in an anonymous round white for
// every answer, pulsing until the bridge confirms it. False when it shows
// neither.
// mute: the centre key takes no input then, so a press of it glows
// (renderGlow).
inline bool choiceCentre(const Participant& p, uint32_t now, Rgb* out, bool& mute) {
    const Participant::Round& r = p.round();
    if (!r.known || r.type != RoundType::Choice || r.phase != Phase::Open) return false;
    uint8_t val = p.value();
    if (r.anonymous ? val != kNoValue : val >= 1 && val <= 4) {
        Rgb c = r.anonymous ? scaleRgb(colorRgb(Color::White),
                                       p.confirmed() ? kLevelCarouselPeak : pulseLevel(now))
                            : scaleRgb(directionRgb(kAnswerKeys[val - 1]), kLevelCarouselPeak);
        mute = !p.rule().release;
        if (!mute) {
            uint32_t held = p.enterHeldMs(now);
            if (held > kReleaseHoldMs) held = kReleaseHoldMs;
            c = blendRgb(c, colorRgb(Color::White), (uint8_t)(255u * held / kReleaseHoldMs));
        }
        for (uint8_t i = 0; i < kZones.centreCount; i++) out[i] = c;
        return true;
    }
    Carousel k = choiceCarousel(p, now);
    if (k.count == 0) return false;
    carouselCentre(k, out);
    // Buzzer teilen: held, it takes back the answer given before.
    mute = p.backPerson() == 0;
    if (!mute) {
        uint32_t held = p.enterHeldMs(now);
        if (held > kReleaseHoldMs) held = kReleaseHoldMs;
        for (uint8_t i = 0; i < kZones.centreCount; i++)
            out[i] =
                blendRgb(out[i], colorRgb(Color::White), (uint8_t)(255u * held / kReleaseHoldMs));
    }
    return true;
}

// The keys of the right answers (rightMask()) at the resolution.
inline void renderRightKeys(Lage l, uint8_t rights, Rgb* px) {
    for (uint8_t a = 0; a < 4; a++)
        if (rights & (1u << a))
            px[logicalLed(l, kAnswerKeys[a])] = scaleRgb(colorRgb(Color::Green), kLevelRight);
}

// Choice round (owner, 2026-11-18, SYSTEM.md "Entscheidungen v7"; colours
// owner 2026-11-28; levels in GameConfig.h): one press gives the answer,
// Enter releases it. Every answer key in its direction colour until the
// resolution. The centre key's light while the round is open comes from
// choiceCentre(). An anonymous round shows only that an answer is in
// (GameConfig.h).
// Resolution (GameConfig.h): keys, ring and column show the result alone. The
// own key pulses green or orange red. A wrong answer fills the column in
// kWrongRgb for as long as a right one celebrates (kCelebrateMs); then the
// column goes dark and the right keys light up.
inline void renderChoice(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    const auto& answers = kAnswerKeys;
    auto inMask = [&](Key k) { return (r.keyMask & (1u << (uint8_t)k)) != 0; };
    uint8_t val = p.value();
    bool given = val >= 1 && val <= 4;
    Rgb own = given ? directionRgb(answers[val - 1]) : Rgb{};
    const uint8_t rights = rightMask(r.correct, r.multi) & 0x0F;
    if (r.phase == Phase::Closed && rights) {
        bool peek = p.peeking(now);
        if (r.anonymous && !peek) return renderAnonymousResolved(p, now, px);
        uint32_t t = now - (peek ? p.peekMs() : r.resultMs);
        bool right = given && rightAnswer(r.correct, r.multi, val);
        bool wrong = given && !right;
        bool fresh = t < kCelebrateMs;
        if (right && fresh)
            renderCelebration(t, rev, px);
        else
            renderResultRing(right   ? RingResult::Right
                             : wrong ? RingResult::Wrong
                                     : RingResult::None,
                             t, px);
        if (wrong && fresh)
            fillColumn(kZones, px, kZones.columnCount, kWrongRgb, rev);
        else
            renderRightKeys(l, rights, px);
        if (given)
            px[logicalLed(l, answers[val - 1])] =
                scaleRgb(right ? colorRgb(Color::Green) : kWrongFullRgb,
                         softPulse(t, kPulsePeriodMs, kLevelDimmed, kLevelBright));
        return;
    }
    const Rgb white = colorRgb(Color::White);
    if (r.phase == Phase::Closed) {
        if (r.anonymous && val != kNoValue)
            px[logicalLed(l, Key::Enter)] = scaleRgb(white, kLevelDimmed);
        else if (given)
            px[logicalLed(l, answers[val - 1])] = scaleRgb(own, kLevelDimmed);
        uint32_t t = now - r.closedMs;
        if (t < kClosedShowMs)
            fillRing(kZones, px,
                     scaleRgb(kWarmWhiteRgb,
                              softPulse(t, kClosedShowMs / 2, kLevelDimmed, kLevelBright)));
        return;
    }
    if (r.anonymous && val != kNoValue)
        return renderRingClock(p, now, scaleRgb(white, kLevelGiven), px);
    if (!given) {
        for (Key k : answers)
            if (inMask(k)) px[logicalLed(l, k)] = freeAnswerRgb(k);
        // Farbkarussell: the key whose colour the centre shows glows up.
        Carousel c = choiceCarousel(p, now);
        if (c.count) {
            Key k = c.current();
            px[logicalLed(l, k)] = scaleRgb(
                directionRgb(k), softPulse(c.t, kCarouselStepMs, kLevelFree, kLevelCarouselKey));
        }
        renderRingClock(p, now, freeKeyRgb(), px);
        return;
    }
    // Given: its colour, pulsing until the bridge confirms it.
    uint8_t lvl = p.confirmed() ? kLevelGiven : pulseLevel(now);
    px[logicalLed(l, answers[val - 1])] = scaleRgb(own, lvl);
    renderRingClock(p, now, scaleRgb(own, kLevelGiven), px);
}

// Stimmen verteilen (owner, 2026-12-19): the column shows the round's votes
// per player as groups of LEDs from where it starts in reading direction
// (columnGroup(), the first LED of each group of two or more dark): the own
// votes in their answer colours, up, right, down, left, then the free ones
// faintly white. The newest vote pulses until the bridge confirms it. Answer
// keys glow faintly while votes are free and light up with an own vote;
// once every vote is given the keys without one go out. The ring is the
// clock in white, brighter with every vote given. A direction pressed with
// every vote given flashes the column (kVotesFullMs). Closed: the own votes
// dimmed until the next round, the ring warm white as in a choice. The
// centre key's light comes from votesCentre(). In an anonymous round the own
// votes are white in the order given and the keys do not show them.
inline void renderVotes(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    if (r.max < 1 || r.max > votes::kMax) return;
    Lage l = p.inputLage();
    bool rev = columnReversed(l);
    bool open = r.phase == Phase::Open;
    uint8_t c[votes::kAnswers];
    votes::decode(p.value(), c);
    bool full = p.votesFull();
    uint8_t count = kZones.columnCount;
    auto group = [&](uint8_t g, Rgb col) {
        ColumnSpan s = columnGroup(count, r.max, false, g);
        for (uint8_t n = s.first; n < s.end && n < count; n++)
            if (!(s.end - s.first >= 2 && n == s.first)) px[kZones.columnLed(n, rev)] = col;
    };
    bool newest = open && !p.confirmed() && p.lastVote() < votes::kAnswers && c[p.lastVote()] != 0;
    uint8_t g = 0;
    for (uint8_t a = 0; a < votes::kAnswers; a++)
        for (uint8_t i = 0; i < c[a] && g < r.max; i++, g++) {
            uint8_t lvl = open ? kLevelGiven : kLevelDimmed;
            bool pulse =
                open && !p.confirmed() && (!newest || (a == p.lastVote() && i + 1 == c[a]));
            if (r.anonymous) pulse = open && !p.confirmed() && (!newest || g + 1 == p.votesGiven());
            if (pulse) lvl = pulseLevel(now);
            group(g, scaleRgb(r.anonymous ? colorRgb(Color::White) : directionRgb(kAnswerKeys[a]),
                              lvl));
        }
    if (open)
        for (; g < r.max; g++) group(g, freeKeyRgb());
    for (uint8_t a = 0; a < votes::kAnswers; a++) {
        Key k = kAnswerKeys[a];
        if (!(r.keyMask & (1u << (uint8_t)k))) continue;
        if (c[a] != 0 && !r.anonymous)
            px[logicalLed(l, k)] = scaleRgb(directionRgb(k), open ? kLevelGiven : kLevelDimmed);
        else if (open && !full)
            px[logicalLed(l, k)] = freeAnswerRgb(k);
    }
    if (!open) {
        uint32_t t = now - r.closedMs;
        if (t < kClosedShowMs)
            fillRing(kZones, px,
                     scaleRgb(kWarmWhiteRgb,
                              softPulse(t, kClosedShowMs / 2, kLevelDimmed, kLevelBright)));
        return;
    }
    renderRingClock(p, now, full ? scaleRgb(colorRgb(Color::White), kLevelGiven) : freeKeyRgb(),
                    px);
    uint32_t hit = p.votesFullMs();
    if (hit != 0 && now - hit < kVotesFullMs)
        fillColumn(kZones, px, count, colorRgb(Color::White), rev);
}

// The centre key's light in an open votes round: the Farbkarussell while
// votes are free, white at kLevelCarouselPeak once every vote is given; with
// an own vote it turns white and brightens while the centre key is held
// toward taking the votes back. mute: the centre key takes no input then.
inline bool votesCentre(const Participant& p, uint32_t now, Rgb* out, bool& mute) {
    const Participant::Round& r = p.round();
    if (!r.known || r.type != RoundType::Votes || r.phase != Phase::Open) return false;
    if (p.votesFull()) {
        Rgb w = scaleRgb(colorRgb(Color::White), kLevelCarouselPeak);
        for (uint8_t i = 0; i < kZones.centreCount; i++) out[i] = w;
    } else {
        Carousel k = keyCarousel(r, now);
        if (k.count == 0) return false;
        carouselCentre(k, out);
    }
    mute = p.value() == kNoValue && p.backPerson() == 0;
    if (!mute) {
        uint32_t held = p.enterHeldMs(now);
        if (held > kReleaseHoldMs) held = kReleaseHoldMs;
        for (uint8_t i = 0; i < kZones.centreCount; i++)
            out[i] =
                blendRgb(out[i], colorRgb(Color::White), (uint8_t)(255u * held / kReleaseHoldMs));
    }
    return true;
}

// ── Buzzer teilen (Share.h; levels in GameConfig.h) ─────────────────────────

// The part of person 1-4 on the ring in c, as the players read it: the places
// turn with the orientation like the keys.
inline void sharePart(const Participant& p, uint8_t person, Rgb c, Rgb* px) {
    const uint8_t mask = share::ringPart(p.people(), person);
    const uint8_t turn = (uint8_t)(2 * lageRotation(p.inputLage()) % kRingPlaces);
    ringPlaces(kZones, px, (uint8_t)((mask << turn) | (mask >> (kRingPlaces - turn))), c);
}

// The colour of a person's part: white in an anonymous round.
inline Rgb shareRgb(const Participant& p, uint8_t person) {
    const Participant::Round& r = p.round();
    return r.type != RoundType::Idle && r.anonymous ? colorRgb(Color::White)
                                                    : share::personRgb(person);
}

// Between rounds: the parts of a shared buzzer faintly in the persons'
// colours. While the players set how many they are (Participant::peopleOpen),
// Up and Down light white and the ring and the column show the persons
// brightly, one of four blocks of the column each; one person alone is white.
inline void renderSharePeople(const Participant& p, uint32_t now, Rgb* px) {
    const bool open = p.peopleOpen(now);
    const uint8_t n = p.people();
    if (!open && n < 2) return;
    fillRing(kZones, px, Rgb{});
    const uint8_t lvl = open ? kLevelBright : kLevelFaint;
    const bool rev = columnReversed(p.inputLage());
    for (uint8_t i = 1; i <= n; i++) {
        const Rgb c = scaleRgb(n > 1 ? shareRgb(p, i) : colorRgb(Color::White), lvl);
        sharePart(p, i, c, px);
        if (open)
            fillGroup(kZones, px,
                      columnGroup(kZones.columnCount, share::kMaxPeople, false, (uint8_t)(i - 1)),
                      c, rev);
    }
    if (!open) return;
    if (n < share::kMaxPeople) px[logicalLed(p.inputLage(), Key::Up)] = freeKeyRgb();
    if (n > 1) px[logicalLed(p.inputLage(), Key::Down)] = freeKeyRgb();
}

// The open round of a shared buzzer: the part whose turn it is pulses, the
// ones that answered glow, the waiting ones glow faintly. An answer going in
// blinks its part off once. While the centre key is held toward taking an
// answer back, the part it belongs to pulses.
inline void renderShareRing(const Participant& p, uint32_t now, Rgb* px) {
    fillRing(kZones, px, Rgb{});
    const uint8_t back = p.enterHeldMs(now) ? p.backPerson() : 0;
    const uint8_t turn = back ? back : p.person();
    const bool done = !back && p.everyoneIn();
    for (uint8_t i = 1; i <= p.people(); i++) {
        const bool in = p.personValue(i) != kNoValue;
        uint8_t lvl = in ? kLevelGiven : kLevelFaint;
        if (i == turn && p.passing() && !back)
            lvl = p.passingMs(now) < kShareBlinkMs ? 0 : kLevelGiven;
        else if (i == turn && !done)
            lvl = softPulse(now, kPulsePeriodMs, kLevelFree, kLevelBright);
        else if (done && i != turn && !p.round().anonymous)
            lvl = kLevelDimmed;  // the one in front shows its answer
        sharePart(p, i, scaleRgb(shareRgb(p, i), lvl), px);
    }
}

// The closed round of a shared buzzer. Without a result the parts of the
// persons with an answer glow dimmed. With one the right keys in green (a
// choice) or the column (a rainbow scale) show what was right, and each part
// its person's result: green, kWrongRgb, or kNotGivenRgb without an answer. An
// anonymous round shows the warm white ring alone.
inline void renderShareClosed(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    const Lage l = p.inputLage();
    const uint8_t rights =
        r.type == RoundType::Choice ? (uint8_t)(rightMask(r.correct, r.multi) & 0x0F) : 0;
    const bool rainbow =
        r.type == RoundType::Scale && r.rainbow && r.correct >= 1 && r.correct <= kRainbowSteps;
    if (!rights && !rainbow) {
        const uint32_t t = now - r.closedMs;
        if (t < kClosedShowMs)
            return fillRing(kZones, px,
                            scaleRgb(kWarmWhiteRgb,
                                     softPulse(t, kClosedShowMs / 2, kLevelDimmed, kLevelBright)));
        for (uint8_t i = 1; i <= p.people(); i++)
            if (p.personValue(i) != kNoValue)
                sharePart(p, i, scaleRgb(shareRgb(p, i), kLevelDimmed), px);
        return;
    }
    if (r.anonymous) return fillRing(kZones, px, scaleRgb(kWarmWhiteRgb, kLevelFaint));
    renderRightKeys(l, rights, px);
    if (rainbow) {
        const uint8_t right = (uint8_t)(r.correct - 1);
        fillGroup(kZones, px, scaleGroup(kRainbowSteps, false, right),
                  blendRgb(colorRgb(Color::White), p.scaleColor(right),
                           softPulse(now - r.resultMs, kPulsePeriodMs, 0, 255)),
                  columnReversed(l));
    }
    for (uint8_t i = 1; i <= p.people(); i++) {
        const uint8_t v = p.personValue(i);
        Rgb c = scaleRgb(kNotGivenRgb, kLevelDimmed);
        if (v != kNoValue) {
            const int off = (int)v - (int)r.correct;
            const bool right = rainbow ? off <= kReviewScaleSteps && -off <= kReviewScaleSteps
                                       : rightAnswer(r.correct, r.multi, v);
            c = right ? colorRgb(Color::Green) : kWrongRgb;
        }
        sharePart(p, i, c, px);
    }
}

// An orientation that waits for Enter (owner, 2026-11-28; hold waehlen): one
// white light runs around the ring from the top toward the turn the change
// animation will take, once per kLageOfferRunMs; Enter pulses white.
inline void renderLageOffer(const Participant& p, Lage offer, uint32_t now, Rgb* px) {
    LageAnimPlan plan = lageAnimPlan(p.inputLage(), offer);
    float a = 360.0f * (float)(now % kLageOfferRunMs) / (float)kLageOfferRunMs;
    ringWave(kZones, px, plan.dir > 0 ? a : -a, 1, Rgb{}, colorRgb(Color::White));
    px[kZones.keyLed(Key::Enter)] =
        scaleRgb(colorRgb(Color::White), softPulse(now, kPulsePeriodMs, kLevelFaint, kLevelBright));
}

// The turn a round or pause asks for (GameConfig.h kLockPulseMs, LightWitch
// #575), over scene layers: while the device stands in another known
// orientation, one white light runs around the ring in the direction to
// turn the device; to or from flat the ring pulses white. Once it
// stands in it between rounds, Enter pulses white until it is pressed.
inline void renderTurn(const Participant& p, uint32_t now, Rgb* px) {
    Rgb white = colorRgb(Color::White);
    if (p.turnConfirmShown()) {
        px[kZones.keyLed(Key::Enter)] =
            scaleRgb(white, softPulse(now, kPulsePeriodMs, kLevelFaint, kLevelBright));
        return;
    }
    Lage from = p.lage(), to = requiredLage(p.round().hold);
    if (!p.lageRequested() || p.lageFulfilled() || from == Lage::Unknown || to == Lage::Unknown)
        return;
    if (from == Lage::Liegend || to == Lage::Liegend) {
        fillRing(kZones, px,
                 scaleRgb(white, softPulse(now, kLockPulseMs, kLevelFaint, kLevelBright)));
        return;
    }
    // The change animation moves the direction colours against the turn
    // (they stay with the player's directions): the device turns the other
    // way, clockwise from hochkant to quer.
    int8_t turn = (int8_t)-lageAnimPlan(from, to).dir;
    float a = 360.0f * (float)(now % kLageOfferRunMs) / (float)kLageOfferRunMs;
    ringWave(kZones, px, turn > 0 ? a : -a, 1, Rgb{}, white);
}

// Aufglimmen (GameConfig.h kLevelGlow): a key pressed within kGlowMs whose
// LED is dark glows white; the buzz key lights the ring when all of it is
// dark. Not while the centre key shows the room colour.
inline void renderGlow(const Participant& p, uint32_t now, Rgb* px) {
    Key k = p.glowKey(now);
    if (k == Key::None || p.roomFlashOn(now)) return;
    Rgb glow = scaleRgb(colorRgb(Color::White), kLevelGlow);
    auto dark = [](const Rgb& c) { return c.r == 0 && c.g == 0 && c.b == 0; };
    if (k == Key::Buzz) {
        for (uint8_t i = 0; i < kZones.ringCount; i++)
            if (!dark(px[kZones.ring[i]])) return;
        fillRing(kZones, px, glow);
        return;
    }
    uint8_t led = kZones.keyLed(k);
    if (led != kNoLed && dark(px[led])) px[led] = glow;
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

// Pause of the session (owner, 2026-12-21): the keys are free to try out. The
// round's keys glow faintly in their colours, all five between rounds; a held
// key lights bright, the held buzz key the ring.
inline void renderPause(const Participant& p, Rgb* px) {
    const Participant::Round& r = p.round();
    for (Key phys : kLitKeys) {
        Key k = roundKey(logicalInput(p.inputLage(), phys));
        bool counts = r.type == RoundType::Idle || (r.keyMask & (1u << (uint8_t)k));
        uint8_t lvl = p.keyDown(phys) ? kLevelBright : counts ? kLevelFaint : 0;
        px[kZones.keyLed(phys)] = scaleRgb(directionRgb(k), lvl);
    }
    if (p.keyDown(Key::Buzz)) fillRing(kZones, px, colorRgb(Color::White));
}

// Teacher device as the hub's remote (owner, 2026-12-08, variant A): it shows
// no round. The keys that act at the hub light white: Buzz, and Left and
// Right between rounds (another question), the centre key in a round (one
// stage back); in a choice the answer keys too, in their colours (they mark,
// set, change or take out the right answer, #589). A closed Schnellrunde
// waiting for Ja or Nein lights Up green and Down red instead of Buzz
// (owner, 2026-12-18). Each press flashes the column for kTeacherPressShowMs.
inline void renderTeacherKeys(const Participant& p, uint32_t now, Rgb* px) {
    const Participant::Round& r = p.round();
    auto lit = [&](Key k, Rgb c) {
        if (kZones.keyLed(k) != kNoLed) px[kZones.keyLed(k)] = c;
    };
    if (r.paused) return lit(Key::Buzz, freeKeyRgb());  // it ends the pause
    bool ready = !r.known || r.type == RoundType::Idle;
    bool judge = !ready && r.type == RoundType::Race && !r.raise && r.phase == Phase::Closed &&
                 r.answering && !(r.winner && !r.winnerWrong);
    if (judge) {
        lit(Key::Up, freeAnswerRgb(Key::Up));
        lit(Key::Down, freeAnswerRgb(Key::Down));
    } else {
        lit(Key::Buzz, freeKeyRgb());
    }
    if (ready) {
        lit(Key::Left, freeKeyRgb());
        lit(Key::Right, freeKeyRgb());
    } else {
        lit(Key::Enter, freeKeyRgb());
    }
    if (!ready && r.type == RoundType::Choice)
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
// nothing. In an anonymous round $choice is white and a bar of $value shows
// only while the player sets it (Participant::valueShown()).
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
        c = inRound && r.anonymous ? colorRgb(Color::White) : directionRgb(p.ownKey());
    }
    switch (pat) {
        case ShowPattern::Bar: {
            float f = (float)y.level / 254.0f;
            if (y.level == kShowOwnValue) {
                uint8_t v = p.value() != kNoValue ? p.value() : p.scaleStart();
                if (v == kNoValue || r.max < r.min || v < r.min || v > r.max) return;
                if (p.value() != kNoValue && !p.valueShown(now)) return;
                // The scale's own fill (scaleSpot()).
                ScaleSpot g =
                    scaleSpot((uint8_t)(r.max - r.min + 1), r.min == 0, (uint8_t)(v - r.min));
                return fillColumn(kZones, px, g.at.end, c, rev);
            }
            return columnLevel(kZones, px, f * kZones.columnCount, c, rev);
        }
        case ShowPattern::Run:
            return columnHead(kZones, px, now, kShowRunMs, c, rev);
        case ShowPattern::Timer: {
            float f = clockLeft(p, now);
            if (zone == ShowZone::Ring)
                return ringClock(kZones, px, (uint8_t)ceilf(kRingPlaces * f), c);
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

// The direct column's kDirectColumn places (from LED1) on the column: each
// place on its group of LEDs (columnGroup()).
inline void renderDirectColumn(const uint8_t* d, Rgb* px) {
    static_assert(kDirectColumn == kColumnValues, "direct column = the column's places");
    for (uint8_t n = 0; n < kZones.columnCount; n++) {
        uint8_t i = columnValueAt(kZones.columnCount, kDirectColumn, false, n);
        px[kZones.columnLed(n, false)] = {d[3 * i], d[3 * i + 1], d[3 * i + 2]};
    }
}

// The direct ring's kDirectRing places (from the top, clockwise) on the
// ring: each LED the mean of its places (rev 1: a corner of two).
inline void renderDirectRing(const uint8_t* d, Rgb* px) {
    static_assert(kDirectRing == kRingPlaces, "direct ring = the ring's places");
    for (uint8_t j = 0; j < kZones.ringCount; j++) {
        uint16_t sum[3] = {0, 0, 0};
        uint8_t n = 0;
        for (uint8_t k = 0; k < kRingPlaces; k++) {
            if (kZones.ringPlace[k] != j) continue;
            for (uint8_t c = 0; c < 3; c++) sum[c] += d[3 * k + c];
            n++;
        }
        if (n)
            px[kZones.ring[j]] = {(uint8_t)((sum[0] + n / 2) / n), (uint8_t)((sum[1] + n / 2) / n),
                                  (uint8_t)((sum[2] + n / 2) / n)};
    }
}

// Direct mode: the pixels of QuizLeds in the device's own frame; over them
// the beat (column and ring) and over that the hold (column). While the beat
// fills upward the upper ring LEDs light white as the target the column
// fills toward (owner, 2026-12-08: no flash of the whole ring at the full
// moment); filling to the middle, the middle of the column is the target
// and the ring keeps the picture. A press shows its rating on the whole ring.
// QuizLeds holds the column's and the ring's places; each board shows them
// on its own LEDs (renderDirectColumn(), renderDirectRing()).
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
            ringPlaces(kZones, px, 0x83, colorRgb(Color::White));  // places 7, 0, 1: the top
    }
    uint16_t hold = p.holdFill(now, kZones.columnCount);
    if (hold == Participant::kHoldDone)
        fillColumn(kZones, px, kZones.columnCount, colorRgb(Color::White));
    else if (hold != Participant::kHoldNone)
        renderColumnFill(hold, p.holdRgb(), px);
}

// Full frame while the device is in a session. px has kLedCount entries.
// calm (optional) tells whether the column is free for the device's calm
// breath: between rounds without an avatar's look (owner, 2026-12-15), while
// no hold and no answer review draw on it. look (optional) tells whether the
// column shows an avatar's look (renderLookColumn()), a slow fade over many
// LEDs (LedDriver::setPixelHue). centre (optional) tells whether
// the frame drew every centre LED itself (choiceCentre()), so the twin keeps
// its own colour; a status dot with a warning keeps the warning.
inline void renderParticipantState(const Participant& p, uint32_t now, Rgb* px,
                                   bool* calm = nullptr, bool* centre = nullptr,
                                   bool* look = nullptr) {
    if (calm) *calm = false;
    if (look) *look = false;
    if (centre) *centre = false;
    sessionKeyColors() = p.keyColors();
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
    auto inMask = [&](Key k) { return (r.keyMask & (1u << (uint8_t)k)) != 0; };
    // The round's display rules for the device's state; an anonymous round
    // with its resolution keeps the house style.
    uint8_t showCount = 0;
    const ShowLayer* show = p.showLayers(showCount, now);
    bool painted = false;  // scene layers or the flash drew
    Rgb mid[kMaxCentreLeds];
    bool midOn = false, midMute = false;  // choiceCentre() drew mid

    if (anim.on) {
        renderLageAnim(anim, now, px);
    } else if (locked) {
        // Keys and column stay dark; the ring shows the turn (renderTurn).
        if (r.paused) renderPause(p, px);
    } else if (p.namingOpen(now)) {
        renderNaming(p, now, px);
    } else if (p.lookShown()) {
        renderLayers(p, p.look(), p.lookCount(), false, now, px);
        painted = true;
    } else if (p.sharing() && r.phase == Phase::Closed) {
        renderShareClosed(p, now, px);
    } else if (show && !p.anonymousResolved()) {
        renderLayers(p, show, showCount, true, now, px);
        painted = true;
    } else if (r.known && r.type == RoundType::Idle && r.ended) {
        renderEnded(p, now, px);
    } else if (r.known && r.type == RoundType::Idle && p.avatarLook()) {
        // Owner, 2026-12-08: between rounds the column breathes softly in
        // the look of the device's avatar.
        renderLookColumn(*p.avatarLook(), now, kLevelDimmed, rev, px);
        if (look) *look = true;
    } else if (r.known && r.type == RoundType::Idle) {
        // Owner, 2026-12-15: without an avatar the column breathes in the
        // device's own colours, as in standby (the caller draws it).
        if (calm) *calm = !p.peopleOpen(now);
    } else if (r.known && r.type == RoundType::Letgo) {
        renderLetgo(p, now, px);
    } else if (r.known && r.type != RoundType::Idle && r.phase != Phase::Announced) {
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
                if (shown != kNoValue && r.max >= r.min && shown >= r.min && shown <= r.max) {
                    // An own value of an anonymous round: white, on the
                    // column only while the player sets it.
                    bool plain = r.anonymous && val != kNoValue;
                    uint8_t idx = (uint8_t)(shown - r.min);
                    Rgb c = plain ? colorRgb(Color::White) : p.scaleColor(idx);
                    renderScaleColumn(p, plain && !p.valueShown(now) ? kNoValue : idx, c,
                                      scaleSelectLevel(p, now), rev, px, plain);
                    if (p.confirmed()) fillRing(kZones, px, c);
                } else {
                    renderScaleColumn(p, kNoValue, {}, 0, rev, px);
                }
                // The console's countdown (link `game countdown`) on a device
                // without a value: the ring is the clock, as in a choice.
                if (p.countdownMe()) renderRingClock(p, now, freeKeyRgb(), px);
                break;
            }
            case RoundType::Race: {
                if (r.raise) {
                    renderRaise(p, now, px);
                    break;
                }
                bool winner = r.winner != 0 && r.winner == p.number();
                if (winner && r.winnerWrong) {
                    fillColumn(kZones, px, kZones.columnCount, kWrongRgb);
                } else if (winner && now - r.resultMs < kCelebrateMs) {
                    renderCelebration(now - r.resultMs, rev, px);
                } else if (winner) {
                    renderResultRing(RingResult::Right, now - r.resultMs, px);
                    fillColumn(kZones, px, kZones.columnCount, colorRgb(Color::Green));
                } else if (p.answeringMe()) {
                    renderAnswering(p, now, px);
                } else if ((r.winner == 0 || r.winnerWrong) && val != kNoValue) {
                    // Pressed: white until confirmed, then the ring glows blue;
                    // also while the winner so far was rated wrong.
                    fillRing(kZones, px, colorRgb(p.confirmed() ? Color::Blue : Color::White));
                } else if (r.phase == Phase::Open && inMask(Key::Buzz) && r.startKnown &&
                           !p.beforeStart(now)) {
                    // The ring lights at the start; with a time limit it is the
                    // clock until the device presses (owner, 2026-12-17).
                    if (p.countdownMe())
                        renderRingClock(p, now, freeKeyRgb(), px);
                    else
                        fillRing(kZones, px, freeKeyRgb());
                }
                break;
            }
            case RoundType::Choice:
                renderChoice(p, now, px);
                midOn = choiceCentre(p, now, mid, midMute);
                break;
            case RoundType::Votes:
                renderVotes(p, now, px);
                midOn = votesCentre(p, now, mid, midMute);
                break;
            case RoundType::Move:
                renderMove(p, now, px);
                if (look) *look = p.avatarLook() != nullptr;
                break;
            default:
                break;
        }
    }

    // Buzzer teilen: the ring belongs to the persons.
    if (!anim.on && !locked && !p.lookShown() && !p.namingOpen(now) && r.known) {
        if (p.sharing() && r.phase == Phase::Open)
            renderShareRing(p, now, px);
        else if (r.type == RoundType::Idle && !r.ended)
            renderSharePeople(p, now, px);
    }

    // A flash over the whole device, not during the change animation.
    if (p.flashOn(now) && !anim.on) {
        Rgb f = p.flashRgb();
        for (uint16_t i = 0; i < kZones.count; i++) px[i] = f;
        painted = true;
        midOn = false;
    }
    if (painted && reserved) px[kZones.dot] = dot;

    if (!anim.on && !locked) {
        Lage offer = p.lageOffer();
        if (offer != Lage::Unknown) {
            renderLageOffer(p, offer, now, px);
            midOn = false;
        }
    }
    if (!anim.on) {
        renderTurn(p, now, px);
        if (p.turnConfirmShown()) midOn = false;
    }
    // A press of a centre key that takes no input glows (renderGlow).
    if (midMute && p.glowKey(now) == Key::Enter && !p.roomFlashOn(now)) midOn = false;
    if (midOn) {
        for (uint8_t i = 0; i < kZones.centreCount; i++)
            if (!(reserved && kZones.centre[i] == kZones.dot)) px[kZones.centre[i]] = mid[i];
        if (centre) *centre = true;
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
    if ((calm && *calm) || (look && *look)) {
        uint32_t done = p.holdDoneMs();
        bool holding = p.holdView(now).needMs != 0 || (done != 0 && now - done < kHoldDoneMs);
        if (painted || holding || p.reviewShown()) {
            if (calm) *calm = false;
            if (look) *look = false;
        }
    }
}

// A member's light; the centre key between rounds shows the room colour on
// the ring for kRoomFlashMs (owner, 2026-12-10), outside direct mode.
inline void renderParticipant(const Participant& p, uint32_t now, Rgb* px, bool* calm = nullptr,
                              bool* look = nullptr) {
    bool centre = false;
    renderParticipantState(p, now, px, calm, &centre, look);
    if (p.roomFlashOn(now) && !p.direct()) fillRing(kZones, px, colorRgb((Color)p.roomColor()));
    renderGlow(p, now, px);
    if (!centre) showTwin(kZones, px);
}

}  // namespace game
