import { test } from 'node:test';
import assert from 'node:assert/strict';
import { scriptedReady } from './helpers.js';

// The hub acts from its own menu (game hub): `did` reports what it did, the
// bridge takes the new state and keeps the gateway's round; `do` wishes the
// client's next or previous step.

const MAC = (i) => `02:00:00:00:00:${i.toString(16).padStart(2, '0')}`;
const join = (i, extra = {}) => ({ ns: 'game', ev: 'join', mac: MAC(i), n: i, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: false, rejoin: false, ...extra });
const hub = (fields) => ({ ns: 'game', ev: 'hub', ...fields });

async function withPlayers() {
  const t = await scriptedReady();
  await t.run('session.open');
  t.push(join(1, { pressed: true }), join(2, { pressed: true }));
  await t.tick(100);
  assert.equal(t.players().length, 2);
  return t;
}

test('hub did close and correct: the bridge takes them and sends no round again', async () => {
  const t = await withPlayers();
  const start = await t.run('round.start', { preset: 'choice', answers: 4 });
  const id = start.data.round;
  const rounds = t.sent('game', 'round').length;
  t.push(hub({ did: 'close', round: id }), { ns: 'game', ev: 'state', round: id, seq: 2, type: 'choice', phase: 'closed', changed: true, sinceOpenMs: 4000, closedAtMs: 0 });
  await t.tick(50);
  assert.equal(t.events('round.state').at(-1).phase, 'closed');
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'close', done: true, round: id });
  t.push(hub({ did: 'correct', round: id, correct: 2 }));
  await t.tick(50);
  assert.equal(t.events('round.state').at(-1).correct, 2);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'correct', done: true, round: id, correct: 2 });
  assert.equal(t.sent('game', 'round').length, rounds, 'no round went out again');
  // Another round number: dropped.
  t.push(hub({ did: 'close', round: id + 50 }));
  await t.tick(50);
  assert.equal(t.events('hub.action').length, 2);
});

test('hub did: the client hears the action before the state it changed', async () => {
  const t = await withPlayers();
  const start = await t.run('round.start', { preset: 'choice', answers: 4 });
  const from = t.got.length;
  t.push(hub({ did: 'correct', round: start.data.round, correct: 2 }), hub({ did: 'login', on: false }), hub({ did: 'release', n: 2, mac: MAC(2) }), hub({ did: 'start', round: 7002, preset: 'buzz' }));
  await t.tick(50);
  const order = t.got.slice(from)
    .filter((m) => ['hub.action', 'round.state', 'session.state', 'player.left'].includes(m.ev))
    .map((m) => (m.ev === 'hub.action' ? m.data.action : m.ev));
  assert.deepEqual(order, ['correct', 'round.state', 'login', 'session.state', 'release', 'player.left', 'start', 'round.state']);
});

test('hub did verdict, release, login, mode, end; do next and back', async () => {
  const t = await withPlayers();
  const start = await t.run('round.start', { preset: 'buzz' });
  const id = start.data.round;
  t.push(hub({ did: 'verdict', round: id, n: 1, verdict: 'wrong' }));
  await t.tick(50);
  const st = t.events('round.state').at(-1);
  assert.deepEqual([st.winner, st.verdict], [1, 'wrong']);
  t.push(hub({ did: 'release', n: 2, mac: MAC(2) }));
  await t.tick(50);
  assert.deepEqual(t.events('player.left').at(-1), { number: 2 });
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'release', done: true, player: 2, buzzer: MAC(2) });
  for (const line of [hub({ did: 'login', on: false }), hub({ did: 'mode', anonymity: 'secret' }), hub({ do: 'next' }), hub({ do: 'back' }), hub({ did: 'end' })]) t.push(line);
  await t.tick(50);
  assert.deepEqual(t.events('hub.action').slice(-5), [
    { action: 'login', done: true, on: false },
    { action: 'mode', done: true, anonymity: 'secret' },
    { action: 'next', done: false },
    { action: 'back', done: false },
    { action: 'end', done: true },
  ]);
  assert.equal(t.sent('game', 'release').length, 0, 'the hub released it already');
});

test('hub did login, mode and end: the bridge keeps the session of the hub, sends none over it', async () => {
  const t = await withPlayers();
  const sessions = t.sent('game', 'session').length;
  const line = (fields) => ({ ns: 'game', ev: 'session', session: t.bridge.core.session.id, channel: t.bridge.core.session.channel, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false, ...fields });
  t.push(hub({ did: 'login', on: false }), line({ login: false }));
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).login, false);
  t.push(hub({ did: 'mode', anonymity: 'secret' }), line({ login: false, anonymity: 'secret' }));
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).anonymity, 'secret');
  t.push(hub({ did: 'ask', on: true }), line({ login: true, anonymity: 'secret', ask: true }));
  await t.tick(50);
  assert.deepEqual([t.events('session.state').at(-1).ask, t.events('session.state').at(-1).login], [true, true], 'asking opens login');
  assert.equal(t.sent('game', 'session').length, sessions, 'no session went out again');
  t.push(hub({ did: 'end' }), { ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false });
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).active, false);
  assert.equal(t.sent('game', 'session').length, sessions, 'the ended session was not sent again');
});

test('hub did start: the hub round runs, a join from the hub is admitted with login closed', async () => {
  const t = await withPlayers();
  t.push(hub({ did: 'start', round: 7000, preset: 'scale', anonymous: true, seconds: 20 }));
  await t.tick(50);
  const sc = t.events('round.state').at(-1);
  assert.deepEqual([sc.preset, sc.anonymous, sc.scale.min, sc.scale.max, sc.scale.red, sc.scale.green], ['scale', true, 1, 10, 3, 8]);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'start', done: true, round: 7000, preset: 'scale', anonymous: true, seconds: 20 });
  await t.run('round.start', { preset: 'pause' });
  t.push(hub({ did: 'start', round: 7001, preset: 'choice', answers: 3 }), { ns: 'game', ev: 'state', round: 7001, seq: 1, type: 'choice', phase: 'open', changed: true, sinceOpenMs: 0, closedAtMs: null });
  await t.tick(50);
  const st = t.events('round.state').at(-1);
  assert.deepEqual([st.round, st.preset, st.phase, st.answers, st.hub, st.adopted], [7001, 'choice', 'open', ['up', 'right', 'down'], true, true]);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'start', done: true, round: 7001, preset: 'choice', answers: ['up', 'right', 'down'] });
  assert.equal(t.sent('game', 'round').filter((c) => c.round !== 7001 && c.type !== 'idle').length, 0, 'no round of the bridge over it');
  // A value in the hub's round counts like any.
  t.push({ ns: 'game', ev: 'value', n: 1, round: 7001, v: 2, vseq: 1, t: 900, arr: 1, late: false, rssi: -50, bat: 80 });
  await t.tick(50);
  assert.equal(t.events('input.choice').at(-1).answer, 2);
  // Login closed, a buzzer the hub took in: admitted.
  assert.equal((await t.run('session.close')).error, undefined);
  t.push(join(3, { hub: true }));
  await t.tick(100);
  assert.ok(t.players().some((p) => p.number === 3));
  t.push(join(4));
  await t.tick(100);
  assert.ok(!t.players().some((p) => p.number === 4), 'without hub: not with login closed');
});
