// Corrections of the session's earlier rounds (docs/glossary.md,
// "Corrections"): their right answers, the verdicts of a buzz round and
// whether a round counts. The bridge keeps the rounds that are over, passes a
// correction on to a hub that keeps the rounds too (gateway feature
// `corrections`), and tells every client in `round.corrected`.
import { ApiError, bad } from './errors.js';
import { needGateway, request } from './fleet.js';

const ROUNDS_KEPT = 64;
const HUB_SOURCES = ['hub', 'teacher', 'tutor'];
const isInt = (v) => Number.isInteger(v);
const isBuzz = (r) => r.type === 'race' && r.preset !== 'raise';

// The verdicts of a buzz round in the order they were given, as the hub
// keeps them: one player wins it, a new winner's place was open before.
export class Verdicts {
  constructor(list = []) {
    this.list = list; // { player, verdict }
  }

  set(player, verdict) {
    this.list = this.list.filter((v) => v.player !== player && !(verdict === 'right' && v.verdict === 'right'));
    if (verdict) this.list.push({ player, verdict });
  }

  // The round as round.set winner rates it: null rates nobody.
  rated(player, verdict) {
    if (!player) this.list = [];
    else {
      this.set(player, verdict);
      if (verdict === 'wrong') this.list = this.list.filter((v) => v.verdict === 'wrong');
    }
  }

  of(player) {
    return this.list.find((v) => v.player === player)?.verdict ?? null;
  }

  // The winner and verdict of the round: who is right, else the last one
  // rated wrong.
  result() {
    const v = this.list.find((x) => x.verdict === 'right') ?? this.list.at(-1);
    return { winner: v?.player ?? 0, verdict: v?.verdict ?? 'right' };
  }

  toJSON() {
    return this.list.map((v) => ({ ...v }));
  }
}

export const verdictsOf = (r) => (r.verdicts ??= new Verdicts());

export class Corrections {
  constructor(core) {
    this.core = core;
    this.rounds = new Map(); // round id -> round, oldest first
  }

  clear() {
    this.rounds.clear();
  }

  // Round r is over: from now on it is an earlier one.
  keep(r) {
    if (!r || r.type === 'idle') return;
    this.rounds.delete(r.id);
    this.rounds.set(r.id, r);
    if (this.rounds.size > ROUNDS_KEPT) this.rounds.delete(this.rounds.keys().next().value);
  }

  // round.correct: the right answers of an earlier choice or rainbow scale
  // (null: none), or with player the verdict on one player of a buzz round.
  async correct(args = {}, source = 'api') {
    const takes = args.player === undefined && args.verdict === undefined ? ['round', 'correct'] : ['round', 'player', 'verdict'];
    for (const k of Object.keys(args)) if (!takes.includes(k)) throw bad('round.correct takes round with correct, or round with player and verdict');
    for (const k of takes) if (args[k] === undefined) throw bad(`round.correct needs ${k}`);
    const r = this._earlier(args.round);
    if (r.struck) throw new ApiError('bad_round', `round ${r.id} is struck; send round.strike with on false first`);
    if (takes.includes('correct')) {
      const correct = args.correct === null ? 0 : this.core._rightAnswer(r, args.correct);
      if (JSON.stringify(correct) === JSON.stringify(r.correct)) return this._data(r);
      // The hub keeps the right answers of choice rounds.
      if (r.type === 'choice') await this._tell({ ns: 'hub', cmd: 'correct', round: r.id, correct: correct || null });
      r.correct = correct;
    } else {
      const { player, verdict } = args;
      if (!isBuzz(r)) throw new ApiError('bad_round', `round ${r.id} is a ${r.preset} round and has no verdicts`);
      if (verdict !== 'right' && verdict !== 'wrong' && verdict !== null) throw bad('verdict must be right, wrong or null');
      if (!r.buzzed.has(player)) throw bad('player must be one who pressed in this round');
      if (verdictsOf(r).of(player) === verdict) return this._data(r);
      await this._tell({ ns: 'hub', cmd: 'correct', round: r.id, n: player, verdict });
      verdictsOf(r).set(player, verdict);
      Object.assign(r, r.verdicts.result());
    }
    return this._changed(r, source);
  }

  // round.strike: an earlier round counts nowhere, or counts again.
  async strike(args = {}, source = 'api') {
    for (const k of Object.keys(args)) if (k !== 'round' && k !== 'on') throw bad('round.strike takes round and on');
    if (typeof args.on !== 'boolean') throw bad('on must be a boolean');
    const r = this._earlier(args.round);
    if (!!r.struck === args.on) return this._data(r);
    await this._tell({ ns: 'hub', cmd: 'strike', round: r.id, on: args.on });
    r.struck = args.on;
    return this._changed(r, source);
  }

  // `game hub` corrected: somebody at the hub corrected an earlier round.
  onHub(ev) {
    if (!isInt(ev.round)) return;
    // A round from before this bridge started is passed on all the same.
    const r = this.rounds.get(ev.round) ?? { id: ev.round, type: ev.verdicts ? 'race' : ev.correct !== undefined ? 'choice' : null, correct: 0 };
    r.struck = ev.struck === true;
    if (ev.correct === null || isInt(ev.correct) || (Array.isArray(ev.correct) && ev.correct.every(isInt))) r.correct = ev.correct ?? 0;
    if (Array.isArray(ev.verdicts)) {
      const list = ev.verdicts.filter((v) => Array.isArray(v) && isInt(v[0]));
      r.verdicts = new Verdicts(list.map(([player, right]) => ({ player, verdict: right ? 'right' : 'wrong' })));
      Object.assign(r, r.verdicts.result());
    }
    this._changed(r, HUB_SOURCES.includes(ev.src) ? ev.src : 'hub');
  }

  _earlier(id) {
    const core = this.core;
    core._needSession();
    if (!isInt(id)) throw bad('round must be the id of an earlier round');
    if (id === core.round?.id && core.round.type !== 'idle') throw new ApiError('bad_round', `round ${id} is the running round; change it with round.set`);
    const r = this.rounds.get(id);
    if (!r) throw new ApiError('no_round', `the bridge knows no earlier round ${id} of this session`);
    return r;
  }

  // The hub counts and logs the round again. One without the round (it
  // restarted, or keeps none of this kind) leaves it to the bridge.
  async _tell(line) {
    needGateway(this.core);
    if (this.core.hubLocal) throw new ApiError('hub_local', 'the hub runs its own session');
    if (!this.core.features().includes('corrections')) return;
    await request(this.core, line).catch((err) => {
      if (err.code !== 'unknown_round') throw err;
    });
  }

  // How the round stands now.
  _data(r) {
    const d = { round: r.id };
    if (r.type === 'choice' || r.scale?.rainbow) d.correct = r.correct || null;
    else if (isBuzz(r)) d.verdicts = verdictsOf(r).toJSON();
    d.struck = !!r.struck;
    return d;
  }

  _changed(r, source) {
    const data = this._data(r);
    this.core._event('round.corrected', { ...data, source });
    return data;
  }
}
