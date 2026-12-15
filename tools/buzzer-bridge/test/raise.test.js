import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, setup } from './helpers.js';

const named = (t) => t.players().filter((p) => p.named && !p.lead).map((p) => p.number);

test('raise: hands up in line, down with the center key, called on with answering', async () => {
  const t = await ready({ named: 3, anonymous: 0, anonymity: null });
  const [a, b, c] = named(t);
  const start = await t.run('round.start', { preset: 'raise' });
  assert.equal(start.data.preset, 'raise');
  assert.equal(start.data.answering, null);
  const gw = t.bridge.sim.round;
  assert.deepEqual([gw.type, gw.keys, gw.raise], ['race', { buzz: 'white' }, true]);

  t.bridge.sim.press(b, 'buzz');
  await t.tick(20);
  t.bridge.sim.press(a, 'buzz');
  await t.tick(20);
  t.bridge.sim.press(c, 'buzz');
  await t.tick(50);
  assert.deepEqual(t.inputs('raise').map((i) => [i.player, i.rank]), [[b, 1], [a, 2], [c, 3]]);

  // b puts the hand down and raises it again: the end of the line.
  t.bridge.sim.press(b, 'enter');
  await t.tick(50);
  assert.deepEqual(t.inputs('release').map((i) => i.player), [b]);
  t.bridge.sim.press(b, 'buzz');
  await t.tick(50);
  assert.deepEqual(t.inputs('raise').at(-1).player, b);
  assert.ok(t.inputs('raise').at(-1).rank > 3);

  // a is called on: its hand goes down, it cannot raise it while it has the turn.
  const call = await t.run('round.set', { answering: a });
  assert.equal(call.data.answering, a);
  await t.tick(50);
  assert.deepEqual(t.inputs('release').map((i) => i.player), [b, a]);
  t.bridge.sim.press(a, 'buzz');
  await t.tick(50);
  assert.equal(t.inputs('raise').filter((i) => i.player === a).length, 1);
  await t.run('round.set', { answering: null });
  t.bridge.sim.press(a, 'buzz');
  await t.tick(50);
  assert.equal(t.inputs('raise').filter((i) => i.player === a).length, 2);
});

test('raise: no options, and only on a gateway with the feature', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const bad = await t.run('round.start', { preset: 'raise', answers: 2 });
  assert.equal(bad.error.code, 'bad_args');
  t.bridge.link.hello.caps = t.bridge.link.hello.caps.filter((w) => w !== 'raise');
  const old = await t.run('round.start', { preset: 'raise' });
  assert.equal(old.error.code, 'unsupported');
});

test('help key: an input once per mark, in the session and outside it', async () => {
  const t = await ready({ named: 2, anonymous: 0, anonymity: null });
  const [a] = named(t);
  const mac = t.players().find((p) => p.number === a).mac;
  await t.run('sim.key', { player: a, key: 'r1' });
  await t.tick(50);
  assert.deepEqual(t.inputs('help'), [{ buzzer: mac, player: a }]);
  // Again within 10 s: the buzzer makes no new mark.
  await t.run('sim.key', { player: a, key: 'r1' });
  await t.tick(50);
  assert.equal(t.inputs('help').length, 1);
  await t.tick(10000);
  await t.run('sim.key', { player: a, key: 'r1' });
  await t.tick(50);
  assert.equal(t.inputs('help').length, 2);

  // Outside a session the fleet status carries the mark, once per number.
  const s = setup({ named: 1, anonymous: 0 });
  await s.tick(50);
  await s.run('hello', { api: 1, client: 'test', role: 'control' });
  const free = s.bridge.sim.list()[0].mac;
  assert.ok(s.bridge.sim.press(free, 'r1'));
  await s.tick(50);
  s.bridge.sim._fleetStatus([s.bridge.sim.devices[0]]);
  await s.tick(50);
  assert.deepEqual(s.inputs('help'), [{ buzzer: free, player: null }]);
});
