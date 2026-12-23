// Breakouts (docs/buzzer-api/breakouts.md): the bridge keeps one room plan,
// which players are in which room and which client controls each room.
// Players in no room are in the plenum. Every client sees the same plan; the
// controlling client changes it, and a client that controls a room acts on
// the players of that room only (api.js).
//
// The plan lives in the bridge alone: one radio session, one round for
// everybody. Inputs of direct mode, scenes, effects and sounds already reach
// single players, so rooms run games and pictures of their own. The plan
// keeps numbers: a player whose buzzer restarts comes back into its room.
//
// Direct mode belongs to the player and stays on through room changes: the
// client of the new room takes the player over as it is. It ends only for a
// player who leaves a room with a client of its own for the plenum or a room
// without one: the controlling client draws those and did not begin it.
import { ApiError, bad } from './errors.js';

export const MAX_ROOMS = 8;
const ROOM_ID = /^[A-Za-z0-9_-]{1,16}$/;
const NAME_MAX = 40;
const REPORT_MAX = 16 * 1024;

const isInt = (v) => Number.isInteger(v);
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const isNumber = (v) => isInt(v) && v >= 1 && v <= 999;
const sorted = (set) => [...set].sort((a, b) => a - b);

export const isRoomId = (v) => typeof v === 'string' && ROOM_ID.test(v);

// Events the bridge tags with the player's room while a breakout runs, by
// the field that names the player.
const PLAYER_FIELD = { 'player.joined': 'number', 'player.changed': 'number', 'player.left': 'number' };

export class Breakout {
  constructor(core) {
    this.core = core;
    this.rooms = new Map(); // id -> { id, name, players: Set, report }
    this.control = new Map(); // id -> name of the client that controls the room (api.js)
  }

  active() {
    return this.rooms.size > 0;
  }

  // The people at a shared buzzer are in one room: the plan keeps the number
  // of the buzzer, the clients see all of them.
  roomOf(player) {
    const [n] = this.core.buzzersOf([player]);
    for (const r of this.rooms.values()) if (r.players.has(n)) return r.id;
    return null;
  }

  // The numbers in room id, [] when there is no such room.
  playersOf(id) {
    const r = this.rooms.get(id);
    return r ? sorted(r.players) : [];
  }

  data() {
    return { active: this.active(), rooms: [...this.rooms.values()].map((r) => this._roomData(r)) };
  }

  _roomData(r) {
    const players = [...r.players].flatMap((n) => {
      const p = this.core.players.get(n);
      return p ? this.core._atBuzzer(p).map((q) => q.number) : [n];
    });
    return { id: r.id, name: r.name, players: sorted(players), control: this.control.get(r.id) ?? null, report: r.report };
  }

  // breakout.set: a new plan from {rooms} or {split}, which replaces the one
  // before, or one {player} into {room} (null: the plenum).
  async set(args = {}) {
    for (const k of Object.keys(args)) if (!['rooms', 'split', 'player', 'room'].includes(k)) throw bad('breakout.set takes rooms, split, or player and room');
    if (args.player === undefined) {
      if (args.room !== undefined) throw bad('room goes with player');
      return this.start(args);
    }
    if (args.rooms !== undefined || args.split !== undefined) throw bad('give rooms, split, or player and room');
    return this.move(args);
  }

  async start({ rooms, split } = {}) {
    const core = this.core;
    core._needSession();
    if ((rooms === undefined) === (split === undefined)) throw bad('give either rooms or split');
    const plan = rooms !== undefined ? planOf(rooms, core) : this._split(split);
    await this._apply(plan);
    return this.data();
  }

  // split: {count, players}: the players (default: every player but the lead
  // device) dealt at random into count rooms "1" … "count" of equal size.
  _split(split) {
    if (!isObj(split)) throw bad('split must be {count, players}');
    const { count, players } = split;
    if (!isInt(count) || count < 1 || count > MAX_ROOMS) throw bad(`split.count must be 1-${MAX_ROOMS}`);
    let list;
    if (players === undefined) {
      list = sorted(new Set([...this.core.players.values()].filter((p) => !p.lead).map((p) => p.device)));
    } else {
      list = this.core.buzzersOf(numbers(players, 'split.players'));
    }
    const shuffled = [...list];
    for (let i = shuffled.length - 1; i > 0; i--) {
      const j = Math.floor(this.core.random() * (i + 1));
      [shuffled[i], shuffled[j]] = [shuffled[j], shuffled[i]];
    }
    const plan = [];
    for (let i = 0; i < count; i++) plan.push({ id: String(i + 1), name: null, players: new Set() });
    shuffled.forEach((n, i) => plan[i % count].players.add(n));
    return plan;
  }

  // One player into room id, or into the plenum (null).
  async move({ player, room } = {}) {
    this.core._needSession();
    if (!isNumber(player)) throw bad('player must be 1-999');
    if (room !== null && !this.rooms.has(room)) throw bad(room === undefined ? 'room must be a room id or null' : `no room ${room}`);
    if (this.roomOf(player) === room) return this.data();
    const [n] = this.core.buzzersOf([player]);
    const plan = [...this.rooms.values()].map((r) => ({ ...r, players: new Set(r.players) }));
    for (const r of plan) r.players.delete(n);
    if (room !== null) plan.find((r) => r.id === room).players.add(n);
    await this._apply(plan);
    return this.data();
  }

  // breakout.end: everybody back into the plenum. The event names the rooms
  // as they ended, with their reports.
  async end() {
    if (!this.active()) return this.data();
    const ended = [...this.rooms.values()].map((r) => this._roomData(r));
    await this._apply([], ended);
    return { ...this.data(), ended };
  }

  // breakout.report: the result of room id, any JSON up to 16 KB.
  report(id, data) {
    const r = this.rooms.get(id);
    if (!r) throw bad(`no room ${id}`);
    if (data === undefined) throw bad('data is missing');
    let text;
    try {
      text = JSON.stringify(data);
    } catch {
      throw bad('data must be JSON');
    }
    if (text.length > REPORT_MAX) throw bad(`data must be at most ${REPORT_MAX} bytes as JSON`);
    r.report = JSON.parse(text);
    this.core._event('breakout.changed', this.data());
    return { room: id };
  }

  // The session ended or changed: the plan goes with it.
  clear() {
    if (!this.active()) return;
    const ended = [...this.rooms.values()].map((r) => this._roomData(r));
    this.rooms.clear();
    this._changed(ended);
  }

  // A player left the session (player.left): its number leaves the plan, so
  // a buzzer that gets the number later starts in the plenum.
  leave(n) {
    const id = this.roomOf(n);
    if (id === null) return;
    this.rooms.get(id).players.delete(n);
    this._changed();
  }

  // A player got another number (player.renumber): its place in the plan
  // goes with it.
  renumber(from, to) {
    const id = this.roomOf(from);
    if (id === null || this.roomOf(to) !== null) return;
    const r = this.rooms.get(id);
    r.players.delete(from);
    r.players.add(to);
    this._changed();
  }

  // The client that controls a room changed (api.js).
  setControl(id, name) {
    if ((this.control.get(id) ?? null) === name) return;
    if (name === null) this.control.delete(id);
    else this.control.set(id, name);
    if (this.rooms.has(id)) this._changed();
  }

  // A new plan. Direct mode ends (before the plan changes, so that nothing
  // the controlling client begins next is undone) for players who leave a
  // room with a client for the plenum or a room without one. The others in
  // direct mode whose room changes stay in it.
  async _apply(plan, ended = null) {
    const core = this.core;
    const next = new Map();
    for (const r of plan) for (const n of r.players) next.set(n, r.id);
    const drawn = (id) => id !== null && this.control.has(id);
    const moved = core.direct.list().filter((n) => (next.get(n) ?? null) !== this.roomOf(n));
    const back = moved.filter((n) => drawn(this.roomOf(n)) && !drawn(next.get(n) ?? null));
    if (back.length && core.session) await core.direct.end({ players: back });
    this.rooms = new Map(plan.map((r) => [r.id, { id: r.id, name: r.name, players: r.players, report: r.report ?? null }]));
    this._changed(ended);
  }

  _changed(ended = null) {
    this.core._event('breakout.changed', { ...this.data(), ...(ended ? { ended } : {}) });
    this.core._queueTally();
  }

  // The event as every client gets it: while a breakout runs, an event about
  // one player carries that player's room (null: the plenum). Anonymous
  // inputs (pseudonyms) carry none.
  tag(name, data) {
    if (!this.active() || !isObj(data) || data.anonymous === true) return data;
    const n = data[PLAYER_FIELD[name] ?? 'player'];
    if (!isNumber(n)) return data;
    return { ...data, room: this.roomOf(n) };
  }

  // round.tally while a breakout runs: per room, the answers that reached
  // the bridge with a number (visible players, and hidden ones once the
  // round is closed). Sums of the gateway (secret, anonymous rounds) stay
  // out: the bridge does not know whose they are.
  tallies(r, closed) {
    const out = {};
    for (const room of this.rooms.values()) {
      const counts = {};
      let answered = 0;
      for (const [player, x] of r.values) {
        if (this.roomOf(player) !== room.id || x.v === null || x.late) continue;
        answered++;
        if (x.hidden && !closed) continue;
        // A votes round: the votes per answer.
        if (Array.isArray(x.v)) x.v.forEach((n, i) => n > 0 && (counts[i + 1] = (counts[i + 1] ?? 0) + n));
        else counts[x.v] = (counts[x.v] ?? 0) + 1;
      }
      out[room.id] = { answered, players: this.core._playerCount(r, room.id), counts };
    }
    return out;
  }
}

// rooms: [{id, name, players}] as given to breakout.set.
function planOf(rooms, core) {
  if (!Array.isArray(rooms) || rooms.length < 1 || rooms.length > MAX_ROOMS) throw bad(`rooms must list 1-${MAX_ROOMS} rooms`);
  const ids = new Set();
  const seen = new Set();
  return rooms.map((r, i) => {
    if (!isObj(r)) throw bad(`rooms[${i}] must be {id, name, players}`);
    if (!isRoomId(r.id)) throw bad(`rooms[${i}].id must be 1-16 letters, digits, _ or -`);
    if (ids.has(r.id)) throw bad(`room ${r.id} is listed twice`);
    ids.add(r.id);
    const name = r.name ?? null;
    if (name !== null && (typeof name !== 'string' || name.length > NAME_MAX)) throw bad(`rooms[${i}].name must be a text of up to ${NAME_MAX} characters`);
    const players = r.players === undefined ? [] : core.buzzersOf(numbers(r.players, `rooms[${i}].players`));
    for (const n of players) {
      if (seen.has(n)) throw bad(`player ${n} is in two rooms`);
      seen.add(n);
    }
    return { id: r.id, name, players: new Set(players) };
  });
}

function numbers(list, where) {
  if (!Array.isArray(list)) throw bad(`${where} must be a list of numbers`);
  for (const n of list) if (!isNumber(n)) throw bad(`${where} must be numbers 1-999`);
  if (new Set(list).size !== list.length) throw bad(`${where} lists a player twice`);
  return [...list];
}

// A room client acts on the players of its room only.
export function needInRoom(core, room, players) {
  const list = Array.isArray(players) ? players : [players];
  for (const n of list) {
    if (core.breakout.roomOf(n) !== room) throw new ApiError('not_in_room', `player ${n} is not in room ${room}`);
  }
}
