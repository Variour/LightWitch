import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

test('a gateway refusal carries the field it named', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  await t.run('round.start', { preset: 'buzz' });
  t.bridge.host.handle(t.client, { id: 'w', cmd: 'round.winner', args: { player: 4242 } });
  await t.tick(100);
  assert.deepEqual(t.got.find((m) => m.re === 'w').error, { code: 'bad_field', message: 'winner must be 0-999 or a pseudonym of this round', field: 'winner' });
  const missing = await scriptedReady({ answer: (c) => (c.cmd === 'session' ? [{ ns: 'link', ev: 'error', id: c.id, code: 'no_session', refNs: 'game', refCmd: 'session', msg: 'busy' }] : undefined) });
  const err = (await missing.run('session.open')).error;
  assert.equal(err.code, 'no_session');
  assert.equal(err.field, undefined);
});

test('requestAll: several commands in one write, one promise each', async () => {
  const t = await scriptedReady();
  const before = t.writes.length;
  const [a, b] = t.bridge.link.requestAll([
    { ns: 'game', cmd: 'session', session: 7, channel: 6, login: true },
    { ns: 'game', cmd: 'round', round: 3, type: 'idle' },
  ]);
  const got = [];
  a.then((ev) => got.push(ev.ev));
  b.then((ev) => got.push(ev.ev));
  await t.tick(20);
  assert.deepEqual(t.writes.slice(before)[0].map((c) => c.cmd), ['session', 'round']);
  assert.deepEqual(got, ['session', 'state']);
});

test('gateway status: mac, features from the hello, stats from the last ping', async () => {
  const t = await scriptedReady({
    hello: { spaces: { link: 0, game: 0, config: 0, fleet: 0, test: 0 }, caps: ['scene', 'direct'], mac: '02:5a:00:00:00:99' },
  });
  let g = (await t.run('state.get')).data.gateway;
  assert.equal(g.connected, true);
  assert.equal(g.mac, '02:5a:00:00:00:99');
  assert.equal(g.firmware, 'aaaa0001');
  assert.deepEqual(g.features, ['config', 'countdown', 'direct', 'fleet', 'scene', 'verdict']);
  assert.equal(g.stats, null);
  await t.tick(2500);
  g = (await t.run('state.get')).data.gateway;
  assert.deepEqual(g.stats, { uptimeMs: 5000, rxFrames: 10, txFrames: 20, rxOverflow: 0, dropped: 1 });
  assert.equal(t.events('bridge.status').at(-1).stats, undefined, 'no stats in the event');

  const old = await scriptedReady({ hello: { proto: 1, spaces: { link: 0, game: 0 } } });
  assert.deepEqual((await old.run('state.get')).data.gateway.features, []);
});

test('connected only once the session replay is in', async () => {
  const running = { ns: 'game', ev: 'session', session: 42, channel: 3, fleet: 0, login: false, active: true, anonymity: 'hidden', ask: false };
  const t = await scriptedReady({ replay: [running] });
  const order = t.got.filter((m) => m.ev === 'session.state' || m.ev === 'bridge.status').map((m) => [m.ev, m.data.connected ?? m.data.active]);
  assert.deepEqual(order, [['session.state', true], ['bridge.status', true]], 'the session comes before connected');
  assert.equal(t.bridge.core.snapshot().session.channel, 3);

  const silent = await scriptedReady({ replay: [] });
  assert.equal(silent.events('bridge.status').length, 0);
  assert.equal(silent.bridge.core.status().connected, false);
  await silent.tick(500);
  assert.equal(silent.events('bridge.status').at(-1).connected, true, '500 ms after a hello without replay');
});
