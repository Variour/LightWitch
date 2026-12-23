import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const state = (t) => t.events('session.state').at(-1);
const named = (t) => t.players().filter((p) => p.named && !p.lead).map((p) => p.number);
const setup = (opts = {}) => ready({ named: 2, anonymous: 0, anonymity: null, ...opts });

test('pause: the round stands still, keys answer nothing and show live', async () => {
  const t = await setup();
  const [a, b] = named(t);
  assert.ok(t.bridge.core.features().includes('pause'));
  await t.run('round.start', { preset: 'choice', answers: 4 });
  await t.tick(1000);
  t.bridge.sim.press(a, 'up');
  await t.tick(50);
  const on = await t.run('session.set', { paused: true });
  assert.deepEqual([on.data.paused, on.data.pausedBy], [true, 'client']);
  assert.deepEqual([state(t).paused, state(t).pausedBy], [true, 'client']);
  await t.tick(20000);
  await t.run('sim.key', { player: b, key: 'right' });
  await t.tick(300);
  assert.equal(t.inputs('choice').length, 1, 'no answer in the pause');
  const live = t.events('player.changed').filter((p) => p.number === b && p.live).map((p) => p.live.keys);
  assert.deepEqual(live, [['right'], []]);
  // Held, with both edges.
  await t.run('sim.key', { player: b, key: 'left', edge: 'down' });
  await t.run('sim.key', { player: b, key: 'left', edge: 'up' });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').filter((p) => p.live).slice(-2).map((p) => p.live.keys), [['left'], []]);

  const off = await t.run('session.set', { paused: false });
  assert.deepEqual([off.data.paused, off.data.pausedBy], [false, null]);
  t.bridge.sim.press(b, 'down');
  await t.tick(50);
  const last = t.inputs('choice').at(-1);
  assert.equal(last.player, b);
  assert.ok(last.ms > 1000 && last.ms < 2000, `the press time leaves the pause out: ${last.ms}`);
});

test('pause: from the hub and from the lead device', async () => {
  const t = await setup({ lead: 1 });
  const lead = t.players().find((p) => p.lead).number;
  t.bridge.sim.pause(true);
  await t.tick(50);
  assert.deepEqual([state(t).paused, state(t).pausedBy], [true, 'hub']);
  // A game that is running names how it is held; the hub keeps its name.
  const set = await t.run('session.set', { paused: true, hold: 'sideways' });
  assert.equal(set.data.pausedBy, 'hub');
  await t.run('sim.key', { player: lead, key: 'buzz' });
  await t.tick(50);
  assert.equal(state(t).paused, false);
  await t.run('sim.key', { player: lead, key: 'center', hold: true });
  await t.tick(50);
  assert.deepEqual([state(t).paused, state(t).pausedBy], [true, 'lead']);
  assert.equal(t.events('input').filter((i) => i.type === 'action').length, 0, 'the key is used up at the gateway');
  await t.run('sim.key', { player: lead, key: 'right', hold: true });
  await t.tick(50);
  assert.equal(t.events('input').filter((i) => i.type === 'action').length, 0, 'the other keys rest');
  await t.run('sim.key', { player: lead, key: 'center', hold: true });
  await t.tick(50);
  assert.equal(state(t).paused, false);
});

test('pause: a new round and the end of the session end it', async () => {
  const t = await setup();
  await t.run('session.set', { paused: true });
  await t.run('round.start', { preset: 'buzz' });
  await t.tick(50);
  assert.deepEqual([state(t).paused, state(t).pausedBy], [false, null]);
  await t.run('session.set', { paused: true });
  await t.run('session.end');
  await t.tick(6000);
  assert.deepEqual([state(t).active, state(t).paused], [false, false]);
});

test('pause: arguments', async () => {
  const t = await setup();
  for (const args of [{ paused: 1 }, { hold: 'sideways' }, { paused: false, hold: 'sideways' }, { paused: true, hold: 'fixed' }, { paused: true, hold: 'quer' }]) {
    assert.equal((await t.run('session.set', args)).error.code, 'bad_args', JSON.stringify(args));
  }
  assert.equal(state(t).paused, false);
});

test('pause: the crowd of the simulator goes on after it', async () => {
  const t = await setup({ named: 6 });
  await t.run('sim.crowd', { on: true, minMs: 1000, maxMs: 2000 });
  await t.run('round.start', { preset: 'choice', answers: 4 });
  await t.run('session.set', { paused: true });
  await t.tick(10000);
  assert.equal(t.inputs('choice').length, 0);
  await t.run('session.set', { paused: false });
  await t.tick(3000);
  assert.equal(t.inputs('choice').length, 6);
});
