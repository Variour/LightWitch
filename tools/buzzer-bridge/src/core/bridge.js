// The bridge: turns the public Buzzer API v1 (docs/buzzer-api/) into the
// gateway's internal protocol and the gateway's lines into API events.
//
// It keeps the state every client may see: the gateway, the session, the
// players and the running round. It admits every buzzer that joins while
// login is open. Every player plays visibly unless they chose anonymous,
// which they can only while the session asks for it (`session.ask`). In the
// anonymity mode hidden (the default) the values of anonymous players come
// with the number and `hidden`, and the bridge passes that on. In the mode
// secret they never reach it with a number: the gateway sends their sums,
// or a pseudonym in buzz and move rounds (docs/usb-link.md, "Players who
// play anonymously"; docs/buzzer-api/anonymity.md).
import { Emitter } from './emitter.js';
import { systemClock } from './clock.js';
import { ApiError, bad } from './errors.js';
import { buildRound } from './presets.js';
import { ANSWER_KEYS, keyFromGateway, orientationFromGateway } from './names.js';
import { gatewayFeatures, statsOf } from './gateway-info.js';

export const API_VERSION = 1;
const PRESET_OF_TYPE = { race: 'buzz', choice: 'choice', scale: 'scale', move: 'move', letgo: 'letgo', idle: 'pause' };
const HOLD_STATES = ['out', 'holding', 'released'];
const ANONYMITY = ['hidden', 'secret'];
const REPLAY_WAIT_MS = 500; // a hello without a session replay: the gateway's state is known after this

const isInt = (v) => Number.isInteger(v);

// A refusal of the gateway as the API reports it: its code and field; a
// gateway that is away or silent as `gateway`.
export const gatewayError = (err) =>
  new ApiError(err.code === 'offline' || err.code === 'timeout' ? 'gateway' : err.code || 'gateway', err.message, err.field);

export class BridgeCore extends Emitter {
  constructor(link, { clock = systemClock, random = Math.random, channel = 6, version = '0.0.0' } = {}) {
    super();
    this.link = link;
    this.clock = clock;
    this.random = random;
    this.defaultChannel = channel;
    this.version = version;
    this.startedAt = clock.now();
    this.session = null; // { id, channel, login }
    this.players = new Map(); // number -> player
    this.macs = new Map(); // mac -> number
    this.admitting = new Map(); // mac -> number
    this.round = null;
    this.nextRoundId = 1 + Math.floor(random() * 60000);
    this.tallyQueued = false;
    // The gateway counts as connected once the bridge knows its session
    // state: after its hello and the session replay that follows it.
    this.gatewayReady = false;
    this.replayTimer = null;
    this.stats = null; // counters of the last pong

    link.on('hello', (h) => this._onHello(h));
    link.on('event', (ev) => this._onGateway(ev));
    link.on('disconnected', () => {
      this._linkDown();
      this._event('bridge.status', this.status());
    });
    link.on('status', () => this._event('bridge.status', this.status()));
  }

  // ── State ────────────────────────────────────────────────────────────────
  status() {
    const h = this.link.connected && this.gatewayReady ? this.link.hello : null;
    return {
      connected: !!h,
      simulated: !!this.link.port?.simulated,
      port: this.link.port?.path ?? null,
      firmware: h?.fw ?? null,
      mac: h?.mac ?? null,
      features: h ? gatewayFeatures(h) : [],
      detail: this.link.transportStatus || null,
    };
  }

  snapshot() {
    return {
      api: API_VERSION,
      bridge: this.version,
      gateway: { ...this.status(), stats: this.stats },
      session: this._sessionData(),
      players: [...this.players.values()].sort((a, b) => a.number - b.number).map((p) => this._playerData(p)),
      round: this.round ? this._roundData() : null,
      tally: this.round && this._tallyType() ? this._tallyData() : null,
    };
  }

  _sessionData() {
    const s = this.session;
    return s
      ? { active: true, login: s.login, channel: s.channel, anonymity: s.anonymity, ask: s.ask }
      : { active: false, login: false, channel: null, anonymity: null, ask: false };
  }

  _playerData(p) {
    return {
      number: p.number,
      named: p.named,
      chosen: p.chosen,
      lead: p.lead,
      battery: p.battery,
      charging: p.charging,
      rssi: p.rssi,
      orientation: p.orientation,
      firmware: p.firmware,
    };
  }

  _roundData() {
    const r = this.round;
    const d = {
      round: r.id,
      preset: r.preset,
      phase: r.phase,
      anonymous: !!r.fields.anonymous,
      answers: r.answers,
      players: this._playerCount(),
    };
    if (r.scale) d.scale = r.scale;
    if (r.correct) d.correct = r.correct;
    if (r.preset === 'buzz') {
      d.winner = r.winner || null;
      if (r.winner) d.verdict = r.verdict;
      d.answering = r.answering || null;
    }
    if (r.meta !== undefined) d.meta = r.meta;
    if (r.adopted) d.adopted = true;
    return d;
  }

  _playerCount() {
    let n = 0;
    for (const p of this.players.values()) if (!p.lead) n++;
    return n;
  }

  // ── Commands ─────────────────────────────────────────────────────────────
  _gw(command, opts) {
    return this.link.request(command, opts).catch((err) => {
      throw gatewayError(err);
    });
  }

  _needSession() {
    if (!this.session) throw new ApiError('no_session', 'no session; send session.open first');
  }

  async sessionOpen(args = {}) {
    const channel = args.channel ?? this.session?.channel ?? this.defaultChannel;
    if (!isInt(channel) || channel < 1 || channel > 13) throw bad('channel must be 1-13');
    const anonymity = args.anonymity ?? this.session?.anonymity ?? 'hidden';
    if (!ANONYMITY.includes(anonymity)) throw bad('anonymity must be hidden or secret');
    const ask = args.ask ?? false;
    if (typeof ask !== 'boolean') throw bad('ask must be a boolean');
    const id = this.session?.id ?? 1 + Math.floor(this.random() * 65535);
    const ev = await this._gw({ ns: 'game', cmd: 'session', session: id, channel, login: true, anonymity, ask });
    this._onSession(ev);
    return this._sessionData();
  }

  async sessionClose() {
    this._needSession();
    const s = this.session;
    const ev = await this._gw({ ns: 'game', cmd: 'session', session: s.id, channel: s.channel, login: false, anonymity: s.anonymity });
    this._onSession(ev);
    return this._sessionData();
  }

  // The anonymity mode, from the next round on; login and ask stay as they are.
  async sessionAnonymity({ mode } = {}) {
    this._needSession();
    if (!ANONYMITY.includes(mode)) throw bad('mode must be hidden or secret');
    const s = this.session;
    const ev = await this._gw({ ns: 'game', cmd: 'session', session: s.id, channel: s.channel, login: s.login, anonymity: mode, ask: s.ask });
    this._onSession(ev);
    return this._sessionData();
  }

  // Asks every player to choose name or anonymous (on), or stops asking.
  // Asking opens login, since the buzzers learn it from the login invites.
  async sessionAsk({ on } = {}) {
    this._needSession();
    if (typeof on !== 'boolean') throw bad('on must be a boolean');
    const s = this.session;
    const ev = await this._gw({ ns: 'game', cmd: 'session', session: s.id, channel: s.channel, login: on || s.login, anonymity: s.anonymity, ask: on });
    this._onSession(ev);
    return this._sessionData();
  }

  async sessionEnd() {
    this._needSession();
    await this._gw({ ns: 'game', cmd: 'end' }, { timeoutMs: 8000, retries: 0 });
    return this._sessionData();
  }

  async playerRelease({ player } = {}) {
    this._needSession();
    const p = this.players.get(player);
    if (!p) throw new ApiError('unknown_player', `no player ${player}`);
    await this._gw({ ns: 'game', cmd: 'release', mac: p.mac });
    this._removePlayer(p.number);
    return {};
  }

  async roundStart(args = {}) {
    this._needSession();
    const { fields, info } = buildRound(args);
    const id = this._newRoundId();
    const phase = fields.type === 'idle' ? null : args.announce ? 'announced' : 'open';
    const cmd = { ns: 'game', cmd: 'round', round: id, ...fields };
    if (phase) cmd.phase = phase;
    if (args.startInMs) cmd.openInMs = args.startInMs;
    const prev = this.round;
    // The new round takes the gateway's lines from the moment it goes out;
    // the old one keeps taking its last values (the gateway sends them first).
    this.prevRound = prev;
    this.round = {
      id,
      preset: info.preset,
      type: fields.type,
      phase: phase ?? 'closed',
      fields,
      answers: info.answers,
      scale: info.scale,
      input: info.input ?? null,
      correct: 0,
      winner: 0,
      verdict: 'right',
      answering: 0,
      meta: args.meta,
      values: new Map(), // player -> { v, vseq, late }
      buzzed: new Set(),
      summed: { scope: null, answered: 0, counts: {} },
    };
    try {
      await this._gw(cmd);
    } catch (err) {
      this.round = prev;
      throw err;
    }
    if (prev && prev.id !== id) this._event('round.state', { ...this._roundDataOf(prev), phase: 'ended' });
    this._event('round.state', this._roundData());
    return this._roundData();
  }

  _roundDataOf(r) {
    const keep = this.round;
    this.round = r;
    const d = this._roundData();
    this.round = keep;
    return d;
  }

  _newRoundId() {
    const id = this.nextRoundId;
    this.nextRoundId = (id % 65535) + 1;
    if (this.round && this.nextRoundId === this.round.id) this.nextRoundId = (this.nextRoundId % 65535) + 1;
    return id;
  }

  _needRound(types) {
    this._needSession();
    const r = this.round;
    if (!r || r.type === 'idle') throw new ApiError('no_round', 'no round runs; send round.start first');
    if (r.adopted) throw new ApiError('no_round', 'the bridge does not know this round; start a new one');
    if (types && !types.includes(r.preset === 'custom' ? r.type : r.preset))
      throw new ApiError('bad_round', `not for a ${r.preset} round`);
    return r;
  }

  // Sends the running round again with changed fields.
  async _update(change) {
    const r = this.round;
    const next = { phase: r.phase, correct: r.correct, winner: r.winner, verdict: r.verdict, ...change };
    const cmd = { ns: 'game', cmd: 'round', round: r.id, ...r.fields, phase: next.phase };
    if (next.correct) cmd.correct = next.correct;
    if (r.type === 'race' && next.winner) {
      cmd.winner = next.winner;
      cmd.verdict = next.verdict;
    }
    await this._gw(cmd);
    const phaseChanged = next.phase !== r.phase;
    Object.assign(r, next);
    this._event('round.state', this._roundData());
    if (phaseChanged && this._tallyType()) this._queueTally();
    return this._roundData();
  }

  async roundOpen() {
    const r = this._needRound();
    if (r.phase !== 'announced') throw new ApiError('bad_phase', 'the round is not announced');
    return this._update({ phase: 'open' });
  }

  async roundClose() {
    const r = this._needRound();
    if (r.phase === 'closed') return this._roundData();
    return this._update({ phase: 'closed' });
  }

  async roundReveal({ correct } = {}) {
    const r = this._needRound(['choice', 'scale']);
    let slot = correct;
    if (r.type === 'choice') {
      if (typeof correct === 'string') slot = ANSWER_KEYS.indexOf(correct) + 1;
      const keys = r.answers ?? [];
      if (!isInt(slot) || slot < 1 || slot > 5 || (r.preset === 'choice' && !keys.includes(ANSWER_KEYS[slot - 1])))
        throw bad('correct must be one of the round\'s answers (1-5 or its key)');
    } else if (!r.scale?.rainbow || !isInt(slot) || slot < 1 || slot > 24) {
      throw bad('correct goes with choice rounds and rainbow scales (1-24)');
    }
    return this._update({ phase: 'closed', correct: slot });
  }

  async roundWinner({ player, verdict = 'right' } = {}) {
    this._needRound(['buzz']);
    if (player !== null && (!isInt(player) || player < 1 || player > 9999)) throw bad('player must be a number or null');
    if (verdict !== 'right' && verdict !== 'wrong') throw bad('verdict must be right or wrong');
    return this._update({ winner: player ?? 0, verdict });
  }

  async roundAnswering({ player, seconds = 0 } = {}) {
    const r = this._needRound(['buzz']);
    if (player !== null && (!isInt(player) || player < 1 || player > 9999)) throw bad('player must be a number or null');
    if (!isInt(seconds) || seconds < 0 || seconds > 60) throw bad('seconds must be 0 or 1-60');
    await this._gw({ ns: 'game', cmd: 'answering', n: player ?? 0, ms: seconds * 1000 });
    r.answering = player ?? 0;
    this._event('round.state', this._roundData());
    return this._roundData();
  }

  async roundCountdown({ seconds } = {}) {
    this._needRound(['choice', 'scale']);
    if (!isInt(seconds) || seconds < 0 || seconds > 60) throw bad('seconds must be 0 or 1-60');
    await this._gw({ ns: 'game', cmd: 'countdown', ms: seconds * 1000 });
    return { seconds };
  }

  // The answer review on the devices (centre key held between rounds).
  async reviewSet({ on } = {}) {
    this._needSession();
    if (typeof on !== 'boolean') throw bad('on must be a boolean');
    await this._gw({ ns: 'game', cmd: 'review', on });
    this.review = on;
    return { on };
  }

  async roundEnd() {
    this._needSession();
    return this.roundStart({ preset: 'pause' });
  }

  // ── Gateway events ───────────────────────────────────────────────────────
  _event(name, data) {
    this.emit('event', { ev: name, t: this.clock.now() - this.startedAt, data });
  }

  _onHello() {
    this.gatewayReady = false;
    this.stats = null;
    this.clock.clearTimeout(this.replayTimer);
    this.replayTimer = this.clock.setTimeout(() => this._replayDone(), REPLAY_WAIT_MS);
  }

  // The gateway's session state is known: it counts as connected.
  _replayDone() {
    this.clock.clearTimeout(this.replayTimer);
    this.replayTimer = null;
    if (this.gatewayReady || !this.link.connected) return;
    this.gatewayReady = true;
    this._event('bridge.status', this.status());
  }

  _linkDown() {
    this.clock.clearTimeout(this.replayTimer);
    this.replayTimer = null;
    this.gatewayReady = false;
    this.stats = null;
  }

  _onGateway(ev) {
    if (ev.ns === 'link') {
      if (ev.ev === 'pong') this.stats = statsOf(ev);
      return;
    }
    if (ev.ns !== 'game') return;
    switch (ev.ev) {
      case 'session': {
        const replay = ev.id === undefined && this.replayTimer !== null;
        this._onSession(ev);
        if (replay) this._replayDone();
        return;
      }
      case 'join':
        return this._onJoin(ev);
      case 'admitted':
        this.admitting.delete(ev.mac);
        return;
      case 'device':
        return this._onDevice(ev);
      case 'state':
        return this._onState(ev);
      case 'value':
        return this._onValue(ev);
      case 'key':
        return this._onKey(ev);
      case 'answered':
        return this._onAnswered(ev);
      case 'tally':
        return this._onTally(ev);
      case 'teacher':
        return this._onTeacher(ev);
      case 'live':
        return this._onLive(ev);
      default:
    }
  }

  _onSession(ev) {
    const was = JSON.stringify(this._sessionData());
    if (ev.active) {
      // A gateway without the field sends self-anonymous players' values
      // with their number: hidden is the honest name for that.
      this.session = {
        id: ev.session,
        channel: ev.channel,
        login: !!ev.login,
        anonymity: ANONYMITY.includes(ev.anonymity) ? ev.anonymity : 'hidden',
        ask: ev.ask === true,
      };
    } else {
      this.session = null;
      for (const n of [...this.players.keys()]) this._removePlayer(n);
      this.admitting.clear();
      if (this.round) this._event('round.state', { ...this._roundData(), phase: 'ended' });
      this.round = null;
    }
    if (JSON.stringify(this._sessionData()) !== was) this._event('session.state', this._sessionData());
  }

  // Admits every buzzer that joins while login is open, and any buzzer the
  // session knows that joins again (restart). The number: its own, else the
  // one it had, else the lowest free one.
  _onJoin(ev) {
    if (!this.session) return;
    const known = this.macs.get(ev.mac);
    if (!this.session.login && known === undefined) return;
    if (this.admitting.has(ev.mac)) return;
    const used = new Set([...this.players.keys(), ...this.admitting.values()]);
    if (known !== undefined) used.delete(known);
    let n = known;
    if (n === undefined && isInt(ev.n) && ev.n >= 1 && ev.n <= 999 && !used.has(ev.n)) n = ev.n;
    if (n === undefined) for (n = 1; used.has(n); n++);
    if (n > 999) return;
    this.admitting.set(ev.mac, n);
    this.link
      .request({ ns: 'game', cmd: 'admit', mac: ev.mac, n }, { timeoutMs: 7000, retries: 0 })
      .catch(() => {})
      .finally(() => this.admitting.delete(ev.mac));
  }

  _onDevice(ev) {
    if (!isInt(ev.n)) return;
    const n = ev.n;
    for (const [mac, num] of this.macs) if (num === n && mac !== ev.mac) this._removePlayer(n);
    const prevNumber = this.macs.get(ev.mac);
    if (prevNumber !== undefined && prevNumber !== n) this._removePlayer(prevNumber);
    const data = {
      number: n,
      named: ev.named === true,
      chosen: ev.chosen === true,
      lead: ev.teacher === true,
      battery: isInt(ev.bat) ? ev.bat : null,
      charging: !!ev.chg,
      rssi: isInt(ev.rssi) ? ev.rssi : null,
      orientation: orientationFromGateway(ev.lage),
      firmware: ev.fw ?? null,
    };
    const p = this.players.get(n);
    if (!p) {
      this.players.set(n, { ...data, mac: ev.mac });
      this.macs.set(ev.mac, n);
      this._event('player.joined', data);
      return;
    }
    const changed = {};
    for (const [k, v] of Object.entries(data)) if (p[k] !== v) changed[k] = v;
    Object.assign(p, data);
    if (Object.keys(changed).length) this._event('player.changed', { number: n, ...changed });
  }

  _removePlayer(n) {
    const p = this.players.get(n);
    if (!p) return;
    this.players.delete(n);
    this.macs.delete(p.mac);
    this._event('player.left', { number: n });
  }

  _onState(ev) {
    const r = this.round;
    // A reply to the bridge's own command: the command keeps the round.
    if (ev.id !== undefined || ev.type === 'idle') return;
    if (!r || r.id !== ev.round) {
      // A round the bridge did not start (gateway replay after a restart).
      if (this.round?.id === ev.round) return;
      this.round = {
        id: ev.round, preset: PRESET_OF_TYPE[ev.type] ?? 'custom', type: ev.type, phase: ev.phase, fields: {}, answers: null,
        scale: null, correct: 0, winner: 0, verdict: 'right', answering: 0, values: new Map(), buzzed: new Set(),
        summed: { scope: null, answered: 0, counts: {} }, adopted: true,
      };
      this._event('round.state', this._roundData());
      return;
    }
    if (ev.phase && ev.phase !== r.phase) {
      r.phase = ev.phase;
      this._event('round.state', this._roundData());
    }
  }

  // The running round, or the one before it for its last lines.
  _roundOf(id) {
    if (this.round?.id === id) return this.round;
    if (this.prevRound?.id === id) return this.prevRound;
    return null;
  }

  _onValue(ev) {
    const r = this._roundOf(ev.round);
    if (!r || !isInt(ev.n)) return;
    const player = ev.n;
    const anon = ev.anon === true;
    const prev = r.values.get(player);
    if (prev && prev.v === ev.v && prev.vseq === ev.vseq && prev.late === !!ev.late && prev.answer === !!ev.answer) return;
    r.values.set(player, { v: ev.v, vseq: ev.vseq, late: !!ev.late, answer: !!ev.answer, hidden: ev.hidden === true });
    const base = { round: r.id, player, ...(anon ? { anonymous: true } : {}), ...(ev.hidden === true ? { hidden: true } : {}), ms: ev.t, late: !!ev.late };
    if (r.type === 'race') {
      if (ev.answer) {
        this._event('input.answer', { ...base, answer: ev.v, key: ANSWER_KEYS[ev.v - 1] ?? null });
      } else if (ev.v !== null && !r.buzzed.has(player)) {
        r.buzzed.add(player);
        this._event('input.buzz', { ...base, rank: ev.arr });
      }
      return;
    }
    if (r.type === 'letgo') {
      if (HOLD_STATES[ev.v]) this._event('input.hold', { ...base, state: HOLD_STATES[ev.v], rank: ev.arr });
      return;
    }
    if (ev.v === null) {
      if (prev && prev.v !== null) this._event('input.release', { round: r.id, player, ...(ev.hidden === true ? { hidden: true } : {}) });
    } else if (r.type === 'choice') {
      this._event('input.choice', { ...base, answer: ev.v, key: r.preset === 'choice' ? ANSWER_KEYS[ev.v - 1] : this._keyOfValue(r, ev.v) });
    } else {
      this._event('input.value', { ...base, value: ev.v });
    }
    this._queueTally(r);
  }

  _keyOfValue(r, v) {
    const values = r.input?.values;
    if (!values) return null;
    for (const [k, x] of Object.entries(values)) if (x === v) return k;
    return null;
  }

  _onKey(ev) {
    const r = this._roundOf(ev.round);
    if (!r || !isInt(ev.n)) return;
    this._event('input.key', {
      round: r.id,
      player: ev.n,
      ...(ev.anon === true ? { anonymous: true } : {}),
      ...(ev.hidden === true ? { hidden: true } : {}),
      key: keyFromGateway(ev.key),
      ...(ev.lage ? { orientation: orientationFromGateway(ev.lage) } : {}),
    });
  }

  _onAnswered(ev) {
    const r = this._roundOf(ev.round);
    if (!r) return;
    if (r.summed.scope !== ev.scope) r.summed = { scope: ev.scope, answered: 0, counts: {} };
    r.summed.answered = ev.count;
    this._queueTally(r);
  }

  _onTally(ev) {
    const r = this._roundOf(ev.round);
    if (!r || !isInt(ev.v)) return;
    const scope = ev.scope ?? 'round';
    if (r.summed.scope !== scope) r.summed = { scope, answered: 0, counts: {} };
    r.summed.counts[ev.v] = ev.count;
    if (isInt(ev.answered)) r.summed.answered = ev.answered;
    this._queueTally(r);
  }

  _tallyType(r = this.round) {
    return r?.type === 'choice' || r?.type === 'scale';
  }

  _queueTally(r = this.round) {
    if (!r || !this._tallyType(r)) return;
    this.tallyQueue ??= new Set();
    this.tallyQueue.add(r);
    if (this.tallyQueued) return;
    this.tallyQueued = true;
    queueMicrotask(() => {
      this.tallyQueued = false;
      const rounds = [...this.tallyQueue];
      this.tallyQueue.clear();
      for (const x of rounds) {
        if (x !== this.round && x !== this.prevRound) continue;
        const data = this._tallyData(x);
        const key = JSON.stringify(data);
        if (key === x.lastTally) continue;
        x.lastTally = key;
        this._event('round.tally', data);
      }
    });
  }

  // What every client may know about the answers: the values of visible
  // players at any time, those of anonymous players (sums, or hidden
  // values) once the round is closed.
  _tallyData(r = this.round) {
    const counts = {};
    let answered = 0;
    let hidden = 0;
    const closed = r.phase === 'closed';
    for (const [player, x] of r.values) {
      if (player > 999 || x.v === null || x.late) continue;
      answered++;
      if (x.hidden) hidden++;
      if (!x.hidden || closed) counts[x.v] = (counts[x.v] ?? 0) + 1;
    }
    if (closed) for (const [v, c] of Object.entries(r.summed.counts)) if (c > 0) counts[v] = (counts[v] ?? 0) + c;
    answered += r.summed.answered;
    return {
      round: r.id,
      answered,
      players: this._playerCount(),
      counts,
      complete: closed,
      anonymous: r.summed.scope
        ? { scope: r.summed.scope === 'self' ? 'players' : 'round', answered: r.summed.answered }
        : hidden
          ? { scope: 'players', answered: hidden }
          : null,
    };
  }

  _onTeacher(ev) {
    this._event('input.action', { player: ev.n, key: keyFromGateway(ev.key), hold: !!ev.hold });
  }

  _onLive(ev) {
    this._event('player.live', {
      number: ev.n,
      keys: Array.isArray(ev.keys) ? ev.keys.map(keyFromGateway) : [],
      orientation: orientationFromGateway(ev.lage) ?? 'upright',
      held: orientationFromGateway(ev.pose),
    });
  }
}
