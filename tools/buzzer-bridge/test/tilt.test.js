import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const named = (t) => t.players().filter((p) => !p.lead && p.named).map((p) => p.number);

async function until(t, at) {
  t.clock.advance(at - t.clock.now());
  for (let i = 0; i < 5; i++) await Promise.resolve();
}

async function direct(opts = {}) {
  const t = await ready({ named: 2, anonymous: 0, ...opts });
  const [a, b] = named(t);
  await t.run('direct.begin', { players: [a] });
  return { t, a, b };
}

const tilts = (t) => t.events('input.tilt').map((e) => [e.player, e.x, e.y]);

test('direct.tilt: zero at the start, changes at most hz times a second, once a second without', async () => {
  const { t, a } = await direct();
  assert.ok(t.bridge.core.features().includes('tilt'));
  assert.deepEqual((await t.run('sim.tilt', { player: a, x: 30, y: -10 })).data, {});
  const t0 = t.clock.now();
  assert.deepEqual((await t.run('direct.tilt', { player: a, hz: 10 })).data, {});
  await until(t, t0 + 60);
  assert.deepEqual(tilts(t), [[a, 0, 0]], 'the posture at the start is zero');

  await t.run('sim.tilt', { player: a, x: 50, y: -10 });
  await until(t, t0 + 260);
  await t.run('sim.tilt', { player: a, x: 51, y: -10 });
  await until(t, t0 + 410);
  assert.deepEqual(tilts(t), [[a, 0, 0], [a, 20, 0]], 'a change below 2 stays back');
  await t.run('sim.tilt', { player: a, x: 30, y: 60 });
  await t.run('sim.tilt', { player: a, x: 30, y: 100 });
  await until(t, t0 + 460);
  await t.run('sim.tilt', { player: a, x: 30, y: 30 });
  await until(t, t0 + 610);
  assert.deepEqual(tilts(t).slice(2), [[a, 0, 100], [a, 0, 40]], 'clamped at 100, at most 10 a second');

  await until(t, t0 + 1660);
  assert.deepEqual(tilts(t).slice(4), [[a, 0, 40]], 'still: once a second');
});

test('direct.tilt: zero again, hz changes keep the zero, the end, 12 at once, caps, the feature', async () => {
  const t = await ready({ named: 14, anonymous: 0 });
  const players = named(t);
  const [a, b] = players;
  await t.run('direct.begin', { players });
  await t.run('sim.tilt', { player: a, x: 20, y: 20 });
  await t.run('direct.tilt', { player: a, hz: 20 });
  await t.tick(100);
  await t.run('sim.tilt', { player: a, x: 40, y: 20 });
  await t.run('direct.tilt', { player: a, hz: 5 });
  await t.tick(200);
  assert.deepEqual(tilts(t), [[a, 0, 0], [a, 20, 0]], 'a new hz keeps the zero');
  await t.run('direct.tilt', { player: a, hz: 5, zero: true });
  await t.tick(100);
  assert.deepEqual(tilts(t).at(-1), [a, 0, 0], 'zero: the posture now');
  assert.deepEqual((await t.run('direct.tilt', { player: a, hz: null })).data, {});
  await t.run('sim.tilt', { player: a, x: -40, y: 0 });
  const count = t.events('input.tilt').length;
  await t.tick(1500);
  assert.equal(t.events('input.tilt').length, count, 'ended');

  for (const n of players.slice(0, 12)) assert.deepEqual((await t.run('direct.tilt', { player: n, hz: 5 })).data, {});
  assert.equal((await t.run('direct.tilt', { player: players[12], hz: 5 })).error.code, 'busy');
  assert.deepEqual((await t.run('direct.tilt', { player: b, hz: 10 })).data, {}, 'a player with tilt may change it');

  assert.equal((await t.run('direct.tilt', { player: a, hz: 4 })).error.code, 'bad_args');
  assert.equal((await t.run('direct.tilt', { player: a, hz: 21 })).error.code, 'bad_args');
  assert.equal((await t.run('direct.tilt', { player: a, hz: 10, zero: 1 })).error.code, 'bad_args');
  assert.equal((await t.run('sim.tilt', { player: a, x: 101, y: 0 })).error.code, 'bad_args');
  const d = t.bridge.sim.devices.find((x) => x.n === a);
  d.caps = d.caps.filter((w) => w !== 'tilt');
  t.bridge.sim._deviceLine(d);
  await t.tick(50);
  let e = (await t.run('direct.tilt', { player: a, hz: 10 })).error;
  assert.deepEqual([e.code, e.message], ['unsupported', `player ${a} has no tilt for direct.tilt`], 'a board without tilt');
  assert.deepEqual((await t.run('direct.tilt', { player: a, hz: null })).data, {}, 'ending always works');
  assert.equal((await t.run('sim.tilt', { player: 999, x: 0, y: 0 })).error.code, 'unknown_player');
  await t.run('direct.end', { players: [a] });
  assert.equal((await t.run('direct.tilt', { player: a, hz: 10 })).error.code, 'bad_phase');
  t.bridge.link.hello.caps = ['beat', 'direct', 'scene'];
  e = (await t.run('direct.tilt', { player: b, hz: 10 })).error;
  assert.deepEqual([e.code, e.message], ['unsupported', 'the gateway firmware has no tilt in direct mode yet']);
});

test('a new link hello: the bridge sends the tilt again without zero', async () => {
  const { t, a } = await direct();
  await t.run('direct.tilt', { player: a, hz: 10, zero: true });
  const sent = [];
  t.bridge.link.on('tx', (o) => o.cmd === 'tilt' && sent.push(o));
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.deepEqual(sent.map((o) => [o.n, o.hz, o.zero]), [[a, 10, undefined]]);
});
