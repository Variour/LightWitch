import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const lookOf = (t, n) => t.bridge.sim.list().find((b) => b.number === n).look;
const named = (t) => t.players().filter((p) => !p.lead && p.named).map((p) => p.number);

test('direct mode: begin, leds, raw keys, orientation, end', async () => {
  const t = await ready({ named: 2, anonymous: 0, lead: 1 });
  const [a, b] = named(t);
  const lead = t.players().find((p) => p.lead).number;
  const begin = await t.run('direct.begin', { players: [a] });
  assert.deepEqual(begin.data, { players: [a], layout: { column: 24, ring: 4, dot: 1, keys: ['up', 'right', 'down', 'left', 'center'] } });
  assert.deepEqual(t.events('direct.state').at(-1), { players: [a] });
  assert.deepEqual((await t.run('state.get')).data.direct, [a]);
  assert.equal(lookOf(t, a).source, 'direct');
  assert.ok(lookOf(t, a).leds.column.every((c) => c === '#000000'), 'dark until the first update');

  const leds = await t.run('direct.leds', { player: a, fill: 'blue', column: ['red', 'green'], ring: '#FFFFFF', dot: 'answer.center', keys: { center: 'yellow' } });
  assert.deepEqual(leds.data, {});
  await t.tick(10);
  const px = lookOf(t, a).leds;
  assert.deepEqual(px.column.slice(0, 3), ['#ff0000', '#00ff00', '#0000ff']);
  assert.deepEqual([px.ring, px.dot, px.keys], [['#ffffff', '#ffffff', '#ffffff', '#ffffff'], '#ff2896', { up: '#0000ff', right: '#0000ff', down: '#0000ff', left: '#0000ff', center: '#ffaa00' }]);
  await t.tick(100);
  await t.run('direct.leds', { player: a, dot: 'red' });
  await t.tick(10);
  assert.deepEqual([lookOf(t, a).leds.dot, lookOf(t, a).leds.ring[0]], ['#ff0000', '#000000'], 'each update is the whole picture');

  // Raw key edges; the round's input of a direct player is ignored.
  await t.run('round.start', { preset: 'choice' });
  t.bridge.sim.press(a, 'enter');
  t.bridge.sim.press(b, 'up');
  await t.tick(20);
  assert.deepEqual(t.events('input.raw'), [{ player: a, key: 'center', edge: 'down' }]);
  await t.tick(100);
  assert.deepEqual(t.events('input.raw').at(-1), { player: a, key: 'center', edge: 'up' });
  t.bridge.sim.press(a, 'up');
  await t.tick(100);
  assert.deepEqual(t.events('input.choice').map((c) => c.player), [b]);
  assert.equal(lookOf(t, a).source, 'direct');

  assert.deepEqual((await t.run('sim.turn', { player: a, orientation: 'sideways' })).data, {});
  await t.run('sim.turn', { player: b, orientation: 'flat' });
  await t.tick(20);
  assert.deepEqual(t.events('input.sensor'), [{ player: a, orientation: 'sideways' }]);
  assert.deepEqual(t.events('player.changed').slice(-2), [{ number: a, orientation: 'sideways' }, { number: b, orientation: 'flat' }]);
  assert.equal(t.bridge.sim.list().find((x) => x.number === b).orientation, 'flat');
  assert.equal((await t.run('sim.turn', { player: a, orientation: 'upside-down' })).error.code, 'bad_args');
  assert.equal((await t.run('sim.turn', { player: 77, orientation: 'flat' })).error.code, 'unknown_player');

  assert.equal((await t.run('direct.leds', { player: b, dot: 'red' })).error.code, 'bad_phase');
  assert.equal((await t.run('direct.leds', { player: a, column: Array(25).fill('red') })).error.code, 'bad_args');
  assert.equal((await t.run('direct.leds', { player: a, keys: { buzz: 'red' } })).error.code, 'bad_args');
  assert.equal((await t.run('direct.leds', { player: a, dot: 'pink' })).error.code, 'bad_args');
  assert.deepEqual((await t.run('direct.begin', { players: [lead] })).data.players, [a, lead].sort((x, y) => x - y), 'the lead device takes part');

  const end = await t.run('direct.end', { players: [a] });
  assert.deepEqual(end.data, { players: [lead] });
  assert.deepEqual(t.events('direct.state').at(-1), { players: [lead] });
  assert.equal(lookOf(t, a).source, 'house', 'back in the running round');
  t.bridge.sim.press(a, 'left');
  await t.tick(50);
  assert.deepEqual(t.events('input.choice').at(-1).player, a);

  await t.run('session.end');
  await t.tick(5200);
  assert.deepEqual(t.events('direct.state').at(-1), { players: [] }, 'the end of the session ends direct mode');
  assert.deepEqual((await t.run('state.get')).data.direct, []);
});

test('direct mode ends when the controlling client disconnects', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = named(t);
  await t.run('direct.begin', { players: [a, b] });
  assert.equal(lookOf(t, a).source, 'direct');
  const viewer = { name: 'screen', send: () => {} };
  t.bridge.host.attach(viewer);
  await t.run('hello', { role: 'view' }, viewer);
  t.bridge.host.detach(viewer);
  await t.tick(50);
  assert.deepEqual((await t.run('state.get')).data.direct, [a, b], 'a viewer leaving changes nothing');
  t.bridge.host.detach(t.client);
  await t.tick(200);
  assert.deepEqual(t.bridge.core.direct.list(), []);
  assert.notEqual(lookOf(t, a).source, 'direct');
  assert.notEqual(lookOf(t, b).source, 'direct');
  assert.ok(t.bridge.core.session, 'the session stays');
});

test('direct mode takes no player who plays anonymously', async () => {
  const t = await ready({ named: 1, anonymous: 3, anonymity: 'hidden' });
  const visible = t.numberOf(true);
  const anon = t.numberOf(false);
  const r = await t.run('direct.begin', { players: [visible, anon] });
  assert.deepEqual([r.error.code, r.error.message], ['anonymous', `player ${anon} plays anonymously and takes no part in direct mode`]);
  assert.equal(t.events('direct.state').length, 0);
  assert.ok(t.bridge.sim.devices.every((d) => !d.direct), 'nothing reached the gateway');
  assert.equal((await t.run('direct.begin', { players: [404] })).error.code, 'unknown_player');
  assert.equal((await t.run('direct.begin', { players: [] })).error.code, 'bad_args');
  assert.equal((await t.run('direct.begin', { players: [visible, visible] })).error.code, 'bad_args');
  // The gateway refuses too.
  const pending = t.bridge.link.request({ ns: 'game', cmd: 'direct', n: anon, on: true }).catch((e) => e);
  await t.tick(20);
  const gw = await pending;
  assert.deepEqual([gw.code, gw.field], ['anonymous', undefined]);
});

test('at most 60 players in direct mode at once', async () => {
  const t = await ready({ named: 62, anonymous: 0 });
  const all = named(t);
  assert.equal((await t.run('direct.begin', { players: all.slice(0, 61) })).error.code, 'bad_args');
  await t.run('direct.begin', { players: all.slice(0, 30) });
  const over = await t.run('direct.begin', { players: all.slice(30, 61) });
  assert.deepEqual([over.error.code, over.error.message], ['bad_args', 'at most 60 players in direct mode at once']);
  assert.equal((await t.run('direct.begin', { players: all.slice(20, 60) })).data.players.length, 60, 'players already in direct mode count once');
  assert.equal(t.bridge.sim.devices.filter((d) => d.direct).length, 60);
  await t.run('direct.end');
  assert.deepEqual((await t.run('state.get')).data.direct, []);
});

test('direct.leds: at most 20 updates per second per player, the latest wins', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = named(t);
  await t.run('direct.begin', { players: [a, b] });
  const sent = [];
  t.bridge.link.on('tx', (o) => o.cmd === 'leds' && sent.push(o));
  const leds = (args) => t.bridge.host.run(t.client, 'direct.leds', args);
  const colors = ['#000001', '#000002', '#000003', '#000004'];
  for (const c of colors) await leds({ player: a, dot: c });
  await leds({ player: b, dot: 'red' });
  assert.deepEqual(sent.map((o) => [o.n, o.dot]), [[a, '#000001'], [b, '#ff0000']], 'the first goes out at once, the next ones wait');
  assert.ok(sent.every((o) => o.id === undefined), 'no reply wanted');
  await t.tick(50);
  assert.deepEqual(sent.map((o) => o.dot), ['#000001', '#ff0000', '#000004'], 'the latest replaced the waiting ones');

  sent.length = 0;
  for (let i = 0; i < 100; i++) {
    await leds({ player: a, dot: `#0000${(i + 16).toString(16).padStart(2, '0')}` });
    await t.tick(10);
  }
  await t.tick(50);
  assert.ok(sent.length <= 21, `${sent.length} updates in 1 s`);
  assert.equal(sent.at(-1).dot, '#000073', 'the last update arrives');
  assert.equal(lookOf(t, a).leds.dot, '#000073');
});

test('direct mode and its last picture come back after the gateway links again', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a] = named(t);
  await t.run('direct.begin', { players: [a] });
  await t.run('direct.leds', { player: a, fill: 'green' });
  await t.tick(20);
  // A gateway that restarted has forgotten direct mode.
  const d = t.bridge.sim.devices.find((x) => x.n === a);
  d.direct = false;
  d.leds = null;
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.equal(lookOf(t, a).source, 'direct');
  assert.equal(lookOf(t, a).leds.dot, '#00ff00');
  assert.deepEqual(t.events('direct.state').at(-1), { players: [a] });
});
