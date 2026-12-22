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
import { deviceDo, deviceSet, gatewayConfig, meshStatus, meshTest } from './fleet.js';
import { hubQuestion, hubRound } from './hub.js';
import { networkOffer, networkPair, networkStatus } from './network.js';
import { soundPlay } from './sound.js';
import { isRoomId, needInRoom } from './breakout.js';

const ROLES = ['view', 'control'];
// Events a client bound to a room gets in full. Inputs and the other events
// about one player reach it for the players of its room only.
const ROOM_ALWAYS = new Set(['bridge.status', 'session.state', 'round.state', 'round.corrected', 'breakout.changed', 'player.joined', 'player.changed', 'player.left']);
const isInt = (v) => Number.isInteger(v);
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

// Who corrects, as round.corrected names it: the game console or any other
// program (the hub tells them apart by the same name).
const sourceOf = (client) => (client.name === 'game-console' ? 'console' : 'api');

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
      this.broadcast(this._statusEvent());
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

  // bridge.status names the controlling client too.
  broadcast(event) {
    if (event.ev === 'bridge.status') event = { ...event, data: { ...event.data, control: this.controller?.name ?? null } };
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
      case 'show.state': {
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
    const snap = this.core.snapshot();
    const state = { ...snap, gateway: { ...snap.gateway, control: this.controller?.name ?? null }, simulator: !!this.sim };
    if (!c.room) return state;
    const inRoom = (n) => this.core.breakout.roomOf(n) === c.room;
    return { ...state, waiting: [], devices: [], direct: state.direct.filter(inRoom), tally: state.tally && roomTally(state.tally, c.room), room: c.room };
  }

  // state.get; with gateway true it also reads from the device on the cable
  // its stored settings, its network and the devices near it without a key,
  // and its place in the mesh.
  async _stateGet(c, args) {
    for (const k of Object.keys(args)) if (k !== 'gateway') throw bad('state.get takes gateway');
    if (args.gateway !== undefined && typeof args.gateway !== 'boolean') throw bad('gateway must be a boolean');
    if (!args.gateway) return this._stateFor(c);
    if (c.room) throw new ApiError('not_allowed', 'the client of a room reads the state without gateway');
    const core = this.core;
    const [config, network, mesh] = [await gatewayConfig(core), await networkStatus(core), await meshStatus(core)];
    const state = this._stateFor(c);
    return { ...state, gateway: { ...state.gateway, config, mesh }, network };
  }

  _heldRoom(client) {
    for (const [id, c] of this.roomControl) if (c === client) return id;
    return null;
  }

  _dropRoom(id) {
    this.roomControl.delete(id);
    this.core.breakout.setControl(id, null);
  }

  _statusEvent() {
    return { ev: 'bridge.status', t: this.core.clock.now() - this.core.startedAt, data: this.core.status() };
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
      if (holder !== client) throw new ApiError('room_taken', `${holder?.name ?? 'no client'} controls room ${client.room}; send hello with the room and role control`);
      if (!spec.room) throw new ApiError('not_allowed', `${cmd} belongs to the client that controls the bridge, not to the client of a room`);
      return client.room;
    }
    if (this.controller !== client) throw new ApiError('control_taken', `${this.controller?.name ?? 'another client'} controls the bridge; send hello with role control`);
    return null;
  }

  // Makes client the controlling one (room null) or the client of a room;
  // it gives up what it controlled before.
  _take(client, force, room = null) {
    if (room === null) {
      if (this.controller && this.controller !== client && !force)
        throw new ApiError('control_taken', `${this.controller.name} controls the bridge; send hello with role control and force true`);
      this._releaseRoom(client);
      if (this.controller !== client) {
        this.controller = client;
        this.broadcast(this._statusEvent());
      }
      return;
    }
    const holder = this.roomControl.get(room);
    if (holder && holder !== client && !force) throw new ApiError('room_taken', `${holder.name} controls room ${room}; send hello with role control and force true`);
    this._releaseBridge(client);
    if (this._heldRoom(client) !== room) this._releaseRoom(client);
    this.roomControl.set(room, client);
    this.core.breakout.setControl(room, client.name);
  }

  _releaseBridge(client) {
    if (this.controller !== client) return;
    this.controller = null;
    this.broadcast(this._statusEvent());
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
    return {
      'direct.set': {
        room: (a, room) => {
          if (Array.isArray(a.players)) inRoom(room, a.players);
          else if (a.on === false && a.players === undefined) {
            const list = core.direct.list().filter(own(room));
            return list.length ? { args: { ...a, players: list } } : { players: [], layout: null };
          }
          return { args: a };
        },
        reply: (data, room) => ({ ...data, players: data.players.filter(own(room)) }),
      },
      show: {
        room: (a, room) => {
          if (a.looks !== undefined) throw new ApiError('not_allowed', 'avatar looks belong to the client that controls the bridge');
          if (a.pixels !== undefined) return player(a, room);
          return target(() => (a.flash !== undefined ? {} : { players: [], layers: a.layers ?? null }))(a, room);
        },
      },
      'sound.play': { room: target(() => ({ players: [] })) },
      'breakout.report': {
        room: (a, room) => {
          if (a.room !== undefined && a.room !== room) throw new ApiError('not_in_room', `this client reports for room ${room}`);
          return { args: { ...a, room } };
        },
      },
      'sim.key': { room: simPlayer },
      'sim.pose': { room: simPlayer },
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
    const who = (a) => a.player ?? a.mac;
    const commands = {
      // hello again with role control takes the control of the bridge (or of
      // a room), force true from another client.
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
      'state.get': { role: 'view', fn: (args, client) => this._stateGet(client, args) },
      'session.open': c((a) => core.sessionOpen(a)),
      'session.set': c((a) => core.sessionSet(a)),
      'session.end': c(() => core.sessionEnd()),
      'player.admit': c((a) => core.playerAdmit(a)),
      'player.set': c((a) => core.playerSet(a)),
      'player.release': c((a) => core.playerRelease(a)),
      'round.start': c((a) => core.roundStart(a)),
      'round.set': c((a) => core.roundSet(a)),
      'round.correct': c((a, client) => core.corrections.correct(a, sourceOf(client))),
      'round.strike': c((a, client) => core.corrections.strike(a, sourceOf(client))),
      show: c((a) => show(core, a)),
      'sound.play': c((a) => soundPlay(core, a)),
      'direct.set': c((a) => core.direct.set(a)),
      'device.set': c((a) => deviceSet(core, a)),
      'device.do': c((a) => deviceDo(core, a)),
      'network.offer': c(() => networkOffer(core)),
      'network.pair': c((a) => networkPair(core, a)),
      'mesh.test': c((a) => meshTest(core, a)),
      // Changes nothing in the session: a test tool beside the console may too.
      'marker.set': { role: 'view', fn: (a) => core.diagnose.mark(a) },
      'hub.question': c((a) => hubQuestion(core, a)),
      'hub.round': c((a) => hubRound(core, a)),
      'hub.settings': c((a) => core.hubSettings.set(a)),
      'hub.flow': c((a) => core.hubFlow.set(a)),
      'hub.flowText': c((a) => core.hubFlow.text(a)),
      'breakout.set': c((a) => core.breakout.set(a)),
      'breakout.end': c(() => core.breakout.end()),
      'breakout.report': c((a) => core.breakout.report(a.room, a.data)),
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
      // A press of a key (hold true: held long), or one edge of it.
      'sim.key': simCmd((a) => {
        if (!ALL_KEYS.includes(a.key)) throw bad(`key must be one of ${ALL_KEYS.join(', ')}`);
        if (a.hold !== undefined && typeof a.hold !== 'boolean') throw bad('hold must be a boolean');
        if (a.edge !== undefined) {
          if (a.edge !== 'down' && a.edge !== 'up') throw bad('edge must be down or up');
          if (a.hold !== undefined) throw bad('hold goes with a press, not with an edge');
          if (!this.sim.key(who(a), keyToGateway(a.key), a.edge)) throw new ApiError('unknown_player', 'no such virtual buzzer, or no session');
          return {};
        }
        if (!this.sim.press(who(a), keyToGateway(a.key), { hold: a.hold === true })) throw new ApiError('unknown_player', 'no such virtual buzzer, or no session');
        return {};
      }),
      // How a virtual buzzer is held: its orientation, its tilt, or both.
      'sim.pose': simCmd((a) => {
        if (a.orientation === undefined && a.x === undefined && a.y === undefined) throw bad('sim.pose needs orientation, or x and y');
        if (a.orientation !== undefined) {
          if (!ORIENTATIONS.includes(a.orientation)) throw bad(`orientation must be one of ${ORIENTATIONS.join(', ')}`);
          if (a.mac !== undefined) throw bad('name the player by number to turn it');
          if (!this.sim.turn(a.player, orientationToGateway(a.orientation))) throw new ApiError('unknown_player', 'no such virtual buzzer in the session');
        }
        if (a.x !== undefined || a.y !== undefined) {
          const ok = (v) => Number.isInteger(v) && v >= -100 && v <= 100;
          if (!ok(a.x) || !ok(a.y)) throw bad('x and y must be -100 to 100');
          if (!this.sim.tilt(who(a), a.x, a.y)) throw new ApiError('unknown_player', 'no such virtual buzzer, or no session');
        }
        return {};
      }),
      'sim.power': simCmd((a) => {
        if (typeof a.on !== 'boolean') throw bad('on must be a boolean');
        if (!this.sim.power(who(a), a.on)) throw new ApiError('unknown_player', 'no such virtual buzzer');
        return {};
      }),
      'sim.crowd': simCmd((a) => {
        const minMs = a.minMs ?? 800;
        const maxMs = a.maxMs ?? 6000;
        if (!Number.isInteger(minMs) || !Number.isInteger(maxMs) || minMs < 0 || maxMs < minMs || maxMs > 120000) throw bad('0 <= minMs <= maxMs <= 120000');
        return this.sim.crowd({ on: a.on !== false, minMs, maxMs });
      }),
      'sim.list': { role: 'view', sim: true, fn: () => ({ buzzers: this.sim.list() }) },
    };
    for (const [cmd, scope] of Object.entries(this._roomScopes())) Object.assign(commands[cmd], scope);
    return commands;
  }
}

// show: one look at a time (docs/buzzer-api/show.md): layers for the players
// of target at rest (null clears them), a flash, the pixels of a player in
// direct mode, or the looks of avatars.
const SHOW_FORMS = ['layers', 'flash', 'pixels', 'looks'];
function show(core, a) {
  const forms = SHOW_FORMS.filter((k) => a[k] !== undefined);
  if (forms.length !== 1) throw bad(`show takes one of ${SHOW_FORMS.join(', ')}`);
  const form = forms[0];
  const takes = { layers: ['target'], flash: ['target'], pixels: ['player'], looks: [] }[form];
  for (const k of Object.keys(a)) if (k !== form && !takes.includes(k)) throw bad(`${k} does not go with ${form}`);
  if (form === 'layers') return a.layers === null ? core.scenes.clear({ target: a.target }) : core.scenes.set({ target: a.target, show: a.layers });
  if (form === 'flash') {
    if (!isObj(a.flash)) throw bad('flash must be { color, ms }');
    for (const k of Object.keys(a.flash)) if (k !== 'color' && k !== 'ms') throw bad('flash takes color and ms');
    return core.scenes.flash({ target: a.target, effect: 'flash', ...a.flash });
  }
  if (form === 'pixels') {
    if (!isObj(a.pixels)) throw bad('pixels must be an object of zones');
    if ('player' in a.pixels) throw bad('pixels: name the player next to it');
    return core.direct.leds({ ...a.pixels, player: a.player });
  }
  return core.avatarLooks({ looks: a.looks });
}

export function errorData(err) {
  if (err instanceof ApiError) return { code: err.code, message: err.message, ...(err.field ? { field: err.field } : {}) };
  return { code: 'internal', message: String(err?.message ?? err) };
}
