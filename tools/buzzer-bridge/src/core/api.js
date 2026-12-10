// The message layer of the Buzzer API v1: envelopes, client roles, the one
// controlling client, and the command table. Transport-free: the Node server
// (src/node/server.js) and the browser playground attach clients to it.
//
// Client: { send(message), name, role } — send gets plain objects.
import { ApiError, bad } from './errors.js';
import { API_VERSION } from './bridge.js';
import { BOARDS, CAP_WORDS } from './caps.js';
import { ALL_KEYS, keyToGateway, orientationToGateway, ORIENTATIONS } from './names.js';
import { fleetBrightness, fleetVolume, fleetCharge, fleetMaintenance, fleetOff, fleetUpdate, gatewayConfig, gatewayNumber, gatewayWifi } from './fleet.js';
import { hubQuestion } from './hub.js';
import { networkOffer, networkPair, networkStatus } from './network.js';
import { soundPlay } from './sound.js';

const ROLES = ['view', 'control'];

export class ApiHost {
  constructor(core, { sim = null } = {}) {
    this.core = core;
    this.sim = sim;
    this.clients = new Set();
    this.controller = null;
    core.on('event', (e) => this.broadcast(e));
    this.commands = this._commands();
  }

  attach(client) {
    client.hello = false;
    client.role = null;
    this.clients.add(client);
  }

  detach(client) {
    this.clients.delete(client);
    if (this.controller === client) {
      this.controller = null;
      this.broadcast(this._controlEvent());
      this._endDirect();
    }
  }

  // The controlling client is gone: its buzzers in direct mode go back to
  // the session, since nobody draws them any more.
  _endDirect() {
    if (!this.core.session || this.core.direct.list().length === 0) return;
    this.core.direct.end().catch(() => {});
  }

  broadcast(event) {
    for (const c of this.clients) if (c.hello) c.send(event);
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
    if (spec.role === 'control') this._needControl(client);
    if (spec.sim && !this.sim) throw new ApiError('no_simulator', 'the bridge runs without the simulator');
    return spec.fn(args, client);
  }

  _needControl(client) {
    if (client.http) {
      if (this.controller) throw new ApiError('control_taken', `${this.controller.name} controls the bridge`);
      return;
    }
    if (client.role !== 'control') throw new ApiError('not_allowed', 'this client has the role view');
    if (this.controller !== client) throw new ApiError('control_taken', `${this.controller?.name ?? 'another client'} controls the bridge; send control.take`);
  }

  _take(client, force) {
    if (this.controller && this.controller !== client && !force)
      throw new ApiError('control_taken', `${this.controller.name} controls the bridge; send control.take with force true`);
    if (this.controller !== client) {
      this.controller = client;
      this.broadcast(this._controlEvent());
    }
  }

  _commands() {
    const core = this.core;
    const c = (fn) => ({ role: 'control', fn });
    const simCmd = (fn) => ({ role: 'control', sim: true, fn });
    return {
      hello: {
        role: null,
        fn: (args, client) => {
          if (args.api !== undefined && args.api !== API_VERSION) throw new ApiError('version', `this bridge speaks API ${API_VERSION}`);
          const role = args.role ?? 'view';
          if (!ROLES.includes(role)) throw bad('role must be view or control');
          if (args.client !== undefined && (typeof args.client !== 'string' || args.client.length > 64)) throw bad('client must be a name of up to 64 characters');
          client.name = args.client || client.name || 'client';
          if (role === 'control') this._take(client, args.force === true);
          else if (this.controller === client) {
            this.controller = null;
            this.broadcast(this._controlEvent());
          }
          client.role = role;
          client.hello = true;
          return { ...core.snapshot(), role, control: this.controller?.name ?? null, simulator: !!this.sim };
        },
      },
      'state.get': { role: 'view', fn: () => ({ ...core.snapshot(), control: this.controller?.name ?? null, simulator: !!this.sim }) },
      'control.take': {
        role: 'view',
        fn: (args, client) => {
          if (client.http) throw new ApiError('not_allowed', 'control.take needs a WebSocket client');
          client.role = 'control';
          this._take(client, args.force === true);
          return { control: client.name };
        },
      },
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
  }
}

export function errorData(err) {
  if (err instanceof ApiError) return { code: err.code, message: err.message, ...(err.field ? { field: err.field } : {}) };
  return { code: 'internal', message: String(err?.message ?? err) };
}
