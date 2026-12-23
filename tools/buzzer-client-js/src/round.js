// One round, as started with hub.startRound(): its commands, its events and
// its result.
import { ApiError } from './errors.js';
import { WAIT, emit, subscribe } from './util.js';

/**
 * Round data as in the event `round.state` (docs/buzzer-api/events.md#roundstate):
 * `{round, preset, phase, anonymous, answers, players, …}`.
 * @typedef {object} RoundData
 * @property {number} round round id
 * @property {string} preset
 * @property {'announced'|'open'|'closed'|'ended'} phase
 */

/**
 * What a round brought, from `Round.result()`.
 * @typedef {object} RoundResult
 * @property {number} round round id
 * @property {string} preset
 * @property {Object<string, number>|null} counts answer or value to the number of players (in a `votes` round: of votes), from the last `round.tally`; null for a round without counts
 * @property {number|null} answered players with an answer, from the last `round.tally`; null for a round without counts
 * @property {number} players players in the session (without the lead device)
 * @property {{scope: string, answered: number}|null} anonymous as in the last `round.tally`, else null
 * @property {Array<object>} inputs the data of the round's `input` events in order, each with its `type` and `source`
 */

// Rounds whose answers the bridge counts in round.tally.
export function tallied(args) {
  if (args.preset === 'choice' || args.preset === 'votes' || args.preset === 'scale') return true;
  if (args.preset === 'custom') return args.type === 'choice' || args.type === 'scale';
  if (args.preset === 'scene') return Object.values(args.scene?.inputs ?? {}).some((b) => b?.do === 'choose' || b?.do === 'adjust');
  return false;
}

const isClosed = (phase) => phase === 'closed' || phase === 'ended';

/**
 * A round started with `hub.startRound()` or one of its shortcuts. Its
 * commands act on the bridge's running round; once this round has ended they
 * reject with code `no_round`.
 */
export class Round {
  /**
   * Created by `hub.startRound()`.
   * @param {import('./hub.js').Hub} hub
   * @param {RoundData} data the reply to `round.start`
   * @param {object} [options]
   * @param {object} [options.args] the arguments of `round.start`
   * @param {Array<object>} [options.events] events that arrived before the round object existed
   */
  constructor(hub, data, { args = {}, events = [] } = {}) {
    this._hub = hub;
    /** Round id. @type {number} */
    this.id = data.round;
    /** The latest round data (`round.state`). @type {RoundData} */
    this.data = data;
    this._tallied = tallied(args);
    this._tally = null;
    this._inputs = [];
    this._handlers = new Map();
    for (const message of events) if (message.data?.round === this.id) this._take(message);
  }

  // An event of this round.
  _take(message) {
    if (message.ev === 'round.state') this.data = message.data;
    else if (message.ev === 'round.tally') this._tally = message.data;
    else if (message.ev === 'input') this._inputs.push(message.data);
    emit(this._handlers, message);
  }

  _cmd(name, args) {
    if (this.data.phase === 'ended') return Promise.reject(new ApiError('no_round', `round ${this.id} has ended`));
    return this._hub.cmd(name, args);
  }

  // Resolves with test()'s value once it is not WAIT, checked now and after every event.
  _until(test, timeoutMs, what) {
    const now = test();
    if (now !== WAIT) return Promise.resolve(now);
    return this._hub._until(test, timeoutMs, what);
  }

  /**
   * Changes the round (`round.set`), e.g. `{open: false, reveal: "up"}`.
   * The methods below are shortcuts for one field each.
   * @param {object} fields `{open?, startInMs?, reveal?, winner?, verdict?, answering?, seconds?, countdown?}`
   * @returns {Promise<RoundData>}
   */
  set(fields) {
    return this._cmd('round.set', fields);
  }

  /**
   * Opens an announced round.
   * @param {number} [startInMs] the shared start this long after the open, 0-5000
   * @returns {Promise<RoundData>}
   */
  open(startInMs) {
    return this.set({ open: true, startInMs });
  }

  /**
   * Closes the round: the buzzers take no more input.
   * @returns {Promise<RoundData>}
   */
  close() {
    return this.set({ open: false });
  }

  /**
   * Reveals the right answer; closes the round if it is open.
   * @param {number|string|Array<number|string>|null} correct 1-5 or the answer's key (`"right"`), a list of
   *   them for a `choice` with several right answers, or the right step of a rainbow scale;
   *   null takes the answer back, the round stays closed
   * @returns {Promise<RoundData>}
   */
  reveal(correct) {
    return this.set({ reveal: correct });
  }

  /**
   * Names the winner of a buzz round.
   * @param {number|null} player number or pseudonym; null for none
   * @param {'right'|'wrong'} [verdict] default `right`
   * @returns {Promise<RoundData>}
   */
  winner(player, verdict) {
    return this.set({ winner: player, verdict });
  }

  /**
   * Names the player who answers now in a buzz round, or calls a player on
   * in a raise round (the hand goes down).
   * @param {number|null} player number or pseudonym; null ends it
   * @param {number} [seconds] 1-60, or 0 (default) for no limit
   * @returns {Promise<RoundData>}
   */
  answering(player, seconds) {
    return this.set({ answering: player, seconds });
  }

  /**
   * Starts a countdown on every buzzer without an answer.
   * @param {number} seconds 1-60; 0 ends it
   * @returns {Promise<RoundData>}
   */
  countdown(seconds) {
    return this.set({ countdown: seconds });
  }

  /**
   * Ends the round without a new one: the buzzers go to rest (`round.start`
   * with the preset `pause`).
   * @param {boolean} [ended] a block of the game ended; the buzzers show it
   * @returns {Promise<RoundData>} the data of the pause that follows
   */
  end(ended) {
    return this._cmd('round.start', { preset: 'pause', ended });
  }

  /**
   * Calls fn for every event of this round with that name (`"*"` for all of
   * them): `round.state`, `round.tally` and `input`.
   * @param {string} event event name or `"*"`
   * @param {(data: object, message: {ev: string, t: number, data: object}) => void} fn
   * @returns {() => void} unsubscribe
   */
  on(event, fn) {
    return subscribe(this._handlers, event, fn);
  }

  /**
   * Waits until the round is closed or has ended.
   * @param {number} [timeoutMs] give up after this long (ApiError `timeout`); no limit when left out
   * @returns {Promise<RoundData>}
   */
  waitClosed(timeoutMs) {
    return this._until(() => (isClosed(this.data.phase) ? this.data : WAIT), timeoutMs, `round ${this.id} to close`);
  }

  /**
   * Waits until the round is closed, and for a round with counts (`choice`,
   * `votes`, `scale`, a custom `choice` or `scale`, a scene with `choose` or
   * `adjust`)
   * until `round.tally` says `complete: true`; or until the round has ended.
   * @param {number} [timeoutMs] give up after this long (ApiError `timeout`); no limit when left out
   * @returns {Promise<RoundResult>}
   */
  result(timeoutMs) {
    const done = () => {
      const phase = this.data.phase;
      if (phase === 'ended' || (phase === 'closed' && (!this._tallied || this._tally?.complete))) return this._result();
      return WAIT;
    };
    return this._until(done, timeoutMs, `the result of round ${this.id}`);
  }

  _result() {
    const t = this._tally;
    const counted = this._tallied;
    return {
      round: this.id,
      preset: this.data.preset,
      counts: counted ? { ...(t?.counts ?? {}) } : null,
      answered: counted ? (t?.answered ?? 0) : null,
      players: t?.players ?? this.data.players,
      anonymous: t?.anonymous ?? null,
      inputs: this._inputs.slice(),
    };
  }
}
