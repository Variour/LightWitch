import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

const state = (t) => t.events('session.state').at(-1);
const named = (t) => t.players().filter((p) => p.named && !p.lead && p.person === 1).map((p) => p.number);
const seen = (t) => t.players().map((p) => [p.number, p.device, p.person, p.people]).sort((a, b) => a[0] - b[0]);
const setup = (opts = {}) => ready({ named: 2, anonymous: 0, anonymity: null, ...opts });
const key = (t, player, k, more = {}) => t.run('sim.key', { player, key: k, ...more });

// Two buzzers, two people at the first one; the option on.
async function shared(opts) {
  const t = await setup(opts);
  const [a, b] = named(t);
  await t.run('session.set', { shared: 'ask' });
  await key(t, a, 'up');
  await t.tick(50);
  return { t, a, b, a2: 500 + (a - 1) * 3 + 1 };
}

test('shared: off by default, the people set their number at the buzzer', async () => {
  const t = await setup();
  const [a, b] = named(t);
  assert.ok(t.bridge.core.features().includes('share'));
  assert.equal(state(t).shared, 'off');
  assert.deepEqual(seen(t), [[a, a, 1, 1], [b, b, 1, 1]]);
  await key(t, a, 'up');
  assert.equal(t.players().length, 2, 'the option is off');

  const ask = await t.run('session.set', { shared: 'ask' });
  assert.equal(ask.data.shared, 'ask');
  assert.equal(state(t).shared, 'ask');
  await key(t, a, 'up');
  await key(t, a, 'up');
  await key(t, b, 'down');
  await t.tick(50);
  const first = 500 + (a - 1) * 3;
  assert.deepEqual(seen(t), [[a, a, 1, 3], [b, b, 1, 1], [first + 1, a, 2, 3], [first + 2, a, 3, 3]]);
  const joined = t.events('player.joined').at(-1);
  assert.deepEqual([joined.buzzer, joined.named, joined.operator, joined.avatar], [t.players().find((p) => p.number === a).mac, true, false, null]);

  await key(t, a, 'down');
  await t.tick(50);
  assert.deepEqual(t.events('player.left').at(-1), { number: first + 2 });
  await t.run('round.start', { preset: 'buzz' });
  await t.tick(50);
  assert.equal(state(t).shared, 'on', 'the first round ends the question');
  await t.run('round.start', { preset: 'pause' });
  await key(t, a, 'up');
  await t.tick(50);
  assert.equal(t.players().length, 3);

  await t.run('session.set', { shared: 'off' });
  await t.tick(50);
  assert.deepEqual(seen(t), [[a, a, 1, 1], [b, b, 1, 1]]);
  assert.equal(state(t).shared, 'off');
});

test('shared: in a choice round each person answers in turn', async () => {
  const { t, a, b, a2 } = await shared();
  const round = await t.run('round.start', { preset: 'choice', answers: 4 });
  assert.equal(round.data.players, 3);
  await key(t, a, 'up');
  await key(t, a, 'right');
  await t.tick(50);
  assert.deepEqual(t.inputs('choice').map((i) => [i.player, i.answer]), [[a, 1]], 'a second press counts for nobody');
  await t.tick(1300);
  await key(t, a, 'right');
  await key(t, b, 'right');
  await t.tick(50);
  assert.deepEqual(t.inputs('choice').map((i) => [i.player, i.answer]), [[a, 1], [a2, 2], [b, 2]]);
  assert.deepEqual([t.events('round.tally').at(-1).answered, t.events('round.tally').at(-1).counts], [3, { 1: 1, 2: 2 }]);

  // The centre key takes back the last answer, the person is on again.
  await key(t, a, 'center');
  await t.tick(50);
  assert.deepEqual(t.inputs('release').map((i) => i.player), [a2]);
  await key(t, a, 'left');
  await t.tick(50);
  assert.deepEqual([t.inputs('choice').at(-1).player, t.inputs('choice').at(-1).answer], [a2, 4]);
});

test('shared: the big button passes on; votes and scale', async () => {
  const { t, a, a2 } = await shared();
  await t.run('round.start', { preset: 'choice', answers: 2 });
  await key(t, a, 'buzz');
  await key(t, a, 'up');
  await t.tick(1300);
  await key(t, a, 'down');
  await t.tick(50);
  assert.deepEqual(t.inputs('choice').map((i) => i.player), [a2, a], 'person 1 waited');

  await t.run('round.start', { preset: 'votes', votes: 2, answers: 4 });
  for (const k of ['up', 'up']) await key(t, a, k);
  await t.tick(1300);
  await key(t, a, 'left');
  await t.tick(50);
  assert.deepEqual(t.inputs('votes').map((i) => [i.player, i.votes]), [[a, [1, 0, 0, 0]], [a, [2, 0, 0, 0]], [a2, [0, 0, 0, 1]]]);

  await t.run('round.start', { preset: 'scale', min: 1, max: 5 });
  await key(t, a, 'up');
  await key(t, a, 'up');
  await key(t, a, 'buzz');
  await key(t, a, 'down');
  await t.tick(50);
  assert.deepEqual(t.inputs('value').map((i) => i.player), [a, a, a2]);
  await t.tick(5100 + 1300);
  await key(t, a, 'down');
  await t.tick(50);
  assert.equal(t.inputs('value').at(-1).player, a2, 'every answer is in: the buzzer stays with the last one');
});

test('shared: a round that is not per person takes the buzzer as one', async () => {
  const { t, a } = await shared();
  for (const args of [{ preset: 'buzz' }, { preset: 'scale', min: 1, max: 10, via: 'tilt' }]) assert.equal((await t.run('round.start', args)).data.players, 2, args.preset);
  await t.run('round.start', { preset: 'buzz' });
  await key(t, a, 'buzz');
  await key(t, a, 'buzz');
  await t.tick(1300);
  await key(t, a, 'buzz');
  await t.tick(50);
  assert.deepEqual(t.inputs('buzz').map((i) => i.player), [a]);
});

test('shared: an anonymous round names nobody and counts every person', async () => {
  const { t, a, b } = await shared();
  await t.run('round.start', { preset: 'choice', answers: 2, anonymous: true });
  await key(t, a, 'up');
  await t.tick(1300);
  await key(t, a, 'down');
  await key(t, b, 'down');
  await t.tick(50);
  await t.run('round.set', { open: false });
  await t.tick(50);
  assert.equal(t.inputs('choice').length, 0);
  const tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.answered, tally.players, tally.counts], [3, 3, { 1: 1, 3: 2 }]);
  assert.ok(!JSON.stringify(t.got.filter((m) => m.ev === 'round.tally')).includes('player":'));
});

test('shared: status, target and way out go by the buzzer', async () => {
  const { t, a, a2 } = await shared();
  await t.run('sim.pose', { player: a, orientation: 'sideways' });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').filter((p) => p.orientation).map((p) => p.number).sort((x, y) => x - y), [a, a2]);
  for (const [cmd, args] of [['player.set', { player: a2, avatar: 3 }], ['player.set', { player: a2, number: 9 }], ['player.release', { player: a2 }]])
    assert.equal((await t.run(cmd, args)).error.code, 'bad_args', cmd);
  assert.equal((await t.run('player.set', { player: a, number: 600 })).error.code, 'bad_args');
  const direct = await t.run('direct.set', { players: [a, a2], on: true });
  assert.deepEqual(direct.data.players, [a]);
  await t.run('direct.set', { on: false });

  await t.run('sim.power', { player: a, on: false });
  await t.tick(50);
  assert.deepEqual(t.players().filter((p) => !p.online).map((p) => p.number), [a, a2]);
  await t.run('player.release', { player: a });
  await t.tick(50);
  assert.equal(t.players().length, 1);
});

test('shared: a breakout keeps the people at a buzzer in one room', async () => {
  const { t, a, b, a2 } = await shared();
  const plan = await t.run('breakout.set', { rooms: [{ id: 'x', players: [a2] }, { id: 'y', players: [b] }] });
  assert.deepEqual(plan.data.rooms.map((r) => r.players), [[a, a2], [b]]);
  await t.run('round.start', { preset: 'choice', answers: 2 });
  await key(t, a, 'up');
  await t.tick(1300);
  await key(t, a, 'down');
  await t.tick(50);
  assert.deepEqual(t.events('round.tally').at(-1).rooms.x, { answered: 2, players: 2, counts: { 1: 1, 3: 1 } });
});

test('shared: the crowd answers for every person', async () => {
  const { t } = await shared();
  await t.run('sim.crowd', { on: true, minMs: 300, maxMs: 900 });
  for (const args of [{ preset: 'choice', answers: 4 }, { preset: 'votes', votes: 3, answers: 4 }, { preset: 'scale', min: 1, max: 10 }]) {
    await t.run('round.start', args);
    await t.tick(9000);
    assert.equal(t.events('round.tally').at(-1).answered, 3, args.preset);
  }
});

test('shared: arguments, the end of the session', async () => {
  const t = await setup();
  for (const shared of [true, 'yes', null]) assert.equal((await t.run('session.set', { shared })).error.code, 'bad_args');
  await t.run('session.set', { shared: 'on' });
  await t.run('session.end');
  await t.tick(6000);
  assert.deepEqual([state(t).active, state(t).shared], [false, 'off']);
});

test('shared: a gateway without it says so', async () => {
  const session = { ns: 'game', ev: 'session', session: 5, channel: 6, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false };
  const t = await scriptedReady({ replay: [session] });
  assert.equal((await t.run('session.set', { shared: 'on' })).error.code, 'unsupported');
});

test('shared: the gateway restarts: the option goes out again before the round, the people stay', async () => {
  const mac = '02:00:00:00:00:01';
  const replyOf = (c, ev, fields) => [{ ns: 'game', ev, id: c.id, ...fields }];
  const t = await scriptedReady({ hello: { caps: ['share'] }, answer: (c) => (c.cmd === 'share' ? replyOf(c, 'share', { mode: c.mode }) : undefined) });
  await t.run('session.open');
  t.push({ ns: 'game', ev: 'join', mac, n: 1, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: true, rejoin: false });
  await t.tick(100);
  await t.run('session.set', { shared: 'on' });
  const device = (more) => ({ ns: 'game', ev: 'device', n: 1, mac, fw: 'aaaa0001', proto: 2, bat: 80, chg: false, rssi: -50, round: 0, seq: 1, named: true, chosen: false, ...more });
  t.push(device({ people: 3 }));
  await t.tick(50);
  assert.deepEqual(seen(t), [[1, 1, 1, 3], [501, 1, 2, 3], [502, 1, 3, 3]]);
  const round = (await t.run('round.start', { preset: 'choice', answers: 2 })).data.round;
  await t.tick(2500);

  const before = t.writes.length;
  t.g.hello = { caps: ['share'], uptimeMs: 800 };
  t.transport.emit('close');
  await t.tick(20);
  t.transport.emit('open', { path: 'scripted' });
  await t.tick(700);
  t.push(device({}));
  await t.tick(50);
  const after = t.writes.slice(before).flat().filter((c) => c.ns === 'game').map((c) => [c.cmd, c.mode ?? c.round ?? null]);
  assert.deepEqual(after.map(([cmd]) => cmd), ['session', 'share', 'round']);
  assert.deepEqual([after[1][1], after[2][1]], ['on', round]);
  assert.equal(t.players().length, 3);
  assert.equal(t.events('player.left').length, 0);
  assert.equal(state(t).shared, 'on');
});
