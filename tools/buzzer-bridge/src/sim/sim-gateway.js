// Simulated gateway with virtual buzzers. It is a transport for GatewayLink
// and speaks the gateway's line protocol like the firmware (src/game/Link.h,
// Bridge.h), including the anonymity rules: sums for anonymous rounds; for
// players who chose anonymous the number with `hidden` (mode hidden) or sums
// and pseudonyms (mode secret); in move rounds the colour marks of the
// players under a pseudonym.
//
// The buzzers follow the round presets of docs/usb-link.md in a simplified
// form; there is no radio and no loss. The `config` and `fleet` lines get the
// firmware's answers; the simulator keeps no WiFi passwords and its buzzers
// do not act on fleet commands. Scenes, direct mode and what each buzzer
// shows are in sim-scenes.js. Runs in Node and in the browser.
import { Emitter } from '../core/emitter.js';
import { systemClock } from '../core/clock.js';
import { LINE_MAX, LineSplitter, parseLine, serialize } from '../core/lines.js';
import { orientationFromGateway } from '../core/names.js';
import { BOARD_CAPS, maskFromCaps } from '../core/caps.js';
import { PICK_CAPS, PICK_KEYS, avatarView, cmdAvatar, cmdLooks, moveAvatar, pickError, pickKey, placeFrame, startPick } from './sim-pick.js';
import { CAPS, clearScenes, cmdBeat, cmdCount, cmdDirect, cmdEffect, cmdHold, cmdLeds, cmdScene, cmdSound, cmdTilt, keyDirect, look, pressDirect, resetLook, showError } from './sim-scenes.js';
import { answered, cmdShare, front, peopleKey, peopleOf, resetSeats, seatsOf, setShare, shareKey, shareLine } from './sim-share.js';

const FW = 'b51d0001';
const VERSION = '1.0.0-dev';
const SLOT_OF_KEY = { up: 1, right: 2, down: 3, left: 4, enter: 5 };
const KEY_OF_SLOT = ['', 'up', 'right', 'down', 'left', 'enter'];
const DIRS = ['up', 'right', 'down', 'left'];
const TYPES = ['idle', 'race', 'scale', 'choice', 'move', 'letgo', 'votes', 'pick'];
const PHASES = ['announced', 'open', 'closed'];
const SELF_ANON_MIN = 3;
const KEY_NAMES = ['buzz', 'up', 'down', 'left', 'right', 'enter'];
const STATUS_EVERY_MS = 10000; // every admitted buzzer reports its status this often
const TARGETS = ['store', 'event'];
const MAC_RE = /^[0-9a-f]{2}(:[0-9a-f]{2}){5}$/;
// `fleet op`: the hub's device ops the USB link accepts, and those a device
// answers with an `info` line.
const OPS = ['identify', 'light', 'role', 'anonymous', 'lage', 'park', 'reboot', 'info', 'join', 'autoupdate', 'equip', 'save', 'move', 'forget'];
const OPS_LISTED = ['join', 'move', 'forget'];
const OPS_ANSWERED = ['identify', 'light', 'role', 'anonymous', 'lage', 'park', 'info', 'autoupdate', 'equip', 'save'];
const TARGETS_MAX = 32;
const HOLDS = ['frei', 'waehlen', 'auto', 'hochkant', 'quer', 'liegend', 'fest'];
const LAGEN = ['hochkant', 'quer', 'quer-links', 'liegend'];
// The orientations that meet a required hold without allow.
const MEETS = { hochkant: ['hochkant'], quer: ['quer', 'quer-links'], liegend: ['liegend'] };
// Colour marks of a move round (Bridge::_markAt): each colour alone, then each pair.
const MARK_COLORS = ['red', 'green', 'yellow', 'blue', 'magenta', 'cyan'];
const MARKS_ALONE = MARK_COLORS.map((c) => [c]);
const MARKS_PAIRED = MARK_COLORS.flatMap((a, i) => MARK_COLORS.slice(i + 1).map((b) => [a, b]));
// Every key of a board: KEY_NAMES and the trigger keys (direct mode only).
const ALL_KEY_NAMES = [...KEY_NAMES, 'l1', 'l2', 'r1', 'r2'];
// The help key (src/fleet/HelpKey.h, src/game/GameConfig.h): a mark at most
// every 10 s, reported for 60 s.
const HELP_GAP_MS = 10000;
const HELP_REPORT_MS = 60000;

const hex2 = (n) => n.toString(16).padStart(2, '0');

// The value of a value line: v, or in a votes round the votes per answer
// (null once taken back).
const valueField = (r, d) => (r.type === 'votes' ? { votes: d.value } : { v: d.value });

// The fields of a votes round (Link::_parseRound): votes 2-6 on 2-4 of the
// directions, no input and no firstOnly; [field, message] or null.
function votesError(c) {
  if (c.type !== 'votes') return c.votes === undefined ? null : ['votes', 'only for votes'];
  if (!Number.isInteger(c.votes) || c.votes < 2 || c.votes > 6) return ['votes', 'votes must be 2-6'];
  const keys = Object.keys(c.keys ?? {});
  if (keys.length < 2 || keys.length > 4 || !keys.every((k) => DIRS.includes(k))) return ['keys', 'votes takes 2-4 of up, right, down, left'];
  if (c.input !== undefined) return ['input', 'omit input for votes'];
  if (c.firstOnly !== undefined) return ['firstOnly', 'only for race, scale and choice'];
  return null;
}

export class SimGateway extends Emitter {
  constructor({ clock = systemClock, random = Math.random, endMs = 5000 } = {}) {
    super();
    this.clock = clock;
    this.random = random;
    this.endMs = endMs;
    this.bootAt = clock.now();
    this.splitter = new LineSplitter();
    this.out = [];
    this.flushTimer = null;
    this.running = false;
    this.linked = false;
    this.session = null; // { id, channel, login, ending }
    this.pausedAt = null; // since when the session pauses
    this.pauseBy = null; // who started or ended it last
    this.held = []; // crowd presses that wait for the end of the pause
    this.share = 'off'; // Buzzer teilen (sim-share.js)
    this.shareOffAt = null; // since when it is off again
    this.devices = [];
    this.round = null;
    this.avatars = new Map(); // number -> avatar (sim-pick.js)
    this.roles = new Map(); // number -> { operator, kid } for the session (#573)
    this.looks = new Map(); // avatar -> look
    this.arrivals = 0;
    this.nextMac = 1;
    this.crowdCfg = { on: false, minMs: 800, maxMs: 6000 };
    this.crowdTimers = [];
    this.tally = { round: 0, sent: {}, answered: null };
    // What the console asks of the orientation: hold and allow of the last
    // round, also an idle one.
    this.request = { hold: 'frei', allow: null };
    // The device on the USB cable.
    this.own = { number: null, wifi: [], target: 'store', name: 'buzzer-sim', look: false, role: 'player', side: false, autoUpdate: true };
    this.mesh = { mode: 'off', until: 0 }; // the mesh test this device runs as its root
    // The simulated devices share one network key; the gateway starts with it.
    this.net = { keyed: true, pairing: false, keyless: [] }; // keyless: `core keyless` lines
    this.sceneAll = null; // the look at rest of `game scene` with targets null
    this.tiltTimer = null; // runs while a device has tilt (sim-scenes.js)
  }

  // ── Transport ────────────────────────────────────────────────────────────
  start() {
    this.running = true;
    this.statusTimer = this.clock.setInterval(() => this._statusRound(), STATUS_EVERY_MS);
    this.clock.setTimeout(() => {
      this.emit('status', 'simulator');
      this.emit('open', { path: 'simulator', simulated: true });
    }, 0);
  }

  async stop() {
    this.running = false;
    this.linked = false;
    this.clock.clearInterval(this.statusTimer);
    this._cancelCrowd();
    if (this.tiltTimer) this.clock.clearTimeout(this.tiltTimer);
    this.tiltTimer = null;
    this.emit('close');
  }

  write(text) {
    for (const line of this.splitter.push(text)) {
      if (new TextEncoder().encode(line).length > LINE_MAX) {
        if (this.linked) this._error({}, 'line_too_long', `line longer than ${LINE_MAX} bytes`);
        continue;
      }
      const cmd = parseLine(line);
      if (cmd) this._command(cmd);
    }
  }

  _out(obj) {
    if (!this.linked && !(obj.ns === 'link')) return;
    this.out.push(serialize(obj));
    if (this.flushTimer === null)
      this.flushTimer = this.clock.setTimeout(() => {
        this.flushTimer = null;
        const text = this.out.join('');
        this.out = [];
        if (this.running) this.emit('data', text);
      }, 0);
  }

  _now() {
    return this.clock.now();
  }

  // The round's clock: it stands still while the session pauses.
  _roundNow() {
    return this.pausedAt ?? this._now();
  }

  // ── Pause ────────────────────────────────────────────────────────────────
  // The session pauses (Bridge::pause): by 'program', 'hub' or 'presenter',
  // null when a new round ends it. A change without a command goes out as a
  // line of its own. False without a session.
  pause(on, by = 'hub', cmd = null) {
    if (!this.session || this.session.ending) return false;
    const changed = on !== (this.pausedAt !== null);
    if (changed) {
      this.pauseBy = by;
      if (on) this.pausedAt = this._now();
      else this._resume();
    }
    if (changed || cmd) this._pauseLine(cmd ?? { ns: 'game' });
    return true;
  }

  _pauseLine(cmd) {
    this._reply(cmd, 'pause', { on: this.pausedAt !== null, ...(this.pauseBy ? { by: this.pauseBy } : {}) });
  }

  _resume() {
    const stood = this._now() - this.pausedAt;
    this.pausedAt = null;
    const r = this.round;
    if (typeof r?.openAt === 'number' && r.closedAtMs === null) r.openAt += stood;
    if (r) r.answerAt += stood;
    for (const fn of this.held.splice(0)) this._later(fn, this._delay() / 2);
  }

  // Keys tried out in the pause answer nothing: a `live` line per change.
  _live(d, keys) {
    this._out({ ns: 'game', ev: 'live', n: d.n, keys, lage: d.belegung ?? d.lage, pose: d.lage });
  }

  // ── Simulator controls ───────────────────────────────────────────────────
  // Adds buzzers. named: true (plays visibly, no choice made), false (chose
  // anonymous) or the share (0-1) of visible players. board and caps: what
  // the buzzers report (default board `sim` with the caps of a rev 1 buzzer
  // without side keys).
  add({ count = 1, named = false, lead = false, board = 'sim', caps = null } = {}) {
    const added = [];
    for (let i = 0; i < count; i++) {
      const k = this.nextMac++;
      const isNamed = typeof named === 'number' ? this.random() < named : !!named;
      const d = {
        mac: `02:5a:00:00:${hex2((k >> 8) & 255)}:${hex2(k & 255)}`,
        n: 0,
        storedN: 0,
        named: !lead && isNamed,
        chosen: !lead && !isNamed,
        lead: !!lead,
        lage: 'hochkant',
        belegung: 'hochkant',
        offer: null,
        tiltRaw: { x: 0, y: 0 }, // sim.pose x, y
        bat: 60 + Math.floor(this.random() * 40),
        rssi: -40 - Math.floor(this.random() * 35),
        admitted: false,
        asked: false,
        target: 'store',
        board,
        caps: caps ?? BOARD_CAPS[board] ?? BOARD_CAPS.sim,
      };
      // Who shares it (sim-share.js): the people, whose turn it is, who
      // answered last, and the wait before the next one.
      Object.assign(d, { people: 1, seats: [d], seat: 0, lastSeat: null, passing: null });
      this._clearValue(d);
      resetLook(d);
      this.devices.push(d);
      added.push(d.mac);
      if (this.session?.login && !this.session.ending) this._scheduleJoin(d);
    }
    return added;
  }

  remove(n) {
    const d = this._dev(n);
    if (!d) return false;
    this.devices.splice(this.devices.indexOf(d), 1);
    return true;
  }

  // Switches buzzer n (or the buzzer with that mac) off or on with its power
  // key (firmware from 2026-12-10). Off: a player says goodbye (`bye` with
  // off) and falls silent. On: it comes back into the session it was in.
  power(who, on) {
    const d = typeof who === 'string' ? this.devices.find((x) => x.mac === who) : this.devices.find((x) => x.storedN === who && (x.admitted || x.off));
    if (!d) return false;
    if (!on === !!d.off) return true;
    d.off = !on;
    const s = this.session;
    const live = s && !s.ending;
    if (!on) {
      if (d.admitted && live) this._out({ ns: 'game', ev: 'bye', n: d.n, mac: d.mac, off: true });
      d.admitted = false;
      this._clearValue(d);
      resetLook(d);
    } else if (live && d.storedN) {
      this._join(d, { rejoin: true });
    }
    return true;
  }

  crowd({ on = true, minMs = 800, maxMs = 6000 } = {}) {
    this.crowdCfg = { on: !!on, minMs, maxMs: Math.max(minMs, maxMs) };
    this._cancelCrowd();
    if (on && this.round?.phase === 'open') this._crowdRound();
    return { ...this.crowdCfg };
  }

  // Buzzer n comes to stand in orientation lage (hochkant, quer, quer-links,
  // liegend). It follows the request: auto takes the mapping, waehlen offers
  // it (enter takes it), the others keep it. In direct mode a new
  // orientation is also a `sensor` line.
  turn(n, lage) {
    const d = this._dev(n);
    if (!d || !LAGEN.includes(lage)) return false;
    const moved = d.lage !== lage;
    d.lage = lage;
    d.offer = null;
    const { hold } = this.request;
    if (lage !== 'liegend' && this._allowed(lage) && lage !== d.belegung) {
      if (hold === 'auto') d.belegung = lage;
      else if (hold === 'waehlen') d.offer = lage;
    }
    this._deviceLine(d);
    if (moved && this.pausedAt !== null && d.admitted && !d.lead && !d.direct) this._live(d, []);
    if (moved && d.direct) this._out({ ns: 'game', ev: 'sensor', n: d.n, lage });
    return true;
  }

  _allowed(lage) {
    const { hold, allow } = this.request;
    const set = allow ?? MEETS[hold] ?? null;
    return !set || set.includes(lage);
  }

  // Whether buzzer d stands as a required hold asks; a device that does not
  // is locked.
  _meets(d) {
    return !MEETS[this.request.hold] || this._allowed(d.lage);
  }

  list() {
    return this.devices.map((d) => ({
      mac: d.mac,
      number: d.n || null,
      admitted: d.admitted,
      off: !!d.off,
      named: d.named,
      chosen: d.chosen,
      lead: d.lead,
      orientation: orientationFromGateway(d.lage),
      look: look(this, front(this, d)),
      people: peopleOf(this, d),
      person: seatsOf(this, d).length > 1 ? d.seat + 1 : 1,
      volume: d.volume ?? 6,
      sound: d.sound ?? null,
      ...avatarView(this, d),
    }));
  }

  // Leans buzzer n (or the buzzer with that mac): x to the right, y forward,
  // -100 to 100 for 45 degrees either way. In direct mode with tilt it
  // reports this against its posture at zeroing.
  tilt(who, x, y) {
    const d = this._find(who);
    if (!d || d.off || !this.session || this.session.ending) return false;
    d.tiltRaw = { x, y };
    return true;
  }

  // A key of buzzer n (or the buzzer with that mac), pressed and let go.
  // Keys: buzz, up, right, down, left, enter; in direct mode also l1, l2,
  // r2; r1 is the help key, also outside a session. hold: the key was held
  // 1 s (a command of the lead device).
  press(who, key, { hold = false } = {}) {
    const d = this._find(who);
    if (!d || d.off || !ALL_KEY_NAMES.includes(key)) return false;
    if (key === 'r1') return this._help(d);
    const s = this.session;
    if (!s || s.ending) return false;
    if (d.admitted && d.direct) {
      pressDirect(this, d, key);
      return true;
    }
    return this._down(d, key, { hold });
  }

  // One edge of a key of buzzer n (or the buzzer with that mac): down or up.
  // In direct mode every edge is a `raw` line; else a key going down acts as
  // a press, and in a letgo round the buzz key going up lets go.
  key(who, key, edge) {
    const d = this._find(who);
    if (!d || d.off || !ALL_KEY_NAMES.includes(key) || (edge !== 'down' && edge !== 'up')) return false;
    const s = this.session;
    if (!s || s.ending) return false;
    d.downAt ??= {};
    if (edge === 'down') d.downAt[key] = this._now();
    else delete d.downAt[key];
    if (d.admitted && d.direct) {
      keyDirect(this, d, key, edge);
      return true;
    }
    if (edge === 'up' && this.pausedAt !== null && d.admitted && !d.lead) {
      this._live(d, Object.keys(d.downAt).filter((k) => KEY_NAMES.includes(k)));
      return true;
    }
    const r = this.round;
    if (d.admitted && !d.lead && key === 'buzz' && r?.type === 'letgo' && this.pausedAt === null) {
      if (edge === 'down' ? d.value !== 1 : d.value === 1) this._letgo(d, r);
      return true;
    }
    return edge === 'down' ? this._down(d, key) : true;
  }

  // The help key (src/fleet/HelpKey.h): a mark with a new running number,
  // at most one per 10 s; in the session a `game help` line, outside it the
  // buzzer's fleet status carries it.
  _help(d) {
    const now = this._now();
    if (d.helpAt !== undefined && now - d.helpAt < HELP_GAP_MS) return true;
    d.helpAt = now;
    d.helpSeq = ((d.helpSeq ?? Math.floor(this.random() * 255)) % 255) + 1;
    if (d.admitted && this.session && !this.session.ending) this._out({ ns: 'game', ev: 'help', n: d.n, mac: d.mac, seq: d.helpSeq });
    else this._fleetStatus([d]);
    return true;
  }

  _find(who) {
    return typeof who === 'string' ? this.devices.find((x) => x.mac === who) : this._dev(who);
  }

  // A key going down outside direct mode.
  _down(d, key, { hold = false } = {}) {
    const s = this.session;
    if (!KEY_NAMES.includes(key)) return true;
    if (!d.admitted) {
      if (s.login && (key === 'buzz' || d.lead)) this._join(d);
      return true;
    }
    // The centre key of the lead device held 1 s starts and ends the pause,
    // its big button ends it; every other key rests meanwhile.
    if (d.lead && hold && key === 'enter') {
      this.pause(this.pausedAt === null, 'presenter');
      return true;
    }
    if (this.pausedAt !== null) {
      if (d.lead && key === 'buzz') this.pause(false, 'presenter');
      if (!d.lead) {
        const edges = d.downAt?.[key] !== undefined;
        this._live(d, edges ? Object.keys(d.downAt).filter((k) => KEY_NAMES.includes(k)) : [key]);
        if (!edges) this.clock.setTimeout(() => this.pausedAt !== null && this._live(d, []), 150);
      }
      return true;
    }
    // The lead device: a key held 1 s is a command, except a key the
    // running round uses held; a short press plays like any
    // device (its value lines carry teacher and arr 0, it counts nowhere).
    if (d.lead && hold) {
      if (!this._heldInRound(key)) this._out({ ns: 'game', ev: 'teacher', n: d.n, mac: d.mac, key, hold: true });
      return true;
    }
    // An open offer: enter takes the orientation and does nothing else.
    if (d.offer) {
      if (key === 'enter') {
        d.belegung = d.offer;
        d.offer = null;
        this._deviceLine(d);
      }
      return true;
    }
    if (!this._meets(d)) return true;
    const r = this.round;
    if (!r || r.type === 'idle') {
      // The big button says "here" while login is open.
      if (s.login && key === 'buzz') {
        this._join(d);
        return true;
      }
      // Up plays with the animal name, Down anonymously, while the console
      // asks for the choice.
      if (s.login && s.ask && (key === 'up' || key === 'down')) {
        d.named = key === 'up';
        d.chosen = true;
        this._deviceLine(d);
      } else if (!d.lead) peopleKey(this, d, key);
      return true;
    }
    this._input(d, r, key);
    return true;
  }

  _dev(n) {
    return this.devices.find((d) => d.admitted && d.n === n);
  }

  // ── Commands ─────────────────────────────────────────────────────────────
  _reply(cmd, ev, fields = {}) {
    const o = { ns: cmd.ns, ev };
    if (cmd.id !== undefined) o.id = cmd.id;
    this._out({ ...o, ...fields });
  }

  _error(cmd, code, msg, field) {
    const o = { ns: 'link', ev: 'error' };
    if (cmd.id !== undefined) o.id = cmd.id;
    Object.assign(o, { code, refNs: cmd.ns, refCmd: cmd.cmd });
    if (field) o.field = field;
    o.msg = msg;
    this._out(o);
  }

  _command(c) {
    if (c.ns === 'link') {
      if (c.cmd === 'hello') return this._hello(c);
      if (!this.linked) return;
      if (c.cmd === 'ping') return this._reply(c, 'pong', { uptimeMs: this._now() - this.bootAt, rxFrames: 0, txFrames: 0, rxOverflow: 0, dropped: 0 });
      if (c.cmd === 'bye') {
        this._reply(c, 'bye');
        this.linked = false;
        return;
      }
      return this._error(c, 'unknown_cmd', 'link commands: hello, ping, bye');
    }
    if (!this.linked) return;
    if (c.ns === 'config') return this._config(c);
    if (c.ns === 'fleet') return this._fleet(c);
    if (c.ns === 'core') return this._core(c);
    if (c.ns === 'mesh') return this._mesh(c);
    if (c.ns !== 'game') return this._error(c, 'unknown_ns', 'supported namespaces: link, game, config, fleet, core, mesh');
    const fn = {
      session: () => this._cmdSession(c),
      end: () => this._cmdEnd(c),
      admit: () => this._cmdAdmit(c),
      release: () => this._cmdRelease(c),
      round: () => this._cmdRound(c),
      answering: () => this._cmdAnswering(c),
      countdown: () => this._cmdCountdown(c),
      number: () => {
        if (c.n !== undefined && c.n !== null && !(Number.isInteger(c.n) && c.n >= 1 && c.n <= 999)) return this._error(c, 'bad_field', 'n must be 1-999 or null', 'n');
        if (c.n !== undefined) this.own.number = c.n;
        this._reply(c, 'number', { n: this.own.number });
      },
      review: () => {
        if (typeof c.on !== 'boolean') return this._error(c, 'bad_field', 'on must be a boolean', 'on');
        if (!this.session) return this._error(c, 'no_session', 'no active session');
        this._reply(c, 'review', { on: c.on });
      },
      pause: () => {
        if (typeof c.on !== 'boolean') return this._error(c, 'bad_field', 'on must be a boolean', 'on');
        if (c.hold !== undefined && (!HOLDS.includes(c.hold) || c.hold === 'fest')) return this._error(c, 'bad_field', 'hold must be frei, waehlen, auto, hochkant, quer or liegend', 'hold');
        if (!this.pause(c.on, 'program', c)) this._error(c, 'no_session', 'no active session');
      },
      share: () => cmdShare(this, c),
      scene: () => cmdScene(this, c),
      effect: () => cmdEffect(this, c),
      sound: () => cmdSound(this, c),
      direct: () => cmdDirect(this, c),
      leds: () => cmdLeds(this, c),
      beat: () => cmdBeat(this, c),
      hold: () => cmdHold(this, c),
      tilt: () => cmdTilt(this, c),
      count: () => cmdCount(this, c),
      avatar: () => cmdAvatar(this, c),
      looks: () => cmdLooks(this, c),
      role: () => this._cmdRole(c),
    }[c.cmd];
    if (!fn) return this._error(c, 'unknown_cmd', 'game commands: session, end, admit, release, round, number, answering, countdown, review, pause, share, scene, effect, direct, leds, beat, hold, tilt, count, sound, avatar, looks, role');
    fn();
  }

  _hello(c) {
    this.linked = true;
    this._reply(c, 'hello', {
      link: 0,
      spaces: { link: 0, game: 0, config: 0, fleet: 0, core: 0, mesh: 0 },
      fw: FW,
      mac: '02:5a:00:00:00:00',
      proto: 2,
      caps: ['lage2', 'latejoin', 'room', 'raise', 'role', 'multi', 'votes', 'pause', 'share', ...CAPS, ...PICK_CAPS],
      ver: VERSION,
      board: 'sim',
      hw: 0,
      uptimeMs: this._now() - this.bootAt,
    });
    this._sessionLine({});
    if (this.session && this.round) this._stateLine({}, false);
    for (const d of this.devices) if (d.admitted) this._deviceLine(d);
    this.tally.round = 0;
    for (const d of this._allSeats()) if (d.hasValue) this._valueLine(d, true);
    this._flushTally();
    this._fleetStatus();
    if (this.session && !this.session.ending) {
      this._pauseLine({ ns: 'game' });
      shareLine(this, { ns: 'game' });
    }
  }

  // ── config and fleet ─────────────────────────────────────────────────────
  _config(c) {
    if (c.cmd === 'get') {
      const o = this.own;
      return this._reply(c, 'config', {
        wifiCount: o.wifi.length, token: false, target: o.target, look: o.look, name: o.name, number: o.number, fw: FW,
        role: o.role, ver: VERSION, board: 'sim', hw: 0, side: o.side, autoUpdate: o.autoUpdate,
      });
    }
    const o = this.own;
    if (c.cmd === 'name') {
      if (typeof c.name !== 'string' || !/^[a-z0-9]([a-z0-9-]{0,29}[a-z0-9])?$/.test(c.name)) return this._error(c, 'bad_field', 'name must be 1-31 of a-z, 0-9 and -', 'name');
      o.name = c.name;
      return this._reply(c, 'name', { ok: true, name: o.name });
    }
    if (c.cmd === 'look') {
      if (!Array.isArray(c.leds) || (c.leds.length !== 0 && c.leds.length !== 24)) return this._error(c, 'bad_field', 'leds must list 24 colours or none', 'leds');
      o.look = c.leds.length > 0;
      return this._reply(c, 'look', { ok: true, leds: c.leds.length });
    }
    if (c.cmd === 'role') {
      if (c.role !== 'player' && c.role !== 'teacher') return this._error(c, 'bad_field', 'role must be player or teacher', 'role');
      o.role = c.role;
      return this._reply(c, 'role', { ok: true, role: o.role });
    }
    if (c.cmd === 'equip') {
      if (typeof c.side !== 'boolean') return this._error(c, 'bad_field', 'side must be a boolean', 'side');
      o.side = c.side;
      return this._reply(c, 'equip', { ok: true, side: o.side });
    }
    if (c.cmd === 'autoupdate') {
      if (typeof c.on !== 'boolean') return this._error(c, 'bad_field', 'on must be a boolean', 'on');
      o.autoUpdate = c.on;
      return this._reply(c, 'autoupdate', { ok: true, on: o.autoUpdate });
    }
    if (c.cmd === 'charge') {
      if (!TARGETS.includes(c.target)) return this._error(c, 'bad_field', 'target must be store or event', 'target');
      o.target = c.target;
      return this._reply(c, 'charge', { ok: true, target: o.target });
    }
    if (c.cmd === 'wifi') {
      if (!Array.isArray(c.networks)) return this._error(c, 'bad_field', 'networks must be an array', 'networks');
      if (c.networks.length > 5) return this._error(c, 'bad_field', 'at most 5 networks', 'networks');
      const bytes = (v) => (typeof v === 'string' ? new TextEncoder().encode(v).length : -1);
      for (const n of c.networks) {
        if (bytes(n?.ssid) < 1 || bytes(n.ssid) > 32) return this._error(c, 'bad_field', 'ssid must be 1-32 bytes', 'ssid');
        const p = bytes(n.pass);
        if (p < 0 || (p !== 0 && (p < 8 || p > 63))) return this._error(c, 'bad_field', 'pass must be "" or 8-63 bytes', 'pass');
      }
      this.own.wifi = c.networks.map((n) => n.ssid);
      return this._reply(c, 'wifi', { ok: true, count: this.own.wifi.length });
    }
    return this._error(c, 'unknown_cmd', 'simulator config commands: get, wifi, name, look, role, equip, autoupdate, charge');
  }

  // The mesh: every simulated device hangs directly below this one.
  _mesh(c) {
    const left = () => (this.mesh.mode === 'off' ? 0 : Math.max(0, Math.ceil((this.mesh.until - this._now()) / 1000)));
    if (c.cmd === 'test') {
      if (!['tree', 'slow', 'off'].includes(c.mode)) return this._error(c, 'bad_field', 'mode must be tree, slow or off', 'mode');
      const s = c.s ?? 300;
      if (c.mode !== 'off' && (!Number.isInteger(s) || s < 10 || s > 3600)) return this._error(c, 'bad_field', 's must be 10-3600', 's');
      this.mesh = c.mode === 'off' ? { mode: 'off', until: 0 } : { mode: c.mode, until: this._now() + s * 1000 };
      this._reply(c, 'test', { mode: c.mode, s: c.mode === 'off' ? 0 : s });
      if (c.mode !== 'off') for (const d of this.devices) this._meshNode(d);
      return;
    }
    if (c.cmd === 'status') {
      const near = this.devices.map((d) => ({ mac: d.mac, n: d.n || d.storedN || null, hops: 1, rssi: d.rssi, loss: 60, prr: 100, age: 0 }));
      return this._reply(c, 'status', {
        root: true, hops: 0, parent: null, parentRssi: null, tx: 20, txMax: 20, powerMax: false, children: this.devices.length, roundOpen: false,
        test: this.mesh.mode, testLeft: left(), sent: 0, relayed: 0, failed: 0, switches: 0, overflow: 0, neighbors: near,
      });
    }
    if (c.cmd === 'nodes') {
      this._reply(c, 'nodes', { root: true, count: this.devices.length });
      for (const d of this.devices) this._meshNode(d);
      return;
    }
    return this._error(c, 'unknown_cmd', 'test, power, status or nodes');
  }

  _meshNode(d) {
    this._out({
      ns: 'mesh', ev: 'node', mac: d.mac, n: d.n || d.storedN || null, parent: '02:5a:00:00:00:00', hops: 1, rssi: d.rssi, tx: 20, children: 0, neighbors: this.devices.length - 1,
      bat: d.bat, usb: false, mobile: false, sent: 0, relayed: 0, failed: 0, switches: 0, lost: !!d.off, age: 0,
    });
  }

  // The network key: every simulated device has it, none waits for pairing.
  _core(c) {
    const net = () => (this.net.keyed ? '5a3c' : null);
    if (c.cmd === 'status') {
      for (const k of this.net.keyless) this._out({ ns: 'core', ev: 'keyless', ...k });
      return this._reply(c, 'status', {
        keyed: this.net.keyed, net: net(), epoch: 1, otherNet: false, offering: false,
        stats: { sent: 0, taken: 0, otherNet: 0, check: 0, replay: 0, refused: 0 }, keyless: this.net.keyless.length,
      });
    }
    if (c.cmd === 'offer') {
      const created = !this.net.keyed;
      this.net.keyed = true;
      return this._reply(c, 'offer', { created, net: net(), s: 10 });
    }
    if (c.cmd === 'forget') {
      this.net.keyed = false;
      this.net.pairing = false;
      return this._reply(c, 'forget');
    }
    if (c.cmd === 'pair') {
      if (typeof c.on !== 'boolean') return this._error(c, 'bad_field', 'on must be true or false', 'on');
      if (c.on && !this.net.keyed) return this._error(c, 'no_key', 'this device has no network key');
      this.net.pairing = c.on;
      return this._reply(c, 'pair', { phase: c.on ? 'searching' : 'off' });
    }
    return this._error(c, 'unknown_cmd', 'status, offer, forget or pair');
  }

  _fleet(c) {
    const bad = (field, msg) => this._error(c, 'bad_field', msg, field);
    if (c.cmd === 'update') {
      if (c.source === 'release') {
        if (c.pr !== undefined) return bad('pr', 'pr only with source pr');
      } else if (c.source === 'pr') {
        if (!Number.isInteger(c.pr) || c.pr < 1 || c.pr > 65535) return bad('pr', 'pr must be 1-65535');
      } else return bad('source', 'source must be release or pr');
    } else if (c.cmd === 'charge') {
      if (!TARGETS.includes(c.target)) return bad('target', 'target must be store or event');
    } else if (c.cmd === 'ap') {
      if (typeof c.mac !== 'string' || !MAC_RE.test(c.mac.toLowerCase())) return bad('mac', 'mac must look like 02:00:00:00:00:11');
    } else if (c.cmd === 'brightness') {
      if (!Number.isInteger(c.level) || c.level < 0 || c.level > 255) return bad('level', 'level must be 0-255');
    } else if (c.cmd === 'volume') {
      if (!Number.isInteger(c.level) || c.level < 0 || c.level > 10) return bad('level', 'level must be 0-10');
    } else if (c.cmd === 'op') {
      return this._fleetOp(c, bad);
    } else if (c.cmd !== 'off') {
      return this._error(c, 'unknown_cmd', 'fleet commands: update, charge, off, ap, brightness, volume, op');
    }
    if (c.cmd !== 'brightness' && c.cmd !== 'volume' && this.session) return this._error(c, 'session_active', 'the radio belongs to the game session');
    this._reply(c, 'sent');
    if (c.cmd === 'volume') for (const d of this.devices) d.volume = c.level;
    if (c.cmd === 'charge') {
      this.own.target = c.target;
      for (const d of this.devices) d.target = c.target;
      this._fleetStatus();
    }
  }

  // `fleet op`: as the firmware checks it; the listed devices (or all)
  // answer with an `info` line where a real device does.
  _fleetOp(c, bad) {
    if (!OPS.includes(c.op)) return bad('op', `op must be ${OPS.slice(0, -1).join(', ')} or forget`);
    const arg = c.arg ?? 0;
    if (!Number.isInteger(arg) || arg < 0 || arg > 255) return bad('arg', 'arg must be 0-255');
    const value = c.value ?? 0;
    if (!Number.isInteger(value) || value < 0 || value > 65535) return bad('value', 'value must be 0-65535');
    let targets = [];
    if (c.targets !== undefined && c.targets !== null) {
      if (!Array.isArray(c.targets) || c.targets.length > TARGETS_MAX) return bad('targets', 'targets must list 0-32 MACs');
      if (c.targets.some((m) => typeof m !== 'string' || !MAC_RE.test(m.toLowerCase()))) return bad('targets', 'targets must list MACs like 02:00:00:00:00:11');
      targets = c.targets.map((m) => m.toLowerCase());
    }
    if (OPS_LISTED.includes(c.op) && !targets.length) return bad('targets', 'forget, join and move need listed targets');
    if ((c.op === 'join' || c.op === 'move') && (!this.session || this.session.ending)) return this._error(c, 'no_session', 'join and move need a session');
    this._reply(c, 'sent');
    const hit = this.devices.filter((d) => !targets.length || targets.includes(d.mac));
    for (const d of hit) {
      if (c.op === 'lage' && arg >= 1 && arg <= LAGEN.length) d.lage = LAGEN[arg - 1];
      if (c.op === 'park') d.parked = arg !== 0;
      if (c.op === 'light') d.dark = arg === 0;
      if (c.op === 'role') d.lead = arg !== 0;
      if (c.op === 'autoupdate') d.autoUpdate = arg !== 0;
      if ((c.op === 'join' || c.op === 'move') && !d.admitted && !d.off) this.clock.setTimeout(() => !d.admitted && this.session && !this.session.ending && this._join(d), 100);
      if (OPS_ANSWERED.includes(c.op)) this._fleetInfo(d);
    }
  }

  // The `info` line a device answers a device op with.
  _fleetInfo(d) {
    this._out({
      ns: 'fleet', ev: 'info', mac: d.mac, n: d.storedN || null, name: '', teacher: !!d.lead, anonymous: !!d.chosen,
      dark: !!d.dark, parked: !!d.parked, session: !!d.admitted, identify: false, usb: false, autoUpdate: d.autoUpdate ?? true,
      lage: d.lage, lageSet: null, uptimeS: Math.floor((this._now() - this.bootAt) / 1000), heapKb: 120, channel: 6, txDbm: 20, hops: 0,
      bat: d.bat, fw: FW, ver: VERSION, board: d.board, hw: maskFromCaps(d.caps), rssi: d.rssi,
    });
  }

  // The fleet status of every buzzer outside the game session; help: the
  // running number of its last help mark for 60 s, else 0.
  _fleetStatus(devices = null) {
    if (!devices && this.session) return;
    const now = this._now();
    for (const d of devices ?? this.devices) {
      if (d.admitted && this.session && !this.session.ending) continue;
      const help = d.helpAt !== undefined && now - d.helpAt < HELP_REPORT_MS ? d.helpSeq : 0;
      this._out({
        ns: 'fleet', ev: 'status', mac: d.mac, n: d.storedN || null, state: 'active', bat: d.bat, vbat: 3500 + d.bat * 7,
        chg: 'discharging', target: d.target, usb: false, wifi: false, fw: FW, upd: 'idle', pct: 0, updErr: '', err: 0, help, rssi: d.rssi, age: 0,
      });
    }
  }

  _sessionLine(c) {
    const s = this.session;
    const active = !!s && !s.ending;
    this._reply({ ns: 'game', id: c.id }, 'session', {
      session: s ? s.id : 0,
      channel: s ? s.channel : 0,
      fleet: 0,
      login: active && s.login,
      active,
      anonymity: s && !s.hidden ? 'secret' : 'hidden',
      ask: active && !!s.ask,
      color: 'green',
    });
  }

  _cmdSession(c) {
    if (!Number.isInteger(c.session) || c.session < 1 || c.session > 65535) return this._error(c, 'bad_field', 'session must be 1-65535', 'session');
    if (!Number.isInteger(c.channel) || c.channel < 1 || c.channel > 13) return this._error(c, 'bad_field', 'channel must be 1-13', 'channel');
    if (typeof c.login !== 'boolean') return this._error(c, 'bad_field', 'login must be a boolean', 'login');
    if (c.anonymity !== undefined && c.anonymity !== 'hidden' && c.anonymity !== 'secret') return this._error(c, 'bad_field', 'anonymity must be hidden or secret', 'anonymity');
    if (c.ask !== undefined && typeof c.ask !== 'boolean') return this._error(c, 'bad_field', 'ask must be a boolean', 'ask');
    const hidden = c.anonymity !== 'secret';
    const ask = c.login && c.ask === true;
    const s = this.session;
    if (s?.ending) return this._error(c, 'no_session', 'session is ending');
    if (s && s.id !== c.session) return this._error(c, 'session_active', 'another session is running; end it first');
    const opening = c.login && !s?.login;
    if (!s) {
      this.share = 'off';
      this.session = { id: c.session, channel: c.channel, login: c.login, ending: false, hidden, ask };
      this.round = null;
    } else {
      s.login = c.login;
      s.channel = c.channel;
      s.hidden = hidden; // the running round keeps its mode
      s.ask = ask;
    }
    this._sessionLine(c);
    if (opening) for (const d of this.devices) if (!d.admitted) this._scheduleJoin(d);
  }

  _cmdEnd(c) {
    const s = this.session;
    if (!s || s.ending) return this._error(c, 'no_session', 'no active session');
    s.ending = true;
    s.login = false;
    this.pausedAt = this.pauseBy = null;
    this.held = [];
    this._cancelCrowd();
    this.clock.setTimeout(() => {
      this.session = null;
      this.round = null;
      this.sceneAll = null;
      setShare(this, 'off');
      this.avatars.clear();
      this.roles.clear();
      for (const d of this.devices) {
        d.admitted = false;
        d.asked = false;
        this._clearValue(d);
        resetLook(d);
      }
      this._out({ ns: 'game', ev: 'session', ...(c.id !== undefined ? { id: c.id } : {}), session: s.id, channel: s.channel, fleet: 0, login: false, active: false });
    }, this.endMs);
  }

  _scheduleJoin(d) {
    if (d.asked || d.off) return;
    d.asked = true;
    this.clock.setTimeout(() => {
      d.asked = false;
      if (this.session?.login && !this.session.ending && !d.admitted) this._join(d);
    }, 150 + Math.floor(this.random() * 1200));
  }

  _join(d, { rejoin = false } = {}) {
    if (!this.session) return;
    const line = {
      ns: 'game', ev: 'join', mac: d.mac, n: d.storedN || null, fw: FW, proto: 2, fleet: 0, bat: d.bat, chg: false,
      rssi: d.rssi, pressed: !d.lead && !rejoin, rejoin, named: d.named, chosen: d.chosen, lage: d.lage, belegung: d.belegung,
      ver: VERSION, board: d.board, hw: maskFromCaps(d.caps),
    };
    if (d.lead) line.teacher = true;
    this._out(line);
  }

  _cmdAdmit(c) {
    if (!this.session || this.session.ending) return this._error(c, 'no_session', 'no active session');
    if (!Number.isInteger(c.n) || c.n < 1 || c.n > 999) return this._error(c, 'bad_field', 'n must be 1-999', 'n');
    const d = this.devices.find((x) => x.mac === c.mac);
    if (!d) {
      this.clock.setTimeout(() => this._error(c, 'admit_timeout', 'device did not confirm the admission within 5 s'), 5000);
      return;
    }
    for (const o of this.devices) if (o !== d && o.admitted && o.n === c.n) o.admitted = false;
    if (d.admitted) moveAvatar(this, d.n, c.n);
    // A new number keeps the roles, as on the hub.
    const role = d.admitted && d.n !== c.n ? this.roles.get(d.n) : undefined;
    this.roles.delete(c.n);
    if (role) {
      this.roles.delete(d.n);
      this.roles.set(c.n, role);
    }
    d.n = c.n;
    d.storedN = c.n;
    d.admitted = true;
    this._clearValue(d);
    resetLook(d);
    if (!d.lead) d.scene = this.sceneAll;
    this._reply(c, 'admitted', { mac: d.mac, n: d.n });
    this._deviceLine(d);
    if (this.round?.type === 'pick') placeFrame(this, d);
  }

  _cmdRelease(c) {
    if (!this.session || this.session.ending) return this._error(c, 'no_session', 'no active session');
    const d = this.devices.find((x) => x.mac === c.mac);
    if (d) {
      if (d.admitted) this.avatars.delete(d.n);
      d.admitted = false;
      this._clearValue(d);
      resetLook(d);
    }
    this._reply(c, 'released', { mac: c.mac });
  }

  // The status every admitted buzzer sends now and then.
  _statusRound() {
    if (!this.session || this.session.ending) return;
    for (const d of this.devices) if (d.admitted) this._deviceLine(d);
  }

  _deviceLine(d) {
    const line = {
      ns: 'game', ev: 'device', n: d.n, mac: d.mac, fw: FW, proto: 2, bat: d.bat, chg: false, rssi: d.rssi,
      round: this.round?.id ?? 0, seq: this.round?.seq ?? 1, named: d.named, chosen: d.chosen, lage: d.lage, belegung: d.belegung,
      ver: VERSION, board: d.board, hw: maskFromCaps(d.caps),
    };
    if (d.lead) line.teacher = true;
    const role = this.roles.get(d.n);
    if (role?.operator) line.operator = true;
    if (role?.kid) line.kid = true;
    if (this.avatars.has(d.n)) line.avatar = this.avatars.get(d.n);
    if (this.share !== 'off' && !d.lead) line.people = peopleOf(this, d);
    this._out(line);
  }

  // `game role` (#573): operator and kid of number n for the session, as the
  // hub sets them at its screen too.
  _cmdRole(c) {
    if (!this.session || this.session.ending) return this._error(c, 'no_session', 'no active session');
    if (!Number.isInteger(c.n) || c.n < 1 || c.n > 999) return this._error(c, 'bad_field', 'n must be 1-999', 'n');
    for (const k of ['operator', 'kid'])
      if (c[k] !== undefined && typeof c[k] !== 'boolean') return this._error(c, 'bad_field', 'operator and kid must be true or false', k);
    const d = this._dev(c.n);
    if (!d) return this._error(c, 'bad_field', 'no device has this number', 'n');
    if (c.operator && (!d.named || d.lead)) return this._error(c, 'bad_field', 'the device plays anonymously or is the teacher device', 'operator');
    const was = this.roles.get(c.n) ?? { operator: false, kid: false };
    const now = { operator: c.operator ?? was.operator, kid: c.kid ?? was.kid };
    if (now.operator || now.kid) this.roles.set(c.n, now);
    else this.roles.delete(c.n);
    this._reply(c, 'role', { n: c.n, ...now });
    if (now.operator !== was.operator || now.kid !== was.kid) this._deviceLine(d);
  }

  _cmdRound(c) {
    if (!this.session || this.session.ending) return this._error(c, 'no_session', 'no active session');
    if (!Number.isInteger(c.round) || c.round < 1 || c.round > 65535) return this._error(c, 'bad_field', 'round must be 1-65535', 'round');
    if (!TYPES.includes(c.type)) return this._error(c, 'bad_field', 'type must be idle, race, scale, choice, move, letgo, votes or pick', 'type');
    const idle = c.type === 'idle';
    if (!idle && !PHASES.includes(c.phase)) return this._error(c, 'bad_field', 'phase must be announced, open or closed', 'phase');
    const phase = idle ? 'closed' : c.phase;
    if (c.start !== undefined) {
      if (c.type !== 'scale' || c.via === 'tilt' || c.display === 'rainbow') return this._error(c, 'bad_field', 'only for scale with keys and zones', 'start');
      if (!Number.isInteger(c.start) || c.start < c.min || c.start > c.max) return this._error(c, 'bad_field', 'start must be min-max', 'start');
    }
    const holdErr = this._checkHold(c, idle);
    if (holdErr) return this._error(c, 'bad_field', holdErr[1], holdErr[0]);
    const pickBad = pickError(c);
    if (pickBad) return this._error(c, 'bad_field', pickBad[1], pickBad[0]);
    const showBad = showError(c.show, c.type);
    if (showBad) return this._error(c, 'bad_field', showBad, 'show');
    const votesBad = votesError(c);
    if (votesBad) return this._error(c, 'bad_field', votesBad[1], votesBad[0]);
    if (c.raise !== undefined && typeof c.raise !== 'boolean') return this._error(c, 'bad_field', 'raise must be a boolean', 'raise');
    if (c.raise && (c.type !== 'race' || JSON.stringify(Object.keys(c.keys ?? {})) !== '["buzz"]' || c.firstOnly || c.input))
      return this._error(c, 'bad_field', 'only for race with keys buzz alone', 'raise');
    const verdict = c.verdict === 'wrong' ? 'wrong' : 'right';
    const fixed = JSON.stringify({ type: c.type, keys: c.keys ?? null, min: c.min, max: c.max, colors: c.colors ?? null, mark: c.mark ?? null, gaps: !!c.gaps, hold: c.hold, allow: c.allow, firstOnly: !!c.firstOnly, anonymous: !!c.anonymous, input: c.input ?? null, display: c.display, confirm: c.confirm, via: c.via, start: c.start, show: c.show ?? null, count: c.count, cols: c.cols, raise: !!c.raise, votes: c.votes });
    let winner = 0;
    if (c.winner !== undefined) {
      if (c.type !== 'race') return this._error(c, 'bad_field', 'only for race', 'winner');
      winner = this._number(c.round, c.winner);
      if (winner === null) return this._error(c, 'bad_field', 'winner must be 0-999 or a pseudonym of this round', 'winner');
    }
    const r = this.round;
    let changed = false;
    if (!r || r.id !== c.round) {
      this._cancelCrowd();
      // A new round ends the pause.
      if (!idle && this.pausedAt !== null) this.pause(false, null);
      // The first round ends the question for the number of people.
      if (!idle && this.share === 'ask') setShare(this, 'on');
      this.round = {
        id: c.round, seq: 1, type: c.type, phase, fixed, keys: c.type === 'pick' ? PICK_KEYS : c.keys ?? {}, min: c.min, max: c.max,
        pick: c.type === 'pick' ? { count: c.count, cols: c.cols } : null,
        firstOnly: !!c.firstOnly, anonymous: !!c.anonymous, confirm: c.confirm === 'enter', input: c.input ?? null,
        tilt: c.via === 'tilt', start: c.start ?? null, show: c.show ?? null, raise: !!c.raise, votes: c.votes ?? 0,
        winner, verdict, correct: c.correct ?? 0, answering: 0, answerMs: 0, answerAt: 0,
        openAt: null, closedAtMs: null, hidden: !!this.session.hidden,
      };
      this.arrivals = 0;
      for (const d of this.devices) this._clearValue(d);
      this._applyRequest(c.hold ?? 'frei', c.allow ?? null);
      this.tally = { round: 0, sent: {}, answered: null };
      if (!idle) clearScenes(this);
      changed = true;
      this._enterPhase(this.round, phase, c.openInMs ?? 0);
      if (phase === 'announced' && this.crowdCfg.on) this._crowdAnnounce();
    } else {
      if (fixed !== r.fixed) return this._error(c, 'round_fixed', 'type, keys, hold, firstOnly, anonymous, scale, count and cols of a running round are fixed');
      if (PHASES.indexOf(phase) < PHASES.indexOf(r.phase)) return this._error(c, 'bad_phase', 'phases only move forward');
      if (phase !== r.phase || winner !== r.winner || verdict !== r.verdict || JSON.stringify(c.correct ?? 0) !== JSON.stringify(r.correct)) {
        const was = r.phase;
        r.phase = phase;
        r.winner = winner;
        r.verdict = verdict;
        r.correct = c.correct ?? 0;
        r.seq++;
        changed = true;
        if (was !== phase) this._enterPhase(r, phase, c.openInMs ?? 0);
      }
    }
    this._stateLine(c, changed);
    if (this.round.type === 'pick' && (!r || r.id !== c.round)) startPick(this);
    if (this._summedType()) this._flushTally();
  }

  // hold and allow of a round command: [field, message] or null.
  _checkHold(c, idle) {
    if (c.hold !== undefined && !HOLDS.includes(c.hold)) return ['hold', `hold must be one of ${HOLDS.join(', ')}`];
    if (idle && c.hold === 'fest') return ['hold', 'hold fest does not go with idle'];
    if (c.allow === undefined) return null;
    const a = c.allow;
    if (!Array.isArray(a) || a.length === 0 || !a.every((l) => LAGEN.includes(l))) return ['allow', 'allow lists hochkant, quer, quer-links, liegend'];
    if (new Set(a).size !== a.length) return ['allow', 'allow names an orientation twice'];
    if (!c.hold || c.hold === 'frei' || c.hold === 'fest') return ['allow', 'allow does not go with hold frei or fest'];
    if (MEETS[c.hold] && !a.some((l) => MEETS[c.hold].includes(l))) return ['allow', 'allow must hold the orientation of hold'];
    return null;
  }

  // A new round's request: required holds switch every mapping at once,
  // waehlen offers, auto follows.
  _applyRequest(hold, allow) {
    this.request = { hold, allow };
    for (const d of this.devices) {
      if (!d.admitted || d.lead) continue;
      const was = d.belegung;
      d.offer = null;
      if (hold === 'hochkant' || hold === 'liegend') d.belegung = hold;
      else if (hold === 'quer') d.belegung = d.lage === 'quer-links' ? 'quer-links' : 'quer';
      else if ((hold === 'auto' || hold === 'waehlen') && d.lage !== 'liegend' && d.lage !== d.belegung && this._allowed(d.lage)) {
        if (hold === 'auto') d.belegung = d.lage;
        else d.offer = d.lage;
      }
      if (d.belegung !== was) this._deviceLine(d);
    }
  }

  _enterPhase(r, phase, openInMs) {
    if (phase === 'open' && r.openAt === null) {
      r.openAt = this._roundNow() + openInMs;
      if (this.crowdCfg.on) this._crowdRound();
    }
    if (phase === 'closed') {
      this._cancelCrowd();
      if (r.openAt !== null && r.closedAtMs === null) r.closedAtMs = this._roundNow() - r.openAt;
    }
  }

  _stateLine(c, changed) {
    const r = this.round;
    if (!r) return;
    const o = { ns: 'game', ev: 'state' };
    if (c.id !== undefined) o.id = c.id;
    Object.assign(o, {
      round: r.id, seq: r.seq, type: r.type, phase: r.type === 'idle' ? null : r.phase, changed,
      sinceOpenMs: r.openAt !== null ? this._roundNow() - r.openAt : null, closedAtMs: r.closedAtMs,
    });
    this._out(o);
  }

  // The device number behind n: n itself up to 999, a pseudonym only for the
  // running round; null = none.
  _number(roundId, n) {
    if (!Number.isInteger(n) || n < 0 || n > 9999) return null;
    if (n <= 999) return n;
    if (this.round?.id !== roundId) return null;
    const d = this.devices.find((x) => x.admitted && x.pseudo === n);
    return d ? d.n : null;
  }

  _cmdAnswering(c) {
    const r = this.round;
    if (!this.session || this.session.ending) return this._error(c, 'no_session', 'no active session');
    if (!r || r.type !== 'race') return this._error(c, 'bad_phase', 'answering only in a race round');
    const raw = c.n === null ? 0 : c.n;
    const n = this._number(r.id, raw);
    if (n === null) return this._error(c, 'bad_field', 'n must be 0-999, a pseudonym of this round, or null', 'n');
    const ms = c.ms ?? 0;
    if (n !== 0 && (!Number.isInteger(ms) || (ms !== 0 && (ms < 1000 || ms > 60000))))
      return this._error(c, 'bad_field', 'ms must be 0 or 1000-60000', 'ms');
    r.answering = n;
    r.answerMs = n ? ms : 0;
    r.answerAt = this._roundNow();
    r.seq++;
    this._reply(c, 'answering', { n: raw, ms: n ? ms : 0 });
    // Melden: the device called on puts its hand down.
    const called = r.raise && n ? this._dev(n) : null;
    if (called && called.hasValue && called.value !== null) this._report(called, r, null);
  }

  _cmdCountdown(c) {
    const r = this.round;
    if (!r || !['choice', 'votes', 'scale'].includes(r.type) || r.phase !== 'open') return this._error(c, 'bad_phase', 'countdown only in an open choice, votes, scale or race');
    if (!Number.isInteger(c.ms) || (c.ms !== 0 && (c.ms < 1000 || c.ms > 60000))) return this._error(c, 'bad_field', 'ms must be 0 or 1000-60000', 'ms');
    this._reply(c, 'countdown', { ms: c.ms });
  }

  // ── Buzzer input ─────────────────────────────────────────────────────────
  _clearValue(d) {
    if (Object.hasOwn(d, 'seats')) resetSeats(this, d);
    d.hasValue = false;
    d.value = null;
    d.vseq = 0;
    d.t = 0;
    d.arr = 0;
    d.late = false;
    d.answerTaken = false;
    d.kseq = 0;
    d.pending = null; // scale value not yet given (confirm enter)
    d.pseudo = 0;
    d.mark = null;
    d.at = 0; // the frame of a pick round
  }

  _openFor(d, r) {
    if (r.phase === 'open' && r.openAt !== null && this._now() >= r.openAt) return true;
    return r.type === 'race' && r.answering === d.n; // the answering device's answer keys
  }

  // Letgo: the buzz key toggles between held and let go (the simulator has
  // no key-up). Before the start holding gives 1 and letting go 0; after the
  // start a held buzzer let go gives 2 once.
  _letgo(d, r) {
    if (r.phase === 'closed' || d.value === 2) return;
    const started = r.phase === 'open' && r.openAt !== null && this._now() >= r.openAt;
    if (!started) return this._report(d, r, d.value === 1 ? 0 : 1);
    if (d.value === 1) this._report(d, r, 2);
  }

  _input(d, r, key) {
    if (d.direct) return;
    if (seatsOf(this, d, r).length > 1) {
      if (this._openFor(d, r)) shareKey(this, d, r, key);
      return;
    }
    this._answer(d, r, key);
  }

  // A key of buzzer d, or of a person at it, in round r.
  _answer(d, r, key) {
    if (r.type === 'letgo') {
      if (key === 'buzz') this._letgo(d, r);
      return;
    }
    if (!this._openFor(d, r)) return;
    if (r.type === 'pick') return pickKey(this, d, r, key);
    if (r.raise) {
      // Melden: buzz raises the hand (not while called on), the center key
      // (held on a buzzer) puts it down.
      if (key === 'buzz' && r.phase === 'open' && d.value === null && r.answering !== d.n) this._report(d, r, 1);
      else if (key === 'enter' && d.value !== null) this._report(d, r, null);
      return;
    }
    if (r.type === 'votes') return this._vote(d, r, key);
    if (!(key in r.keys) && !(key === 'enter' && r.confirm)) return;
    if (r.input) return this._inputRule(d, r, key, r.input);
    if (r.type === 'choice') {
      const enterAnswers = 'enter' in r.keys;
      if (!d.hasValue || d.value === null) {
        if (SLOT_OF_KEY[key]) this._report(d, r, SLOT_OF_KEY[key]);
      } else if (key === 'enter' && !enterAnswers && !r.firstOnly) {
        this._report(d, r, null);
      }
      return;
    }
    if (r.type === 'scale') {
      const lo = r.min ?? 1;
      const hi = r.max ?? 10;
      if (r.tilt) return;
      if (key === 'up' || key === 'down') {
        if (r.firstOnly && d.hasValue) return;
        const cur = r.confirm ? d.pending ?? d.value : d.value;
        const mid = (lo + hi) / 2;
        const step = (v) => Math.min(hi, Math.max(lo, v + (key === 'up' ? 1 : -1)));
        const first = r.start !== null ? step(r.start) : key === 'up' ? Math.ceil(mid) : Math.floor(mid);
        const next = cur === null ? first : step(cur);
        if (r.confirm) d.pending = next;
        else this._report(d, r, next);
      } else if (key === 'enter' && r.confirm) {
        if (d.hasValue && d.value !== null && !r.firstOnly) this._report(d, r, null);
        else if (d.pending !== null) this._report(d, r, d.pending);
      }
      return;
    }
    if (r.type === 'race') {
      if (key === 'buzz') {
        if (!d.hasValue && r.phase === 'open') this._report(d, r, 1);
      } else if (r.answering === d.n && !d.answerTaken && SLOT_OF_KEY[key] && d.hasValue) {
        d.answerTaken = true;
        const used = this._now() - r.answerAt;
        this._report(d, r, SLOT_OF_KEY[key], { late: r.answerMs !== 0 && used > r.answerMs });
      }
      return;
    }
    if (r.type === 'move' && DIRS.includes(key)) this._keyLine(d, r, key);
  }

  // Stimmen verteilen: a direction of the round adds a vote until all are
  // given; the center key (held on a buzzer) takes them all back.
  _vote(d, r, key) {
    if (key === 'enter') {
      if (d.value !== null) this._report(d, r, null);
      return;
    }
    const i = DIRS.indexOf(key);
    if (i < 0 || !(key in r.keys)) return;
    const votes = d.value ? [...d.value] : [0, 0, 0, 0];
    if (votes.reduce((a, b) => a + b, 0) >= r.votes) return;
    votes[i]++;
    this._report(d, r, votes);
  }

  // The link field `input` (docs/game-building-blocks.md), simplified.
  _inputRule(d, r, key, rule) {
    const values = rule.values ?? {};
    if (rule.mode === 'log') {
      if (values[key]) this._keyLine(d, r, key);
      return;
    }
    // The value given stays with firstOnly, release or a confirm key
    // (InputRule.h, Participant::answerLocked).
    const locked = (r.firstOnly || rule.release || (rule.mode === 'counter' && !!rule.confirm)) && d.hasValue && d.value !== null;
    if (rule.mode === 'once' || rule.mode === 'pick') {
      if (rule.release && key === 'enter' && d.hasValue && d.value !== null) return this._report(d, r, null);
      if (!values[key]) return;
      if (d.hasValue && d.value !== null && (rule.mode === 'once' || locked)) return;
      return this._report(d, r, values[key]);
    }
    if (rule.mode === 'counter') {
      if (key === rule.up || key === rule.down) {
        if (locked) return;
        const cur = rule.confirm ? d.pending ?? d.value : d.value;
        const next = cur === null ? (key === rule.up ? rule.firstUp : rule.firstDown) : Math.min(rule.max, Math.max(rule.min, cur + (key === rule.up ? 1 : -1)));
        if (rule.confirm) d.pending = next;
        else this._report(d, r, next);
      } else if (key === rule.confirm) {
        if (rule.release && d.hasValue && d.value !== null) this._report(d, r, null);
        else if (!locked && d.pending !== null) this._report(d, r, d.pending);
      }
    }
  }

  // A key the running round uses held: buzz in a letgo, the round's keys in
  // a move, the directions in a stepping scale.
  _heldInRound(key) {
    const r = this.round;
    if (!r || r.type === 'idle') return false;
    if (r.type === 'letgo') return key === 'buzz';
    if (r.type === 'move' || r.type === 'pick') return key in r.keys;
    if (r.type === 'scale') return !r.tilt && DIRS.includes(key);
    return false;
  }

  _report(d, r, v, { late = false } = {}) {
    if (d.lead) d.arr = 0;
    else if (r.raise) d.arr = v === null ? 0 : ++this.arrivals; // a hand raised again goes to the end
    else if (!d.hasValue || (r.type === 'letgo' && v === 2)) d.arr = ++this.arrivals;
    d.hasValue = true;
    d.value = v;
    d.vseq = (d.vseq % 255) + 1;
    d.t = r.type === 'letgo' && v !== 2 ? 0 : this._now() - (r.openAt ?? this._now());
    d.late = late;
    if (v !== null && d.pending !== null) d.pending = null;
    this._valueLine(d, false);
  }

  // Every player: the admitted buzzers, with the people who share one.
  _allSeats() {
    return this.devices.filter((d) => d.admitted).flatMap((d) => seatsOf(this, d));
  }

  _selfAnon(d) {
    return !d.named && !d.lead;
  }

  _summedType() {
    const t = this.round?.type;
    return t === 'choice' || t === 'votes' || t === 'scale';
  }

  // Hidden anonymity (session `anonymity`): the running round's mode.
  _hidden() {
    return !!this.round?.hidden;
  }

  _summed(d) {
    return !d.lead && this._summedType() && (this.round.anonymous || (!this._hidden() && this._selfAnon(d)));
  }

  _pseudonym(d) {
    while (!d.pseudo) {
      const p = 1000 + Math.floor(this.random() * 9000);
      if (!this.devices.some((x) => x.pseudo === p)) d.pseudo = p;
    }
    return d.pseudo;
  }

  _valueLine(d, replay) {
    const r = this.round;
    if (!r) return;
    if (this._summed(d)) {
      if (!replay) this._flushTally();
      return;
    }
    if (this._selfAnon(d) && !this._hidden()) {
      const o = { ns: 'game', ev: 'value', n: this._pseudonym(d), anon: true, round: r.id, ...valueField(r, d), vseq: d.vseq, t: d.t, arr: d.arr, late: d.late };
      if (d.answerTaken) o.answer = true;
      this._out(o);
      return;
    }
    const o = { ns: 'game', ev: 'value', n: d.n, round: r.id, ...valueField(r, d), vseq: d.vseq, t: d.t, arr: d.arr, late: d.late, rssi: d.rssi, bat: d.bat, lage: d.lage };
    if (d.answerTaken) o.answer = true;
    if (this._selfAnon(d)) o.hidden = true;
    if (d.lead) o.teacher = true;
    this._out(o);
  }

  // In an anonymous move round every device but the lead goes by a
  // pseudonym, in any other a device that chose anonymous (mode secret).
  _keyLine(d, r, key) {
    d.kseq = (d.kseq % 255) + 1;
    d.pressedAt = this._now();
    d.pressedRound = r.id;
    const mark = this._markOf(d);
    const m = mark ? { mark } : {};
    if ((r.anonymous && !d.lead) || (this._selfAnon(d) && !this._hidden())) this._out({ ns: 'game', ev: 'key', n: this._pseudonym(d), anon: true, round: r.id, key, kseq: d.kseq, ...m });
    else this._out({ ns: 'game', ev: 'key', n: d.n, round: r.id, key, kseq: d.kseq, lage: d.lage, ...(this._selfAnon(d) ? { hidden: true } : {}), ...m });
  }

  // A colour mark in a move round (Bridge::wantsMark): every device that goes
  // by a pseudonym, also a device that chose anonymous in mode hidden.
  _wantsMark(d) {
    const r = this.round;
    if (r?.type === 'pick') return d.admitted;
    return !!r && r.type === 'move' && d.admitted && !d.lead && (r.anonymous || this._selfAnon(d));
  }

  _markOf(d) {
    if (!this._wantsMark(d)) return null;
    if (!d.mark) this._assignMarks();
    return d.mark;
  }

  // Bridge::_assignMarks: the free marks of one colour first, then those of
  // two, each group shuffled and handed out in random order.
  _assignMarks() {
    const need = this.devices.filter((d) => !d.mark && this._wantsMark(d));
    if (need.length === 0) return;
    const taken = new Set(this.devices.filter((d) => d.mark).map((d) => d.mark.join('+')));
    const free = (list) => this._shuffle(list.filter((m) => !taken.has(m.join('+'))));
    const pool = [...free(MARKS_ALONE), ...free(MARKS_PAIRED)].slice(0, need.length);
    const all = [...MARKS_ALONE, ...MARKS_PAIRED];
    for (const d of need) {
      if (pool.length === 0) {
        d.mark = all[Math.floor(this.random() * all.length)];
        continue;
      }
      d.mark = pool.splice(Math.floor(this.random() * pool.length), 1)[0];
    }
  }

  _shuffle(a) {
    for (let i = a.length - 1; i > 0; i--) {
      const j = Math.floor(this.random() * (i + 1));
      [a[i], a[j]] = [a[j], a[i]];
    }
    return a;
  }

  // Sums of the summed devices, as the firmware sends them (Link::_flushTally).
  _flushTally() {
    const r = this.round;
    if (!r || !this._summedType()) return;
    if (this.tally.round !== r.id) this.tally = { round: r.id, sent: {}, answered: null };
    const selfCount = this.devices.filter((d) => d.admitted && this._selfAnon(d)).length;
    if (!r.anonymous && (this._hidden() || selfCount < SELF_ANON_MIN)) return;
    const scope = r.anonymous ? 'round' : 'self';
    // A votes round sums the votes per answer 1-4.
    const spread = r.type === 'votes';
    const lo = r.type === 'choice' || spread ? 1 : r.min;
    const hi = r.type === 'choice' ? 5 : spread ? 4 : r.max;
    const counts = {};
    let answered = 0;
    for (const d of this._allSeats()) {
      if (!this._summed(d) || !d.hasValue || d.late || d.value === null) continue;
      if (spread) {
        d.value.forEach((n, i) => (counts[i + 1] = (counts[i + 1] ?? 0) + n));
        answered++;
        continue;
      }
      if (d.value < lo || d.value > hi) continue;
      counts[d.value] = (counts[d.value] ?? 0) + 1;
      answered++;
    }
    if (answered !== this.tally.answered) {
      this._out({ ns: 'game', ev: 'answered', round: r.id, scope, count: answered });
      this.tally.answered = answered;
    }
    if (r.phase !== 'closed') return;
    for (let v = lo; v <= hi; v++) {
      const c = counts[v] ?? 0;
      if (this.tally.sent[v] === c) continue;
      this._out({ ns: 'game', ev: 'tally', round: r.id, scope, v, count: c, answered });
      this.tally.sent[v] = c;
    }
  }

  // ── Crowd ────────────────────────────────────────────────────────────────
  _cancelCrowd() {
    for (const t of this.crowdTimers) this.clock.clearTimeout(t);
    this.crowdTimers = [];
    this.held = [];
  }

  _later(fn, ms) {
    this.crowdTimers.push(this.clock.setTimeout(() => (this.pausedAt === null ? fn() : this.held.push(fn)), ms));
  }

  _delay() {
    const { minMs, maxMs } = this.crowdCfg;
    return minMs + Math.floor(this.random() * (maxMs - minMs + 1));
  }

  // Letgo: everybody takes hold of the buzzer before the start.
  _crowdAnnounce() {
    const r = this.round;
    if (r?.type !== 'letgo') return;
    for (const d of this.devices) if (d.admitted && !d.lead && this.random() < 0.9) this._later(() => this._input(d, r, 'buzz'), 100 + Math.floor(this.random() * 600));
  }

  // Every player acts once at a random moment of the open round.
  _crowdRound() {
    const r = this.round;
    if (!r || r.type === 'idle') return;
    const start = Math.max(0, (r.openAt ?? this._now()) - this._now());
    for (const buzzer of this.devices) {
      if (!buzzer.admitted || buzzer.lead || buzzer.direct) continue;
      // The people at a shared buzzer one after the other.
      const seats = seatsOf(this, buzzer, r);
      seats.forEach((d, i) => this._crowdPlayer(r, d, start + (i && i * this._delay()), seats.length > 1 ? () => answered(this, buzzer, r, i) : null));
    }
  }

  // The presses of player d from start on; then: after each of them.
  _crowdPlayer(r, d, start, then) {
    const press = (key) => {
      if (!then) return this._input(d, r, key);
      if (!this._openFor(d, r)) return;
      this._answer(d, r, key);
      then();
    };
    if (r.type === 'votes') {
      // Random votes on the round's answers, one after the other.
      const keys = Object.keys(r.keys).filter((k) => DIRS.includes(k));
      let at = start + this._delay();
      for (let i = 0; i < r.votes; i++) {
        const key = keys[Math.floor(this.random() * keys.length)];
        this._later(() => press(key), at);
        at += 200 + Math.floor(this.random() * 800);
      }
    } else if (r.type === 'choice' || (r.input && r.input.mode !== 'counter' && r.type !== 'move')) {
      const keys = Object.keys(r.input?.values ?? r.keys).filter((k) => r.input || SLOT_OF_KEY[k]);
      if (keys.length) this._later(() => press(keys[Math.floor(this.random() * keys.length)]), start + this._delay());
    } else if (r.type === 'scale' && r.tilt) {
      const lo = r.min ?? 1;
      const hi = r.max ?? 10;
      this._later(() => this._report(d, r, lo + Math.floor(this.random() * (hi - lo + 1))), start + this._delay());
    } else if (r.type === 'letgo') {
      if (d.value !== 1) this._later(() => press('buzz'), 0);
      this._later(() => press('buzz'), start + this._delay());
    } else if (r.type === 'scale') {
      const steps = 1 + Math.floor(this.random() * 6);
      const dir = this.random() < 0.5 ? (r.input?.up ?? 'up') : (r.input?.down ?? 'down');
      const confirm = r.input ? r.input.confirm : r.confirm && 'enter';
      const at = start + this._delay();
      for (let i = 0; i < steps; i++) this._later(() => press(dir), at + i * 120);
      if (confirm) this._later(() => press(confirm), at + steps * 120 + 300);
    } else if (r.type === 'race') {
      if (this.random() < 0.8) this._later(() => press('buzz'), start + this._delay());
    } else if (r.type === 'move' || r.type === 'pick') {
      let at = start + this._delay() / 4;
      for (let i = 0; i < 6; i++) {
        const key = DIRS[Math.floor(this.random() * 4)];
        this._later(() => press(key), at);
        at += 300 + Math.floor(this.random() * 1200);
      }
      // A pick round: Enter takes the avatar under the frame.
      if (r.type === 'pick') this._later(() => press('enter'), at);
    }
  }
}

export { KEY_OF_SLOT };
