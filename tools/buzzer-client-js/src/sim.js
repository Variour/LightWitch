// The simulator commands (docs/buzzer-api/simulator.md), as hub.sim.

/**
 * The simulator's commands; reach them as `hub.sim`. They work when the
 * bridge runs with `--simulate`.
 */
export class Simulator {
  /** @param {import('./hub.js').Hub} hub */
  constructor(hub) {
    this._hub = hub;
  }

  /**
   * Adds virtual buzzers (`sim.add`).
   * @param {object} [options]
   * @param {number} [options.count] 1-200, default 1
   * @param {boolean|number} [options.named] true: plays visibly, false: chose anonymous, or the share 0-1 of visible ones
   * @param {boolean} [options.lead] add lead devices
   * @param {string} [options.board] the board they report, default `sim`, e.g. `buzzerboard-rev2`
   * @param {string[]} [options.caps] the capability words they report, default the board's
   * @returns {Promise<{added: number}>}
   */
  add({ count, named, lead, board, caps } = {}) {
    return this._hub.cmd('sim.add', { count, named, lead, board, caps });
  }

  /**
   * Presses a key of a virtual buzzer (`sim.key` without an edge).
   * @param {number|string} player player number, or the mac of a virtual buzzer
   * @param {'buzz'|'up'|'right'|'down'|'left'|'center'|'l1'|'l2'|'r1'|'r2'} key
   * @param {object} [options]
   * @param {boolean} [options.hold] hold it long (a held key of the lead device)
   * @returns {Promise<object>}
   */
  press(player, key, { hold } = {}) {
    return this._hub.cmd('sim.key', { player, key, hold });
  }

  /**
   * One key edge of a virtual buzzer (`sim.key`): hold a key with `down`,
   * let it go with `up`.
   * @param {number|string} player player number, or the mac of a virtual buzzer
   * @param {'buzz'|'up'|'right'|'down'|'left'|'center'|'l1'|'l2'|'r1'|'r2'} key
   * @param {'down'|'up'} edge
   * @returns {Promise<object>}
   */
  key(player, key, edge) {
    return this._hub.cmd('sim.key', { player, key, edge });
  }

  /**
   * How a virtual buzzer is held (`sim.pose`): its orientation, its tilt
   * (with tilt on it reports this against its posture at zeroing), or both.
   * @param {number|string} player player number, or the mac of a virtual buzzer (tilt only)
   * @param {object} pose
   * @param {'upright'|'sideways'|'sideways-left'|'flat'} [pose.orientation]
   * @param {number} [pose.x] to the right, -100 to 100
   * @param {number} [pose.y] forward, -100 to 100
   * @returns {Promise<object>}
   */
  pose(player, { orientation, x, y } = {}) {
    return this._hub.cmd('sim.pose', { player, orientation, x, y });
  }

  /**
   * Lets every player act once per round at a random moment (`sim.crowd`).
   * @param {object} [options]
   * @param {boolean} [options.on] default true
   * @param {number} [options.minMs] earliest moment after the start
   * @param {number} [options.maxMs] latest moment after the start
   * @returns {Promise<{on: boolean, minMs: number, maxMs: number}>}
   */
  crowd({ on, minMs, maxMs } = {}) {
    return this._hub.cmd('sim.crowd', { on, minMs, maxMs });
  }

  /**
   * Lists the virtual buzzers (the `buzzers` of `sim.list`).
   * @returns {Promise<Array<object>>}
   */
  async list() {
    return (await this._hub.cmd('sim.list')).buzzers;
  }

  /**
   * Switches a virtual buzzer off or on with its power key (`sim.power`).
   * Off, a player is offline at once and keeps its number; on, it comes
   * back into the session.
   * @param {number|string} player player number, or the mac of a virtual buzzer
   * @param {boolean} on
   * @returns {Promise<object>}
   */
  power(player, on) {
    return this._hub.cmd('sim.power', { player, on });
  }
}
