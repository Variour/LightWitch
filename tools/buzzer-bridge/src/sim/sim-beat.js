// What a buzzer in direct mode times and draws by itself (docs/buzzer-api/
// direct.md, "Beat" and "Hold"), as the firmware does it (src/game/
// Participant.h, GameRender.h): the beat, the rating of presses against it,
// and the hold. Times in ms of one clock; pure, no timers.

export const RING_TOP = [7, 0, 1]; // ring places upper left, top, upper right: the beat's target, white
const BASE_STEPS = 31; // the base travels in 1/31 of the column
export const BEAT_RATED_MS = 220; // the ring in the rating colour after a press
export const HOLD_DONE_MS = 300; // the column white once a hold is full
// Firmware palette green and yellow; a miss shows in the orange red of a
// wrong answer (GameTypes.h kWrongRgb), never in red.
export const RATING_COLOR = { perfect: '#00ff00', good: '#ffaa00', miss: '#802800', double: '#802800' };

export class Beat {
  constructor() {
    this.on = false;
    this.gen = null; // the last `game beat` taken
  }

  // A `game beat` for this device: {gen, period, color, perfect, good, keys,
  // restart, fill, base}; period null ends the beat. The same gen again
  // changes nothing.
  apply(cfg, now) {
    if (cfg.gen === this.gen) return;
    this.gen = cfg.gen;
    if (!cfg.period) {
      this.on = false;
      return;
    }
    this.color = cfg.color;
    this.center = cfg.fill === 'center';
    // as on the device: in 1/31 of the column (GameFrames.h kBeatBaseMax)
    this.base = Math.round(((cfg.base ?? 0) * BASE_STEPS) / 100) / BASE_STEPS;
    this.perfect = cfg.perfect;
    this.good = cfg.good;
    this.keys = cfg.keys;
    if (cfg.restart || !this.on) {
      this.on = true;
      this.n = 0; // full moments so far
      this.rated = 0; // the newest full moment with a rated press
      this.startAt = now;
      this.last = null; // the newest full moment, null before the first
      this.lastPeriod = 0; // the period that ended in it
      this.period = cfg.period;
      this.next = now + cfg.period;
      this.pending = null;
      this.ratedAt = null;
    } else {
      // The column filling now keeps its period; the new one starts at the
      // next full moment.
      this.pending = cfg.period;
    }
  }

  stop() {
    this.on = false;
    this.gen = null;
  }

  advance(now) {
    while (this.on && now >= this.next) {
      this.lastPeriod = this.next - (this.last ?? this.startAt);
      this.last = this.next;
      this.n++;
      if (this.pending) {
        this.period = this.pending;
        this.pending = null;
      }
      this.next = this.last + this.period;
    }
  }

  // A key going down at time t: {key, offset, period, rating, n} for a key
  // of the beat, else null. Each press belongs to the nearer full moment;
  // the first one rates by its distance, every further one is double.
  press(key, t) {
    if (!this.on || !this.keys.includes(key)) return null;
    this.advance(t);
    let n, offset, period;
    if (this.last !== null && 2 * (t - this.last) < this.next - this.last) {
      n = this.n;
      offset = t - this.last;
      period = this.lastPeriod;
    } else {
      n = this.n + 1;
      offset = t - this.next;
      period = this.next - (this.last ?? this.startAt);
    }
    let rating = 'double';
    if (n > this.rated) {
      this.rated = n;
      const a = Math.abs(offset);
      rating = a <= this.perfect ? 'perfect' : a <= this.good ? 'good' : 'miss';
    }
    this.ratedAt = t;
    this.rating = rating;
    return { key, offset, period, rating, n };
  }

  // What the beat shows at now: the share 0-1 of the column (of each half
  // with center) in its colour, from the base to full, and the rating
  // colour for the whole ring after a press (null: the picture's ring, with
  // the places at the top white when the column fills upward, RING_TOP).
  draw(now) {
    this.advance(now);
    const from = this.last ?? this.startAt;
    const k = Math.min(1, Math.max(0, (now - from) / (this.next - from)));
    const fill = this.base + (1 - this.base) * k;
    const rated = this.ratedAt !== null && now - this.ratedAt < BEAT_RATED_MS;
    return { fill, center: this.center, color: this.color, ring: rated ? RATING_COLOR[this.rating] : null };
  }
}

// The hold of a device ({key, ms, color}) while its key is held since
// downAt: the column fills over ms in color, then shows white for
// HOLD_DONE_MS; null when the hold shows nothing.
export function drawHold(hold, downAt, now) {
  if (!hold || downAt === undefined || downAt === null) return null;
  const held = now - downAt;
  if (held < hold.ms) return { fill: held / hold.ms, color: hold.color };
  if (held < hold.ms + HOLD_DONE_MS) return { fill: 1, color: '#ffffff' };
  return null;
}
