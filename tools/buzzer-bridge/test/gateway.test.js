import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

// bridge.status names a restart of the gateway once.
const restarts = (t) => t.events('bridge.status').filter((s) => s.restarted).map((s) => s.restarted);

test('a gateway refusal carries the field it named', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  await t.run('round.start', { preset: 'buzz' });
  t.bridge.host.handle(t.client, { id: 'w', cmd: 'round.set', args: { winner: 4242 } });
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

test('gateway status: mac from the hello, stats from the last ping', async () => {
  const t = await scriptedReady({
    hello: { spaces: { link: 0, game: 0, config: 0, fleet: 0, test: 0 }, caps: ['scene', 'direct'], mac: '02:5a:00:00:00:99' },
  });
  let g = (await t.run('state.get')).data.gateway;
  assert.equal(g.connected, true);
  assert.equal(g.mac, '02:5a:00:00:00:99');
  assert.equal(g.firmware, 'aaaa0001');
  assert.equal(g.stats, null);
  await t.tick(2500);
  g = (await t.run('state.get')).data.gateway;
  assert.deepEqual(g.stats, { uptimeMs: 5000, rxFrames: 10, txFrames: 20, rxOverflow: 0, dropped: 1 });
  assert.equal('features' in g, false, 'what a device can do stands in its caps');
  const sent = t.events('bridge.status').filter((s) => s.stats);
  assert.deepEqual(sent.at(-1).stats, g.stats, 'the event carries the stats');
  await t.tick(5000);
  assert.equal(t.events('bridge.status').filter((s) => s.stats).length, sent.length, 'at most every 10 s');
  await t.tick(6000);
  assert.equal(t.events('bridge.status').filter((s) => s.stats).length, sent.length + 1);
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

test('gateway restart: session and running round again in one write, then the review', async () => {
  const t = await scriptedReady();
  await t.run('session.open', { fleet: 12, anonymity: 'secret' });
  const round = (await t.run('round.start', { preset: 'buzz' })).data.round;
  await t.run('session.set', { review: true });
  t.push({ ns: 'game', ev: 'join', mac: '02:00:00:00:00:21', n: 3, fw: 'f00d0001', proto: 2, fleet: 12, bat: 70, chg: false, rssi: -40, pressed: true, rejoin: false, named: true, chosen: false });
  await t.tick(50);
  assert.equal(t.players().length, 1);
  const before = t.writes.length;

  // The gateway restarts: its port goes away and comes back without a session.
  t.transport.emit('close');
  await t.tick(20);
  assert.equal(t.events('bridge.status').at(-1).connected, false);
  t.transport.emit('open', { path: 'scripted' });
  await t.tick(50);
  const writes = t.writes.slice(before).filter((w) => w[0].ns === 'game');
  assert.deepEqual(writes[0].map((c) => c.cmd), ['session', 'round'], 'one write');
  assert.deepEqual([writes[0][0].session, writes[0][0].fleet, writes[0][0].anonymity, writes[0][0].login], [t.bridge.core.session.id, 12, 'secret', true]);
  assert.deepEqual([writes[0][1].round, writes[0][1].type, writes[0][1].phase], [round, 'race', 'open']);
  assert.deepEqual(writes[1].map((c) => [c.cmd, c.on]), [['review', true]]);
  assert.deepEqual(restarts(t), [{ round }]);
  assert.equal(t.events('bridge.status').at(-1).connected, true);
  assert.equal(t.events('player.left').length, 0, 'the players stay');
  assert.equal((await t.run('state.get')).data.session.active, true);
});

test('gateway restart without a round', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  t.transport.emit('close');
  t.transport.emit('open', { path: 'scripted' });
  await t.tick(50);
  assert.deepEqual(restarts(t), [{ round: null }]);
});

test('a session line that differs gets the session again; a state line that differs the round', async () => {
  const t = await scriptedReady();
  const s = (await t.run('session.open', { channel: 4 })).data;
  const id = t.bridge.core.session.id;
  const sessions = () => t.sent('game', 'session').length;
  const line = { ns: 'game', ev: 'session', session: id, channel: 4, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false };
  let n = sessions();
  t.push(line);
  await t.tick(50);
  assert.equal(sessions(), n, 'the same session: nothing to send');
  for (const change of [{ login: false }, { channel: 5 }, { fleet: 3 }, { anonymity: 'secret' }, { ask: true }]) {
    n = sessions();
    t.push({ ...line, ...change });
    await t.tick(50);
    assert.equal(sessions(), n + 1, JSON.stringify(change));
    assert.deepEqual(t.sent('game', 'session').at(-1), { ns: 'game', cmd: 'session', id: t.sent('game', 'session').at(-1).id, session: id, channel: 4, fleet: 0, login: true, anonymity: 'hidden', ask: false });
  }
  assert.deepEqual((await t.run('state.get')).data.session, s, 'the bridge keeps its session');

  const r = (await t.run('round.start', { preset: 'choice', announce: true })).data;
  const rounds = () => t.sent('game', 'round').length;
  const state = { ns: 'game', ev: 'state', round: r.round, seq: 1, type: 'choice', phase: 'announced', changed: false, sinceOpenMs: null, closedAtMs: null };
  n = rounds();
  t.push(state);
  await t.tick(50);
  assert.equal(rounds(), n, 'the same round and phase');
  t.push({ ...state, phase: 'closed' });
  t.push({ ...state, round: 0, type: 'idle', phase: null });
  await t.tick(50);
  assert.equal(rounds(), n + 2);
  assert.deepEqual([t.sent('game', 'round').at(-1).round, t.sent('game', 'round').at(-1).phase], [r.round, 'announced']);
  assert.equal(t.events('round.state').at(-1).phase, 'announced');
});

test('a running session of the gateway that the bridge did not open: taken over', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  await t.run('round.start', { preset: 'choice' });
  const rounds = t.sent('game', 'round').length;
  t.push(
    { ns: 'game', ev: 'session', session: 999, channel: 2, fleet: 0, login: false, active: true, anonymity: 'hidden', ask: false },
    { ns: 'game', ev: 'state', round: 77, seq: 3, type: 'scale', phase: 'open', changed: false, sinceOpenMs: 100, closedAtMs: null },
  );
  await t.tick(50);
  assert.equal(t.bridge.core.session.id, 999);
  assert.equal(t.events('round.state').at(-2).phase, 'ended');
  assert.deepEqual([t.events('round.state').at(-1).round, t.events('round.state').at(-1).adopted], [77, true]);
  assert.equal(t.sent('game', 'round').length, rounds, 'the old round does not go to the other session');
});
