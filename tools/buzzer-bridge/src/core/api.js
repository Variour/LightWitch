// The message layer of the Buzzer API v1: envelopes, client roles, the one
// controlling client, the clients that control one room of a breakout, and
// the command table. Transport-free: the Node server (src/node/server.js)
// and the browser playground attach clients to it.
//
// Client: { send(message), name, role, room } — send gets plain objects;
// room: the breakout room the client is bound to, or null.
import { ApiError, bad } from './errors.js';
import { API_VERSION } from './bridge.js';
import { BOARDS, CAP_WORDS } from './caps.js';
import { ALL_KEYS, keyToGateway, orientationToGateway, ORIENTATIONS } from './names.js';
import { fleetBrightness, fleetVolume, fleetCharge, fleetMaintenance, fleetOff, fleetUpdate, gatewayConfig, gatewayNumber, gatewayWifi } from './fleet.js';
import { hubQuestion } from './hub.js';
import { networkOffer, networkPair, networkStatus } from './network.js';
import { soundPlay } from './sound.js';
import { isRoomId, needInRoom } from './breakout.js';

const ROLES = ['view', 'control'];
// Events a client bound to a room gets in full. Inputs and the other events
// about one player reach it for the players of its room only.
const ROOM_ALWAYS = new Set([
  'bridge.status',
  'control.changed',
  'session.state',
  'round.state',
  'breakout.changed',
  'breakout.report',
  'gateway.restarted',
  'player.joined',
  'player.changed',
  'player.left',
]);
const isInt = (v) => Number.isInteger(v);
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

// A round.tally as a room's client gets it: the counts of its room.
function roomTally(t, room) {
  const own = t.rooms?.[room];
  return own ? { round: t.round, room, ...own, complete: t.complete } : null;
}

export class ApiHost {
  constructor(core, { sim = null } = {}) {
    this.core = core;
    this.sim = sim;
    this.clients = new Set();
    this.controller = null;
    this.roomControl = new Map(); // room id -> the client that controls it
    core.on('event', (e) => this.broadcast(e));
    this.commands = this._commands();
  }

  attach(client) {
    client.hello = false;
    client.role = null;
    client.room = null;
    this.clients.add(client);
  }

  detach(client) {
    this.clients.delete(client);
    if (this.controller === client) {
      this.controller = null;
      this.broadcast(this._controlEvent());
      this._endDirect(null);
    }
    const room = this._heldRoom(client);
    if (room !== null) {
      this._dropRoom(room);
      this._endDirect(room);
    }
  }

  // A controlling client is gone: the buzzers it drew in direct mode go back
  // to the session. The controlling client draws the plenum and every room
  // without a client of its own (room null); a room's client its room.
  _endDirect(room) {
    const core = this.core;
    if (!core.session) return;
    const mine = (n) => {
      const r = core.breakout.roomOf(n);
      return room === null ? r === null || !this.roomControl.has(r) : r === room;
    };
    const players = core.direct.list().filter(mine);
    if (players.length) core.direct.end({ players }).catch(() => {});
  }

  broadcast(event) {
    for (const c of this.clients) {
      if (!c.hello) continue;
      const e = this._viewFor(c, event);
      if (e) c.send(e);
    }
  }

  // The event as client c gets it: a client bound to a room gets the events
  // of its room (ROOM_ALWAYS in full).
  _viewFor(c, event) {
    const room = c.room;
    if (!room || ROOM_ALWAYS.has(event.ev)) return event;
    const d = event.data ?? {};
    const inRoom = (n) => this.core.breakout.roomOf(n) === room;
    switch (event.ev) {
      case 'round.tally': {
        const t = roomTally(d, room);
        return t ? { ...event, data: t } : null;
      }
      case 'direct.state':
        return { ...event, data: { players: d.players.filter(inRoom) } };
      case 'scene.state': {
        if (!Array.isArray(d.players)) return event;
        const players = d.players.filter(inRoom);
        return players.length ? { ...event, data: { ...d, players } } : null;
      }
      default:
        return isInt(d.player) && d.room === room ? event : null;
    }
  }

  // The state as client c sees it (state.get, hello).
  _stateFor(c) {
    const state = { ...this.core.snapshot(), control: this.controller?.name ?? null, simulator: !!this.sim };
    if (!c.room) return state;
    const inRoom = (n) => this.core.breakout.roomOf(n) === c.room;
    return { ...state, waiting: [], direct: state.direct.filter(inRoom), tally: state.tally && roomTally(state.tally, c.room), room: c.room };
  }

  _heldRoom(client) {
    for (const [id, c] of this.roomControl) if (c === client) return id;
    return null;
  }

  _dropRoom(id) {
    this.roomControl.delete(id);
    this.core.breakout.setControl(id, null);
  }

  _controlEvent() {
    return { ev: 'control.changed', t: this.core.clock.now() - this.core.startedAt, data: { client: this.controller?.name ?? null } };
  }

  // One message from a client: { id, cmd, args }. Answers with { re, ok, data | error }.
  async handle(client, message) {
    let msg = message;
    if (typeof msg === 'string') {
      try {
        msg = JSON.parse(msg);
      } catch {
        client.send({ re: null, ok: false, error: { code: 'bad_json', message: 'not JSON' } });
        return;
      }
    }
    const re = msg && (typeof msg.id === 'number' || typeof msg.id === 'string') ? msg.id : null;
    try {
      if (!msg || typeof msg !== 'object' || typeof msg.cmd !== 'string') throw new ApiError('bad_request', 'a command is { "id": 1, "cmd": "…", "args": {…} }');
      const data = await this.run(client, msg.cmd, msg.args);
      client.send({ re, ok: true, data });
    } catch (err) {
      client.send({ re, ok: false, error: errorData(err) });
    }
  }

  // Runs a command for a client; resolves with its data, throws ApiError.
  async run(client, cmd, args = {}) {
    if (args === null || typeof args !== 'object' || Array.isArray(args)) throw bad('args must be an object');
    const spec = this.commands[cmd];
    if (!spec) throw new ApiError('unknown_cmd', `unknown command ${cmd}`);
    if (cmd !== 'hello' && !client.hello && !client.http) throw new ApiError('no_hello', 'send hello first');
    const room = spec.role === 'control' ? this._needControl(client, cmd, spec) : null;
    if (spec.sim && !this.sim) throw new ApiError('no_simulator', 'the bridge runs without the simulator');
    if (room === null) return spec.fn(args, client);
    const scoped = spec.room(args, room);
    if (!isObj(scoped) || !('args' in scoped)) return scoped; // answered without the gateway
    const data = await spec.fn(scoped.args, client);
    return spec.reply ? spec.reply(data, room) : data;
  }

  // Whether client may send a command of the role control: null for the
  // controlling client (and HTTP), the room id for a client that controls a
  // room and sends a command it may send for its room.
  _needControl(client, cmd, spec) {
    if (client.http) {
      if (this.controller) throw new ApiError('control_taken', `${this.controller.name} controls the bridge`);
      return null;
    }
    if (client.role !== 'control') throw new ApiError('not_allowed', 'this client has the role view');
    if (client.room) {
      const holder = this.roomControl.get(client.room);
      if (holder !== client) throw new ApiError('room_taken', `${holder?.name ?? 'no client'} controls room ${client.room}; send control.take with the room`);
      if (!spec.room) throw new ApiError('not_allowed', `${cmd} belongs to the client that controls the bridge, not to the client of a room`);
      return client.room;
    }
    if (this.controller !== client) throw new ApiError('control_taken', `${this.controller?.name ?? 'another client'} controls the bridge; send control.take`);
    return null;
  }

  // Makes client the controlling one (room null) or the client of a room;
  // it gives up what it controlled before.
  _take(client, force, room = null) {
    if (room === null) {
      if (this.controller && this.controller !== client && !force)
        throw new ApiError('control_taken', `${this.controller.name} controls the bridge; send control.take with force true`);
      this._releaseRoom(client);
      if (this.controller !== client) {
        this.controller = client;
        this.broadcast(this._controlEvent());
      }
      return;
    }
    const holder = this.roomControl.get(room);
    if (holder && holder !== client && !force) throw new ApiError('room_taken', `${holder.name} controls room ${room}; send control.take with force true`);
    this._releaseBridge(client);
    if (this._heldRoom(client) !== room) this._releaseRoom(client);
    this.roomControl.set(room, client);
    this.core.breakout.setControl(room, client.name);
  }

  _releaseBridge(client) {
    if (this.controller !== client) return;
    this.controller = null;
    this.broadcast(this._controlEvent());
  }

  _releaseRoom(client) {
    const held = this._heldRoom(client);
    if (held !== null) this._dropRoom(held);
  }

  // The commands a client of a room may send, and how its room scopes them:
  // each returns {args} to run, or the answer itself.
  _roomScopes() {
    const core = this.core;
    const inRoom = (room, list) => needInRoom(core, room, list.filter(isInt));
    const players = (a, room) => {
      if (Array.isArray(a.players)) inRoom(room, a.players);
      return { args: a };
    };
    const player = (a, room) => {
      if (isInt(a.player)) inRoom(room, [a.player]);
      return { args: a };
    };
    // sim.* name the player by number: a room's client may not use mac.
    const simPlayer = (a, room) => {
      if (a.mac !== undefined) throw bad('the client of a room names the player by number');
      return player(a, room);
    };
    // "all" (or no target) is every player of the room but the lead device.
    const target = (empty) => (a, room) => {
      const t = a.target;
      if (t === undefined || t === 'all') {
        const list = core.breakout.playersOf(room).filter((n) => core.players.has(n) && !core.players.get(n).lead);
        return list.length ? { args: { ...a, target: { players: list } } } : empty(a);
      }
      if (isObj(t) && Array.isArray(t.players)) inRoom(room, t.players);
      return { args: a };
    };
    const own = (room) => (n) => core.breakout.roomOf(n) === room;
    const directReply = (data, room) => ({ ...data, players: data.players.filter(own(room)) });
    return {
      'direct.begin': { room: players, reply: directReply },
      'direct.leds': { room: player },
      'direct.beat': { room: player },
      'direct.hold': { room: player },
      'direct.tilt': { room: player },
      'direct.end': {
        room: (a, room) => {
          if (a.players !== undefined) return players(a, room);
          const list = core.direct.list().filter(own(room));
          return list.length ? { args: { players: list } } : { players: [] };
        },
        reply: directReply,
      },
      'scene.set': { room: target((a) => ({ players: [], show: a.show ?? null })) },
      'scene.clear': { room: target(() => ({ players: [], show: null })) },
      'effect.play': { room: target(() => ({})) },
      'sound.play': { room: target(() => ({ players: [] })) },
      'breakout.report': {
        room: (a, room) => {
          if (a.room !== undefined && a.room !== room) throw new ApiError('not_in_room', `this client reports for room ${room}`);
          return { args: { ...a, room } };
        },
      },
      'sim.press': { room: simPlayer },
      'sim.key': { room: simPlayer },
      'sim.tilt': { room: simPlayer },
      'sim.turn': { room: player },
    };
  }

  _commands() {
    const core = this.core;
    const c = (fn) => ({ role: 'control', fn });
    const simCmd = (fn) => ({ role: 'control', sim: true, fn });
    const roomArg = (args) => {
      const room = args.room ?? null;
      if (room !== null && !isRoomId(room)) throw bad('room must be 1-16 letters, digits, _ or -');
      return room;
    };
    const commands = {
      hello: {
        role: null,
        fn: (args, client) => {
          if (args.api !== undefined && args.api !== API_VERSION) throw new ApiError('version', `this bridge speaks API ${API_VERSION}`);
          const role = args.role ?? 'view';
          if (!ROLES.includes(role)) throw bad('role must be view or control');
          if (args.client !== undefined && (typeof args.client !== 'string' || args.client.length > 64)) throw bad('client must be a name of up to 64 characters');
          const room = roomArg(args);
          client.name = args.client || client.name || 'client';
          if (role === 'control') this._take(client, args.force === true, room);
          else {
            this._releaseBridge(client);
            this._releaseRoom(client);
          }
          client.role = role;
          client.room = room;
          client.hello = true;
          return { ...this._stateFor(client), role };
        },
      },
      'state.get': { role: 'view', fn: (args, client) => this._stateFor(client) },
      'control.take': {
        role: 'view',
        fn: (args, client) => {
          if (client.http) throw new ApiError('not_allowed', 'control.take needs a WebSocket client');
          const room = roomArg(args);
          this._take(client, args.force === true, room);
          client.role = 'control';
          client.room = room;
          return room === null ? { control: client.name } : { room, control: client.name };
        },
      },
      'breakout.start': c((a) => core.breakout.start(a)),
      'breakout.move': c((a) => core.breakout.move(a)),
      'breakout.end': c(() => core.breakout.end()),
      'breakout.report': c((a) => core.breakout.report(a.room, a.data)),
      'session.open': c((a) => core.sessionOpen(a)),
      'session.close': c(() => core.sessionClose()),
      'session.anonymity': c((a) => core.sessionAnonymity(a)),
      'session.ask': c((a) => core.sessionAsk(a)),
      'session.end': c(() => core.sessionEnd()),
      'session.admission': c((a) => core.sessionAdmission(a)),
      'player.release': c((a) => core.playerRelease(a)),
      'player.admit': c((a) => core.playerAdmit(a)),
      'player.renumber': c((a) => core.playerRenumber(a)),
      'player.avatar': c((a) => core.playerAvatar(a)),
      'player.role': c((a) => core.playerRole(a)),
      'avatar.looks': c((a) => core.avatarLooks(a)),
      'round.start': c((a) => core.roundStart(a)),
      'round.open': c((a) => core.roundOpen(a)),
      'round.close': c(() => core.roundClose()),
      'round.reveal': c((a) => core.roundReveal(a)),
      'round.winner': c((a) => core.roundWinner(a)),
      'round.answering': c((a) => core.roundAnswering(a)),
      'round.countdown': c((a) => core.roundCountdown(a)),
      'round.end': c((a) => core.roundEnd(a)),
      'review.set': c((a) => core.reviewSet(a)),
      'gateway.number': c((a) => gatewayNumber(core, a)),
      'gateway.wifi': c((a) => gatewayWifi(core, a)),
      'gateway.config': c(() => gatewayConfig(core)),
      'fleet.update': c((a) => fleetUpdate(core, a)),
      'fleet.charge': c((a) => fleetCharge(core, a)),
      'fleet.off': c(() => fleetOff(core)),
      'fleet.maintenance': c((a) => fleetMaintenance(core, a)),
      'fleet.brightness': c((a) => fleetBrightness(core, a)),
      'fleet.volume': c((a) => fleetVolume(core, a)),
      'hub.question': c((a) => hubQuestion(core, a)),
      'hub.settings': c((a) => core.hubSettings.set(a)),
      'network.status': c(() => networkStatus(core)),
      'network.offer': c(() => networkOffer(core)),
      'network.pair': c((a) => networkPair(core, a)),
      'scene.set': c((a) => core.scenes.set(a)),
      'scene.clear': c((a) => core.scenes.clear(a)),
      'effect.play': c((a) => core.scenes.flash(a)),
      'sound.play': c((a) => soundPlay(core, a)),
      'direct.begin': c((a) => core.direct.begin(a)),
      'direct.leds': c((a) => core.direct.leds(a)),
      'direct.end': c((a) => core.direct.end(a)),
      'direct.beat': c((a) => core.direct.beat(a)),
      'direct.hold': c((a) => core.direct.hold(a)),
      'direct.tilt': c((a) => core.direct.tilt(a)),
      'sim.add': simCmd((a) => {
        const count = a.count ?? 1;
        if (!Number.isInteger(count) || count < 1 || count > 200) throw bad('count must be 1-200');
        const named = a.named ?? false;
        if (typeof named !== 'boolean' && !(typeof named === 'number' && named >= 0 && named <= 1)) throw bad('named must be a boolean or a share 0-1');
        const board = a.board ?? 'sim';
        if (!BOARDS.includes(board)) throw bad(`board must be one of ${BOARDS.join(', ')}`);
        const caps = a.caps ?? null;
        if (caps !== null && (!Array.isArray(caps) || caps.some((w) => !CAP_WORDS.includes(w)))) {
          throw bad(`caps must be a list of ${CAP_WORDS.join(', ')}`);
        }
        return { added: this.sim.add({ count, named, lead: a.lead === true, board, caps: caps && [...new Set(caps)] }).length };
      }),
      'sim.press': simCmd((a) => {
        if (!ALL_KEYS.includes(a.key)) throw bad(`key must be one of ${ALL_KEYS.join(', ')}`);
        const who = a.player ?? a.mac;
        if (a.hold !== undefined && typeof a.hold !== 'boolean') throw bad('hold must be a boolean');
        if (!this.sim.press(who, keyToGateway(a.key), { hold: a.hold === true })) throw new ApiError('unknown_player', 'no such virtual buzzer, or no session');
        return {};
      }),
      'sim.turn': simCmd((a) => {
        if (!ORIENTATIONS.includes(a.orientation)) throw bad(`orientation must be one of ${ORIENTATIONS.join(', ')}`);
        if (!this.sim.turn(a.player, orientationToGateway(a.orientation))) throw new ApiError('unknown_player', 'no such virtual buzzer in the session');
        return {};
      }),
      'sim.key': simCmd((a) => {
        if (!ALL_KEYS.includes(a.key)) throw bad(`key must be one of ${ALL_KEYS.join(', ')}`);
        if (a.edge !== 'down' && a.edge !== 'up') throw bad('edge must be down or up');
        const who = a.player ?? a.mac;
        if (!this.sim.key(who, keyToGateway(a.key), a.edge)) throw new ApiError('unknown_player', 'no such virtual buzzer, or no session');
        return {};
      }),
      'sim.crowd': simCmd((a) => {
        const minMs = a.minMs ?? 800;
        const maxMs = a.maxMs ?? 6000;
        if (!Number.isInteger(minMs) || !Number.isInteger(maxMs) || minMs < 0 || maxMs < minMs || maxMs > 120000) throw bad('0 <= minMs <= maxMs <= 120000');
        return this.sim.crowd({ on: a.on !== false, minMs, maxMs });
      }),
      'sim.tilt': simCmd((a) => {
        const ok = (v) => Number.isInteger(v) && v >= -100 && v <= 100;
        if (!ok(a.x) || !ok(a.y)) throw bad('x and y must be -100 to 100');
        if (!this.sim.tilt(a.player ?? a.mac, a.x, a.y)) throw new ApiError('unknown_player', 'no such virtual buzzer, or no session');
        return {};
      }),
      'sim.power': simCmd((a) => {
        if (typeof a.on !== 'boolean') throw bad('on must be a boolean');
        if (!this.sim.power(a.player ?? a.mac, a.on)) throw new ApiError('unknown_player', 'no such virtual buzzer');
        return {};
      }),
      'sim.list': { role: 'view', sim: true, fn: () => ({ buzzers: this.sim.list() }) },
    };
    for (const [cmd, scope] of Object.entries(this._roomScopes())) Object.assign(commands[cmd], scope);
    return commands;
  }
}

export function errorData(err) {
  if (err instanceof ApiError) return { code: err.code, message: err.message, ...(err.field ? { field: err.field } : {}) };
  return { code: 'internal', message: String(err?.message ?? err) };
}
