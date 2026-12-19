import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

// Stimmen verteilen (owner, 2026-12-19): preset votes.

test('votes: the round goes to the gateway with its votes and answers', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  const start = await t.run('round.start', { preset: 'votes' });
  assert.equal(start.data.votes, 3, 'three votes without a number');
  assert.deepEqual(start.data.answers, ['up', 'right', 'down', 'left']);
  const cmd = t.sent('game', 'round').at(-1);
  assert.deepEqual([cmd.type, cmd.votes, cmd.keys], ['votes', 3, { up: 'white', right: 'white', down: 'white', left: 'white' }]);
  const two = await t.run('round.start', { preset: 'votes', answers: 2, votes: 6 });
  assert.deepEqual([two.data.answers, two.data.votes], [['up', 'down'], 6]);
  const list = await t.run('round.start', { preset: 'votes', answers: ['left', 'right'], votes: 2 });
  assert.deepEqual(list.data.answers, ['right', 'left']);
  for (const args of [
    { votes: 1 },
    { votes: 7 },
    { answers: 5 },
    { answers: ['up', 'center'] },
    { firstOnly: true },
  ])
    assert.equal((await t.run('round.start', { preset: 'votes', ...args })).error.code, 'bad_args', JSON.stringify(args));
  assert.equal((await t.run('round.start', { preset: 'choice', votes: 3 })).error.code, 'bad_args');
});

test('votes: every change as an input of type votes, release when all are taken back', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  await t.run('round.start', { preset: 'votes', votes: 3 });
  const [a, b] = t.players().filter((p) => p.named).map((p) => p.number);
  for (const key of ['up', 'up', 'left', 'right']) t.bridge.sim.press(a, key);
  t.bridge.sim.press(b, 'down');
  await t.tick(50);
  const votes = t.inputs('votes').filter((e) => e.player === a).map((e) => e.votes);
  assert.deepEqual(votes, [[1, 0, 0, 0], [2, 0, 0, 0], [2, 0, 0, 1]], 'a full hand takes no more');
  let tally = t.events('round.tally').at(-1);
  assert.deepEqual(tally.counts, { 1: 2, 3: 1, 4: 1 });
  assert.deepEqual([tally.answered, tally.cast], [2, 4]);
  t.bridge.sim.press(a, 'enter');
  await t.tick(50);
  assert.deepEqual(t.inputs('release').at(-1), { round: t.events('round.state').at(-1).round, player: a });
  tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.answered, tally.cast, tally.counts], [1, 1, { 3: 1 }]);
  // The countdown runs in a votes round.
  assert.deepEqual((await t.run('round.set', { countdown: 10 })).error, undefined);
});

test('votes: anonymous players only as sums of votes once closed', async () => {
  const t = await ready({ named: 1, anonymous: 3 });
  await t.run('round.start', { preset: 'votes', votes: 2, anonymous: true });
  for (const p of t.players()) {
    t.bridge.sim.press(p.number, 'right');
    t.bridge.sim.press(p.number, 'up');
  }
  await t.tick(50);
  assert.equal(t.inputs('votes').length, 0);
  let tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.answered, tally.counts], [4, {}]);
  await t.run('round.set', { open: false });
  await t.tick(50);
  tally = t.events('round.tally').at(-1);
  assert.deepEqual(tally.counts, { 1: 4, 2: 4 });
  assert.equal(tally.cast, 8);
  assert.equal(tally.complete, true);
  assert.deepEqual(tally.anonymous, { scope: 'round', answered: 4, counts: { 1: 4, 2: 4 } });
});

test('votes: the crowd spreads its votes', async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  await t.run('sim.crowd', { on: true, minMs: 100, maxMs: 300 });
  await t.run('round.start', { preset: 'votes', votes: 3 });
  await t.tick(6000);
  const tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.answered, tally.cast], [3, 9]);
});
