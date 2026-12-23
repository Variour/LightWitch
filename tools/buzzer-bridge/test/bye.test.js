import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

// Owner, 2026-12-10: login may stay open, and players come and go with the
// power key. A buzzer switched off is offline at once and keeps its number;
// switched on, it comes back by itself. One that leaves at the buzzer is gone.

test('switched off: offline at once, back with its number when switched on', async () => {
  const t = await ready({ named: 3, anonymous: 0, anonymity: null });
  const sim = t.bridge.sim;
  const d = sim.devices[0];
  const n = d.n;
  assert.deepEqual((await t.run('sim.power', { player: n, on: false })).data, {});
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: n, online: false });
  assert.equal(t.players().find((p) => p.number === n).online, false, 'keeps its number');
  assert.equal(t.events('player.left').length, 0);
  assert.equal(sim.list().find((b) => b.mac === d.mac).off, true);
  assert.equal((await t.run('sim.key', { player: d.mac, key: 'buzz' })).error.code, 'unknown_player', 'a buzzer switched off takes no keys');

  await t.run('session.set', { login: false });
  await t.run('sim.power', { player: d.mac, on: true });
  await t.tick(500);
  assert.deepEqual(t.events('player.changed').at(-1), { number: n, online: true });
  assert.equal(t.players().find((p) => p.mac === d.mac).number, n, 'back with its number, login closed');
});

test('a goodbye from the buzzer: off keeps the player, leave drops it', async () => {
  const t = await ready({ named: 2, anonymous: 0, anonymity: null });
  const sim = t.bridge.sim;
  const [a, b] = sim.devices;
  sim._out({ ns: 'game', ev: 'bye', n: a.n, mac: b.mac, off: false });
  await t.tick(50);
  assert.equal(t.players().length, 2, 'another buzzer under that number changes nothing');

  sim._out({ ns: 'game', ev: 'bye', n: a.n, mac: a.mac, off: true });
  sim._out({ ns: 'game', ev: 'bye', n: a.n, mac: a.mac, off: true });
  await t.tick(50);
  assert.equal(t.events('player.changed').filter((c) => c.online === false).length, 1, 'once');

  sim._out({ ns: 'game', ev: 'bye', n: b.n, mac: b.mac, off: false });
  await t.tick(50);
  assert.deepEqual(t.events('player.left').at(-1), { number: b.n });
  assert.deepEqual(t.players().map((p) => p.number), [a.n]);
});

test('login open all the time: a latecomer joins while a round runs', async () => {
  const t = await ready({ named: 2, anonymous: 0, anonymity: null });
  assert.ok((await t.run('round.start', { preset: 'choice', answers: 4 })).data);
  assert.equal(t.bridge.core.session.login, true);
  const sim = t.bridge.sim;
  sim.add({ count: 1, named: true });
  await t.tick(2000);
  assert.equal(t.players().length, 3);
});
