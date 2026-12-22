import { createBridge, ManualClock } from '../src/core/index.js';
import { Emitter } from '../src/core/emitter.js';
import { BASELINE_CAPS } from '../src/core/gateway-info.js';

// Commands, events and time for a bridge on a manual clock, with one client
// that records everything it gets.
function harness(bridge, clock) {
  const got = [];
  const client = { name: 'test', send: (m) => got.push(m) };
  bridge.host.attach(client);
  bridge.start();

  const flush = async () => {
    for (let i = 0; i < 5; i++) await Promise.resolve();
  };
  const tick = async (ms = 50) => {
    for (let t = 0; t < ms; t += 10) {
      clock.advance(10);
      await flush();
    }
  };
  // Runs a command as the client; resolves with { data } or { error }.
  const run = async (cmd, args = {}, who = client) => {
    let out;
    bridge.host.run(who, cmd, args).then(
      (data) => (out = { data }),
      (error) => (out = { error }),
    );
    for (let i = 0; i < 1000 && !out; i++) await tick(10);
    return out;
  };
  const events = (name) => got.filter((m) => m.ev === name).map((m) => m.data);
  // The inputs of one type (event input), without type and source.
  const inputs = (type, source = 'buzzer') =>
    events('input')
      .filter((d) => d.type === type && d.source === source)
      .map(withoutKind);
  const players = () => [...bridge.core.players.values()];
  const numberOf = (named) => players().find((p) => p.named === named && !p.lead).number;
  return { clock, bridge, client, got, tick, run, events, inputs, players, numberOf };
}

// A bridge with the simulator on a manual clock.
// The data of an input event without its type and source.
export function withoutKind(d) {
  const rest = { ...d };
  delete rest.type;
  delete rest.source;
  return rest;
}

export function setup({ named = 2, anonymous = 4, lead = 0 } = {}) {
  const clock = new ManualClock();
  let seed = 11;
  const random = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648;
  const bridge = createBridge({ clock, random });
  if (named) bridge.sim.add({ count: named, named: true });
  if (anonymous) bridge.sim.add({ count: anonymous, named: false });
  if (lead) bridge.sim.add({ count: lead, lead: true });
  return harness(bridge, clock);
}

// hello as controller, session open, everybody admitted. Most tests check
// the strictest level (anonymity secret); anonymity null opens the session
// without the argument.
export async function ready({ anonymity = 'secret', ...opts } = {}) {
  const t = setup(opts);
  await t.tick(50);
  await t.run('hello', { api: 1, client: 'test', role: 'control' });
  await t.run('session.open', anonymity ? { anonymity } : {});
  await t.tick(2000);
  return t;
}

const HELLO = { link: 0, spaces: { link: 0, game: 0 }, fw: 'aaaa0001', ver: '1.0.0', mac: '02:5a:00:00:00:00', proto: 2, uptimeMs: 1000 };
// The hello of a 1.0 gateway: every baseline word, plus the test's own.
const helloOf = (own) => ({ ...HELLO, ...own, caps: [...new Set([...BASELINE_CAPS, ...(own.caps ?? [])])] });
const NO_SESSION = { ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false };

// The plain answers of a gateway to the lines the bridge sends.
function plainAnswer(c, g) {
  const re = (ns, ev, fields = {}) => [{ ns, ev, ...(c.id !== undefined ? { id: c.id } : {}), ...fields }];
  if (c.ns === 'link' && c.cmd === 'hello') return [...re('link', 'hello', helloOf(g.hello)), ...g.replay];
  if (c.ns === 'link' && c.cmd === 'ping') return re('link', 'pong', { uptimeMs: 5000, rxFrames: 10, txFrames: 20, rxOverflow: 0, dropped: 1 });
  if (c.ns === 'link' && c.cmd === 'bye') return re('link', 'bye');
  if (c.ns !== 'game') return re('link', 'error', { code: 'unknown_ns', refNs: c.ns, refCmd: c.cmd, msg: 'supported namespaces: link, game' });
  if (c.cmd === 'session') {
    return re('game', 'session', {
      session: c.session, channel: c.channel, fleet: c.fleet ?? 0, login: c.login, active: true,
      anonymity: c.anonymity ?? 'hidden', ask: c.login && c.ask === true,
    });
  }
  if (c.cmd === 'round') return re('game', 'state', { round: c.round, seq: 1, type: c.type, phase: c.type === 'idle' ? null : c.phase, changed: true, sinceOpenMs: null, closedAtMs: null });
  if (c.cmd === 'admit') return re('game', 'admitted', { mac: c.mac, n: c.n });
  if (c.cmd === 'release') return re('game', 'released', { mac: c.mac });
  if (c.cmd === 'review') return re('game', 'review', { on: c.on });
  return re('link', 'error', { code: 'unknown_cmd', refNs: c.ns, refCmd: c.cmd, msg: 'not in this script' });
}

// A bridge on a scripted gateway. Every command the bridge writes is kept
// (`writes`: one list of commands per write) and answered by `answer(cmd)`:
// a list of lines, null for no answer, undefined for the plain answer.
// `push(...lines)` sends lines of the gateway's own.
export function scripted({ hello = {}, replay = [NO_SESSION], answer = () => undefined, diagnose = null } = {}) {
  const clock = new ManualClock();
  const g = { hello, replay };
  const transport = new Emitter();
  const writes = [];
  const push = (...lines) =>
    clock.setTimeout(() => transport.emit('data', lines.map((l) => `${JSON.stringify(l)}\n`).join('')), 0);
  transport.start = () => clock.setTimeout(() => transport.emit('open', { path: 'scripted' }), 0);
  transport.stop = async () => transport.emit('close');
  transport.write = (text) => {
    const cmds = text.trim().split('\n').map((l) => JSON.parse(l));
    writes.push(cmds);
    for (const c of cmds) {
      const lines = answer(c);
      const out = lines === undefined ? plainAnswer(c, g) : lines;
      if (out?.length) push(...out);
    }
  };
  const bridge = createBridge({ transport, clock, diagnose });
  const t = harness(bridge, clock);
  // Commands of the bridge after the hello, without pings.
  const sent = (ns, cmd) => writes.flat().filter((c) => c.ns === ns && (cmd === undefined || c.cmd === cmd));
  return { ...t, g, transport, writes, push, sent };
}

// hello as controller on a scripted gateway, before the gateway's hello.
export async function scriptedReady(opts) {
  const t = scripted(opts);
  await t.run('hello', { api: 1, client: 'test', role: 'control' });
  await t.tick(50);
  return t;
}
