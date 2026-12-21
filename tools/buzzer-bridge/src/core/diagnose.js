// The diagnostic log of a run and the markers in it (LightWitch #604,
// docs/buzzer-api/diagnose.md): when the gateway came and went, when each
// device was there, how it was held and how well it was heard. Off without a
// sink, `{ write(entry), close() }`; src/node/diagnose-file.js is the one that
// writes a file.
//
// It knows devices by their number only and holds no answers. While a round
// is or may be anonymous (secret()), a device is only online or offline.
import { ApiError, bad } from './errors.js';
import { API_VERSION } from './bridge.js';
import { request } from './fleet.js';

const SAMPLE_MS = 60000; // battery and reception of a device at most this often
const TWICE_MS = 15000; // a part of an event memory comes twice within this
const LABEL_RE = /^[A-Za-z0-9._-]{1,23}$/;
// The kinds of the entries in a buzzer's event memory (docs/protocol.md).
const TRACE_KINDS = [null, 'start', 'crash', 'battery', 'parent', 'radio', 'keys', 'orientation', 'rest', 'mark'];
const TRACE_TIME = 0x07ffffff; // its clock: 0.1 s in 27 bits

const pick = (d, keys) => Object.fromEntries(keys.filter((k) => d[k] !== undefined && d[k] !== null).map((k) => [k, d[k]]));

export class Diagnose {
  constructor(core, sink = null) {
    this.core = core;
    this.sink = sink;
    this.seq = 0; // running number of the last marker of a program, 1-255
    if (!sink) return;
    this.port = null;
    this.connected = false;
    this.boot = false; // the gateway said it restarted, since its last hello
    this.said = new Set(); // details of the port since the last hello
    this.roundSecret = false;
    this.sampled = new Map(); // mac -> time of its last battery line
    this.rest = new Map(); // mac -> rest state outside a session
    this.parts = new Map(); // part of an event memory -> when it came
    const { link } = core;
    link.on('rx', (ev) => {
      if (ev.ns === 'link' && ev.ev === 'boot') this.boot = true;
    });
    link.on('hello', (h) => this._onHello(h));
    link.on('change', () => this._onLink());
    link.on('disconnected', () => this._onLink());
    link.on('status', (detail) => this._onPort(detail));
    link.on('event', (ev) => {
      if (ev.ns === 'fleet' && ev.ev === 'trace') this._onTrace(ev);
    });
    core.on('event', (e) => this._onEvent(e));
  }

  start() {
    this._write('bridge.started', { api: API_VERSION, version: this.core.version });
  }

  stop() {
    this._write('bridge.stopped', {});
    this.sink?.close?.();
    this.sink = null;
  }

  // marker.set: a marker with the next running number, in the file and in the
  // technical log of a hub on the cable.
  async mark(args = {}) {
    for (const k of Object.keys(args)) if (k !== 'label') throw bad('marker.set takes label');
    const { label } = args;
    if (label !== undefined && (typeof label !== 'string' || !LABEL_RE.test(label))) throw bad("label must be 1-23 letters, digits, '.', '_' or '-'");
    const { core } = this;
    const toHub = core.status().connected && core.features().includes('mark');
    const file = !!this.sink && this.sink.failed !== true;
    if (!file && !toHub) throw new ApiError('unsupported', 'nothing takes the marker: the bridge writes no diagnostic file and no hub with a technical log is on the cable');
    this.seq = (this.seq % 255) + 1;
    const { seq } = this;
    this._write('marker', { seq, source: 'program', ...(label ? { label } : {}) });
    const hub = toHub && (await request(core, { ns: 'hub', cmd: 'mark', seq, ...(label ? { label } : {}) }).then(() => true, () => false));
    return { seq, file, hub };
  }

  _write(ev, data) {
    this.sink?.write({ t: this.core.clock.now() - this.core.startedAt, ev, data });
  }

  // Only online and offline go in per device: in a secret session, in an
  // anonymous round, and until the round that began so ends.
  secret() {
    return this.core.session?.anonymity === 'secret' || this.roundSecret;
  }

  // ── The gateway ──────────────────────────────────────────────────────────
  _onHello(h) {
    this._onLink();
    this.connected = true;
    this.said.clear();
    const restarted = this.boot || this.core.gatewayRestarted;
    this.boot = false;
    this._write('gateway.connected', { port: this.port, firmware: h.fw ?? null, version: h.ver ?? null, board: h.board ?? null, uptimeMs: h.uptimeMs ?? null, restarted });
  }

  _onLink() {
    const { link } = this.core;
    if (this.connected && !link.connected) {
      this.connected = false;
      this._write('gateway.lost', { port: this.port, reason: !link.port ? 'port' : this.boot ? 'restart' : link.state === 'refused' ? 'refused' : 'silence' });
    }
    const port = link.port?.path ?? null;
    if (port === this.port) return;
    this.port = port;
    this._write('gateway.port', { port });
  }

  // What the transport says about the port, or the gateway about a refused
  // hello: each text once until the next hello, retries repeat them.
  _onPort(detail) {
    if (!detail || this.said.has(detail)) return;
    this.said.add(detail);
    this._write('gateway.port', { port: this.port, detail });
  }

  // ── Session and devices ──────────────────────────────────────────────────
  _onEvent({ ev, data: d }) {
    switch (ev) {
      case 'gateway.error':
        return this._write(ev, d);
      case 'session.state':
        return this._write(ev, pick(d, ['active', 'id', 'channel', 'login', 'anonymity']));
      case 'round.state':
        if (d.phase === 'ended') this.roundSecret = false;
        else this.roundSecret = d.round === this.roundId ? this.roundSecret || this._secretNow(d) : this._secretNow(d);
        this.roundId = d.round;
        return;
      case 'player.joined':
        if (this.secret()) return this._write('player.changed', { number: d.number, online: true });
        this._write(ev, pick(d, ['number', 'lead', 'firmware', 'version', 'board', 'orientation', 'rest']));
        return this._sample(d.buzzer, ev, d.number, d);
      case 'player.left':
        if (this.secret()) return this._write('player.changed', { number: d.number, online: false });
        return this._write(ev, { number: d.number });
      case 'player.changed':
        return this._onPlayer(d);
      case 'device.changed':
        return this._onDevice(d);
      case 'input':
        if (d.type !== 'help') return;
        return this._write('marker', { seq: d.seq, source: 'buzzer', ...(this.secret() ? {} : { number: d.player ?? this.core.devices.map.get(d.buzzer)?.number ?? null }) });
      default:
    }
  }

  _secretNow(round) {
    return round.anonymous === true || this.core.session?.anonymity === 'secret';
  }

  _onPlayer(d) {
    const changed = pick(d, this.secret() ? ['online'] : ['online', 'orientation', 'rest']);
    if (Object.keys(changed).length) this._write('player.changed', { number: d.number, ...changed });
    const p = this.core.players.get(d.number);
    if (p) this._sample(p.mac, 'player.changed', d.number, p);
  }

  // A buzzer outside a session: its fleet status.
  _onDevice(d) {
    const s = d.status;
    if (!s || this.secret() || s.age > SAMPLE_MS / 1000) return;
    if (s.rest && this.rest.get(d.buzzer) !== s.rest) {
      this.rest.set(d.buzzer, s.rest);
      this._write('device.changed', { number: d.number, rest: s.rest });
    }
    this._sample(d.buzzer, 'device.changed', d.number, s);
  }

  _sample(mac, ev, number, s) {
    if (this.secret()) return;
    const now = this.core.clock.now();
    if (now - (this.sampled.get(mac) ?? -Infinity) < SAMPLE_MS) return;
    const d = pick(s, ['battery', 'charging', 'rssi', 'failed', 'switches']);
    if (!Object.keys(d).length) return;
    this.sampled.set(mac, now);
    this._write(ev === 'device.changed' ? ev : 'player.changed', { number, ...d });
  }

  // A part of a buzzer's event memory, as the gateway hears it: the last 60 s
  // before a help mark, or all of it when a hub fetched it.
  _onTrace(ev) {
    if (this.secret()) return;
    const now = this.core.clock.now();
    const part = [ev.mac, ev.id, ev.part, ev.from ?? 'crash'].join();
    for (const [k, at] of this.parts) if (now - at > TWICE_MS) this.parts.delete(k);
    if (this.parts.has(part)) return;
    this.parts.set(part, now);
    const ago = (at) => ((ev.now - at) & TRACE_TIME) / 10;
    const head = { number: ev.n ?? null, ...(ev.mark ? { seq: ev.mark } : {}) };
    if (ev.crash) {
      const { at, pc, reason, bt } = ev.crash;
      const hex = (v) => `0x${v.toString(16).padStart(8, '0')}`;
      return this._write('device.crash', { ...head, agoS: ago(at), reason, pc: hex(pc), backtrace: bt.map(hex) });
    }
    if (ev.e?.length) this._write('device.events', { ...head, events: ev.e.map(([at, kind, value]) => ({ agoS: ago(at), kind: TRACE_KINDS[kind] ?? kind, value })) });
  }
}
