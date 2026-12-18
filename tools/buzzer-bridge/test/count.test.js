import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const named = (t) => t.players().filter((p) => !p.lead && p.named).map((p) => p.number);

async function direct(opts = {}) {
  const t = await ready({ named: 2, anonymous: 0, ...opts });
  const [a, b] = named(t);
  await t.run('direct.set', { players: [a, b], on: true });
  return { t, a, b };
}

// A press of the buzz key: down, up downMs later, then upMs to the next.
async function press(t, player, downMs = 60, upMs = 60) {
  await t.run('sim.key', { player, key: 'buzz', edge: 'down' });
  await t.tick(downMs);
  await t.run('sim.key', { player, key: 'buzz', edge: 'up' });
  await t.tick(upMs);
}

const keys = (t, player) => t.inputs('key').filter((e) => e.player === player && e.key === 'buzz').map((e) => e.edge);
const counts = (t, player) => t.inputs('count').filter((e) => e.player === player);
const sum = (list) => list.reduce((s, e) => s + e.n, 0);

test('direct.set count: the first press at once, the rest as input count every 500 ms', async () => {
  const { t, a, b } = await direct();
  assert.ok(t.bridge.core.features().includes('count'));
  assert.equal((await t.run('direct.set', { players: [a], count: true })).error, undefined);

  await t.run('sim.key', { player: a, key: 'buzz', edge: 'down' });
  await t.tick(10);
  assert.deepEqual(keys(t, a), ['down'], 'the first press goes out at once');
  await t.tick(50);
  await t.run('sim.key', { player: a, key: 'buzz', edge: 'up' });
  await t.tick(60);
  for (let i = 0; i < 7; i++) await press(t, a);
  await t.tick(1500);
  assert.deepEqual(keys(t, a), ['down', 'up'], 'counted presses send no key edges');
  assert.equal(sum(counts(t, a)), 7);
  assert.equal(counts(t, a).length, 2, 'one report per 500 ms');
  assert.deepEqual(Object.keys(counts(t, a)[0]).sort(), ['key', 'n', 'player']);
  assert.equal(counts(t, a)[0].key, 'buzz');

  // A report time without a press ended the run: the next press goes out at once.
  await press(t, a);
  assert.deepEqual(keys(t, a), ['down', 'up', 'down', 'up']);

  // Other keys and players without counting keep their edges.
  await press(t, a);
  await t.run('sim.key', { player: a, key: 'up' });
  await press(t, b);
  await press(t, b);
  await t.tick(1500);
  assert.equal(t.inputs('key').filter((e) => e.player === a && e.key === 'up').length, 2);
  assert.deepEqual(keys(t, b), ['down', 'up', 'down', 'up']);
  assert.equal(counts(t, b).length, 0);
});

test('direct.set count false: the presses still counted come at once, every edge again', async () => {
  const { t, a } = await direct();
  await t.run('direct.set', { players: [a], count: true });
  await press(t, a);
  await t.run('sim.key', { player: a, key: 'buzz', edge: 'down' });
  await t.tick(40);
  assert.equal((await t.run('direct.set', { players: [a], count: false })).error, undefined);
  await t.tick(10);
  assert.equal(sum(counts(t, a)), 1, 'reported at once');
  await t.run('sim.key', { player: a, key: 'buzz', edge: 'up' });
  await t.tick(10);
  assert.deepEqual(keys(t, a), ['down', 'up'], 'the release of a counted press stays back');
  await press(t, a);
  await press(t, a);
  await t.tick(1000);
  assert.deepEqual(keys(t, a), ['down', 'up', 'down', 'up', 'down', 'up']);
  assert.equal(sum(counts(t, a)), 1);
});

test('direct.set count: arguments, direct mode, the feature, a new link hello', async () => {
  const { t, a, b } = await direct();
  assert.equal((await t.run('direct.set', { players: [a], count: 1 })).error.code, 'bad_args');
  assert.equal((await t.run('direct.set', { players: [a], count: null })).error.code, 'bad_args');
  assert.equal((await t.run('direct.set', { players: [a], on: false, count: true })).error.code, 'bad_args');

  // On together with direct mode.
  await t.run('direct.set', { players: [a, b], on: false });
  assert.equal((await t.run('direct.set', { players: [a], count: true })).error.code, 'bad_phase');
  assert.equal((await t.run('direct.set', { players: [a], on: true, count: true })).error, undefined);
  await press(t, a);
  await press(t, a);
  await t.tick(1000);
  assert.equal(sum(counts(t, a)), 1);

  // The gateway linked again: the bridge sends counting again.
  const sent = [];
  t.bridge.link.on('tx', (o) => o.cmd === 'count' && sent.push(o));
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.deepEqual(sent.map((o) => [o.n, o.on]), [[a, true]]);

  // Out of direct mode and in again: counting is off.
  await t.run('direct.set', { players: [a], on: false });
  await t.run('direct.set', { players: [a], on: true });
  await press(t, a);
  await press(t, a);
  await t.tick(1000);
  assert.equal(sum(counts(t, a)), 1);
  assert.equal(keys(t, a).length, 2 + 4);

  t.bridge.link.hello.caps = t.bridge.link.hello.caps.filter((w) => w !== 'count');
  const e = (await t.run('direct.set', { players: [b], on: true, count: true })).error;
  assert.deepEqual([e.code, e.message], ['unsupported', 'the gateway firmware cannot count presses in direct mode yet']);
  assert.ok(!t.bridge.core.direct.list().includes(b), 'nothing switched');
});
