// Level 3 of the Buzzer API (docs/buzzer-api/direct.md): single buzzers
// leave rounds and scenes, show the pixels the game sends and report raw key
// edges and their orientation. Needs the gateway feature "direct"; the beat
// and the hold, which the buzzer times and draws by itself, need "beat", the
// tilt "tilt".
// Players who play anonymously take no part.
import { ApiError, bad } from './errors.js';
import { requireCaps } from './caps.js';
import { ALL_KEYS, KEYS, keyFromGateway, keyToGateway, orientationFromGateway } from './names.js';
import { checkLine, colorHex, needFeature, PALETTE } from './scene.js';

export const MAX_DIRECT = 60; // players in direct mode at once
export const BEAT_PERIOD_MIN = 333; // ms: 3 per second, the fastest anything blinks
export const BEAT_PERIOD_MAX = 2000;
// How the column fills over a period: from the bottom up, or from both ends
// to the middle (for a buzzer held sideways).
export const BEAT_FILLS = ['up', 'center'];
export const HOLD_MS_MIN = 200;
export const HOLD_MS_MAX = 5000;
export const TILT_HZ_MIN = 5;
export const TILT_HZ_MAX = 20;
export const MAX_TILT = 12; // players with tilt at once
const RATINGS = ['perfect', 'good', 'miss', 'double'];
export const LEDS_PER_SECOND = 20; // direct.leds per player
const GAP_MS = 1000 / LEDS_PER_SECOND;
const LED_KEYS = ['up', 'right', 'down', 'left', 'center'];

const isInt = (v) => Number.isInteger(v);
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

function color(c, where) {
  const hex = colorHex(c);
  if (!hex) throw bad(`${where} must be a palette name (${Object.keys(PALETTE).join(', ')}), answer.<key> or #rrggbb`);
  return hex;
}

// A zone of direct.leds: one colour, or a list from index 0 on.
function zone(v, where, size) {
  if (!Array.isArray(v)) return color(v, where);
  if (v.length < 1 || v.length > size) throw bad(`${where} must be a colour or a list of 1-${size} colours`);
  return v.map((c, i) => color(c, `${where}[${i}]`));
}

function playerList(players, max) {
  if (!Array.isArray(players) || players.length < 1 || players.length > max || !players.every(isInt))
    throw bad(`players must list 1-${max} player numbers`);
  if (new Set(players).size !== players.length) throw bad('players lists a player twice');
  return players;
}

export class Direct {
  constructor(core) {
    this.core = core;
    this.players = new Set();
    this.layout = null; // from the gateway's reply
    this.out = new Map(); // player -> { lastAt, pending, timer, last }
    this.local = new Map(); // player -> { beat, hold, tilt }: the last `game beat`, `game hold` and `game tilt`
  }

  list() {
    return [...this.players].sort((a, b) => a - b);
  }

  async begin({ players } = {}) {
    const core = this.core;
    core._needSession();
    const list = playerList(players, MAX_DIRECT);
    needFeature(core, 'direct');
    for (const n of list) {
      const p = core.players.get(n);
      if (!p) throw new ApiError('unknown_player', `no player ${n}`);
      if (!p.named && !p.lead) throw new ApiError('anonymous', `player ${n} plays anonymously and takes no part in direct mode`);
    }
    const next = list.filter((n) => !this.players.has(n));
    if (this.players.size + next.length > MAX_DIRECT) throw bad(`at most ${MAX_DIRECT} players in direct mode at once`);
    try {
      for (const n of next) {
        const ev = await core._gw({ ns: 'game', cmd: 'direct', n, on: true });
        if (isObj(ev.layout)) this.layout = ev.layout;
        this.players.add(n);
      }
    } finally {
      if (next.some((n) => this.players.has(n))) this._changed();
    }
    return { players: this.list(), layout: this._layout() };
  }

  _layout() {
    const l = this.layout;
    if (!l) return null;
    return { ...l, keys: Array.isArray(l.keys) ? l.keys.map(keyFromGateway) : l.keys };
  }

  // Sends at most LEDS_PER_SECOND updates per player; a faster one replaces
  // the update still waiting.
  leds(args = {}) {
    const core = this.core;
    core._needSession();
    needFeature(core, 'direct');
    const n = args.player;
    if (!isInt(n)) throw bad('player must be a number');
    if (!this.players.has(n)) throw new ApiError('bad_phase', `player ${n} is not in direct mode (direct.begin)`);
    const cmd = { ns: 'game', cmd: 'leds', n };
    if (args.fill !== undefined) cmd.fill = color(args.fill, 'fill');
    if (args.column !== undefined) cmd.column = zone(args.column, 'column', 24);
    if (args.ring !== undefined) cmd.ring = zone(args.ring, 'ring', 4);
    if (args.dot !== undefined) cmd.dot = color(args.dot, 'dot');
    if (args.keys !== undefined) {
      if (!isObj(args.keys)) throw bad(`keys must be an object of key (${LED_KEYS.join(', ')}) to colour`);
      cmd.keys = {};
      for (const [k, c] of Object.entries(args.keys)) {
        if (!LED_KEYS.includes(k)) throw bad(`keys: ${k} has no LED; keys are ${LED_KEYS.join(', ')}`);
        cmd.keys[keyToGateway(k)] = color(c, `keys.${k}`);
      }
    }
    checkLine(cmd, 'this update');
    this._queue(n, cmd);
    return {};
  }

  _queue(n, cmd) {
    const clock = this.core.clock;
    const now = clock.now();
    let o = this.out.get(n);
    if (!o) this.out.set(n, (o = { lastAt: -Infinity, pending: null, timer: null, last: null }));
    o.last = cmd;
    if (!o.timer && now - o.lastAt >= GAP_MS) {
      o.lastAt = now;
      this.core.link.send(cmd);
      return;
    }
    o.pending = cmd;
    if (o.timer) return;
    o.timer = clock.setTimeout(() => {
      o.timer = null;
      const next = o.pending;
      o.pending = null;
      if (!next || !this.players.has(n)) return;
      o.lastAt = clock.now();
      this.core.link.send(next);
    }, o.lastAt + GAP_MS - now);
  }

  // The beat of a player in direct mode: the buzzer fills its column over
  // each period and rates every press of the keys against the full moment
  // itself (input.beat). period null ends the beat.
  beat(args = {}) {
    const n = this._player(args.player);
    const cmd = { ns: 'game', cmd: 'beat', n };
    if (args.period === null) {
      cmd.period = null;
    } else {
      const p = args.period;
      if (!isInt(p) || p < BEAT_PERIOD_MIN || p > BEAT_PERIOD_MAX) throw bad(`period must be ${BEAT_PERIOD_MIN}-${BEAT_PERIOD_MAX} ms, or null to end the beat`);
      const half = Math.floor(p / 2);
      if (!isInt(args.perfect) || args.perfect < 1 || args.perfect > half) throw bad(`perfect must be 1-${half} ms (half the period at most)`);
      if (!isInt(args.good) || args.good < args.perfect || args.good > half) throw bad(`good must be ${args.perfect}-${half} ms (perfect to half the period)`);
      const keys = args.keys ?? ['buzz'];
      if (!Array.isArray(keys) || keys.length < 1 || !keys.every((k) => ALL_KEYS.includes(k)) || new Set(keys).size !== keys.length)
        throw bad(`keys must list keys of ${ALL_KEYS.join(', ')}, each once`);
      if (args.restart !== undefined && typeof args.restart !== 'boolean') throw bad('restart must be a boolean');
      if (args.fill !== undefined && !BEAT_FILLS.includes(args.fill)) throw bad(`fill must be one of ${BEAT_FILLS.join(', ')}`);
      if (args.base !== undefined && (!isInt(args.base) || args.base < 0 || args.base > 100)) throw bad('base must be 0-100 (percent of the column)');
      this._needSide(n, keys, 'direct.beat');
      Object.assign(cmd, { period: p, color: color(args.color, 'color'), perfect: args.perfect, good: args.good, keys: keys.map(keyToGateway) });
      if (args.restart) cmd.restart = true;
      if (args.fill === 'center') cmd.fill = 'center';
      if (args.base) cmd.base = args.base;
    }
    needFeature(this.core, 'beat');
    this.core.link.send(cmd);
    this._local(n).beat = cmd.period === null ? null : cmd;
    return {};
  }

  // The hold of a player in direct mode: while the key is held, the column
  // fills over ms in colour, then flashes white. ms null ends it.
  hold(args = {}) {
    const n = this._player(args.player);
    const cmd = { ns: 'game', cmd: 'hold', n };
    if (args.ms === null) {
      cmd.ms = null;
    } else {
      if (!ALL_KEYS.includes(args.key)) throw bad(`key must be one of ${ALL_KEYS.join(', ')}`);
      if (!isInt(args.ms) || args.ms < HOLD_MS_MIN || args.ms > HOLD_MS_MAX) throw bad(`ms must be ${HOLD_MS_MIN}-${HOLD_MS_MAX}, or null to end the hold`);
      this._needSide(n, [args.key], 'direct.hold');
      Object.assign(cmd, { key: keyToGateway(args.key), ms: args.ms, color: color(args.color ?? 'white', 'color') });
    }
    needFeature(this.core, 'beat');
    this.core.link.send(cmd);
    this._local(n).hold = cmd.ms === null ? null : cmd;
    return {};
  }

  // The tilt of a player in direct mode: the buzzer zeroes on its posture
  // when the tilt starts (and with zero) and reports how far it leans from
  // it (input.tilt). hz null ends it.
  tilt(args = {}) {
    const n = this._player(args.player);
    const cmd = { ns: 'game', cmd: 'tilt', n };
    if (args.hz === null) {
      cmd.hz = null;
    } else {
      if (!isInt(args.hz) || args.hz < TILT_HZ_MIN || args.hz > TILT_HZ_MAX) throw bad(`hz must be ${TILT_HZ_MIN}-${TILT_HZ_MAX}, or null to end the tilt`);
      if (args.zero !== undefined && typeof args.zero !== 'boolean') throw bad('zero must be a boolean');
      const others = [...this.local].filter(([m, l]) => m !== n && l.tilt).length;
      if (others >= MAX_TILT) throw new ApiError('busy', `at most ${MAX_TILT} players with tilt at once`);
      requireCaps(this.core.players.get(n), ['tilt'], 'direct.tilt');
      cmd.hz = args.hz;
      if (args.zero) cmd.zero = true;
    }
    needFeature(this.core, 'tilt');
    this.core.link.send(cmd);
    this._local(n).tilt = cmd.hz === null ? null : cmd;
    return {};
  }

  // A player number of a player in direct mode.
  _player(n) {
    this.core._needSession();
    needFeature(this.core, 'direct');
    if (!isInt(n)) throw bad('player must be a number');
    if (!this.players.has(n)) throw new ApiError('bad_phase', `player ${n} is not in direct mode (direct.begin)`);
    return n;
  }

  // The trigger keys need a board with side keys (capability `side`).
  _needSide(n, keys, what) {
    if (keys.some((k) => !KEYS.includes(k))) requireCaps(this.core.players.get(n), ['side'], what);
  }

  _local(n) {
    let l = this.local.get(n);
    if (!l) this.local.set(n, (l = { beat: null, hold: null, tilt: null }));
    return l;
  }

  async end({ players } = {}) {
    const core = this.core;
    core._needSession();
    const list = players === undefined ? this.list() : playerList(players, 999);
    needFeature(core, 'direct');
    const leaving = list.filter((n) => this.players.has(n));
    try {
      for (const n of leaving) {
        await core._gw({ ns: 'game', cmd: 'direct', n, on: false });
        this._drop(n);
      }
    } finally {
      if (leaving.some((n) => !this.players.has(n))) this._changed();
    }
    return { players: this.list() };
  }

  _drop(n) {
    const o = this.out.get(n);
    if (o?.timer) this.core.clock.clearTimeout(o.timer);
    this.out.delete(n);
    this.local.delete(n);
    return this.players.delete(n);
  }

  _changed() {
    this.core._event('direct.state', { players: this.list() });
  }

  // ── From the bridge ──────────────────────────────────────────────────────
  // Only players in direct mode who play visibly (or the lead device) report.
  _reporting(n) {
    const p = this.core.players.get(n);
    return this.players.has(n) && !!p && (p.named || p.lead);
  }

  onRaw(ev) {
    if (!this._reporting(ev.n) || (ev.edge !== 'down' && ev.edge !== 'up')) return;
    this.core._event('input.raw', { player: ev.n, key: keyFromGateway(ev.key), edge: ev.edge });
  }

  // A press of a key of the beat, rated by the buzzer (gateway line `timing`).
  onTiming(ev) {
    if (!this._reporting(ev.n) || !RATINGS.includes(ev.rating) || !isInt(ev.offset)) return;
    this.core._event('input.beat', { player: ev.n, key: keyFromGateway(ev.key), offset: ev.offset, period: ev.period, rating: ev.rating, n: ev.beat });
  }

  // The tilts of players with tilt on, bundled by the gateway (line `tilt`,
  // `t` = [[n, x, y], …]).
  onTilt(ev) {
    if (!Array.isArray(ev.t)) return;
    for (const e of ev.t) {
      if (!Array.isArray(e) || e.length !== 3 || !e.every(isInt)) continue;
      const [n, x, y] = e;
      if (this._reporting(n) && this.local.get(n)?.tilt) this.core._event('input.tilt', { player: n, x, y });
    }
  }

  onSensor(ev) {
    const orientation = orientationFromGateway(ev.lage);
    if (!this._reporting(ev.n) || !orientation) return;
    this.core._event('input.sensor', { player: ev.n, orientation });
  }

  // A player who left the session, or who now plays anonymously, leaves
  // direct mode.
  check(n) {
    const p = this.core.players.get(n);
    if (!this.players.has(n) || (p && (p.named || p.lead))) return;
    this._drop(n);
    if (p) this.core.link.request({ ns: 'game', cmd: 'direct', n, on: false }).catch(() => {});
    this._changed();
  }

  // The gateway linked again (a new link hello): a gateway that restarted
  // has forgotten direct mode, so the bridge sends it again with the last
  // picture; the same `on` again changes nothing on one that did not.
  async relink() {
    if (!this.players.size || !this.core.session || !this.core.features().includes('direct')) return;
    for (const n of this.list()) {
      try {
        await this.core._gw({ ns: 'game', cmd: 'direct', n, on: true });
        const last = this.out.get(n)?.last;
        if (last) this.core.link.send(last);
        // The beat goes on where it is: without restart a buzzer that still
        // runs it keeps its phase.
        const local = this.local.get(n);
        if (local?.beat && this.core.features().includes('beat')) this.core.link.send({ ...local.beat, restart: undefined });
        if (local?.hold && this.core.features().includes('beat')) this.core.link.send(local.hold);
        // A buzzer that still runs the tilt keeps its zero.
        if (local?.tilt && this.core.features().includes('tilt')) this.core.link.send({ ...local.tilt, zero: undefined });
      } catch {
        this._drop(n);
        this._changed();
      }
    }
  }

  // The session ended: nobody is in direct mode.
  reset() {
    if (!this.players.size) return;
    for (const n of this.list()) this._drop(n);
    this._changed();
  }
}
