// The bridge: turns the public Buzzer API v1 (docs/buzzer-api/) into the
// gateway's internal protocol and the gateway's lines into API events.
//
// It keeps the state every client may see: the gateway, the session, the
// players and the running round. It admits the buzzers that join while
// login is open (admission auto), or lets them wait for player.admit
// (manual). Every player plays visibly unless they chose anonymous,
// which they can only while the session asks for it (session.set ask). In the
// anonymity mode hidden (the default) the values of anonymous players come
// with the number and `hidden`, and the bridge passes that on. In the mode
// secret they never reach it with a number: the gateway sends their sums,
// or a pseudonym in buzz and move rounds (docs/usb-link.md, "Players who
// play anonymously"; docs/buzzer-api/anonymity.md).
import { Emitter } from './emitter.js';
import { systemClock } from './clock.js';
import { ApiError, bad, gatewayError } from './errors.js';
import { answerKeys, buildRound, voteKeys, VOTES_MAX, VOTES_MIN } from './presets.js';
import { ANSWER_KEYS, HOLDS, HOLD_MEETS, holdToGateway, keyFromGateway, markOf, orientationFromGateway, restFromGateway } from './names.js';
import { gatewayFeatures, statsOf } from './gateway-info.js';
import { Devices } from './devices.js';
import { networkPairOf } from './network.js';
import { Scenes, actionEvent, checkSceneRound, sceneCorrect, sceneWorksLike } from './scene.js';
import { Direct } from './direct.js';
import { HubFlow } from './hub-flow.js';
import { HubSettings } from './hub-settings.js';
import { capsFromMask } from './caps.js';
import { Breakout } from './breakout.js';
import { Corrections, verdictsOf } from './corrections.js';
import { Diagnose } from './diagnose.js';
import { canShare, isPersonNumber, MAX_PEOPLE, perPerson, personNumber, SHARED } from './share.js';

export const API_VERSION = 1;
const PRESET_OF_TYPE = { race: 'buzz', choice: 'choice', votes: 'votes', scale: 'scale', move: 'move', letgo: 'letgo', idle: 'pause', pick: 'pick' };
const HOLD_STATES = ['out', 'holding', 'released'];
const ANONYMITY = ['hidden', 'secret'];
// The room colour of the hub that runs the session (gateway cap `room`).
const ROOM_COLORS = ['turquoise', 'green', 'yellow', 'orange', 'red', 'pink', 'blue'];
const REPLAY_WAIT_MS = 500; // a hello without a session replay: the gateway's state is known after this
const ADMISSION = ['auto', 'manual'];
const RELEASE_GRACE_MS = 5000; // the gateway repeats a release for 2 s; the buzzer may report once more
const ONLINE_MS = 40000; // a player heard from within this time is online
const STATUS_FIELDS = ['named', 'chosen', 'lead', 'battery', 'charging', 'rssi', 'orientation', 'rest', 'mapping', 'firmware', 'version', 'board', 'caps', 'avatar'];
const MAX_AVATAR = 250;
const LOOKS_PER_LINE = 6; // gateway `game looks`
export const LOOK_PATTERNS = ['none', 'breathe', 'wave', 'sparkle', 'flicker', 'hop', 'beat', 'shimmer', 'dash'];
export const LOOK_TEMPOS = ['slow', 'medium', 'fast'];
const HEX = /^#[0-9a-fA-F]{6}$/;

const isInt = (v) => Number.isInteger(v);
// Wrap-aware "a is newer than b" for an 8-bit counter: (a - b) mod 256 in 1..127.
const seq8Newer = (a, b) => {
  const d = (a - b) & 0xff;
  return d >= 1 && d <= 127;
};
const isNumber = (v) => isInt(v) && v >= 1 && v <= 999;
// The votes of a value line of a votes round: four counts, or null.
const votesOf = (v) => (Array.isArray(v) && v.length === 4 && v.every((n) => isInt(n) && n >= 0) && v.some((n) => n > 0) ? v : null);
const sameValue = (a, b) => a === b || (Array.isArray(a) && Array.isArray(b) && a.every((n, i) => n === b[i]));

// The kinds of input the bridge passes on as one event `input` with `type`
// (docs/buzzer-api/events.md#input).
const INPUT_TYPES = {
  'input.choice': 'choice',
  'input.votes': 'votes',
  'input.release': 'release',
  'input.value': 'value',
  'input.buzz': 'buzz',
  'input.raise': 'raise',
  'input.help': 'help',
  'input.answer': 'answer',
  'input.hold': 'hold',
  'input.key': 'key',
  'input.pick': 'pick',
  'input.action': 'action',
  'input.raw': 'key',
  'input.beat': 'beat',
  'input.tilt': 'tilt',
  'input.count': 'count',
};
const ROUND_SET = ['open', 'startInMs', 'reveal', 'winner', 'verdict', 'answering', 'seconds', 'countdown'];
const SESSION_SET = ['login', 'admission', 'anonymity', 'ask', 'review', 'paused', 'hold', 'shared'];
// Who started the pause (gateway: by).
const PAUSED_BY = { program: 'client', hub: 'hub', presenter: 'lead' };
const STATUS_EVERY_MS = 10000; // bridge.status with the gateway's counters at most this often

const summedCounts = (r) => Object.fromEntries(Object.entries(r.summed.counts).filter(([, c]) => c > 0));

export class BridgeCore extends Emitter {
  constructor(link, { clock = systemClock, random = Math.random, channel = 6, version = '0.0.0', diagnose = null } = {}) {
    super();
    this.link = link;
    this.clock = clock;
    this.random = random;
    this.defaultChannel = channel;
    this.version = version;
    this.startedAt = clock.now();
    this.session = null; // { id, channel, fleet, login, anonymity, ask, admission }
    this.ending = false; // session.end sent, the gateway releases everybody
    this.players = new Map(); // number -> player
    this.macs = new Map(); // mac -> number
    this.admitting = new Map(); // mac -> number
    this.buzzers = new Map(); // mac -> { stored, data } from its last join line
    this.waiting = new Map(); // mac -> the waiting data of device.changed
    this.released = new Map(); // mac -> time of its release
    this.helpSeen = new Map(); // mac -> the running number of its last help mark passed on
    this.onlineTimer = null;
    this.round = null;
    this.corrections = new Corrections(this); // the session's earlier rounds
    this.avatars = new Map(); // number -> avatar, as the gateway has them
    // mac -> { operator, kid }: the roles of player.set for the session.
    // They stay with the buzzer when it gets another number.
    this.roles = new Map();
    this.looks = new Map(); // avatar -> look, sent again after every gateway hello
    this.paused = false; // the session pauses (`game pause`)
    this.pausedBy = null; // 'client', 'hub' or 'lead' while it does
    this.pauseHold = null; // how the client's game is held, sent along
    this.pauseAgain = false; // sent again after a gateway restart: its reply counts, not the lines before it
    this.shared = 'off'; // several people may share a buzzer (`game share`, share.js)
    this.shareAgain = false; // as pauseAgain
    this.nextRoundId = 1 + Math.floor(random() * 60000);
    this.tallyQueued = false;
    // The gateway counts as connected once the bridge knows its session
    // state: after its hello and the session replay that follows it.
    this.gatewayReady = false;
    this.replayTimer = null;
    this.stats = null; // counters of the last pong
    this.hubGroup = undefined; // the group picked at the hub (null: none), once it named one
    this.hubLocal = false; // the hub runs a session started at the hub (`game hub` local)
    this.hubLocalEnded = false; // that session just ended: the next session line is its end
    // The gateway's address and uptime from its last hello or pong: a hello
    // with a lower uptime from the same gateway says it restarted.
    this.gatewayUptime = null; // { mac, ms }
    this.gatewayRestarted = false; // since this hello, until its replay is done
    this.scenes = new Scenes(this);
    this.direct = new Direct(this);
    this.breakout = new Breakout(this);
    this.devices = new Devices(this);
    this.hubSettings = new HubSettings(this); // the client's settings on the hub's screen
    this.hubFlow = new HubFlow(this); // the client's Ablauf there

    link.on('hello', (h) => this._onHello(h));
    link.on('event', (ev) => this._onGateway(ev));
    link.on('disconnected', () => {
      this._linkDown();
      this._event('bridge.status', this.status());
    });
    link.on('status', () => this._event('bridge.status', this.status()));
    // Last: it reads what the lines above made of the gateway's.
    this.diagnose = new Diagnose(this, diagnose);
  }

  // ── State ────────────────────────────────────────────────────────────────
  status() {
    const h = this.link.connected && this.gatewayReady ? this.link.hello : null;
    return {
      connected: !!h,
      simulated: !!this.link.port?.simulated,
      port: this.link.port?.path ?? null,
      firmware: h?.fw ?? null,
      version: typeof h?.ver === 'string' ? h.ver : null,
      board: typeof h?.board === 'string' ? h.board : null,
      mac: h?.mac ?? null,
      features: h ? gatewayFeatures(h) : [],
      stats: h ? this.stats : null,
      ...(h && this.hubGroup !== undefined ? { group: this.hubGroup } : {}),
      // A hub that runs a session started at the hub: the game waits.
      ...(h && this.hubLocal ? { hubLocal: true } : {}),
      detail: this.link.refusal || this.link.transportStatus || null,
    };
  }

  // gateway.features: what the gateway announces in its link hello
  // (namespaces and `caps`, see gateway-info.js); the bridge checks the
  // hub's (hub, settings, poll, mark) before a command (unsupported).
  features() {
    return this.link.connected && this.link.hello ? gatewayFeatures(this.link.hello) : [];
  }

  snapshot() {
    return {
      api: API_VERSION,
      bridge: this.version,
      gateway: this.status(),
      session: this._sessionData(),
      players: [...this.players.values()].sort((a, b) => a.number - b.number).map((p) => this._playerData(p)),
      round: this.round ? this._roundData() : null,
      tally: this.round && this._tallyType() ? this._tallyData() : null,
      direct: this.direct.list(),
      devices: this.devices.list(),
      breakout: this.breakout.data(),
    };
  }

  _sessionData() {
    const s = this.session;
    return s
      ? { active: true, id: s.id, login: s.login, channel: s.channel, anonymity: s.anonymity, ask: s.ask, admission: s.admission, review: this.review, paused: this.paused, pausedBy: this.pausedBy, shared: this.shared, fleet: s.fleet, color: s.color }
      : { active: false, id: null, login: false, channel: null, anonymity: null, ask: false, admission: null, review: false, paused: false, pausedBy: null, shared: 'off', fleet: null, color: null };
  }

  _playerData(p) {
    return {
      number: p.number,
      buzzer: p.mac,
      device: p.device,
      person: p.person,
      people: p.people,
      online: p.online,
      named: p.named,
      chosen: p.chosen,
      lead: p.lead,
      battery: p.battery,
      charging: p.charging,
      rssi: p.rssi,
      orientation: p.orientation,
      rest: p.rest,
      mapping: p.mapping,
      meets: p.meets,
      firmware: p.firmware,
      version: p.version,
      board: p.board,
      caps: p.caps,
      avatar: p.avatar ?? null,
      operator: p.operator === true,
      kid: p.kid === true,
    };
  }

  // Whether player p stands as round r asks (hold choose, upright, sideways,
  // flat, within allow): upright/sideways/flat when the device stands in an
  // allowed orientation; choose when it also took that orientation's key
  // mapping (flat keeps the mapping and counts as taken). null: the round
  // asks for nothing, the player leads, or the device reports no orientation
  // or (with choose) no mapping.
  _meets(p, r = this.round) {
    const hold = r?.hold;
    if (hold !== 'choose' && !HOLD_MEETS[hold]) return null;
    if (p.lead || !p.orientation) return null;
    const allow = r.allow ?? HOLD_MEETS[hold] ?? null;
    if (allow && !allow.includes(p.orientation)) return false;
    if (hold !== 'choose') return true;
    if (!p.mapping) return null;
    return p.orientation === 'flat' || p.mapping === p.orientation;
  }

  // After a new request: player.changed for every player whose meets changed.
  _refreshMeets() {
    for (const p of this.players.values()) {
      const m = this._meets(p);
      if (m === p.meets) continue;
      p.meets = m;
      this._event('player.changed', { number: p.number, meets: m });
    }
  }

  _roundData() {
    const r = this.round;
    const d = {
      round: r.id,
      preset: r.preset,
      phase: r.phase,
      anonymous: !!r.fields.anonymous,
      answers: r.answers,
      players: this._playerCount(r),
    };
    if (r.scale) d.scale = r.scale;
    if (r.votes) d.votes = r.votes;
    if (r.correct) d.correct = r.correct;
    if (r.scene) d.scene = r.scene.given;
    if (r.pick) d.pick = r.pick;
    if (r.preset === 'buzz' || r.scene?.kind === 'buzz') {
      d.winner = r.winner || null;
      if (r.winner) d.verdict = r.verdict;
      d.answering = r.answering || null;
    }
    if (r.preset === 'raise') d.answering = r.answering || null;
    if (r.fields.ended) d.ended = true;
    if (r.hold) d.hold = r.hold;
    if (r.allow) d.allow = r.allow;
    if (r.meta !== undefined) d.meta = r.meta;
    if (r.adopted) d.adopted = true;
    if (r.hub) d.hub = true;
    return d;
  }

  // The players round r asks, of one room or all: outside perPerson a shared
  // buzzer is one.
  _playerCount(r, room) {
    const each = perPerson(r.type, r.scale?.via === 'tilt');
    let n = 0;
    for (const p of this.players.values()) if (!p.lead && (each || p.person === 1) && (room === undefined || this.breakout.roomOf(p.number) === room)) n++;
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

  // The gateway's `game session` for the bridge's session, with changes.
  _sessionCmd(change = {}) {
    const s = { ...this.session, ...change };
    return { ns: 'game', cmd: 'session', session: s.id, channel: s.channel, fleet: s.fleet, login: s.login, anonymity: s.anonymity, ask: s.ask };
  }

  async sessionOpen(args = {}) {
    const channel = args.channel ?? this.session?.channel ?? this.defaultChannel;
    if (!isInt(channel) || channel < 1 || channel > 13) throw bad('channel must be 1-13');
    const anonymity = args.anonymity ?? this.session?.anonymity ?? 'hidden';
    if (!ANONYMITY.includes(anonymity)) throw bad('anonymity must be hidden or secret');
    const ask = args.ask ?? false;
    if (typeof ask !== 'boolean') throw bad('ask must be a boolean');
    const admission = args.admission ?? this.session?.admission ?? 'auto';
    if (!ADMISSION.includes(admission)) throw bad('admission must be auto or manual');
    const fleet = args.fleet ?? this.session?.fleet ?? 0;
    if (!isInt(fleet) || fleet < 0 || fleet > 65535) throw bad('fleet must be 0-65535');
    const id = this.session?.id ?? 1 + Math.floor(this.random() * 65535);
    const ev = await this._gw({ ns: 'game', cmd: 'session', session: id, channel, fleet, login: true, anonymity, ask });
    this._onSession(ev, admission);
    this._admitWaiting();
    return this._sessionData();
  }

  // Switching to auto while login is open admits every waiting buzzer.
  _admitWaiting() {
    const s = this.session;
    if (!s || !s.login || s.admission !== 'auto') return;
    for (const mac of this.waiting.keys()) if (!this.admitting.has(mac)) this._admit(mac);
  }

  // session.set: changes the running session. login false closes the
  // login (and stops asking), ask true asks every player to choose name or
  // anonymous and opens the login for it; anonymity applies from the next
  // round on. Login, ask and anonymity go to the gateway in one line.
  // paused true pauses the session, hold names how the client's game is held.
  // shared lets several people share a buzzer: ask, and they set at the buzzer
  // how many they are until the next round starts, then on.
  async sessionSet(args = {}) {
    this._needSession();
    for (const k of Object.keys(args)) if (!SESSION_SET.includes(k)) throw bad(`session.set takes ${SESSION_SET.join(', ')}`);
    const { login, admission, anonymity, ask, review, paused, hold, shared } = args;
    for (const [k, v] of Object.entries({ login, ask, review, paused })) if (v !== undefined && typeof v !== 'boolean') throw bad(`${k} must be a boolean`);
    if (admission !== undefined && !ADMISSION.includes(admission)) throw bad('admission must be auto or manual');
    if (anonymity !== undefined && !ANONYMITY.includes(anonymity)) throw bad('anonymity must be hidden or secret');
    if (login === false && ask === true) throw bad('asking needs the login open');
    if (hold !== undefined && (!HOLDS.includes(hold) || hold === 'fixed')) throw bad(`hold must be one of ${HOLDS.filter((h) => h !== 'fixed').join(', ')}`);
    if (hold !== undefined && paused !== true) throw bad('hold goes with paused true');
    if (paused !== undefined && !this.features().includes('pause')) throw new ApiError('unsupported', `the gateway does not support pause (firmware ${this.status().firmware})`);
    if (shared !== undefined && !SHARED.includes(shared)) throw bad(`shared must be ${SHARED.slice(0, -1).join(', ')} or ${SHARED.at(-1)}`);
    if (shared !== undefined && !this.features().includes('share')) throw new ApiError('unsupported', `the gateway does not support shared buzzers (firmware ${this.status().firmware})`);
    const change = {};
    if (anonymity !== undefined) change.anonymity = anonymity;
    if (ask !== undefined) Object.assign(change, { ask }, ask ? { login: true } : {});
    if (login !== undefined) Object.assign(change, { login }, login ? {} : { ask: false });
    if (Object.keys(change).length) this._onSession(await this._gw(this._sessionCmd(change)));
    if (admission !== undefined && this.session.admission !== admission) {
      this.session.admission = admission;
      this._event('session.state', this._sessionData());
    }
    this._admitWaiting();
    if (review !== undefined) await this._review(review);
    if (shared !== undefined) await this._gw(shareCmd(shared));
    if (paused !== undefined) await this._pause(paused, hold ?? null);
    return this._sessionData();
  }

  async sessionEnd() {
    this._needSession();
    this.ending = true;
    try {
      await this._gw({ ns: 'game', cmd: 'end' }, { timeoutMs: 8000, retries: 0 });
    } finally {
      this.ending = false;
    }
    return this._sessionData();
  }

  async playerRelease({ player } = {}) {
    this._needSession();
    const p = this.players.get(player);
    if (!p) throw new ApiError('unknown_player', `no player ${player}`);
    needBuzzer(p);
    await this._gw({ ns: 'game', cmd: 'release', mac: p.mac });
    this.released.set(p.mac, this.clock.now());
    this._removePlayer(p.number);
    return {};
  }

  // Admits a waiting buzzer, with its stored number if free, else the
  // lowest free one, or with the number given.
  async playerAdmit({ buzzer, number } = {}) {
    this._needSession();
    if (!this.waiting.has(buzzer)) throw new ApiError('unknown_player', `no buzzer ${buzzer} waits to join`);
    if (number !== undefined) this._checkFree(number, buzzer);
    const n = number ?? this._numberFor(buzzer);
    if (n === null) throw bad('no number is free (1-999)');
    const ev = await this._admit(buzzer, n).catch((err) => {
      throw gatewayError(err);
    });
    return { number: ev.n };
  }

  // player.set: another free number (player.left for the old number and
  // player.joined for the new one come with it), then the avatar, then the
  // roles operator and kid.
  async playerSet(args = {}) {
    this._needSession();
    for (const k of Object.keys(args)) if (!['player', 'number', 'avatar', 'operator', 'kid'].includes(k)) throw bad('player.set takes player, number, avatar, operator and kid');
    if (['number', 'avatar', 'operator', 'kid'].every((k) => args[k] === undefined)) throw bad('player.set needs number, avatar, operator or kid');
    needBuzzer(this.players.get(args.player));
    const roles = args.operator !== undefined || args.kid !== undefined;
    if (roles) this._checkRole(this.players.get(args.player), args);
    let n = args.player;
    if (args.number !== undefined && args.number !== n) n = (await this._renumber(n, args.number)).number;
    if (args.avatar !== undefined) await this._avatar(n, args.avatar);
    if (roles) await this._role(this.players.get(n), args);
    const p = this.players.get(n);
    return { player: n, avatar: this.avatars.get(n) ?? null, operator: p?.operator === true, kid: p?.kid === true };
  }

  // The roles of a player for the session (owner, 2026-12-11, option B):
  // operator operates the application between rounds like the lead device,
  // kid tells the application that a child plays. Only a joined player who
  // plays visibly operates; the lead device operates anyway. The bridge
  // keeps both and tells every client; the buzzers know nothing of them.
  _checkRole(p, { player, operator, kid }) {
    if (!p) throw new ApiError('unknown_player', `no player ${player}`);
    if (operator !== undefined && typeof operator !== 'boolean') throw bad('operator must be true or false');
    if (kid !== undefined && typeof kid !== 'boolean') throw bad('kid must be true or false');
    if (operator && p.lead) throw bad('the lead device operates anyway');
    if (operator && !p.named) throw new ApiError('anonymous', `player ${player} plays anonymously and does not operate`, 'operator');
  }

  async _role(p, { operator, kid }) {
    // The gateway keeps the roles too: the hub shows them (#573).
    await this._gw({ ns: 'game', cmd: 'role', n: p.number, operator, kid });
    const changed = {};
    if (operator !== undefined && operator !== (p.operator === true)) changed.operator = p.operator = operator;
    if (kid !== undefined && kid !== (p.kid === true)) changed.kid = p.kid = kid;
    this._noteRole(p);
    if (Object.keys(changed).length) this._event('player.changed', { number: p.number, ...changed });
  }

  _noteRole(p) {
    if (p.operator || p.kid) this.roles.set(p.mac, { operator: p.operator === true, kid: p.kid === true });
    else this.roles.delete(p.mac);
  }

  async _renumber(player, number) {
    const p = this.players.get(player);
    if (!p) throw new ApiError('unknown_player', `no player ${player}`);
    this._checkFree(number, p.mac);
    const ev = await this._admit(p.mac, number).catch((err) => {
      throw gatewayError(err);
    });
    return { number: ev.n };
  }

  // The avatar of a player (1-250), null takes it away. The number need not
  // have joined yet: an application restores the avatars of a session this
  // way. Each avatar belongs to one player at most.
  async _avatar(player, avatar) {
    if (!isNumber(player)) throw bad('player must be 1-999');
    if (avatar !== null && (!isInt(avatar) || avatar < 1 || avatar > MAX_AVATAR)) throw bad('avatar must be 1-250 or null');
    const holder = avatar === null ? undefined : [...this.avatars].find(([n, a]) => a === avatar && n !== player);
    if (holder) throw new ApiError('taken', `player ${holder[0]} has avatar ${avatar}`, 'avatar');
    try {
      await this._gw({ ns: 'game', cmd: 'avatar', n: player, avatar: avatar ?? 0 });
    } catch (err) {
      if (err.code === 'bad_args' || err.field !== 'avatar') throw err;
      throw new ApiError('taken', 'another player has this avatar', 'avatar');
    }
    this._noteAvatar(player, avatar);
    const p = this.players.get(player);
    if (p && p.avatar !== avatar) {
      p.avatar = avatar;
      this._event('player.changed', { number: player, avatar });
    }
    return { player, avatar };
  }

  // The looks of avatars on the buzzers' LEDs: { "<avatar>": look | null }.
  // A look is { a, b, pattern, tempo }: colour a at both ends of the column,
  // b in its middle. null drops a look. The bridge keeps them and sends
  // them again to a gateway that restarted.
  async avatarLooks({ looks } = {}) {
    if (!looks || typeof looks !== 'object' || Array.isArray(looks)) throw bad('looks must be an object of avatar numbers');
    const next = new Map();
    for (const [k, l] of Object.entries(looks)) {
      const a = Number(k);
      if (!/^[1-9][0-9]*$/.test(k) || a > MAX_AVATAR) throw bad(`looks: ${k} is no avatar 1-250`);
      next.set(a, l === null ? null : lookOf(l, k));
    }
    for (const [a, l] of next) {
      if (l) this.looks.set(a, l);
      else this.looks.delete(a);
    }
    await this._sendLooks([...next.keys()]);
    return { looks: this.looks.size };
  }

  // Sends the looks of these avatars, as runs of neighbouring numbers of up
  // to LOOKS_PER_LINE; an avatar without a look goes as null.
  _sendLooks(avatars) {
    const sorted = [...new Set(avatars)].sort((x, y) => x - y);
    const lines = [];
    for (const a of sorted) {
      const last = lines.at(-1);
      const look = this.looks.get(a) ?? null;
      if (last && last.first + last.looks.length === a && last.looks.length < LOOKS_PER_LINE) last.looks.push(look);
      else lines.push({ ns: 'game', cmd: 'looks', first: a, looks: [look] });
    }
    return Promise.all(this.link.requestAll(lines).map((p) => p.catch((err) => Promise.reject(gatewayError(err)))));
  }

  // What the gateway says about the avatar of number n.
  _noteAvatar(n, avatar) {
    if (avatar === undefined) return;
    if (avatar) this.avatars.set(n, avatar);
    else this.avatars.delete(n);
  }

  _checkFree(number, mac) {
    if (!isInt(number) || number < 1 || number > 999) throw bad('number must be 1-999');
    if (this.shared !== 'off' && isPersonNumber(number)) throw bad('the numbers above 500 belong to the people at shared buzzers');
    const holder = this.players.get(number);
    if (holder && holder.mac !== mac) throw bad(`number ${number} is taken by another player`);
    for (const [m, n] of this.admitting) if (n === number && m !== mac) throw bad(`number ${number} is taken by a buzzer being admitted`);
  }

  async roundStart(args = {}) {
    this._needSession();
    const { fields, info } = buildRound(args);
    const id = this._newRoundId();
    const phase = fields.type === 'idle' ? null : args.announce ? 'announced' : 'open';
    const cmd = { ns: 'game', cmd: 'round', round: id, ...fields };
    if (phase) cmd.phase = phase;
    if (args.startInMs) cmd.openInMs = args.startInMs;
    if (info.scene) checkSceneRound(this, cmd, info.scene);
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
      votes: info.votes ?? null,
      input: info.input ?? null,
      hold: info.hold,
      allow: info.allow,
      scene: info.scene ?? null,
      pick: info.pick ?? null,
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
    if (prev && prev.id !== id) {
      this.corrections.keep(prev);
      this._event('round.state', { ...this._roundDataOf(prev), phase: 'ended' });
    }
    if (fields.type !== 'idle') this.scenes.ended();
    this._event('round.state', this._roundData());
    this._refreshMeets();
    return this._roundData();
  }

  // The gateway's `game round` with the whole state of round r, with changes.
  _roundCmd(r, change = {}) {
    const next = { phase: r.phase, correct: r.correct, winner: r.winner, verdict: r.verdict, ...change };
    const cmd = { ns: 'game', cmd: 'round', round: r.id, ...r.fields };
    if (r.type === 'idle') return cmd;
    cmd.phase = next.phase;
    if (next.correct) cmd.correct = next.correct;
    if (r.type === 'race' && next.winner) {
      cmd.winner = next.winner;
      cmd.verdict = next.verdict;
    }
    return cmd;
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
    if (types && !types.includes(r.preset === 'custom' ? r.type : r.scene ? sceneWorksLike(r.scene) : r.preset))
      throw new ApiError('bad_round', `not for a ${r.preset} round`);
    return r;
  }

  // Sends the running round again with changed fields.
  async _update(change, openInMs = 0) {
    const r = this.round;
    const next = { phase: r.phase, correct: r.correct, winner: r.winner, verdict: r.verdict, ...change };
    const cmd = this._roundCmd(r, next);
    if (openInMs) cmd.openInMs = openInMs;
    await this._gw(cmd);
    const phaseChanged = next.phase !== r.phase;
    Object.assign(r, next);
    this._event('round.state', this._roundData());
    if (phaseChanged && this._tallyType()) this._queueTally();
    return this._roundData();
  }

  // round.set: changes the running round, in this order: open (startInMs:
  // the shared start this long after the open), reveal (closes it), open
  // false, reveal null (takes the Auflösung back), winner (with verdict),
  // answering (with seconds), countdown.
  async roundSet(args = {}) {
    const r = this._needRound();
    for (const k of Object.keys(args)) if (!ROUND_SET.includes(k)) throw bad(`round.set takes ${ROUND_SET.join(', ')}`);
    if (!Object.keys(args).length) throw bad('round.set needs a field');
    const { open, startInMs, reveal, winner, verdict, answering, seconds, countdown } = args;
    if (open !== undefined && typeof open !== 'boolean') throw bad('open must be a boolean');
    if (startInMs !== undefined && open !== true) throw bad('startInMs goes with open true');
    if (verdict !== undefined && winner === undefined) throw bad('verdict goes with winner');
    if (seconds !== undefined && answering === undefined) throw bad('seconds goes with answering');
    if (open === true && r.phase !== 'announced') throw new ApiError('bad_phase', 'the round is not announced');
    if (open === true) await this._open(startInMs);
    if (reveal !== undefined && reveal !== null) await this._reveal(reveal);
    else if (open === false) await this._close();
    if (reveal === null) await this._unreveal();
    if (winner !== undefined) await this._winner(winner, verdict);
    if (answering !== undefined) await this._answering(answering, seconds);
    if (countdown !== undefined) await this._countdown(countdown);
    return this._roundData();
  }

  // startInMs: the shared start this long after the open.
  async _open(startInMs = 0) {
    const r = this._needRound();
    if (!isInt(startInMs) || startInMs < 0 || startInMs > 5000) throw bad('startInMs must be 0-5000');
    if (r.phase !== 'announced') throw new ApiError('bad_phase', 'the round is not announced');
    return this._update({ phase: 'open' }, startInMs);
  }

  async _close() {
    const r = this._needRound();
    if (r.phase === 'closed') return this._roundData();
    return this._update({ phase: 'closed' });
  }

  async _reveal(correct) {
    const r = this._needRound(['choice', 'scale']);
    return this._update({ phase: 'closed', correct: this._rightAnswer(r, correct) });
  }

  // The right answer of round r as the gateway takes it: the slot of a
  // choice, the step of a rainbow scale, or the list for a choice with
  // several right answers.
  _rightAnswer(r, correct) {
    if (Array.isArray(correct)) return this._rightList(r, correct);
    if (r.scene) return sceneCorrect(r.scene, correct);
    if (r.type === 'choice') return this._rightSlot(r, correct, 'correct must be one of the round\'s answers (1-5 or its key)');
    if (!r.scale?.rainbow || !isInt(correct) || correct < 1 || correct > 21) throw bad('correct goes with choice rounds and rainbow scales (1-21)');
    return correct;
  }

  _rightSlot(r, answer, otherwise) {
    const slot = typeof answer === 'string' ? ANSWER_KEYS.indexOf(answer) + 1 : answer;
    if (!isInt(slot) || slot < 1 || slot > 5 || (r.preset === 'choice' && !(r.answers ?? ANSWER_KEYS).includes(ANSWER_KEYS[slot - 1]))) throw bad(otherwise);
    return slot;
  }

  // Several right answers of a choice (owner, 2026-12-19, mehrere richtige):
  // every player still gave one answer, each right one counts. One answer
  // in the list is a plain reveal.
  _rightList(r, list) {
    if (r.type !== 'choice' || r.scene) throw bad('a list of right answers goes with choice rounds');
    const slots = [...new Set(list.map((a) => this._rightSlot(r, a, 'each right answer must be one of the round\'s answers (1-5 or its key)')))];
    if (!slots.length) throw bad('reveal needs at least one answer');
    slots.sort((x, y) => x - y);
    return slots.length === 1 ? slots[0] : slots;
  }

  // The Auflösung taken back (#589): the round stays closed, the buzzers
  // show their own answers again.
  async _unreveal() {
    const r = this._needRound(['choice', 'scale']);
    if (!r.correct) return this._roundData();
    return this._update({ correct: 0 });
  }

  async _winner(player, verdict = 'right') {
    const r = this._needRound(['buzz']);
    if (player !== null && (!isInt(player) || player < 1 || player > 9999)) throw bad('player must be a number or null');
    if (verdict !== 'right' && verdict !== 'wrong') throw bad('verdict must be right or wrong');
    const data = await this._update({ winner: player ?? 0, verdict });
    verdictsOf(r).rated(player, verdict);
    return data;
  }

  async _answering(player, seconds = 0) {
    const r = this._needRound(['buzz', 'raise']);
    if (player !== null && (!isInt(player) || player < 1 || player > 9999)) throw bad('player must be a number or null');
    if (!isInt(seconds) || seconds < 0 || seconds > 60) throw bad('seconds must be 0 or 1-60');
    await this._gw({ ns: 'game', cmd: 'answering', n: player ?? 0, ms: player !== null ? seconds * 1000 : 0 });
    r.answering = player ?? 0;
    this._event('round.state', this._roundData());
    return this._roundData();
  }

  async _countdown(seconds) {
    this._needRound(['choice', 'votes', 'scale']);
    if (!isInt(seconds) || seconds < 0 || seconds > 60) throw bad('seconds must be 0 or 1-60');
    await this._gw({ ns: 'game', cmd: 'countdown', ms: seconds * 1000 });
    return { seconds };
  }

  // The answer review on the devices (centre key held between rounds).
  async _review(on) {
    await this._gw({ ns: 'game', cmd: 'review', on });
    if (this.review === on) return;
    this.review = on;
    this._event('session.state', this._sessionData());
  }

  // The pause of the session: the round's clock stands still, no key
  // answers. Its `pause` line, the reply as well, sets the state (_onPause).
  async _pause(on, hold = null) {
    this.pauseHold = on ? hold : null;
    await this._gw({ ns: 'game', cmd: 'pause', on, ...(on && hold ? { hold: holdToGateway(hold) } : {}) });
  }

  // The pause started or ended: by a client, at the hub, by the lead device,
  // or by a new round.
  _onPause(ev) {
    if (ev.id !== undefined) this.pauseAgain = false;
    else if (this.pauseAgain) return;
    const on = ev.on === true;
    const by = on ? PAUSED_BY[ev.by] ?? null : null;
    if (!on) this.pauseHold = null;
    if (on === this.paused && by === this.pausedBy) return;
    this.paused = on;
    this.pausedBy = by;
    this._event('session.state', this._sessionData());
  }

  // Buzzer teilen went on, off or back to asking: by a client, at the hub, or
  // by the first round after asking. Off: every buzzer is one player again.
  _onShare(ev) {
    if (!SHARED.includes(ev.mode)) return;
    if (ev.id !== undefined) this.shareAgain = false;
    else if (this.shareAgain) return;
    if (ev.mode === this.shared) return;
    this.shared = ev.mode;
    this._event('session.state', this._sessionData());
    if (ev.mode === 'off') for (const p of [...this.players.values()]) if (p.person === 1) this._setPeople(p, 1);
  }

  // The players at the buzzer of player p, person 1 first.
  _atBuzzer(p) {
    const out = [];
    for (let k = 1; k <= p.people; k++) {
      const q = this.players.get(personNumber(p.device, k));
      if (q) out.push(q);
    }
    return out;
  }

  // The buzzers of the players of list, each once: what acts on a buzzer
  // (looks, sounds, direct mode) takes the people at it as one.
  buzzersOf(list) {
    return [...new Set(list.map((n) => this.players.get(n)?.device ?? n))];
  }

  // people (1-4) share the buzzer of player p (person 1): the persons 2-4
  // join and leave as players, with the buzzer's status and no role or
  // avatar of their own.
  _setPeople(p, people) {
    const had = p.people;
    if (people === had) return;
    for (let k = had; k > people; k--) {
      const number = personNumber(p.number, k);
      this._removePlayer(number);
      // The gateway drops their answers in the running round as well.
      if (this.round && this.round.phase !== 'closed') this.round.values.delete(number);
    }
    for (const q of [p, ...this._atBuzzer(p).filter((x) => x !== p)]) {
      if (q.people === people) continue;
      q.people = people;
      this._event('player.changed', { number: q.number, people });
    }
    for (let k = had + 1; k <= people; k++) {
      const number = personNumber(p.number, k);
      const q = { ...p, number, person: k, avatar: null, operator: false, kid: false };
      this.players.set(number, q);
      this._event('player.joined', this._playerData(q));
    }
    this._queueTally();
    if (this.breakout.roomOf(p.number) !== null) this.breakout._changed();
  }

  // ── Gateway events ───────────────────────────────────────────────────────
  // Every input goes out as one event `input`: its kind in `type`, who gave
  // it in `source` (a player's buzzer, the lead device, the device on the
  // cable).
  _event(name, data) {
    let ev = name;
    let d = data;
    if (INPUT_TYPES[name]) {
      const { lead, ...rest } = data;
      ev = 'input';
      d = { type: INPUT_TYPES[name], source: lead ? 'lead' : 'buzzer', ...rest };
    }
    this.emit('event', { ev, t: this.clock.now() - this.startedAt, data: this.breakout.tag(ev, d) });
  }

  _onHello(h) {
    const up = this.gatewayUptime;
    this.gatewayRestarted = !!up && up.mac === h.mac && isInt(h.uptimeMs) && h.uptimeMs < up.ms;
    this.gatewayUptime = isInt(h.uptimeMs) ? { mac: h.mac, ms: h.uptimeMs } : null;
    this.gatewayReady = false;
    this.stats = null;
    this.hubGroup = undefined;
    this.hubLocal = false; // the replay says it again
    this.hubLocalEnded = false;
    this.hubSettings.linkDown();
    this.hubFlow.linkDown();
    this.clock.clearTimeout(this.replayTimer);
    this.replayTimer = this.clock.setTimeout(() => this._replayDone(), REPLAY_WAIT_MS);
  }

  // The gateway's session state is known: it counts as connected.
  _replayDone() {
    this.clock.clearTimeout(this.replayTimer);
    this.replayTimer = null;
    this.gatewayRestarted = false;
    if (this.gatewayReady || !this.link.connected) return;
    this.gatewayReady = true;
    this._event('bridge.status', this.status());
    this.scenes.relink().then(() => this.direct.relink());
    this.hubSettings.relink();
    this.hubFlow.relink();
    if (this.looks.size) this._sendLooks([...this.looks.keys()]).catch(() => {});
  }

  _linkDown() {
    this.clock.clearTimeout(this.replayTimer);
    this.replayTimer = null;
    this.gatewayReady = false;
    this.stats = null;
    this.hubLocal = false;
    this.hubSettings.linkDown();
    this.hubFlow.linkDown();
  }

  _onGateway(ev) {
    if (ev.ns === 'link') {
      if (ev.ev === 'pong') {
        this.stats = statsOf(ev);
        if (this.gatewayUptime && isInt(ev.uptimeMs)) this.gatewayUptime.ms = ev.uptimeMs;
        const now = this.clock.now();
        if (this.gatewayReady && now - (this.statusAt ?? -Infinity) >= STATUS_EVERY_MS) {
          this.statusAt = now;
          this._event('bridge.status', this.status());
        }
      }
      // An error line that answers no command.
      else if (ev.ev === 'error' && ev.id === undefined) this._event('gateway.error', { code: ev.code ?? null, message: ev.msg ?? null, field: ev.field ?? null });
      return;
    }
    if (ev.ns === 'fleet') {
      if (ev.ev === 'status' && typeof ev.mac === 'string') {
        this.devices.onStatus(ev);
        if (isInt(ev.help) && ev.help > 0) this._onHelp({ mac: ev.mac, seq: ev.help });
      }
      if (ev.ev === 'info' && typeof ev.mac === 'string') this.devices.onInfo(ev);
      return;
    }
    if (ev.ns === 'mesh') {
      if (ev.ev === 'node' && ev.id === undefined && typeof ev.mac === 'string') this.devices.onMesh(ev);
      return;
    }
    if (ev.ns === 'hub') {
      if (ev.ev === 'group') this._onHubGroup(ev);
      // A value picked at the hub's screen; a reply has the command's id.
      if (ev.ev === 'setting' && ev.id === undefined) {
        const d = this.hubSettings.onPicked(ev);
        if (d) this._event('hub.action', { action: 'setting', done: false, ...d });
      }
      // A tap on the client's Ablauf.
      if (ev.ev === 'flow' && ev.id === undefined) {
        const d = this.hubFlow.onPicked(ev);
        if (d) this._event('hub.action', { action: 'flow', done: false, ...d });
      }
      return;
    }
    if (ev.ns === 'core') {
      // A change of the gateway's pairing; a reply belongs to network.pair.
      if (ev.ev === 'pair' && ev.id === undefined) this._event('network.pair', networkPairOf(ev));
      return;
    }
    if (ev.ns !== 'game') return;
    switch (ev.ev) {
      case 'session': {
        // An active reply belongs to the command that asked for it.
        if (ev.id !== undefined && ev.active) return;
        const replay = ev.id === undefined && this.replayTimer !== null;
        if (ev.id === undefined) this._onSessionLine(ev);
        else this._onSession(ev);
        if (replay) this._replayDone();
        return;
      }
      case 'join':
        return this._onJoin(ev);
      case 'admitted':
        return this._onAdmitted(ev);
      case 'device':
        return this._onDevice(ev);
      case 'state':
        return this._onState(ev);
      case 'value':
        return this._onValue(ev);
      case 'key':
        return this._onKey(ev);
      case 'pick':
        return this._onPick(ev);
      case 'answered':
        return this._onAnswered(ev);
      case 'tally':
        return this._onTally(ev);
      case 'teacher':
        return this._onTeacher(ev);
      case 'bye':
        return this._onBye(ev);
      case 'help':
        return this._onHelp(ev);
      case 'hub':
        return this._onHub(ev);
      case 'pause':
        return this._onPause(ev);
      case 'share':
        return this._onShare(ev);
      case 'live':
        return this._onLive(ev);
      case 'remote':
        // A key of the device on the cable: the presenter's remote.
        if (typeof ev.key === 'string') this._event('input', { type: 'key', source: 'gateway', key: keyFromGateway(ev.key) });
        return;
      case 'raw':
        return this.direct.onRaw(ev);
      case 'sensor':
        return this.direct.onSensor(ev);
      case 'timing':
        return this.direct.onTiming(ev);
      case 'tilt':
        return this.direct.onTilt(ev);
      case 'count':
        return this.direct.onCount(ev);
      default:
    }
  }

  // The gateway's session line. admission: the mode for it, else as before
  // (auto for a session the bridge did not know).
  _onSession(ev, admission) {
    const was = JSON.stringify(this._sessionData());
    const s = this.session;
    if (ev.active) {
      const same = s?.id === ev.session;
      if (s && !same) this._leaveSession();
      // A gateway without the field sends self-anonymous players' values
      // with their number: hidden is the honest name for that.
      this.session = {
        id: ev.session,
        channel: ev.channel,
        fleet: isInt(ev.fleet) ? ev.fleet : 0,
        login: !!ev.login,
        anonymity: ANONYMITY.includes(ev.anonymity) ? ev.anonymity : 'hidden',
        ask: ev.ask === true,
        admission: admission ?? (same ? s.admission : 'auto'),
        color: ROOM_COLORS.includes(ev.color) ? ev.color : null,
      };
    } else {
      this.session = null;
      this._leaveSession();
      this.direct.reset();
      this.scenes.ended();
    }
    if (JSON.stringify(this._sessionData()) !== was) this._event('session.state', this._sessionData());
  }

  // What belonged to the session before: its players, waiting buzzers,
  // round, review and pause.
  _leaveSession() {
    this.ending = false;
    this.review = false;
    this.paused = false;
    this.pausedBy = null;
    this.pauseHold = null;
    this.shared = 'off';
    this._dropBuzzers();
    this.avatars.clear();
    this.roles.clear();
    if (this.round) this._event('round.state', { ...this._roundData(), phase: 'ended' });
    this.round = null;
    this.corrections.clear();
    this.breakout.clear();
  }

  // A session line nobody asked for (the replay after a hello). The bridge
  // keeps the gateway in step with its own session.
  _onSessionLine(ev) {
    // The hub's own session (`local`): the bridge's session waits for its end.
    if (this.hubLocal) return;
    const after = this.hubLocalEnded;
    this.hubLocalEnded = false;
    const s = this.session;
    if (s && !this.ending) {
      // No session while the bridge has one: the gateway restarted, or the
      // hub's own session ended (no restart in bridge.status then).
      if (!ev.active) return this._resendAll(!after);
      if (ev.session === s.id && this.gatewayRestarted) {
        // A hub restarted and resumed the session: it gets the session
        // (the hub keeps it only for a client that still runs it), the
        // avatars and the review; the round follows from its state line.
        this.gatewayRestarted = false;
        return this._resendAll(true, { round: false });
      }
      if (ev.session === s.id) {
        // The room colour is the hub's: the bridge takes it as it comes.
        const color = ROOM_COLORS.includes(ev.color) ? ev.color : null;
        if (color !== s.color) {
          s.color = color;
          this._event('session.state', this._sessionData());
        }
        const anonymity = ANONYMITY.includes(ev.anonymity) ? ev.anonymity : 'hidden';
        const differs = !!ev.login !== s.login || ev.channel !== s.channel || (isInt(ev.fleet) ? ev.fleet : 0) !== s.fleet ||
          anonymity !== s.anonymity || (ev.ask === true) !== s.ask;
        if (differs) this.link.request(this._sessionCmd()).catch(() => {});
        return;
      }
    }
    this._onSession(ev);
  }

  // After a gateway restart: session and running round in one write, so the
  // gateway goes straight from no session to the running round; then the
  // review if it was on and the pause if it ran. round false: the round goes out with the gateway's
  // state line (_onState).
  _resendAll(restarted = true, { round = true } = {}) {
    const r = this.round && !this.round.adopted ? this.round : null;
    const commands = [this._sessionCmd()];
    // Shared buzzers before the round: the first one ends the asking.
    const share = this.shared !== 'off' && this.link.hello && gatewayFeatures(this.link.hello).includes('share');
    if (share) {
      this.shareAgain = true;
      commands.push(shareCmd(this.shared));
    }
    // The avatars before the round: a pick round sets each frame on its own.
    for (const [n, a] of this.avatars) commands.push({ ns: 'game', cmd: 'avatar', n, avatar: a });
    for (const p of this.players.values()) if (p.operator || p.kid) commands.push({ ns: 'game', cmd: 'role', n: p.number, operator: p.operator === true, kid: p.kid === true });
    if (r && round) commands.push(this._roundCmd(r));
    const sent = this.link.requestAll(commands);
    for (const p of sent) p.catch(() => {});
    if (share) {
      sent[1].catch(() => {
        this.shareAgain = false;
        this._onShare({ mode: 'off' });
      });
    } else this._onShare({ mode: 'off' });
    if (this.review) this.link.request({ ns: 'game', cmd: 'review', on: true }).catch(() => {});
    if (this.paused) {
      this.pauseAgain = true;
      this._pause(true, this.pauseHold).catch(() => {
        this.pauseAgain = false;
        this._onPause({ on: false });
      });
    }
    if (restarted) this._event('bridge.status', { ...this.status(), restarted: { round: r ? r.id : null } });
  }

  // Every player leaves; nobody waits any more.
  _dropBuzzers() {
    for (const n of [...this.players.keys()]) this._removePlayer(n, { keepRoom: true });
    this.admitting.clear();
    this.buzzers.clear();
    for (const mac of this.waiting.keys()) this.devices.onAdmitted(mac);
    this.waiting.clear();
    this.released.clear();
  }

  // Admits, at any time, a buzzer that is a player of this session, one that
  // restarted and lost its admission (rejoin), and the lead device. While
  // login is open it admits every other buzzer (admission auto) or lets it
  // wait (manual).
  _onJoin(ev) {
    const mac = ev.mac;
    if (!this.session || typeof mac !== 'string' || this._justReleased(mac)) return;
    const data = this._statusData(ev, this._knownData(mac));
    const stored = isNumber(ev.n) ? ev.n : null;
    this.buzzers.set(mac, { stored, data });
    const known = this.macs.get(mac);
    if (known !== undefined) this._heard(this.players.get(known));
    // A buzzer that joins counts its key presses from 1 again.
    for (const r of [this.round, this.prevRound]) for (const n of [known, stored]) if (n !== undefined && n !== null) r?.kseq?.delete(n);
    if (ev.pressed === true) this._event('input', { type: 'press', source: 'buzzer', buzzer: mac, player: known ?? null });
    if (this.admitting.has(mac) || this.ending) return;
    const s = this.session;
    // `hub`: the hub's own menu took the buzzer into the session.
    if (known !== undefined || ev.rejoin === true || ev.hub === true || data.lead || (s.login && s.admission === 'auto')) {
      this._admit(mac);
    } else if (s.login && !this.waiting.has(mac)) {
      const waiting = { buzzer: mac, number: stored, lead: data.lead, battery: data.battery, charging: data.charging, firmware: data.firmware };
      this.waiting.set(mac, waiting);
      this.devices.onWaiting(waiting);
    }
  }

  // Sends `game admit`; the number: the one given, else its own, else its
  // stored one, else the lowest free one (null: none is free). Resolves with
  // the gateway's `admitted`.
  _admit(mac, number) {
    const n = number ?? this._numberFor(mac);
    if (n === null) return null;
    this.admitting.set(mac, n);
    const req = this.link.request({ ns: 'game', cmd: 'admit', mac, n }, { timeoutMs: 7000, retries: 0 });
    req.catch(() => {}).finally(() => {
      if (this.admitting.get(mac) === n) this.admitting.delete(mac);
    });
    return req;
  }

  _numberFor(mac) {
    const used = new Set();
    for (const [m, n] of this.macs) if (m !== mac) used.add(n);
    for (const [m, n] of this.admitting) if (m !== mac) used.add(n);
    const free = (n) => !used.has(n) && !(this.shared !== 'off' && isPersonNumber(n));
    for (const want of [this.macs.get(mac), this.buzzers.get(mac)?.stored]) if (want && free(want)) return want;
    for (let n = 1; n <= 999; n++) if (free(n)) return n;
    return null;
  }

  _justReleased(mac) {
    const at = this.released.get(mac);
    return at !== undefined && this.clock.now() - at < RELEASE_GRACE_MS;
  }

  // A player counts as joined on `admitted` or its first `device` line,
  // whichever comes first.
  _onAdmitted(ev) {
    if (this.admitting.get(ev.mac) === ev.n) this.admitting.delete(ev.mac);
    if (!this.session || typeof ev.mac !== 'string' || !isNumber(ev.n) || this._justReleased(ev.mac)) return;
    const known = this.macs.get(ev.mac);
    const data = known !== undefined ? this._statusOf(this.players.get(known)) : this.buzzers.get(ev.mac)?.data;
    if (data) this._seat(ev.mac, ev.n, data);
  }

  _onDevice(ev) {
    if (!this.session || !isNumber(ev.n) || typeof ev.mac !== 'string' || this._justReleased(ev.mac)) return;
    const data = this._statusData(ev, this._knownData(ev.mac));
    // The device line names the roles (#573): the hub may have set them.
    Object.assign(data, { operator: ev.operator === true, kid: ev.kid === true });
    this._seat(ev.mac, ev.n, data);
    // people: said while buzzers are shared, 1 = nobody else at this one.
    if (this.shared !== 'off' && isInt(ev.people) && ev.people >= 1 && ev.people <= MAX_PEOPLE && !data.lead && canShare(ev.n)) this._setPeople(this.players.get(ev.n), ev.people);
    else if (data.lead) this._setPeople(this.players.get(ev.n), 1);
  }

  // The status the bridge has of a buzzer: as a player, else from its join line.
  _knownData(mac) {
    const known = this.macs.get(mac);
    if (known !== undefined) return this._statusOf(this.players.get(known));
    return this.buzzers.get(mac)?.data ?? null;
  }

  // What a join or device line says about a buzzer. A line without `lage`
  // keeps the orientation.
  _statusData(ev, prev = null) {
    return {
      named: ev.named !== false,
      chosen: ev.chosen === true,
      lead: ev.teacher === true,
      battery: isInt(ev.bat) ? ev.bat : null,
      charging: !!ev.chg,
      rssi: isInt(ev.rssi) ? ev.rssi : null,
      orientation: ev.lage !== undefined ? orientationFromGateway(ev.lage) : (prev?.orientation ?? null),
      // A device line without `rest`: the device does not report it.
      rest: ev.ev === 'device' ? restFromGateway(ev.rest) : (prev?.rest ?? null),
      mapping: ev.belegung !== undefined ? orientationFromGateway(ev.belegung) : (prev?.mapping ?? null),
      firmware: ev.fw ?? null,
      // Version, board and capabilities (`hw` bits).
      version: typeof ev.ver === 'string' ? ev.ver : (prev?.version ?? null),
      board: typeof ev.board === 'string' ? ev.board : (prev?.board ?? null),
      caps: isInt(ev.hw) && ev.hw >= 0 ? capsFromMask(ev.hw) : (prev?.caps ?? []),
      // A device line names the avatar while the player has one; a join
      // line keeps what the bridge knows (undefined: the number's, _seat).
      avatar: ev.ev === 'device' ? (isInt(ev.avatar) && ev.avatar > 0 ? ev.avatar : null) : prev?.avatar,
    };
  }

  _statusOf(p) {
    return Object.fromEntries(STATUS_FIELDS.map((k) => [k, p[k]]));
  }

  // Buzzer mac plays as number n: joins, moves from another number, or
  // reports changed data.
  _seat(mac, n, data) {
    if (data.avatar === undefined) data = { ...data, avatar: this.avatars.get(n) ?? null };
    for (const [m, num] of this.macs) if (num === n && m !== mac) this._removePlayer(n);
    const prevNumber = this.macs.get(mac);
    if (prevNumber !== undefined && prevNumber !== n) {
      this._removePlayer(prevNumber, { keepRoom: true });
      this.breakout.renumber(prevNumber, n);
    }
    const p = this.players.get(n);
    if (!p) {
      this._noteAvatar(n, data.avatar);
      const role = data.operator !== undefined ? data : this.roles.get(mac);
      const player = { number: n, mac, device: n, person: 1, people: 1, ...data, online: true, lastSeen: this.clock.now(), operator: !!role?.operator && data.named && !data.lead, kid: !!role?.kid };
      this._noteRole(player);
      player.meets = this._meets(player);
      this.players.set(n, player);
      this.macs.set(mac, n);
      if (this.waiting.delete(mac)) this.devices.onAdmitted(mac);
      this._event('player.joined', this._playerData(player));
      this._armOnline();
      return;
    }
    this._noteAvatar(n, data.avatar);
    const changed = {};
    const same = (a, b) => (Array.isArray(a) && Array.isArray(b) ? a.join() === b.join() : a === b);
    for (const [k, v] of Object.entries(data)) if (!same(p[k], v)) changed[k] = v;
    Object.assign(p, data);
    // A player who turns anonymous or becomes the lead device stops operating.
    if (p.operator && (!p.named || p.lead)) changed.operator = p.operator = false;
    if (changed.operator !== undefined || changed.kid !== undefined) this._noteRole(p);
    const meets = this._meets(p);
    if (meets !== p.meets) changed.meets = p.meets = meets;
    if (Object.keys(changed).length) this._event('player.changed', { number: n, ...changed });
    for (const q of this._atBuzzer(p)) if (q !== p) this._personStatus(q, p, changed);
    this._heard(p);
    this.direct.check(n);
  }

  // What changed at buzzer p, for person q (2-4) at it.
  _personStatus(q, p, changed) {
    const out = {};
    for (const k of Object.keys(changed)) if (!['avatar', 'operator', 'kid'].includes(k)) out[k] = q[k] = p[k];
    if (Object.keys(out).length) this._event('player.changed', { number: q.number, ...out });
  }

  // A line of player p came in: online, and the check for going offline.
  // People who share a buzzer are heard together.
  _heard(p) {
    if (!p) return;
    for (const q of this._atBuzzer(p)) {
      q.lastSeen = this.clock.now();
      if (!q.online) {
        q.online = true;
        this._event('player.changed', { number: q.number, online: true });
      }
    }
    this._armOnline();
  }

  // One timer for the next player to go offline.
  _armOnline() {
    if (this.onlineTimer !== null) return;
    let next = Infinity;
    for (const p of this.players.values()) if (p.online) next = Math.min(next, p.lastSeen + ONLINE_MS);
    if (next === Infinity) return;
    this.onlineTimer = this.clock.setTimeout(() => {
      this.onlineTimer = null;
      const now = this.clock.now();
      for (const p of this.players.values()) {
        if (!p.online || now - p.lastSeen < ONLINE_MS) continue;
        p.online = false;
        this._event('player.changed', { number: p.number, online: false });
      }
      this._armOnline();
    }, Math.max(0, next - this.clock.now()));
    // Never keeps a Node process alive.
    this.onlineTimer?.unref?.();
  }

  // A buzzer's help key (owner, 2026-12-15): each running number once, from
  // the session (`game help`) or from its status outside one.
  _onHelp(ev) {
    if (typeof ev.mac !== 'string' || !isInt(ev.seq) || ev.seq < 1 || ev.seq > 255) return;
    if (this.helpSeen.get(ev.mac) === ev.seq) return;
    this.helpSeen.set(ev.mac, ev.seq);
    this._event('input.help', { buzzer: ev.mac, player: this.macs.get(ev.mac) ?? null, seq: ev.seq });
  }

  // A player said goodbye at its buzzer (firmware from 2026-12-10). Switched
  // off: offline at once; it keeps its number and comes back by itself when
  // switched on. Left with the leave combination: gone.
  _onBye(ev) {
    if (!this.session || !isNumber(ev.n)) return;
    const p = this.players.get(ev.n);
    if (!p || (typeof ev.mac === 'string' && ev.mac !== p.mac)) return;
    if (ev.off !== true) return this._removePlayer(p.number);
    if (!p.online) return;
    for (const q of this._atBuzzer(p)) {
      q.online = false;
      this._event('player.changed', { number: q.number, online: false });
    }
  }

  // keepRoom: the plan keeps the number (renumber takes it along, the
  // session end clears the plan with its rooms as they were).
  _removePlayer(n, { keepRoom = false } = {}) {
    const p = this.players.get(n);
    if (!p) return;
    this.players.delete(n);
    if (p.person === 1) {
      for (let k = p.people; k > 1; k--) this._removePlayer(personNumber(n, k), { keepRoom });
      this.macs.delete(p.mac);
      this.avatars.delete(n);
      if (!keepRoom) this.roles.delete(p.mac);
    }
    this._event('player.left', { number: n });
    if (!keepRoom) this.breakout.leave(n);
    this.direct.check(n);
  }

  _onState(ev) {
    const r = this.round;
    // A reply to the bridge's own command: the command keeps the round.
    if (ev.id !== undefined || !this.session || this.ending) return;
    if (r && !r.adopted) {
      // The gateway names another round, or another phase: it gets the
      // running round again.
      if (ev.round !== r.id || (r.type !== 'idle' && ev.phase !== r.phase)) this.link.request(this._roundCmd(r)).catch(() => {});
      return;
    }
    if (ev.type === 'idle') return;
    if (!r || r.id !== ev.round) {
      // A round the bridge did not start (gateway replay after a restart).
      if (r) this.corrections.keep(r);
      this.round = {
        id: ev.round, preset: PRESET_OF_TYPE[ev.type] ?? 'custom', type: ev.type, phase: ev.phase, fields: {}, answers: null,
        scale: null, correct: 0, winner: 0, verdict: 'right', answering: 0, values: new Map(), buzzed: new Set(),
        summed: { scope: null, answered: 0, counts: {} }, adopted: true,
      };
      this._event('round.state', this._roundData());
      this._refreshMeets();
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
    this._heard(this.players.get(ev.n));
    const r = this._roundOf(ev.round);
    if (!r || !isInt(ev.n)) return;
    const player = ev.n;
    const anon = ev.anon === true;
    // The lead device plays to show the round and counts nowhere: its value
    // lines carry `teacher`, under a pseudonym (race, letgo) only `arr` 0.
    const lead = ev.teacher === true || this.players.get(player)?.lead === true || (anon && ev.arr === 0);
    const values = lead ? (r.leadValues ??= new Map()) : r.values;
    const prev = values.get(player);
    // A votes round: the votes per answer (up, right, down, left) in place
    // of v, null once taken back.
    const v = r.type === 'votes' ? votesOf(ev.votes) : ev.v;
    if (prev && sameValue(prev.v, v) && prev.vseq === ev.vseq && prev.late === !!ev.late && prev.answer === !!ev.answer) return;
    values.set(player, { v, vseq: ev.vseq, late: !!ev.late, answer: !!ev.answer, hidden: ev.hidden === true });
    const base = { round: r.id, player, ...(anon ? { anonymous: true } : {}), ...(ev.hidden === true ? { hidden: true } : {}), ...(lead ? { lead: true } : {}), ms: ev.t, late: !!ev.late };
    if (ev.lage && !anon) base.orientation = orientationFromGateway(ev.lage);
    if (r.preset === 'raise') {
      // Melden: a hand up takes the end of the line (rank), a hand down
      // (center key held, or called on) is a release.
      if (lead) return;
      if (ev.v !== null && isInt(ev.arr) && ev.arr > 0) this._event('input.raise', { ...base, rank: ev.arr });
      else if (ev.v === null && prev && prev.v !== null) this._event('input.release', { round: r.id, player });
      return;
    }
    if (r.type === 'race') {
      if (lead) {
        if (ev.v !== null && !ev.answer) this._event('input.buzz', { ...base, rank: null });
      } else if (ev.answer) {
        this._event('input.answer', { ...base, answer: ev.v, key: ANSWER_KEYS[ev.v - 1] ?? null });
      } else if (ev.v !== null && !r.buzzed.has(player)) {
        r.buzzed.add(player);
        this._event('input.buzz', { ...base, rank: ev.arr });
      }
      return;
    }
    if (r.type === 'letgo') {
      if (HOLD_STATES[ev.v]) this._event('input.hold', { ...base, state: HOLD_STATES[ev.v], rank: lead ? null : ev.arr });
      return;
    }
    if (v === null) {
      if (prev && prev.v !== null) this._event('input.release', { round: r.id, player, ...(ev.hidden === true ? { hidden: true } : {}), ...(lead ? { lead: true } : {}) });
    } else if (r.type === 'votes') {
      this._event('input.votes', { ...base, votes: [...v] });
    } else if (r.type === 'choice') {
      this._event('input.choice', { ...base, answer: ev.v, key: r.preset === 'choice' ? ANSWER_KEYS[ev.v - 1] : this._keyOfValue(r, ev.v) });
    } else {
      this._event('input.value', { ...base, value: ev.v });
    }
    if (!lead) this._queueTally(r);
  }

  _keyOfValue(r, v) {
    const values = r.input?.values;
    if (!values) return null;
    for (const [k, x] of Object.entries(values)) if (x === v) return k;
    return null;
  }

  // A pick round: where a player's frame stands and the avatar it has.
  _onPick(ev) {
    const p = this.players.get(ev.n);
    this._heard(p);
    const r = this._roundOf(ev.round);
    if (!r || !isNumber(ev.n) || !isInt(ev.at)) return;
    const avatar = isInt(ev.avatar) && ev.avatar > 0 ? ev.avatar : null;
    this._event('input.pick', { round: r.id, player: ev.n, at: ev.at, avatar, ...(markOf(ev.mark) ? { mark: markOf(ev.mark) } : {}) });
    this._noteAvatar(ev.n, avatar);
    if (p && p.avatar !== avatar) {
      p.avatar = avatar;
      this._event('player.changed', { number: ev.n, avatar });
    }
  }

  _onKey(ev) {
    this._heard(this.players.get(ev.n));
    const r = this._roundOf(ev.round);
    if (!r || !isInt(ev.n)) return;
    // Each press once: a kseq that is not 1-127 ahead of the last one of
    // this player in this round is a repeat (docs/usb-link.md, move rounds).
    if (isInt(ev.kseq)) {
      r.kseq ??= new Map();
      const last = r.kseq.get(ev.n);
      if (last !== undefined && !seq8Newer(ev.kseq, last)) return;
      r.kseq.set(ev.n, ev.kseq);
    }
    if (r.scene?.kind === 'action') return this._event('input.action', actionEvent(r, ev, keyFromGateway(ev.key)));
    this._event('input.key', {
      round: r.id,
      player: ev.n,
      ...(ev.anon === true ? { anonymous: true } : {}),
      ...(ev.hidden === true ? { hidden: true } : {}),
      ...(ev.teacher === true || this.players.get(ev.n)?.lead === true ? { lead: true } : {}),
      key: keyFromGateway(ev.key),
      ...(ev.lage ? { orientation: orientationFromGateway(ev.lage) } : {}),
      ...(markOf(ev.mark) ? { mark: markOf(ev.mark) } : {}),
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
    return r?.type === 'choice' || r?.type === 'votes' || r?.type === 'scale';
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
  // A votes round counts votes per answer (1 up, 2 right, 3 down, 4 left),
  // answered the players with at least one vote, cast every vote counted.
  _tallyData(r = this.round) {
    const counts = {};
    let answered = 0;
    let hidden = 0;
    const closed = r.phase === 'closed';
    const spread = r.type === 'votes';
    for (const [player, x] of r.values) {
      if (player > 999 || x.v === null || x.late) continue;
      answered++;
      if (x.hidden) hidden++;
      if (x.hidden && !closed) continue;
      if (spread) x.v.forEach((n, i) => n > 0 && (counts[i + 1] = (counts[i + 1] ?? 0) + n));
      else counts[x.v] = (counts[x.v] ?? 0) + 1;
    }
    if (closed) for (const [v, c] of Object.entries(r.summed.counts)) if (c > 0) counts[v] = (counts[v] ?? 0) + c;
    answered += r.summed.answered;
    return {
      round: r.id,
      answered,
      players: this._playerCount(r),
      counts,
      ...(spread ? { cast: Object.values(counts).reduce((a, b) => a + b, 0) } : {}),
      complete: closed,
      // counts: once closed, the answers that reached the bridge only as sums.
      anonymous: r.summed.scope
        ? { scope: r.summed.scope === 'self' ? 'players' : 'round', answered: r.summed.answered, counts: closed ? summedCounts(r) : null }
        : hidden
          ? { scope: 'players', answered: hidden, counts: closed ? {} : null }
          : null,
      ...(this.breakout.active() ? { rooms: this.breakout.tallies(r, closed) } : {}),
    };
  }

  _onTeacher(ev) {
    this._heard(this.players.get(ev.n));
    this._event('input', { type: 'action', source: 'lead', player: ev.n, key: keyFromGateway(ev.key), hold: !!ev.hold });
  }

  // The hub runs a session started at the hub (true) or that session ended
  // (false). Meanwhile the gateway refuses game commands (`hub_local`) and
  // sends no game lines; after the end its session line (inactive) makes
  // the bridge send its own session and round again.
  _onHubLocal(on) {
    if (this.hubLocal === on) return;
    this.hubLocal = on;
    this.hubLocalEnded = !on;
    if (this.gatewayReady) this._event('bridge.status', this.status());
    if (on) return;
    this.hubSettings.relink();
    this.hubFlow.relink();
  }

  // The hub did something itself from its own menu (`did`), or wishes the
  // next or previous step of the client (`do`). `did` comes before the
  // session or state line it causes; the bridge takes the new state so it
  // keeps the gateway's round. A `did` for another round is dropped.
  _onHub(ev) {
    if (typeof ev.local === 'boolean') return this._onHubLocal(ev.local);
    if (!this.session || this.ending) return;
    if (ev.do === 'next' || ev.do === 'back') {
      this._event('hub.action', { action: ev.do, done: false });
      return;
    }
    const r = ev.round === undefined ? null : this._roundOf(ev.round);
    const out = { action: ev.did, done: true };
    // The state the hub changed: taken now, its events after hub.action.
    let then = () => {};
    switch (ev.did) {
      case 'close':
        if (!r) return;
        then = this._hubPhase(r, 'closed');
        out.round = r.id;
        break;
      case 'correct':
        // null: the hub took the Auflösung back.
        if (!r || !(ev.correct === null || isInt(ev.correct) || (Array.isArray(ev.correct) && ev.correct.length && ev.correct.every(isInt)))) return;
        r.correct = ev.correct ?? 0;
        then = this._hubPhase(r, 'closed', true);
        Object.assign(out, { round: r.id, correct: ev.correct });
        break;
      case 'verdict':
        // null: the hub took the verdict on this player back (n 0: all).
        if (!r || r.type !== 'race' || !isInt(ev.n) || (ev.verdict !== 'right' && ev.verdict !== 'wrong' && ev.verdict !== null)) return;
        if (ev.n) verdictsOf(r).set(ev.n, ev.verdict);
        else verdictsOf(r).rated(null);
        Object.assign(r, r.verdicts.result());
        then = this._hubPhase(r, r.phase, true);
        Object.assign(out, { round: r.id, player: ev.n || null, verdict: ev.verdict });
        break;
      case 'corrected':
        this.corrections.onHub(ev);
        return;
      case 'release': {
        const n = this.macs.get(ev.mac) ?? (isInt(ev.n) ? ev.n : undefined);
        const p = n === undefined ? null : this.players.get(n);
        if (!p) return;
        this.released.set(p.mac, this.clock.now());
        then = () => this._removePlayer(p.number);
        Object.assign(out, { player: p.number, buzzer: p.mac });
        break;
      }
      case 'login':
        if (typeof ev.on !== 'boolean') return;
        then = this._hubSession({ login: ev.on });
        out.on = ev.on;
        break;
      case 'ask':
        if (typeof ev.on !== 'boolean') return;
        // Asking opens login on the hub.
        then = this._hubSession(ev.on ? { ask: true, login: true } : { ask: false });
        out.on = ev.on;
        break;
      case 'mode':
        if (ev.anonymity !== 'hidden' && ev.anonymity !== 'secret') return;
        then = this._hubSession({ anonymity: ev.anonymity });
        out.anonymity = ev.anonymity;
        break;
      case 'end':
        // The hub names the session it ended (firmware from 2026-12-08) and
        // says it again after every hello: another session's end is not this one's.
        if (isInt(ev.session) && ev.session !== this.session.id) return;
        // The session line without a session follows: the session ends. After
        // a hello it may come only once the hub's own session is over: the
        // bridge ends it now.
        this.ending = true;
        if (this.replayTimer !== null || this.hubLocal) {
          then = () => {
            this.session = null;
            this._leaveSession();
            this.direct.reset();
            this.scenes.ended();
            this._event('session.state', this._sessionData());
          };
        }
        break;
      case 'call':
        // Melden at the hub: a player called on, null for nobody.
        if (!r || r.preset !== 'raise' || !isInt(ev.n)) return;
        r.answering = ev.n;
        then = () => this._event('round.state', this._roundData());
        Object.assign(out, { round: r.id, player: ev.n || null });
        break;
      case 'start': {
        const type = { choice: 'choice', votes: 'votes', buzz: 'race', raise: 'race', scale: 'scale' }[ev.preset];
        if (!type || !isInt(ev.round)) return;
        const votes = type === 'votes' && isInt(ev.votes) && ev.votes >= VOTES_MIN && ev.votes <= VOTES_MAX ? ev.votes : null;
        if (type === 'votes' && !votes) return;
        let answers;
        try {
          answers = ev.preset === 'choice' ? answerKeys(ev.answers) : type === 'votes' ? voteKeys(ev.answers) : null;
        } catch {
          return;
        }
        if (this.round && this.round.id !== ev.round) {
          this.prevRound = this.round;
          this.corrections.keep(this.round);
        }
        // The hub's templates: choice 2 (up, down), 3, 4; votes; buzz; scale
        // (1-10 from a hub that names no range).
        this.round = {
          id: ev.round, preset: ev.preset, type, phase: 'open', fields: ev.anonymous === true ? { anonymous: true } : {}, answers, votes,
          scale: ev.preset === 'scale' ? { min: ev.min ?? 1, max: ev.max ?? 10, colors: null, show: 'mark', gaps: false, rainbow: false, start: null } : null,
          correct: 0, winner: 0, verdict: 'right', answering: 0, values: new Map(), buzzed: new Set(),
          summed: { scope: null, answered: 0, counts: {} }, adopted: true, hub: true,
        };
        then = () => {
          this._event('round.state', this._roundData());
          this._refreshMeets();
        };
        Object.assign(out, {
          round: ev.round,
          preset: ev.preset,
          ...(answers ? { answers } : {}),
          ...(votes ? { votes } : {}),
          ...(type === 'scale' && isInt(ev.min) && isInt(ev.max) ? { min: ev.min, max: ev.max } : {}),
          ...(ev.anonymous === true ? { anonymous: true } : {}),
          ...(ev.multi === true && answers ? { multi: true } : {}),
          ...(isInt(ev.seconds) && ev.seconds > 0 ? { seconds: ev.seconds } : {}),
        });
        break;
      }
      default:
        return;
    }
    this._event('hub.action', out);
    then();
  }

  // The group picked at the hub: after its hello and whenever it changes.
  _onHubGroup(ev) {
    const name = typeof ev.name === 'string' ? ev.name : null;
    if (name === this.hubGroup) return;
    this.hubGroup = name;
    if (this.gatewayReady) this._event('bridge.status', this.status());
  }

  // The session as the hub changed it, before its session line arrives.
  // Returns what sends session.state, if it changed.
  _hubSession(fields) {
    const was = JSON.stringify(this._sessionData());
    Object.assign(this.session, fields);
    if (JSON.stringify(this._sessionData()) === was) return () => {};
    return () => this._event('session.state', this._sessionData());
  }

  // A round the hub changed: its new phase. Returns what sends round.state
  // for the running round.
  _hubPhase(r, phase, changed = false) {
    if (r.phase === phase && !changed) return () => {};
    r.phase = phase;
    return () => {
      if (r === this.round) this._event('round.state', this._roundData());
    };
  }

  _onLive(ev) {
    this._heard(this.players.get(ev.n));
    this._event('player.changed', {
      number: ev.n,
      live: {
        keys: Array.isArray(ev.keys) ? ev.keys.map(keyFromGateway) : [],
        orientation: orientationFromGateway(ev.lage) ?? 'upright',
        held: orientationFromGateway(ev.pose),
      },
    });
  }
}

const shareCmd = (mode) => ({ ns: 'game', cmd: 'share', mode });

// Number, roles, avatar and the way out belong to the buzzer, which goes by
// its person 1.
function needBuzzer(p) {
  if (p && p.person > 1) throw bad(`player ${p.number} is person ${p.person} at buzzer ${p.device}: name player ${p.device}`);
}

// A look of show with looks in the gateway's form.
function lookOf(l, k) {
  if (!l || typeof l !== 'object' || Array.isArray(l)) throw bad(`looks.${k} must be an object { a, b, pattern, tempo } or null`);
  for (const f of Object.keys(l)) if (!['a', 'b', 'pattern', 'tempo'].includes(f)) throw bad(`looks.${k}: unknown field ${f}`);
  if (!HEX.test(l.a) || !HEX.test(l.b)) throw bad(`looks.${k}: a and b must be colours #rrggbb`);
  if (!LOOK_PATTERNS.includes(l.pattern)) throw bad(`looks.${k}: pattern must be one of ${LOOK_PATTERNS.join(', ')}`);
  if (l.tempo !== undefined && !LOOK_TEMPOS.includes(l.tempo)) throw bad(`looks.${k}: tempo must be one of ${LOOK_TEMPOS.join(', ')}`);
  return { a: l.a.toLowerCase(), b: l.b.toLowerCase(), pattern: l.pattern, tempo: l.tempo ?? 'medium' };
}
