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
 * @property {object} gateway as in `bridge.status`: `{connected, simulated, port, firmware, version, board, mac, stats, control, detail}`
 * @property {object} session as in `session.state`: `{active, id, login, channel, anonymity, ask, admission, review, paused, pausedBy, shared, fleet, color}`
 * @property {Array<object>} players sorted by number
 * @property {object|null} round round data of the running round
 * @property {object|null} tally the running round's last `round.tally`
 * @property {boolean} simulator
 * @property {string} role
 * @property {number[]} [direct] players in direct mode
 * @property {Array<object>} [devices] every buzzer the gateway hears, as in `device.changed`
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
   * @param {string} event event name, e.g. `input`, or `"*"`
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
   * @param {'auto'|'manual'} [options.admission] `manual`: buzzers wait for `player.admit`
   * @returns {Promise<object>} the session as in `session.state`
   */
  openSession({ channel, anonymity, ask, admission } = {}) {
    return this.cmd('session.open', { channel, anonymity, ask, admission });
  }

  /**
   * Changes the running session (`session.set`): `{login: false}` closes
   * login, `{ask: true}` asks every player to choose name (Up) or anonymous
   * (Down), `{anonymity}` applies from the next round on, `{paused: true}`
   * pauses the session (gateway feature `pause`): the round stands still and
   * no key answers until `{paused: false}`, a new round, or an end at the
   * hub or the lead device; `session.state` says so (`paused`, `pausedBy`).
   * `{shared: 'ask'}` lets the people at a buzzer set how many share it
   * (gateway feature `share`); each of them is a player.
   * @param {object} fields
   * @param {boolean} [fields.login]
   * @param {'auto'|'manual'} [fields.admission]
   * @param {'hidden'|'secret'} [fields.anonymity]
   * @param {boolean} [fields.ask]
   * @param {boolean} [fields.review] the answer review on the buzzers between rounds
   * @param {boolean} [fields.paused]
   * @param {'off'|'ask'|'on'} [fields.shared]
   * @param {string} [fields.hold] with `paused: true`: how the application's game is held, for the hub's screen
   * @returns {Promise<object>} the session as in `session.state`
   */
  setSession(fields = {}) {
    return this.cmd('session.set', fields);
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
   * Gives a player another number, an avatar or roles for the session
   * (`player.set`). For the avatar the number need not have joined yet, so
   * an application can restore the avatars of a session. Rejects with code
   * `taken` if another player has the number or the avatar, `anonymous` for
   * an operator who plays anonymously.
   * @param {number} player number 1-999
   * @param {object} fields
   * @param {number} [fields.number] the new number 1-999
   * @param {number|null} [fields.avatar] 1-250, null takes it away
   * @param {boolean} [fields.operator] operates the application between rounds
   * @param {boolean} [fields.kid] a child plays
   * @returns {Promise<{player: number, avatar: number|null, operator: boolean, kid: boolean}>}
   */
  setPlayer(player, { number, avatar, operator, kid } = {}) {
    return this.cmd('player.set', { player, number, avatar, operator, kid });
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
   * Splits the players into rooms, or moves one player (`breakout.set`). A
   * new plan replaces the one before.
   * @param {object} plan `{rooms}`, `{split}` or `{player, room}`
   * @param {Array<{id: string, name?: string|null, players?: number[]}>} [plan.rooms] 1-8 rooms
   * @param {{count: number, players?: number[]}} [plan.split] deal the players at random into rooms "1" … "count"; default every player but the lead device
   * @param {number} [plan.player] number 1-999 of the player to move
   * @param {string|null} [plan.room] its room id; null: the plenum
   * @returns {Promise<{active: boolean, rooms: Array<object>}>}
   */
  setBreakout(plan = {}) {
    return this.cmd('breakout.set', plan);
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
   * Starts a `votes` round (Stimmen verteilen): every player spreads
   * `votes` votes over the answers, several on one answer too.
   * @param {number} [votes] 2-6; default 3
   * @param {number|string[]} [answers] 2-4, or a list of directions; default 4
   * @param {object} [options] more arguments of `round.start`, e.g. `{anonymous: true}`
   * @returns {Promise<Round>}
   */
  startVotes(votes = 3, answers = 4, options = {}) {
    return this.startRound({ ...options, preset: 'votes', votes, answers });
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
   * Starts a `raise` round (Melden): the big button raises the hand, the
   * center key held puts it down; `round.answering(player)` calls one on.
   * @param {object} [options] more arguments of `round.start`, e.g. `{meta: …}`
   * @returns {Promise<Round>}
   */
  startRaise(options = {}) {
    return this.startRound({ ...options, preset: 'raise' });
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
   * centre key. The round's inputs have the type `pick`.
   * @param {number} count 1-100
   * @param {number} cols 1-20
   * @param {object} [options] more arguments of `round.start`, e.g. `{announce: true}`
   * @returns {Promise<Round>}
   */
  startPick(count, cols, options = {}) {
    return this.startRound({ ...options, preset: 'pick', count, cols });
  }

  /**
   * Corrects the right answers of an earlier round of the session
   * (`round.correct`); `round.reveal()` does it for the running one.
   * @param {number} round its id
   * @param {number|string|Array<number|string>|null} correct as for `round.reveal()`; null for none
   * @returns {Promise<{round: number, correct: number|number[]|null, struck: boolean}>}
   */
  correctRound(round, correct) {
    return this.cmd('round.correct', { round, correct });
  }

  /**
   * Corrects the verdict on one player of an earlier buzz round
   * (`round.correct`). One player wins a round: a new `right` leaves the
   * winner before without a verdict.
   * @param {number} round its id
   * @param {number} player number or pseudonym of a player who pressed
   * @param {'right'|'wrong'|null} verdict null takes the verdict back
   * @returns {Promise<{round: number, verdicts: Array<{player: number, verdict: string}>, struck: boolean}>}
   */
  correctVerdict(round, player, verdict) {
    return this.cmd('round.correct', { round, player, verdict });
  }

  /**
   * Strikes an earlier round of the session, so it counts nowhere, or lets
   * it count again (`round.strike`).
   * @param {number} round its id
   * @param {boolean} [on] default true; false lets it count again
   * @returns {Promise<{round: number, struck: boolean}>} with `correct` or `verdicts` as they stand
   */
  strikeRound(round, on = true) {
    return this.cmd('round.strike', { round, on });
  }

  // ── Light and sound ────────────────────────────────────────────────────

  /**
   * Shows something on the buzzers' LEDs (`show`), one form at a time:
   * `{target?, layers}` while no round runs (null takes them away),
   * `{target?, flash: {color?, ms?}}`, `{player, pixels}` for a player in
   * direct mode, or `{looks}` for how avatars look.
   * @param {object} args
   * @returns {Promise<object>}
   */
  show(args) {
    return this.cmd('show', args);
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

  // ── Direct ─────────────────────────────────────────────────────────────

  /**
   * Direct mode (`direct.set`): `{players, on: true}` takes players into it
   * (up to 60 at once, in one gateway line), `{on: false}` ends it for the
   * players or everyone; `beat`, `hold`, `tilt` and `count` set what the
   * buzzers of the players do themselves (null ends beat, hold and tilt,
   * false counting).
   * @param {object} args `{players?, on?, beat?, hold?, tilt?, count?}`
   * @returns {Promise<{players: number[], layout: object|null, failed?: Array<{player: number, code: string}>}>}
   */
  setDirect(args) {
    return this.cmd('direct.set', args);
  }

  // ── Devices ────────────────────────────────────────────────────────────

  /**
   * Settings of the device on the cable (`"gateway"`), of every buzzer
   * (`"all"`) or of listed ones (their addresses) (`device.set`).
   * @param {"gateway"|"all"|string[]} devices
   * @param {object} fields e.g. `{brightness: 64}` or `{orientation: "flat"}`
   * @returns {Promise<object>} the fields applied
   */
  setDevices(devices, fields = {}) {
    return this.cmd('device.set', { ...fields, devices });
  }

  /**
   * Something buzzers do once (`device.do`), e.g. `identify`, `park`,
   * `info`, `update`; their answers come as `device.changed`.
   * @param {"all"|string[]} devices
   * @param {string} action
   * @param {object} [options] e.g. `{seconds: 10}` for identify, `{on: true}` for park
   * @returns {Promise<object>}
   */
  doDevices(devices, action, options = {}) {
    return this.cmd('device.do', { ...options, devices, action });
  }

  /**
   * Runs the mesh test (`mesh.test`): every device shows its place in the
   * mesh on its LEDs; the table comes as `device.changed` with `mesh`.
   * @param {object} [options]
   * @param {'tree'|'slow'|'off'} [options.mode] default `tree`
   * @param {number} [options.seconds] 10-3600, default 300
   * @returns {Promise<{mode: string, seconds: number}>}
   */
  meshTest({ mode, seconds } = {}) {
    return this.cmd('mesh.test', { mode, seconds });
  }

  /**
   * Notes this moment (`marker.set`) in the bridge's diagnostic file and the
   * hub's technical log.
   * @param {string} [label] 1-23 letters, digits, `.`, `_` or `-`, no names of people
   * @returns {Promise<{seq: number, file: boolean, hub: boolean}>}
   */
  setMarker(label) {
    return this.cmd('marker.set', { label });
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
    if (Number.isInteger(id) && (message.ev.startsWith('round.') || message.ev === 'input')) this._roundEvent(id, message);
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
    case 'player.changed': {
      const { direct } = data;
      const rest = { ...data };
      delete rest.direct;
      delete rest.live;
      state.players = state.players.map((p) => (p.number === data.number ? { ...p, ...rest } : p));
      if (direct !== undefined && Array.isArray(state.direct)) {
        const list = state.direct.filter((n) => n !== data.number);
        state.direct = direct ? [...list, data.number].sort((a, b) => a - b) : list;
      }
      break;
    }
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
    case 'bridge.status': {
      const gateway = { ...data };
      delete gateway.restarted;
      state.gateway = { ...state.gateway, ...gateway };
      break;
    }
    case 'device.changed':
      if (Array.isArray(state.devices)) state.devices = [...state.devices.filter((d) => d.buzzer !== data.buzzer), data].sort((a, b) => (a.buzzer < b.buzzer ? -1 : 1));
      break;
    case 'breakout.changed':
      state.breakout = { active: data.active, rooms: data.rooms };
      break;
    default:
  }
}
