// Scenes and direct mode of the simulated gateway (docs/usb-link.md, "Scenes
// and direct mode"): the link hello's `caps`, `show` in `game round`, the
// lines `game scene`, `game effect`, `game direct` and `game leds`, the events
// `raw` and `sensor`, and what each virtual buzzer shows (its look). Direct
// mode with `game beat` and `game hold` (link hello cap "beat"): the beat,
// its `timing` lines and the hold run on the virtual buzzer (sim-beat.js).
// `game tilt` (cap "tilt"): the virtual buzzer reports its tilt (sim.pose x, y)
// against the posture at zeroing, bundled into one `tilt` line per 50 ms.
// `game count` (cap "count"): the virtual buzzer counts the presses of its
// buzz key after the first and reports them as `count` lines.
// Checks every line like the firmware: `bad_field` with `field`. No
// animation: a look names its patterns.
import { DIRECTION, HEX, MAX_LAYERS, PATTERNS, STATES, ZONES } from '../core/scene.js';
import { keyFromGateway } from '../core/names.js';
import { Beat, drawHold, RING_TOP } from './sim-beat.js';

export const CAPS = ['beat', 'count', 'direct', 'scene', 'sound', 'tilt'];
// Buzzerboard rev 1 (src/game/GameConfig.h, LedZones.h).
export const LAYOUT = { column: 21, ring: 8, dot: 1, keys: ['up', 'right', 'down', 'left', 'enter'] };
const LED_KEYS = LAYOUT.keys;
const OFF = '#000000';
const RAW_UP_MS = 80; // sim.key: the key goes up this long after it went down
const MAX_LOOKS = 8; // different looks at rest at once (firmware: QuizScene slots)
const MAX_TARGETS = 60; // numbers per target list
const MAX_DIRECT = 60; // devices in direct mode at once
// Keys of the beat and the hold: every key of a board (gateway names).
const BEAT_KEYS = ['buzz', 'up', 'down', 'left', 'right', 'enter', 'l1', 'l2', 'r1', 'r2'];
const BEAT_PERIOD_MIN = 333; // 3 per second, the fastest anything blinks
const BEAT_PERIOD_MAX = 2000;
const HOLD_MS_MIN = 200;
const HOLD_MS_MAX = 5000;
const TILT_HZ_MIN = 5;
const TILT_HZ_MAX = 20;
const MAX_TILT = 12; // devices with tilt at once
const TILT_LINE_MS = 50; // the gateway bundles tilts per this time
const TILT_STEP = 2; // a device sends a change of at least this much
const TILT_REFRESH_MS = 1000; // and its tilt at least this often
const FLASH_GAP_MS = 333; // a device starts at most one flash per this time
const COUNT_REPORT_MS = 500; // counting: a report of the presses this often (GameConfig.h kCountReportMs)
const COUNT_MAX = 255; // counting: presses in one report at most
const CHOICE_STATES = ['chosen', 'closed', 'right', 'wrong'];
const DIR = { up: DIRECTION.up, right: DIRECTION.right, down: DIRECTION.down, left: DIRECTION.left, enter: DIRECTION.center };
const SLOT_KEYS = ['', 'up', 'right', 'down', 'left', 'enter'];

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const isHex = (c) => typeof c === 'string' && HEX.test(c);

// ── Checks ─────────────────────────────────────────────────────────────────
// A layer; round: the layer belongs to a round's show (tokens allowed) in
// that state.
function layerError(l, round, state) {
  if (!isObj(l)) return 'a layer is an object {zone, pattern, color, level}';
  for (const k of Object.keys(l)) if (!['zone', 'pattern', 'color', 'level'].includes(k)) return `unknown layer field ${k}`;
  if (!ZONES.includes(l.zone)) return `zone must be ${ZONES.join(', ')}`;
  if (!PATTERNS.includes(l.pattern)) return `pattern must be ${PATTERNS.join(', ')}`;
  if ((l.pattern === 'bar' || l.pattern === 'run') && l.zone !== 'column') return 'bar and run only on the column';
  if (l.pattern === 'timer' && l.zone !== 'column' && l.zone !== 'ring') return 'timer only on the column or the ring';
  if (l.pattern === 'off') {
    if (l.color !== undefined) return 'omit color for off';
  } else if (l.color === '$choice') {
    if (!round || !CHOICE_STATES.includes(state)) return `$choice only in a round, in ${CHOICE_STATES.join(', ')}`;
  } else if (l.color === '$key') {
    if (!round || l.zone !== 'keys') return '$key only in a round, on the keys';
  } else if (!isHex(l.color)) {
    return round ? 'color must be #rrggbb, $choice or $key' : 'color must be #rrggbb';
  }
  if (l.pattern === 'bar') {
    const ok = (round && l.level === '$value') || (typeof l.level === 'number' && l.level >= 0 && l.level <= 1);
    if (!ok) return round ? 'bar needs level 0-1 or $value' : 'bar needs level 0-1';
  } else if (l.level !== undefined) {
    return 'level only for bar';
  }
  return null;
}

function layersError(layers, round, state) {
  if (!Array.isArray(layers) || layers.length > MAX_LAYERS) return `0-${MAX_LAYERS} layers`;
  for (const l of layers) {
    const e = layerError(l, round, state);
    if (e) return e;
  }
  return null;
}

// `show` of `game round`: null when it is fine, else the message.
export function showError(show, type) {
  if (show === undefined) return null;
  if (type === 'idle') return 'omit show for idle';
  if (!isObj(show)) return 'show must be an object of state to layers';
  for (const [state, layers] of Object.entries(show)) {
    if (!STATES.includes(state)) return `show: states are ${STATES.join(', ')}`;
    const e = layersError(layers, true, state);
    if (e) return `show.${state}: ${e}`;
  }
  return null;
}

function activeSession(sim, c) {
  if (sim.session && !sim.session.ending) return true;
  sim._error(c, 'no_session', 'no active session');
  return false;
}

function targetsOk(sim, c) {
  const t = c.targets;
  if (t === null || (Array.isArray(t) && t.length > 0 && t.length <= MAX_TARGETS && t.every((n) => Number.isInteger(n) && n >= 1 && n <= 999))) return true;
  sim._error(c, 'bad_field', `targets must be null or a list of 1-${MAX_TARGETS} numbers 1-999`, 'targets');
  return false;
}

// Devices a line targets: null = every admitted device but the teacher.
function targeted(sim, targets) {
  return sim.devices.filter((d) => d.admitted && (targets === null ? !d.lead : targets.includes(d.n)));
}

// ── Commands ───────────────────────────────────────────────────────────────
// `game scene`: the look at rest for its targets; show null clears it.
export function cmdScene(sim, c) {
  if (!activeSession(sim, c) || !targetsOk(sim, c)) return;
  if (c.show !== null) {
    const e = layersError(c.show, false);
    if (e) return sim._error(c, 'bad_field', `show: ${e}, or null`, 'show');
    if (sim.round && sim.round.type !== 'idle') return sim._error(c, 'bad_phase', 'scene only while no round runs');
  }
  const hit = targeted(sim, c.targets);
  if (c.show !== null) {
    const key = JSON.stringify(c.show);
    const looks = new Set(sim.devices.filter((d) => d.admitted && d.scene && !hit.includes(d)).map((d) => JSON.stringify(d.scene)));
    looks.add(key);
    if (looks.size > MAX_LOOKS) return sim._error(c, 'busy', `at most ${MAX_LOOKS} different scenes at once`);
  }
  for (const d of hit) d.scene = c.show;
  if (c.targets === null) sim.sceneAll = c.show;
  sim._reply(c, 'scene', { targets: c.targets });
}

// `game effect`: a flash of the whole device over what it shows.
export function cmdEffect(sim, c) {
  if (!activeSession(sim, c) || !targetsOk(sim, c)) return;
  if (c.effect !== 'flash') return sim._error(c, 'bad_field', 'effect must be flash', 'effect');
  if (!isHex(c.color)) return sim._error(c, 'bad_field', 'color must be #rrggbb', 'color');
  if (!Number.isInteger(c.ms) || c.ms < 100 || c.ms > 2000) return sim._error(c, 'bad_field', 'ms must be 100-2000', 'ms');
  const now = sim._now();
  for (const d of targeted(sim, c.targets)) {
    if (d.flash && now - d.flash.at < FLASH_GAP_MS) continue;
    d.flash = { color: c.color.toLowerCase(), at: now, until: now + c.ms };
  }
  sim._reply(c, 'effect', { targets: c.targets });
}

// `game sound`: the targets play a built-in sound or notes. Every virtual
// buzzer has a piezo; it keeps the last sound for sim.list.
const SOUND_NAMES = ['lock', 'unlock', 'right', 'wrong', 'winner', 'buzz', 'join', 'leave', 'start', 'end', 'tick', 'hold', 'done', 'locate', 'beat', 'perfect', 'good', 'miss', 'hit', 'boom', 'charge', 'fail', 'alarm', 'pop'];
export function cmdSound(sim, c) {
  if (!activeSession(sim, c) || !targetsOk(sim, c)) return;
  if ((c.sound === undefined) === (c.notes === undefined)) return sim._error(c, 'bad_field', 'give either sound or notes', 'sound');
  let sound = null;
  if (c.sound !== undefined) {
    sound = typeof c.sound === 'string' ? c.sound : Number.isInteger(c.sound) ? SOUND_NAMES[c.sound - 1] : undefined;
    if (!SOUND_NAMES.includes(sound)) return sim._error(c, 'bad_field', "sound must be a built-in sound's name or number", 'sound');
  } else {
    const ok = Array.isArray(c.notes) && c.notes.length >= 1 && c.notes.length <= 16 && c.notes.every((n) => n && Number.isInteger(n.hz) && (n.hz === 0 || (n.hz >= 200 && n.hz <= 12000)) && Number.isInteger(n.ms) && n.ms >= 1 && n.ms <= 5000);
    if (!ok) return sim._error(c, 'bad_field', 'notes must be an array of 1-16 notes', 'notes');
  }
  const at = sim._now();
  for (const d of targeted(sim, c.targets)) d.sound = sound ? { sound, at } : { notes: c.notes.map((n) => ({ ...n })), at };
  sim._reply(c, 'sound', { targets: c.targets });
}

function dark() {
  return { column: Array(LAYOUT.column).fill(OFF), ring: Array(LAYOUT.ring).fill(OFF), dot: OFF, keys: Object.fromEntries(LED_KEYS.map((k) => [k, OFF])) };
}

// One device into direct mode (on) or back: null, or the error code and message.
function switchDirect(sim, d, on) {
  if (on && !d.named && !d.lead) return ['anonymous', `${d.n} plays anonymously and takes no part in direct mode`];
  if (on && !d.direct && sim.devices.filter((x) => x.direct).length >= MAX_DIRECT) return ['busy', `at most ${MAX_DIRECT} devices in direct mode at once`];
  if (on && !d.direct) {
    d.leds = dark();
    d.beat = new Beat();
    d.beatGen = 0;
    d.hold = null;
  }
  if (!on) endDirect(d);
  d.direct = on;
  return null;
}

const FAILED_MAX = 8; // the list form names at most this many devices it did not switch

// `game direct`: device n leaves rounds and scenes (on) or comes back (off);
// `n` may list up to 60 devices.
export function cmdDirect(sim, c) {
  if (!activeSession(sim, c)) return;
  if (Array.isArray(c.n)) {
    if (c.n.length < 1 || c.n.length > MAX_DIRECT) return sim._error(c, 'bad_field', 'n must list 1-60 devices', 'n');
    if (!c.n.every((n) => Number.isInteger(n) && n >= 1 && n <= 999)) return sim._error(c, 'bad_field', 'n must list devices 1-999', 'n');
    if (typeof c.on !== 'boolean') return sim._error(c, 'bad_field', 'on must be a boolean', 'on');
    let count = 0;
    const failed = [];
    for (const n of c.n) {
      const d = sim._dev(n);
      // An unknown device: the gateway turns it on as a number without a buzzer.
      const err = d ? switchDirect(sim, d, c.on) : null;
      if (!err) count++;
      else if (failed.length < FAILED_MAX) failed.push({ n, code: err[0] });
    }
    return sim._reply(c, 'direct', { on: c.on, failed, count, layout: LAYOUT });
  }
  const d = Number.isInteger(c.n) ? sim._dev(c.n) : null;
  if (!d) return sim._error(c, 'bad_field', 'n must be an admitted device', 'n');
  if (typeof c.on !== 'boolean') return sim._error(c, 'bad_field', 'on must be a boolean', 'on');
  const err = switchDirect(sim, d, c.on);
  if (err) return sim._error(c, err[0], err[1]);
  sim._reply(c, 'direct', { n: d.n, on: c.on, layout: LAYOUT });
}

function zoneOk(v, size) {
  return isHex(v) || (Array.isArray(v) && v.length >= 1 && v.length <= size && v.every(isHex));
}

// `game leds`: the whole picture of a device in direct mode: everything
// off, then fill, then the zones. Replies only to a line with an id.
export function cmdLeds(sim, c) {
  if (!activeSession(sim, c)) return;
  const d = Number.isInteger(c.n) ? sim._dev(c.n) : null;
  if (!d) return sim._error(c, 'bad_field', 'n must be an admitted device', 'n');
  if (!d.direct) return sim._error(c, 'bad_phase', 'the device is not in direct mode');
  if (c.fill !== undefined && !isHex(c.fill)) return sim._error(c, 'bad_field', 'fill must be #rrggbb', 'fill');
  if (c.column !== undefined && !zoneOk(c.column, LAYOUT.column)) return sim._error(c, 'bad_field', 'column must be #rrggbb or a list of 1-21', 'column');
  if (c.ring !== undefined && !zoneOk(c.ring, LAYOUT.ring)) return sim._error(c, 'bad_field', 'ring must be #rrggbb or a list of 1-8', 'ring');
  if (c.dot !== undefined && !isHex(c.dot)) return sim._error(c, 'bad_field', 'dot must be #rrggbb', 'dot');
  if (c.keys !== undefined && (!isObj(c.keys) || !Object.entries(c.keys).every(([k, v]) => LED_KEYS.includes(k) && isHex(v))))
    return sim._error(c, 'bad_field', `keys: ${LED_KEYS.join(', ')} to #rrggbb`, 'keys');
  const px = dark();
  const lc = (h) => h.toLowerCase();
  if (c.fill !== undefined) {
    px.column.fill(lc(c.fill));
    px.ring.fill(lc(c.fill));
    px.dot = lc(c.fill);
    for (const k of LED_KEYS) px.keys[k] = lc(c.fill);
  }
  for (const z of ['column', 'ring']) {
    if (c[z] === undefined) continue;
    if (Array.isArray(c[z])) c[z].forEach((h, i) => (px[z][i] = lc(h)));
    else px[z].fill(lc(c[z]));
  }
  if (c.dot !== undefined) px.dot = lc(c.dot);
  for (const [k, h] of Object.entries(c.keys ?? {})) px.keys[k] = lc(h);
  d.leds = px;
  if (c.id !== undefined) sim._reply(c, 'leds', { n: d.n });
}

// `game beat`: the beat of a device in direct mode, timed and rated on the
// device; period null ends it. Replies only to a line with an id.
export function cmdBeat(sim, c) {
  if (!activeSession(sim, c)) return;
  const d = Number.isInteger(c.n) ? sim._dev(c.n) : null;
  if (!d) return sim._error(c, 'bad_field', 'n must be an admitted device', 'n');
  if (!d.direct) return sim._error(c, 'bad_phase', 'the device is not in direct mode');
  if (c.period === null) {
    d.beat.apply({ gen: ++d.beatGen, period: null }, sim._now());
    if (c.id !== undefined) sim._reply(c, 'beat', { n: d.n });
    return;
  }
  const p = c.period;
  if (!Number.isInteger(p) || p < BEAT_PERIOD_MIN || p > BEAT_PERIOD_MAX)
    return sim._error(c, 'bad_field', `period must be ${BEAT_PERIOD_MIN}-${BEAT_PERIOD_MAX} or null`, 'period');
  if (!isHex(c.color)) return sim._error(c, 'bad_field', 'color must be #rrggbb', 'color');
  const half = Math.floor(p / 2);
  if (!Number.isInteger(c.perfect) || c.perfect < 1 || c.perfect > half)
    return sim._error(c, 'bad_field', 'perfect must be 1 to half the period', 'perfect');
  if (!Number.isInteger(c.good) || c.good < c.perfect || c.good > half)
    return sim._error(c, 'bad_field', 'good must be perfect to half the period', 'good');
  const keys = c.keys ?? ['buzz'];
  if (!Array.isArray(keys) || keys.length < 1 || !keys.every((k) => BEAT_KEYS.includes(k)) || new Set(keys).size !== keys.length)
    return sim._error(c, 'bad_field', `keys must list keys of ${BEAT_KEYS.join(', ')}`, 'keys');
  if (c.restart !== undefined && typeof c.restart !== 'boolean') return sim._error(c, 'bad_field', 'restart must be a boolean', 'restart');
  if (c.fill !== undefined && c.fill !== 'up' && c.fill !== 'center') return sim._error(c, 'bad_field', 'fill must be up or center', 'fill');
  if (c.base !== undefined && (!Number.isInteger(c.base) || c.base < 0 || c.base > 100)) return sim._error(c, 'bad_field', 'base must be 0-100', 'base');
  d.beat.apply({ gen: ++d.beatGen, period: p, color: c.color.toLowerCase(), perfect: c.perfect, good: c.good, keys, restart: c.restart === true, fill: c.fill, base: c.base }, sim._now());
  if (c.id !== undefined) sim._reply(c, 'beat', { n: d.n });
}

// `game hold`: the column fills while the key is held; ms null ends it.
// Replies only to a line with an id.
export function cmdHold(sim, c) {
  if (!activeSession(sim, c)) return;
  const d = Number.isInteger(c.n) ? sim._dev(c.n) : null;
  if (!d) return sim._error(c, 'bad_field', 'n must be an admitted device', 'n');
  if (!d.direct) return sim._error(c, 'bad_phase', 'the device is not in direct mode');
  if (c.ms === null) {
    d.hold = null;
  } else {
    if (!BEAT_KEYS.includes(c.key)) return sim._error(c, 'bad_field', `key must be one of ${BEAT_KEYS.join(', ')}`, 'key');
    if (!Number.isInteger(c.ms) || c.ms < HOLD_MS_MIN || c.ms > HOLD_MS_MAX)
      return sim._error(c, 'bad_field', `ms must be ${HOLD_MS_MIN}-${HOLD_MS_MAX} or null`, 'ms');
    if (!isHex(c.color)) return sim._error(c, 'bad_field', 'color must be #rrggbb', 'color');
    d.hold = { key: c.key, ms: c.ms, color: c.color.toLowerCase() };
  }
  if (c.id !== undefined) sim._reply(c, 'hold', { n: d.n });
}

// `game tilt`: the device reports its tilt; it zeroes on its posture when
// the tilt starts or with zero. hz null ends it. Replies only to a line with
// an id.
export function cmdTilt(sim, c) {
  if (!activeSession(sim, c)) return;
  const d = Number.isInteger(c.n) ? sim._dev(c.n) : null;
  if (!d) return sim._error(c, 'bad_field', 'n must be an admitted device', 'n');
  if (!d.direct) return sim._error(c, 'bad_phase', 'the device is not in direct mode');
  if (c.hz === null) {
    d.tilt = null;
  } else {
    if (!Number.isInteger(c.hz) || c.hz < TILT_HZ_MIN || c.hz > TILT_HZ_MAX)
      return sim._error(c, 'bad_field', `hz must be ${TILT_HZ_MIN}-${TILT_HZ_MAX} or null`, 'hz');
    if (c.zero !== undefined && typeof c.zero !== 'boolean') return sim._error(c, 'bad_field', 'zero must be a boolean', 'zero');
    if (!d.tilt && sim.devices.filter((x) => x.tilt).length >= MAX_TILT)
      return sim._error(c, 'busy', `at most ${MAX_TILT} devices with tilt at once`);
    if (!d.tilt || c.zero === true) d.tilt = { zx: d.tiltRaw.x, zy: d.tiltRaw.y, sentAt: null, x: 0, y: 0 };
    d.tilt.hz = c.hz;
    tiltTimer(sim);
  }
  if (c.id !== undefined) sim._reply(c, 'tilt', { n: d.n });
}

// `game count`: the device in direct mode counts the presses of its buzz key
// after the first and reports their number every COUNT_REPORT_MS; on false
// ends it and reports the presses still counted. Replies only to a line
// with an id.
export function cmdCount(sim, c) {
  if (!activeSession(sim, c)) return;
  const d = Number.isInteger(c.n) ? sim._dev(c.n) : null;
  if (!d) return sim._error(c, 'bad_field', 'n must be an admitted device', 'n');
  if (typeof c.on !== 'boolean') return sim._error(c, 'bad_field', 'on must be a boolean', 'on');
  if (!d.direct) return sim._error(c, 'bad_phase', 'the device is not in direct mode');
  if (c.on && !d.count) d.count = { run: false, n: 0 };
  if (!c.on && d.count) {
    reportCount(sim, d);
    d.count = null;
  }
  if (c.id !== undefined) sim._reply(c, 'count', { n: d.n });
}

const clampTilt = (v) => Math.max(-100, Math.min(100, v));

// Every TILT_LINE_MS while a device has tilt: what each device sends (a
// change of TILT_STEP at most hz times a second, else once a second), as
// one `tilt` line.
function tiltTimer(sim) {
  if (sim.tiltTimer) return;
  sim.tiltTimer = sim.clock.setTimeout(() => {
    sim.tiltTimer = null;
    const now = sim._now();
    const t = [];
    const on = sim.devices.filter((d) => d.tilt && d.direct && d.admitted);
    for (const d of on) {
      const s = d.tilt;
      const x = clampTilt(d.tiltRaw.x - s.zx);
      const y = clampTilt(d.tiltRaw.y - s.zy);
      const since = s.sentAt === null ? Infinity : now - s.sentAt;
      const moved = Math.abs(x - s.x) >= TILT_STEP || Math.abs(y - s.y) >= TILT_STEP;
      if (since === Infinity || since >= TILT_REFRESH_MS || (moved && since >= 1000 / s.hz)) {
        Object.assign(s, { x, y, sentAt: now });
        t.push([d.n, x, y]);
      }
    }
    if (t.length) sim._out({ ns: 'game', ev: 'tilt', t });
    if (on.length) tiltTimer(sim);
  }, TILT_LINE_MS);
}

function endDirect(d) {
  d.leds = null;
  d.beat = null;
  d.hold = null;
  d.tilt = null;
  d.count = null;
  d.countHidden = false;
}

// ── Device side ────────────────────────────────────────────────────────────
// A key edge of a device in direct mode: a `raw` line, and for a key of the
// beat going down its rating as a `timing` line. A press the device counts
// sends neither.
export function keyDirect(sim, d, key, edge) {
  if (key === 'buzz' && !countEdge(sim, d, edge)) return;
  sim._out({ ns: 'game', ev: 'raw', n: d.n, key, edge });
  if (edge !== 'down' || !d.beat) return;
  const t = d.beat.press(key, sim._now());
  if (t) sim._out({ ns: 'game', ev: 'timing', n: d.n, key, offset: t.offset, period: t.period, rating: t.rating, beat: t.n });
}

// Counting, as the firmware does it (Participant.h _countEdge): whether this
// edge of the buzz key goes out. The first press goes out with both edges
// and starts the report times; each press after it counts until a report
// time passes without one. The release of a counted press stays back, also
// once counting is off.
function countEdge(sim, d, edge) {
  if (edge === 'up') {
    const out = !d.countHidden;
    d.countHidden = false;
    return out;
  }
  const c = d.count;
  if (!c) return true;
  if (!c.run) {
    c.run = true;
    countTimer(sim, d, c);
    return true;
  }
  d.countHidden = true;
  if (++c.n === COUNT_MAX) reportCount(sim, d);
  return false;
}

// Every COUNT_REPORT_MS while counting runs: a `count` line with the presses
// since the last one; a report time without a press ends the run.
function countTimer(sim, d, c) {
  sim.clock.setTimeout(() => {
    if (d.count !== c || !c.run) return;
    if (!c.n) {
      c.run = false;
      return;
    }
    reportCount(sim, d);
    countTimer(sim, d, c);
  }, COUNT_REPORT_MS);
}

function reportCount(sim, d) {
  if (!d.count?.n) return;
  sim._out({ ns: 'game', ev: 'count', n: d.n, key: 'buzz', presses: d.count.n });
  d.count.n = 0;
}

// sim.key on a device in direct mode: down now, up RAW_UP_MS later.
export function pressDirect(sim, d, key) {
  sim.key(d.n, key, 'down');
  sim.clock.setTimeout(() => {
    if (d.direct && d.admitted) sim.key(d.n, key, 'up');
  }, RAW_UP_MS);
}

// Back to rest: after a release, a restart or the end of the session.
export function resetLook(d) {
  d.direct = false;
  endDirect(d);
  d.scene = null;
  d.flash = null;
}

// A new round other than idle ends every look at rest.
export function clearScenes(sim) {
  sim.sceneAll = null;
  for (const d of sim.devices) d.scene = null;
}

// ── Look ───────────────────────────────────────────────────────────────────
// What device d shows: {source, state, layers?, leds?, flash?}. source:
// house (the firmware's own look in a round), scene-round (the round's show
// for the device's state), scene (show with layers), direct, rest.
export function look(sim, d) {
  const out = lookOf(sim, d);
  if (d.flash && sim._now() < d.flash.until) out.flash = d.flash.color;
  return out;
}

function lookOf(sim, d) {
  if (!d.admitted) return { source: 'rest', state: null };
  if (d.direct) {
    const px = d.leds ?? dark();
    const leds = { ...px, ring: [...px.ring], column: [...px.column], keys: apiKeys(px.keys) };
    const now = sim._now();
    // The beat over the picture (column and ring), the hold over the beat.
    const beat = d.beat?.on ? d.beat.draw(now) : null;
    if (beat) {
      if (beat.center) fillCenter(leds.column, beat.fill, beat.color);
      else fillColumn(leds.column, beat.fill, beat.color);
      if (beat.ring) leds.ring.fill(beat.ring);
      else if (!beat.center) for (const c of RING_TOP) leds.ring[c] = '#ffffff';
    }
    const hold = d.hold ? drawHold(d.hold, d.downAt?.[d.hold.key], now) : null;
    if (hold) fillColumn(leds.column, hold.fill, hold.color);
    const out = { source: 'direct', state: null, leds };
    // The look changes by itself: look again soon.
    if (beat || hold) out.moving = true;
    return out;
  }
  const r = sim.round;
  if (r && r.type !== 'idle') {
    if (d.lead) return { source: 'house', state: null };
    const state = deviceState(d, r, sim._now());
    const layers = r.show?.[state];
    if (layers) {
      const out = { source: 'scene-round', state, layers: layers.map((l) => resolve(d, r, l)) };
      // A press shows for a while: look again soon.
      if (state === 'chosen' && r.type === 'move') out.moving = true;
      return out;
    }
    return { source: 'house', state };
  }
  if (d.scene) return { source: 'scene', state: null, layers: d.scene.map((l) => resolve(d, null, l)) };
  return { source: 'rest', state: null };
}

// The column lit to share 0-1 from the bottom in colour, dark above.
function fillColumn(column, share, color) {
  const lit = Math.round(share * column.length);
  for (let i = 0; i < column.length; i++) column[i] = i < lit ? color : OFF;
}

// The column lit from both ends, each half to share 0-1 in colour; the
// middle LED of each half white until the fill reaches it (GameRender.h
// renderColumnCenter).
function fillCenter(column, share, color) {
  const n = column.length;
  const half = Math.ceil(n / 2);
  const lit = Math.round(share * half);
  for (let i = 0; i < half; i++) {
    const v = i < lit ? color : i === half - 1 ? '#ffffff' : OFF;
    column[i] = v;
    column[n - 1 - i] = v;
  }
}

const apiKeys = (keys) => Object.fromEntries(Object.entries(keys).map(([k, v]) => [keyFromGateway(k), v]));

// A round of presses shows chosen this long after each own press
// (GameConfig.h kPressShownMs).
export const PRESS_SHOWN_MS = 600;

// The device's state in round r (docs/buzzer-api/scenes.md, "States").
function deviceState(d, r, now) {
  if (r.phase === 'announced') return 'announced';
  if (r.type === 'race' && r.winner && r.winner === d.n) return r.verdict === 'wrong' ? 'wrong' : 'right';
  if (r.type === 'race' && r.answering && r.answering === d.n) return 'turn';
  const given = d.hasValue && d.value !== null;
  if (r.phase === 'closed') {
    if (r.type === 'choice' && r.correct && given) {
      const right = Array.isArray(r.correct) ? r.correct.includes(d.value) : d.value === r.correct;
      return right ? 'right' : 'wrong';
    }
    return 'closed';
  }
  if (r.type === 'move') return d.pressedAt !== undefined && d.pressedRound === r.id && now - d.pressedAt < PRESS_SHOWN_MS ? 'chosen' : 'open';
  return given ? 'chosen' : 'open';
}

// A layer with its colours as #rrggbb; zones keys and all list their lit
// keys: the round's keys with an LED, or all five at rest.
function resolve(d, r, l) {
  const out = { zone: l.zone, pattern: l.pattern };
  if (l.level !== undefined) out.level = l.level === '$value' ? valueLevel(d, r) : l.level;
  if (l.pattern === 'off') return out;
  const lit = r ? LED_KEYS.filter((k) => k in r.keys) : LED_KEYS;
  if (l.zone === 'keys' || l.zone === 'all') {
    out.keys = Object.fromEntries(lit.map((k) => [keyFromGateway(k), l.color === '$key' ? DIR[k] : colorOf(d, r, l.color)]));
  }
  if (l.zone !== 'keys') out.color = colorOf(d, r, l.color);
  return out;
}

function colorOf(d, r, c) {
  if (c !== '$choice') return c.toLowerCase();
  if (!d.hasValue || d.value === null) return OFF;
  const values = r.input?.values;
  const key = values ? Object.keys(values).find((k) => values[k] === d.value) : SLOT_KEYS[d.value];
  if (key === 'buzz') return '#ffffff';
  return DIR[key] ?? OFF;
}

// bar $value, as the firmware draws it: (value - min + 1) / (max - min + 1)
// of the column for the own value (set, or given), before the first tap
// the round's start value.
function valueLevel(d, r) {
  if (!r) return 0;
  const v = d.pending ?? (d.hasValue ? d.value : null) ?? r.start;
  if (v === null || v === undefined) return 0;
  const min = r.input?.min ?? r.min;
  const max = r.input?.max ?? r.max;
  return max >= min ? Math.min(1, Math.max(0, (v - min + 1) / (max - min + 1))) : 0;
}

// The LEDs of a look ({column, ring, dot, keys}, #rrggbb or null for dark),
// for drawing it: the layers bottom to top, a bar lights level · 21 places.
export function lookPixels(lk) {
  if (lk.leds) return lk.leds;
  const px = { column: Array(LAYOUT.column).fill(null), ring: Array(LAYOUT.ring).fill(null), dot: null, keys: {} };
  for (const l of lk.layers ?? []) {
    const c = l.pattern === 'off' ? null : l.color;
    const zones = l.zone === 'all' ? ['column', 'ring', 'dot', 'keys'] : [l.zone];
    for (const z of zones) {
      if (z === 'column') {
        const n = l.pattern === 'bar' ? Math.round(l.level * LAYOUT.column) : LAYOUT.column;
        for (let i = 0; i < n; i++) px.column[i] = c;
      } else if (z === 'ring') {
        px.ring.fill(c);
      } else if (z === 'dot') {
        px.dot = c;
      } else if (l.pattern === 'off') {
        px.keys = {};
      } else {
        Object.assign(px.keys, l.keys);
      }
    }
  }
  return px;
}
