// The client's settings on the hub's screen (owner, 2026-12-10;
// docs/buzzer-api/commands.md, `hub.settings`): the client names each
// setting, the hub shows it and reports a change as `hub.action` with action `setting`. The hub
// knows nothing about what a setting means. The bridge keeps the list,
// sends only what changed (`hub settings`, `hub setting`, docs/usb-link.md)
// and sends it again after every hello of the gateway.
import { bad, gatewayError } from './errors.js';

export const MAX_SETTINGS = 16;
export const TYPES = ['switch', 'number', 'choice'];
const KEY = /^[A-Za-z0-9._-]{1,23}$/;
const INT16 = (v) => Number.isInteger(v) && v >= -32768 && v <= 32767;
const encoder = new TextEncoder();
const bytes = (s) => encoder.encode(s).length;
const text = (s, lo, hi) => typeof s === 'string' && bytes(s) >= lo && bytes(s) <= hi;
const isScalar = (v) => typeof v === 'string' || typeof v === 'boolean' || (typeof v === 'number' && Number.isFinite(v));

// One setting of the API as the gateway's line without value ({ def }) and
// its value on the line ({ wire }); throws bad_args.
function checkItem(it, i) {
  const at = `items[${i}]`;
  if (!it || typeof it !== 'object' || Array.isArray(it)) throw bad(`${at} must be an object`);
  if (typeof it.key !== 'string' || !KEY.test(it.key)) throw bad(`${at}.key must be 1-23 letters, digits, '.', '_' or '-'`);
  if (!text(it.label, 1, 31)) throw bad(`${at}.label must be a text of 1-31 bytes`);
  if (!TYPES.includes(it.type)) throw bad(`${at}.type must be one of ${TYPES.join(', ')}`);
  if (it.help !== undefined && !text(it.help, 0, 191)) throw bad(`${at}.help must be a text of 0-191 bytes`);
  if (it.pin !== undefined && typeof it.pin !== 'boolean') throw bad(`${at}.pin must be true or false`);
  const def = { key: it.key, label: it.label, type: it.type };
  if (it.help) def.help = it.help;
  if (it.pin) def.pin = true;
  let wire;
  if (it.type === 'switch') {
    if (typeof it.value !== 'boolean') throw bad(`${at}.value must be true or false`);
    wire = it.value ? 1 : 0;
  } else if (it.type === 'number') {
    const step = it.step ?? 1;
    if (!INT16(it.min) || !INT16(it.max) || it.min >= it.max) throw bad(`${at}: min and max must be integers -32768 to 32767 with min < max`);
    if (!Number.isInteger(step) || step < 1 || step > it.max - it.min) throw bad(`${at}.step must be 1 to max - min`);
    if (it.unit !== undefined && !text(it.unit, 0, 7)) throw bad(`${at}.unit must be a text of 0-7 bytes`);
    if (!Number.isInteger(it.value) || it.value < it.min || it.value > it.max) throw bad(`${at}.value must be an integer from min to max`);
    Object.assign(def, { min: it.min, max: it.max, step });
    if (it.unit) def.unit = it.unit;
    wire = it.value;
  } else {
    const o = it.options;
    if (!Array.isArray(o) || o.length < 2 || o.length > 16) throw bad(`${at}.options must list 2-16 options`);
    for (const [k, x] of o.entries()) {
      if (!x || typeof x !== 'object' || !isScalar(x.value) || !text(x.label, 1, 15)) throw bad(`${at}.options[${k}] must be { value, label } with a label of 1-15 bytes`);
    }
    if (new Set(o.map((x) => JSON.stringify(x.value))).size !== o.length) throw bad(`${at}.options: each value once`);
    wire = o.findIndex((x) => x.value === it.value);
    if (wire < 0) throw bad(`${at}.value must be the value of one of its options`);
    def.options = o.map((x) => x.label);
  }
  return { def, wire, item: JSON.parse(JSON.stringify(it)) };
}

export class HubSettings {
  constructor(core) {
    this.core = core;
    this.list = null; // { title, items: [{ def, wire, item }] } as the client set it; null: none
    this.sent = null; // what the hub shows: { title, items: [{ key, def, wire }] }; null: unknown
    this.picked = new Set(); // keys changed at the hub: their value goes again
    this.chain = Promise.resolve();
  }

  // hub.settings: the list (title and items), or none (title null).
  set({ title, items } = {}) {
    let list = null;
    if (title !== null) {
      if (!text(title, 1, 31)) throw bad('title must be a text of 1-31 bytes, or null');
      if (!Array.isArray(items) || items.length > MAX_SETTINGS) throw bad(`items must list up to ${MAX_SETTINGS} settings`);
      const checked = items.map(checkItem);
      if (new Set(checked.map((c) => c.def.key)).size !== checked.length) throw bad('items: each key once');
      list = { title, items: checked };
    } else if (items !== undefined) {
      throw bad('items go with a title');
    }
    this.list = list;
    return this.send();
  }

  // The hub can show settings now.
  _able() {
    const core = this.core;
    return core.gatewayReady && core.link.connected && !core.hubLocal && core.features().includes('settings');
  }

  // Sends what changed; resolves with { shown }: the hub shows the list now.
  send() {
    const run = () => this._send();
    const p = this.chain.then(run, run);
    this.chain = p.catch(() => {});
    return p;
  }

  async _send() {
    if (!this._able()) return { shown: false };
    const want = this.list;
    const lines = [];
    let next;
    if (!want) {
      if (!this.sent || this.sent.title !== null) lines.push({ ns: 'hub', cmd: 'settings', title: null });
      next = { title: null, items: [] };
    } else {
      const was = this.sent;
      const keys = (l) => l.items.map((x) => x.key ?? x.def.key).join('\n');
      const full = !was || was.title !== want.title || keys(was) !== keys(want);
      if (full) lines.push({ ns: 'hub', cmd: 'settings', title: want.title });
      want.items.forEach(({ def, wire }, i) => {
        const had = full ? null : was.items[i];
        const same = had && JSON.stringify(had.def) === JSON.stringify(def);
        if (!same) lines.push({ ns: 'hub', cmd: 'setting', ...def, value: wire });
        else if (had.wire !== wire || this.picked.has(def.key)) lines.push({ ns: 'hub', cmd: 'setting', key: def.key, value: wire });
      });
      next = { title: want.title, items: want.items.map(({ def, wire }) => ({ key: def.key, def, wire })) };
    }
    this.picked.clear();
    if (!lines.length) return { shown: !!want };
    try {
      await Promise.all(this.core.link.requestAll(lines));
    } catch (err) {
      this.sent = null; // send it whole next time
      throw gatewayError(err);
    }
    this.sent = next;
    return { shown: !!want };
  }

  // After every hello: the hub starts without the list.
  linkDown() {
    this.sent = null;
  }

  // The gateway's state is known (after its hello, after the hub's own
  // session ended): the list goes again.
  relink() {
    if (this.list && this._able()) this.send().catch(() => {});
  }

  // `hub setting` without id: the value picked at the hub, as the API's
  // `hub.action` setting; null for a key the list does not have.
  onPicked(ev) {
    const at = this.list ? this.list.items.findIndex((x) => x.def.key === ev.key) : -1;
    if (at < 0 || !Number.isInteger(ev.value)) return null;
    const { item } = this.list.items[at];
    let value;
    if (item.type === 'switch') value = ev.value !== 0;
    else if (item.type === 'number') value = ev.value;
    else value = item.options[ev.value]?.value;
    if (value === undefined) return null;
    this.picked.add(ev.key);
    return { key: ev.key, value };
  }
}
