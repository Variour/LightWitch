// The client's Ablauf on the hub's screen (docs/buzzer-api/commands.md,
// `hub.flow` and `hub.flowText`): cards with what each of them allows, the
// choices to pick from, and what is tapped there as `hub.action` with action
// `flow`. Like the client's settings (hub-settings.js) the client owns the
// list; the bridge keeps it, sends only what changed (`hub flow`, `hub
// choices`, `hub card`, `hub text`, docs/usb-link.md) and sends it again after
// every hello of the gateway.
import { bad, gatewayError } from './errors.js';

export const FLOW_CARDS = 12; // cards at the hub, the running one among them
export const FLOW_CHOICES = 32; // entries of one list of choices
export const FLOW_LINE = 512; // bytes of a whole line
// Bytes of each text, counted as on the line. Title and line of a card fit
// one radio frame to a Tutor-Hub (206 bytes) together.
export const FLOW_TEXT = { title: 31, card: 47, line: 63, undo: 47, why: 95, note: 95, label: 31, question: 203, answer: 83 };
export const FLOW_KINDS = ['question', 'game', 'standings', 'break', 'step'];
export const FLOW_CAN = ['skip', 'up', 'down', 'redraw', 'category', 'style', 'remove'];
export const FLOW_LISTS = ['category', 'game', 'style', 'break'];
const NONE = { head: null, cards: [], choices: {} }; // a hub without a list
const ID_ROOM = 16; // `,"id":` with the link's id
const encoder = new TextEncoder();

// Bytes of a text on the line, without its quotation marks.
export const lineBytes = (s) => encoder.encode(JSON.stringify(s)).length - 2;
const size = (line) => encoder.encode(JSON.stringify(line)).length + ID_ROOM;

// A text cut to n bytes at a character, with "…" where something is missing.
export function cutText(s, n) {
  const t = String(s ?? '');
  if (lineBytes(t) <= n) return t;
  let out = '';
  for (const ch of t) {
    if (lineBytes(out + ch) > n - 3) break;
    out += ch;
  }
  return `${out.trimEnd()}…`;
}

const isText = (s, lo, hi) => typeof s === 'string' && lineBytes(s) >= lo && lineBytes(s) <= hi;
const isKey = (v) => Number.isInteger(v) && v >= 1 && v <= 255;
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

function flag(o, k, at) {
  if (o[k] !== undefined && typeof o[k] !== 'boolean') throw bad(`${at}.${k} must be true or false`);
  return o[k] === true;
}

// One list of choices, [{ value, label }]; value null: no longer offered.
function checkChoices(list, of) {
  if (!Array.isArray(list) || list.length > FLOW_CHOICES) throw bad(`choices.${of} must list up to ${FLOW_CHOICES} entries`);
  for (const [k, x] of list.entries()) {
    if (!x || typeof x !== 'object' || !['string', 'number'].includes(typeof x.value) || !isText(x.label, 1, FLOW_TEXT.label)) throw bad(`choices.${of}[${k}] must be { value, label } with a label of 1-${FLOW_TEXT.label} bytes`);
  }
  if (new Set(list.map((x) => x.value)).size !== list.length) throw bad(`choices.${of}: each value once`);
  return list.map(({ value, label }) => ({ value, label }));
}

// One card of the API as the gateway's line.
function checkCard(c, i, choices) {
  const at = `cards[${i}]`;
  if (!c || typeof c !== 'object' || Array.isArray(c)) throw bad(`${at} must be an object`);
  if (!isKey(c.key)) throw bad(`${at}.key must be 1-255`);
  if (!FLOW_KINDS.includes(c.kind)) throw bad(`${at}.kind must be one of ${FLOW_KINDS.join(', ')}`);
  if (!isText(c.title, 1, FLOW_TEXT.card)) throw bad(`${at}.title must be a text of 1-${FLOW_TEXT.card} bytes`);
  if (c.line !== undefined && !isText(c.line, 0, FLOW_TEXT.line)) throw bad(`${at}.line must be a text of 0-${FLOW_TEXT.line} bytes`);
  const can = c.can ?? [];
  if (!Array.isArray(can) || can.some((w) => !FLOW_CAN.includes(w))) throw bad(`${at}.can takes ${FLOW_CAN.join(', ')}`);
  const index = (of, value) => {
    const k = choices[of].findIndex((x) => x.value === value);
    return k < 0 ? null : k;
  };
  const def = { key: c.key, kind: c.kind, title: c.title };
  if (c.line) def.line = c.line;
  if (flag(c, 'now', at)) def.now = true;
  if (flag(c, 'locked', at)) def.locked = true;
  if (can.length) def.can = [...can];
  if (flag(c, 'after', at)) def.after = true;
  for (const of of ['category', 'style']) if (c[of] !== undefined && index(of, c[of]) !== null) def[of] = index(of, c[of]);
  if (c.styles !== undefined) {
    if (!Array.isArray(c.styles)) throw bad(`${at}.styles must be a list`);
    const list = c.styles.map((v) => index('style', v)).filter((k) => k !== null);
    if (list.length) def.styles = list;
  }
  return def;
}

export class HubFlow {
  constructor(core) {
    this.core = core;
    this.list = null; // { head, cards, choices } as the client set it; null: none
    this.sent = NONE; // what the hub shows, the same form; null: unknown
    this.chain = Promise.resolve();
  }

  // hub.flow: the list, or none (title null). `seq` answers a tap at the
  // hub, `note` says why it did not count.
  set({ title, cards, choices = {}, more = 0, add, free, undo, why, seq, note } = {}) {
    if (seq !== undefined && !(Number.isInteger(seq) && seq >= 1 && seq <= 65535)) throw bad('seq must be 1-65535');
    if (note !== undefined && !isText(note, 1, FLOW_TEXT.note)) throw bad(`note must be a text of 1-${FLOW_TEXT.note} bytes`);
    let list = null;
    if (title !== null) {
      if (!isText(title, 1, FLOW_TEXT.title)) throw bad(`title must be a text of 1-${FLOW_TEXT.title} bytes, or null`);
      if (!Array.isArray(cards) || cards.length > FLOW_CARDS) throw bad(`cards must list up to ${FLOW_CARDS} cards`);
      if (!Number.isInteger(more) || more < 0) throw bad('more must be a number from 0');
      if (choices === null || typeof choices !== 'object') throw bad('choices must be an object');
      const lists = Object.fromEntries(FLOW_LISTS.map((of) => [of, checkChoices(choices[of] ?? [], of)]));
      const lines = cards.map((c, i) => checkCard(c, i, lists));
      if (new Set(lines.map((c) => c.key)).size !== lines.length) throw bad('cards: each key once');
      const head = { title, keys: lines.map((c) => c.key) };
      if (more) head.more = Math.min(more, 255);
      if (flag({ add }, 'add', 'flow')) head.add = true;
      if (flag({ free }, 'free', 'flow')) head.free = true;
      for (const [k, v] of [['undo', undo], ['why', why]]) {
        if (v === undefined) continue;
        if (!isText(v, 1, FLOW_TEXT[k])) throw bad(`${k} must be a text of 1-${FLOW_TEXT[k]} bytes`);
        head[k] = v;
      }
      list = { head, cards: lines, choices: lists };
    } else if (cards !== undefined) {
      throw bad('cards go with a title');
    }
    this.list = list;
    return this.send(seq === undefined ? null : { seq, ...(note ? { note } : {}) });
  }

  // hub.flowText: the text of a card opened at the hub, never its solution.
  async text({ key, question = '', answers = [] } = {}) {
    if (!isKey(key)) throw bad('key must be 1-255');
    if (typeof question !== 'string' || !Array.isArray(answers) || answers.length > 5 || answers.some((a) => typeof a !== 'string')) throw bad('question must be a text, answers up to 5 texts');
    if (!this._able()) return { shown: false };
    const line = { ns: 'hub', cmd: 'text', key, question: cutText(question, FLOW_TEXT.question), answers: answers.map((a) => cutText(a, FLOW_TEXT.answer)) };
    // The whole line in its limit: the longest text gives way.
    while (size(line) > FLOW_LINE) {
      const k = line.answers.reduce((best, a, i) => (lineBytes(a) > lineBytes(best < 0 ? line.question : line.answers[best]) ? i : best), -1);
      if (k < 0) line.question = cutText(line.question, lineBytes(line.question) - 8);
      else line.answers[k] = cutText(line.answers[k], lineBytes(line.answers[k]) - 8);
    }
    try {
      await this.core.link.request(line);
    } catch (err) {
      throw gatewayError(err);
    }
    return { shown: true };
  }

  _able() {
    const { core } = this;
    return core.gatewayReady && core.link.connected && !core.hubLocal && core.features().includes('flow');
  }

  // Sends what changed; resolves with { shown }: the hub shows the list now.
  // Whatever answers a tap goes out even when nothing changed.
  send(answer = null) {
    const run = () => this._send(answer);
    const p = this.chain.then(run, run);
    this.chain = p.catch(() => {});
    return p;
  }

  async _send(answer) {
    if (!this._able()) return { shown: false };
    const want = this.list;
    const was = this.sent;
    const lines = this._lines(want, was, answer);
    if (!lines.length) return { shown: !!want };
    try {
      await Promise.all(this.core.link.requestAll(lines));
    } catch (err) {
      this.sent = null; // send it whole next time
      throw gatewayError(err);
    }
    this.sent = want ?? NONE;
    return { shown: !!want };
  }

  // The order in one write: the list, the choices, the cards.
  _lines(want, was, answer) {
    if (!want) return was && !was.head && !answer ? [] : [{ ns: 'hub', cmd: 'flow', title: null, ...answer }];
    const lines = [];
    const fresh = !was || !was.head;
    if (answer || fresh || !same(was.head, want.head)) lines.push({ ns: 'hub', cmd: 'flow', ...want.head, ...answer });
    for (const of of FLOW_LISTS) {
      const labels = want.choices[of].map((x) => x.label);
      if (!fresh && same(was.choices[of].map((x) => x.label), labels)) continue;
      if (fresh && !labels.length) continue; // a new list starts without choices
      lines.push(...pages(of, labels));
    }
    const had = new Map(fresh ? [] : was.cards.map((c) => [c.key, c]));
    for (const c of want.cards) if (!same(had.get(c.key), c)) lines.push({ ns: 'hub', cmd: 'card', ...c });
    return lines;
  }

  // After every hello the hub starts without the list.
  linkDown() {
    this.sent = NONE;
  }

  // The gateway's state is known, or the hub's own session is over.
  relink() {
    if ((this.list || (this.sent && this.sent.head)) && this._able()) this.send().catch(() => {});
  }

  // `hub flow` without id: a tap at the hub, as the API's `hub.action`; null
  // for one that names nothing the list has.
  onPicked(ev) {
    if (typeof ev.do !== 'string') return null;
    const seq = Number.isInteger(ev.seq) && ev.seq >= 1 && ev.seq <= 65535 ? ev.seq : undefined;
    const d = { do: ev.do, ...(seq ? { seq } : {}), source: ev.src === 'tutor' ? 'tutor' : 'hub' };
    if (typeof ev.name === 'string' && ev.name) d.hub = ev.name;
    if (Number.isInteger(ev.key)) d.key = ev.key;
    if (Number.isInteger(ev.after)) d.after = ev.after;
    if (typeof ev.what === 'string') d.what = ev.what;
    if (ev.value !== undefined) {
      const of = ev.do === 'add' ? { question: 'category', game: 'game', break: 'break' }[ev.what] : ev.do;
      const x = this.list && FLOW_LISTS.includes(of) ? this.list.choices[of][ev.value] : null;
      if (!x) {
        this.send(seq ? { seq } : null).catch(() => {}); // chosen from a list that is gone
        return null;
      }
      d.value = x.value;
    }
    return d;
  }
}

// The labels of one list of choices, as many lines as they take.
function pages(of, labels) {
  const out = [];
  let from = 0;
  do {
    const line = { ns: 'hub', cmd: 'choices', of, from, n: labels.length, labels: [] };
    while (from < labels.length) {
      line.labels.push(labels[from]);
      if (size(line) > FLOW_LINE) {
        line.labels.pop();
        break;
      }
      from++;
    }
    out.push(line);
  } while (from < labels.length);
  return out;
}
