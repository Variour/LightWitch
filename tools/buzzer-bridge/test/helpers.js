import { createBridge, ManualClock } from '../src/core/index.js';

// A bridge with the simulator on a manual clock, and one client that records
// everything it gets.
export function setup({ named = 2, anonymous = 4, lead = 0 } = {}) {
  const clock = new ManualClock();
  let seed = 11;
  const random = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648;
  const bridge = createBridge({ clock, random });
  if (named) bridge.sim.add({ count: named, named: true });
  if (anonymous) bridge.sim.add({ count: anonymous, named: false });
  if (lead) bridge.sim.add({ count: lead, lead: true });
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
  const players = () => [...bridge.core.players.values()];
  const numberOf = (named) => players().find((p) => p.named === named && !p.lead).number;
  return { clock, bridge, client, got, tick, run, events, players, numberOf };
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
