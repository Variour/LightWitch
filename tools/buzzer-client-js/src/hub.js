// The connection to the buzzer bridge: commands with replies, events, the
// state kept current, and the helpers for sessions, rounds, scenes, direct
// mode and the simulator. Runs in browsers and in Node (globalThis.WebSocket,
// or the option WebSocket).
import { ApiError } from './errors.js';
import { Round } from './round.js';
import { Simulator } from './sim.js';
import { WAIT, emit, subscribe } from './util.js';

const OPEN = 1;

/**
 * The state as `state.get` gives it (docs/buzzer-api/commands.md#stateget),
 * plus `role` from `hello`.
 * @typedef {object} HubState
 * @property {number} api
 * @property {string} bridge
 * @property {object} gateway `{connected, simulated, port, firmware, detail, features}`
 * @property {object} session `{active, login, channel, anonymity, ask}`
 * @property {Array<object>} players sorted by number
 * @property {object|null} round round data of the running round
 * @property {object|null} tally the running round's last `round.tally`
 * @property {string|null} control name of the controlling client
 * @property {boolean} simulator
 * @property {string} role
 * @property {number[]} [direct] players in direct mode
 * @property {{active: boolean, rooms: Array<object>}} breakout the room plan, rooms `{id, name, players, control, report}`
 * @property {string} [room] the room this client is bound to; its state and events cover that room
 */

/**
 * Connects to the bridge and says `hello`.
 * @param {string} [url] the API's WebSocket address, default `ws://127.0.0.1:8737/v1`
 * @param {object} [options]
 * @param {string} [options.client] name shown to other clients (up to 64 characters)
 * @param {'control'|'view'} [options.role] default `control`
 * @param {boolean} [options.force] take control from another client
 * @param {string} [options.room] bind the client to this breakout room: with role `control` it controls that room
 * @param {string} [options.token] the bridge's token (`--token`), sent as `?token=`
 * @param {Function} [options.WebSocket] a WebSocket class, e.g. from the `ws` package in Node 20; default `globalThis.WebSocket`
 * @returns {Promise<Hub>} the hub, with `hub.state` from the reply to `hello`
 * @throws {ApiError} the bridge's error when it refuses `hello`; code `closed` when the connection fails
 */
export async function connect(url = 'ws://127.0.0.1:8737/v1', { client, role = 'control', force, room, token, WebSocket: Socket = globalThis.WebSocket } = {}) {
  if (typeof Socket !== 'function') throw new TypeError('this runtime has no WebSocket: pass the option WebSocket, e.g. from the ws package');
  const address = new URL(url);
  if (token !== undefined && token !== null) address.searchParams.set('token', token);
  const hub = new Hub(new Socket(address.href));
  await hub._opened;
  try {
    await hub.cmd('hello', { api: 1, client, role, force, room });
  } catch (err) {
    await hub.close();
    throw err;
  }
  return hub;
}

/** A connection to the bridge. Create it with `connect()`. */
export class Hub {
  /**
   * Created by `connect()`.
   * @param {WebSocket} socket a WebSocket to the API
   */
  constructor(socket) {
    /**
     * The state from the reply to `hello`, kept current from events.
     * @type {HubState|null}
     */
    this.state = null;
    /**
     * The simulator's commands.
     * @type {Simulator}
     */
    this.sim = new Simulator(this);
    this._socket = socket;
    this._nextId = 1;
    this._pending = new Map(); // id -> { name, resolve, reject }
    this._handlers = new Map();
    this._waiters = new Set();
    this._captures = new Set(); // round events seen while a round.start is pending
    this._rounds = new Map(); // round id -> Round
    this._roundIds = []; // the last two rounds: the bridge sends events only for these
    this._closed = false; // no more commands
    this._ended = false; // the connection is gone
    this._opened = new Promise((resolve, reject) => {
      this._openDone = { resolve, reject };
    });
    this._opened.catch(() => {});
    this._done = new Promise((resolve) => {
      this._closeDone = resolve;
    });
    this._open = socket.readyState === OPEN;
    socket.onopen = () => {
      this._open = true;
      this._openDone.resolve();
    };
    // A failed connection may report only an error (Node's built-in WebSocket).
    socket.onerror = () => {
      if (!this._open) this._onClose();
    };
    socket.onmessage = (e) => this._onMessage(e.data);
    socket.onclose = (e) => this._onClose(e);
    if (this._open) this._openDone.resolve();
  }

  /**
   * Sends a command and waits for its reply.
   * @param {string} name command name, e.g. `round.start`
   * @param {object} [args] the command's arguments
   * @returns {Promise<any>} the reply's `data`
   * @throws {ApiError} the bridge's error; code `closed` when the connection closes first
   */
  cmd(name, args = {}) {
    if (this._closed) return Promise.reject(closedError());
    const id = this._nextId++;
    return new Promise((resolve, reject) => {
      this._pending.set(id, { name, resolve, reject });
      try {
        this._socket.send(JSON.stringify({ id, cmd: name, args }));
      } catch (err) {
        this._pending.delete(id);
        reject(err);
      }
    });
  }

  /**
   * Calls fn for every event with this name, or for every event with `"*"`.
   * @param {string} event event name, e.g. `input.choice`, or `"*"`
   * @param {(data: object, message: {ev: string, t: number, data: object}) => void} fn
   * @returns {() => void} unsubscribe
   */
  on(event, fn) {
    return subscribe(this._handlers, event, fn);
  }

  /**
   * Waits for the next event with this name (`"*"`: any event) for which
   * predicate returns true.
   * @param {string} event event name or `"*"`
   * @param {((data: object, message: object) => boolean)|null} [predicate] default: any
   * @param {number} [timeoutMs] give up after this long (ApiError `timeout`); no limit when left out
   * @returns {Promise<object>} the event's data
   */
  waitFor(event, predicate = null, timeoutMs = undefined) {
    const test = (message) =>
      message && (event === '*' || message.ev === event) && (!predicate || predicate(message.data, message)) ? message.data : WAIT;
    return this._until(test, timeoutMs, `event ${event}`);
  }

  /**
   * Closes the connection. Pending commands and waits reject with code `closed`.
   * @returns {Promise<void>} resolves once the connection is closed
   */
  close() {
    if (!this._closed) {
      this._closed = true;
      this._socket.close();
    }
    return this._done;
  }

  // ── Session ────────────────────────────────────────────────────────────

  /**
   * Starts a session if none runs and opens login (`session.open`).
   * @param {object} [options]
   * @param {number} [options.channel] radio channel 1-13 for a new session
   * @param {'hidden'|'secret'} [options.anonymity] the anonymity mode
   * @param {boolean} [options.ask] ask the players to choose name or anonymous
   * @returns {Promise<object>} `{active, login, channel, anonymity, ask}`
   */
  openSession({ channel, anonymity, ask } = {}) {
    return this.cmd('session.open', { channel, anonymity, ask });
  }

  /**
   * Closes login and ends the asking (`session.close`).
   * @returns {Promise<object>} `{active, login, channel, anonymity, ask}`
   */
  closeSession() {
    return this.cmd('session.close');
  }

  /**
   * Asks every player to choose name (Up) or anonymous (Down), or stops asking (`session.ask`).
   * @param {boolean} on
   * @returns {Promise<object>} `{active, login, channel, anonymity, ask}`
   */
  ask(on) {
    return this.cmd('session.ask', { on });
  }

  /**
   * Sets the anonymity mode from the next round on (`session.anonymity`).
   * @param {'hidden'|'secret'} mode
   * @returns {Promise<object>} `{active, login, channel, anonymity, ask}`
   */
  setAnonymity(mode) {
    return this.cmd('session.anonymity', { mode });
  }

  /**
   * Releases every buzzer (`session.end`). The session is over once
   * `session.state` says `active: false`.
   * @returns {Promise<object>}
   */
  endSession() {
    return this.cmd('session.end');
  }

  /**
   * Lets one buzzer leave the session (`player.release`).
   * @param {number} player number
   * @returns {Promise<object>}
   */
  releasePlayer(player) {
    return this.cmd('player.release', { player });
  }

  // ── Breakouts ──────────────────────────────────────────────────────────

  /**
   * Splits the players into rooms (`breakout.start`); the plan replaces the
   * one before. Give either `rooms` or `split`.
   * @param {object} plan
   * @param {Array<{id: string, name?: string|null, players?: number[]}>} [plan.rooms] 1-8 rooms
   * @param {{count: number, players?: number[]}} [plan.split] deal the players at random into rooms "1" … "count"; default every player but the lead device
   * @returns {Promise<{active: boolean, rooms: Array<object>}>}
   */
  startBreakout({ rooms, split } = {}) {
    return this.cmd('breakout.start', { rooms, split });
  }

  /**
   * Moves one player into a room, or back into the plenum (`breakout.move`).
   * @param {number} player number 1-999
   * @param {string|null} room room id; null: the plenum
   * @returns {Promise<{active: boolean, rooms: Array<object>}>}
   */
  moveToRoom(player, room) {
    return this.cmd('breakout.move', { player, room });
  }

  /**
   * Brings everybody back into the plenum (`breakout.end`).
   * @returns {Promise<{active: boolean, rooms: Array<object>, ended?: Array<object>}>} `ended`: the rooms as they ended, with their reports
   */
  endBreakout() {
    return this.cmd('breakout.end');
  }

  /**
   * Hands in the result of a room (`breakout.report`), any JSON up to 16 KB.
   * @param {*} data the result
   * @param {string} [room] the room; the client of a room leaves it out
   * @returns {Promise<{room: string}>}
   */
  reportRoom(data, room) {
    return this.cmd('breakout.report', { room, data });
  }

  // ── Rounds ─────────────────────────────────────────────────────────────

  /**
   * Starts a round (`round.start`); the one before it ends.
   * @param {object} args the arguments of `round.start`, e.g. `{preset: "choice", answers: 4}`
   * @returns {Promise<Round>}
   */
  async startRound(args = {}) {
    const seen = [];
    this._captures.add(seen);
    try {
      const data = await this.cmd('round.start', args);
      const round = new Round(this, data, { args, events: seen });
      if (this._roundIds.includes(round.id)) this._rounds.set(round.id, round);
      return round;
    } finally {
      this._captures.delete(seen);
    }
  }

  /**
   * Starts a `choice` round.
   * @param {number|string[]} [answers] 2-5, or a list of keys; default 4
   * @param {object} [options] more arguments of `round.start`, e.g. `{anonymous: true}`
   * @returns {Promise<Round>}
   */
  startChoice(answers = 4, options = {}) {
    return this.startRound({ ...options, preset: 'choice', answers });
  }

  /**
   * Starts a `buzz` round.
   * @param {object} [options] more arguments of `round.start`, e.g. `{answers: 4}`
   * @returns {Promise<Round>}
   */
  startBuzz(options = {}) {
    return this.startRound({ ...options, preset: 'buzz' });
  }

  /**
   * Starts a `scale` round.
   * @param {object} [options] more arguments of `round.start`, e.g. `{min: 1, max: 10}`
   * @returns {Promise<Round>}
   */
  startScale(options = {}) {
    return this.startRound({ ...options, preset: 'scale' });
  }

  /**
   * Starts a scene round (`preset: "scene"`).
   * @param {object} scene `{inputs, show?, value?}`
   * @param {object} [options] more arguments of `round.start`, e.g. `{anonymous: true}`
   * @returns {Promise<Round>}
   */
  startScene(scene, options = {}) {
    return this.startRound({ ...options, preset: 'scene', scene });
  }

  /**
   * Starts a pick round (`preset: "pick"`): every player moves a frame over
   * the avatars 1-`count` on a grid of `cols` columns and takes one with the
   * centre key. The round's events are `input.pick`.
   * @param {number} count 1-100
   * @param {number} cols 1-20
   * @param {object} [options] more arguments of `round.start`, e.g. `{announce: true}`
   * @returns {Promise<Round>}
   */
  startPick(count, cols, options = {}) {
    return this.startRound({ ...options, preset: 'pick', count, cols });
  }

  // ── Avatars ────────────────────────────────────────────────────────────

  /**
   * Gives a player an avatar or takes it away (`player.avatar`). The number
   * need not have joined yet, so an application can restore the avatars of
   * a session. Rejects with code `taken` if another player has it.
   * @param {number} player number 1-999
   * @param {number|null} avatar 1-250, null takes it away
   * @returns {Promise<{player: number, avatar: number|null}>}
   */
  setAvatar(player, avatar) {
    return this.cmd('player.avatar', { player, avatar });
  }

  // ── Roles ──────────────────────────────────────────────────────────────

  /**
   * Sets the roles of a player for the session (`player.role`): `operator`
   * operates the application between rounds, `kid` marks a child the
   * application balances for. Leave a role out to keep it. Rejects with
   * code `anonymous` for an operator who plays anonymously.
   * @param {number} player number 1-999
   * @param {{operator?: boolean, kid?: boolean}} roles
   * @returns {Promise<{player: number, operator: boolean, kid: boolean}>}
   */
  setRole(player, roles) {
    return this.cmd('player.role', { player, ...roles });
  }

  /**
   * Sets how avatars look on the buzzers' LEDs (`avatar.looks`); null drops a look.
   * @param {Object<string, {a: string, b: string, pattern: string, tempo?: string}|null>} looks avatar number to look
   * @returns {Promise<{looks: number}>} how many looks the bridge keeps
   */
  setLooks(looks) {
    return this.cmd('avatar.looks', { looks });
  }

  // ── Scenes ─────────────────────────────────────────────────────────────

  /**
   * Shows layers on buzzers while no round runs (`scene.set`).
   * @param {object} options
   * @param {"all"|{players: number[]}} [options.target] default `"all"`
   * @param {Array<object>} options.show layers `{zone, pattern, color, level?}`
   * @returns {Promise<object>}
   */
  setScene({ target, show } = {}) {
    return this.cmd('scene.set', { target, show });
  }

  /**
   * Takes a scene away (`scene.clear`).
   * @param {"all"|{players: number[]}} [target] default `"all"`
   * @returns {Promise<object>}
   */
  clearScene(target) {
    return this.cmd('scene.clear', { target });
  }

  /**
   * Flashes whole buzzers once (`effect.play` with `effect: "flash"`).
   * @param {object} [options]
   * @param {"all"|{players: number[]}} [options.target] default `"all"`
   * @param {string} [options.color] palette name or `#rrggbb`, default white
   * @param {number} [options.ms] 100-2000, default 300
   * @returns {Promise<object>}
   */
  flash({ target, color, ms } = {}) {
    return this.cmd('effect.play', { target, effect: 'flash', color, ms });
  }

  /**
   * Plays a sound on the buzzers with a piezo (`sound.play`, gateway feature
   * `sound`). Buzzers without one (Buzzerboard rev 1) stay silent.
   * @param {object} options either `sound` or `notes`
   * @param {"all"|{players: number[]}} [options.target] default `"all"`
   * @param {string} [options.sound] a built-in sound: lock, unlock, right, wrong, winner, buzz, join, leave, start, end, tick, hold, done, locate, beat, perfect, good, miss, hit, boom, charge, fail, alarm, pop
   * @param {object[]} [options.notes] 1-16 notes `{hz, ms, to?, level?, toLevel?, noise?}`; hz 0 is a rest
   * @returns {Promise<{players: "all"|number[]}>}
   */
  playSound({ target, sound, notes } = {}) {
    return this.cmd('sound.play', { target, sound, notes });
  }

  /**
   * Sets the volume of every buzzer with a piezo (`fleet.volume`), also
   * during a session.
   * @param {number} level 0-10, 0 = silent
   * @returns {Promise<{level: number}>}
   */
  setVolume(level) {
    return this.cmd('fleet.volume', { level });
  }

  // ── Direct ─────────────────────────────────────────────────────────────

  /**
   * Takes players into direct mode (`direct.begin`).
   * @param {number[]} players numbers of players who play visibly, or the lead device; up to 60 in direct mode at once
   * @returns {Promise<{players: number[], layout: object}>}
   */
  beginDirect(players) {
    return this.cmd('direct.begin', { players });
  }

  /**
   * Sets the LEDs of a player in direct mode (`direct.leds`).
   * @param {number} player number
   * @param {object} zones `{fill?, column?, ring?, dot?, keys?}`
   * @returns {Promise<object>}
   */
  leds(player, zones = {}) {
    return this.cmd('direct.leds', { ...zones, player });
  }

  /**
   * Sets the beat of a player in direct mode (`direct.beat`): the buzzer
   * fills its column over each period and rates presses itself, reported as
   * `input.beat`.
   * @param {number} player number
   * @param {object} options
   * @param {number|null} options.period 333-2000 ms; null ends the beat
   * @param {string} [options.color] palette name or `#rrggbb`; needed with a period
   * @param {number} [options.perfect] ms on either side of the full moment
   * @param {number} [options.good] ms, perfect to half the period
   * @param {string[]} [options.keys] keys that count, default `['buzz']`
   * @param {boolean} [options.restart] start anew now
   * @param {'up'|'center'} [options.fill] from the bottom (default), or from both ends to the middle
   * @param {number} [options.base] 0-100: percent of the column that stays lit
   * @returns {Promise<object>}
   */
  beat(player, { period, color, perfect, good, keys, restart, fill, base } = {}) {
    return this.cmd('direct.beat', { player, period, color, perfect, good, keys, restart, fill, base });
  }

  /**
   * Shows a hold on a player in direct mode (`direct.hold`): while `key` is
   * held the column fills over `ms`.
   * @param {number} player number
   * @param {object} options
   * @param {string} [options.key] the key; needed with ms
   * @param {number|null} options.ms 200-5000; null ends the hold
   * @param {string} [options.color] default white
   * @returns {Promise<object>}
   */
  hold(player, { key, ms, color } = {}) {
    return this.cmd('direct.hold', { player, key, ms, color });
  }

  /**
   * Switches the tilt of a player in direct mode (`direct.tilt`): the buzzer
   * takes its posture as zero and reports how far it leans from it, as
   * `input.tilt` `{player, x, y}` (-100 to 100 for 45 degrees).
   * @param {number} player number
   * @param {object} options
   * @param {number|null} options.hz 5-20 reports a second at most; null ends the tilt
   * @param {boolean} [options.zero] the posture now becomes zero again
   * @returns {Promise<object>}
   */
  tilt(player, { hz, zero } = {}) {
    return this.cmd('direct.tilt', { player, hz, zero });
  }

  /**
   * Ends direct mode (`direct.end`).
   * @param {number[]} [players] default: every player in direct mode
   * @returns {Promise<object>}
   */
  endDirect(players) {
    return this.cmd('direct.end', { players });
  }

  // ── Internals ──────────────────────────────────────────────────────────

  // Resolves with test(message)'s value once it is not WAIT, checked after
  // every event; rejects on timeout or when the connection closes.
  _until(test, timeoutMs, what) {
    if (this._closed) return Promise.reject(closedError());
    return new Promise((resolve, reject) => {
      const w = { test, resolve, reject, timer: null };
      if (Number.isFinite(timeoutMs)) {
        w.timer = setTimeout(() => {
          this._waiters.delete(w);
          reject(new ApiError('timeout', `waited ${timeoutMs} ms for ${what}`));
        }, timeoutMs);
      }
      this._waiters.add(w);
    });
  }

  _onMessage(text) {
    let message;
    try {
      message = JSON.parse(typeof text === 'string' ? text : String(text));
    } catch {
      return;
    }
    if (!message || typeof message !== 'object') return;
    if ('re' in message) this._onReply(message);
    else if (typeof message.ev === 'string') this._onEvent(message);
  }

  _onReply(message) {
    const p = this._pending.get(message.re);
    if (!p) return;
    this._pending.delete(message.re);
    if (message.ok) {
      if (p.name === 'hello') this.state = message.data;
      p.resolve(message.data);
    } else {
      p.reject(new ApiError(message.error?.code ?? 'internal', message.error?.message ?? `${p.name} failed`));
    }
  }

  _onEvent(message) {
    if (this.state) applyEvent(this.state, message.ev, message.data ?? {});
    const id = message.data?.round;
    if (Number.isInteger(id) && (message.ev.startsWith('round.') || message.ev.startsWith('input.'))) this._roundEvent(id, message);
    emit(this._handlers, message);
    for (const w of [...this._waiters]) {
      let value;
      try {
        value = w.test(message);
      } catch (err) {
        this._settle(w);
        w.reject(err);
        continue;
      }
      if (value === WAIT) continue;
      this._settle(w);
      w.resolve(value);
    }
  }

  _settle(w) {
    clearTimeout(w.timer);
    this._waiters.delete(w);
  }

  _roundEvent(id, message) {
    for (const seen of this._captures) seen.push(message);
    if (message.ev === 'round.state' && !this._roundIds.includes(id)) {
      this._roundIds.push(id);
      while (this._roundIds.length > 2) this._rounds.delete(this._roundIds.shift());
    }
    this._rounds.get(id)?._take(message);
  }

  _onClose(e) {
    if (this._ended) return;
    this._ended = true;
    this._closed = true;
    const err = closedError(e?.code);
    this._openDone.reject(err);
    for (const p of this._pending.values()) p.reject(err);
    this._pending.clear();
    for (const w of this._waiters) {
      clearTimeout(w.timer);
      w.reject(err);
    }
    this._waiters.clear();
    this._closeDone();
  }
}

function closedError(code) {
  return new ApiError('closed', code ? `the connection to the bridge is closed (${code})` : 'the connection to the bridge is closed');
}

// Keeps the state of state.get current with one event.
function applyEvent(state, ev, data) {
  switch (ev) {
    case 'session.state':
      state.session = data;
      break;
    case 'player.joined':
      state.players = [...state.players.filter((p) => p.number !== data.number), data].sort((a, b) => a.number - b.number);
      break;
    case 'player.changed':
      state.players = state.players.map((p) => (p.number === data.number ? { ...p, ...data } : p));
      break;
    case 'player.left':
      state.players = state.players.filter((p) => p.number !== data.number);
      break;
    case 'round.state':
      if (data.phase === 'ended') {
        if (state.round?.round === data.round) {
          state.round = null;
          state.tally = null;
        }
      } else {
        if (state.round?.round !== data.round) state.tally = null;
        state.round = data;
      }
      break;
    case 'round.tally':
      if (state.round?.round === data.round) state.tally = data;
      break;
    case 'control.changed':
      state.control = data.client;
      break;
    case 'bridge.status':
      state.gateway = { ...state.gateway, ...data };
      break;
    case 'direct.state':
      state.direct = data.players;
      break;
    case 'breakout.changed':
      state.breakout = { active: data.active, rooms: data.rooms };
      break;
    case 'breakout.report':
      if (state.breakout) state.breakout = { ...state.breakout, rooms: state.breakout.rooms.map((r) => (r.id === data.room ? { ...r, report: data.data } : r)) };
      break;
    default:
  }
}
