import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';
import { SOUNDS } from '../src/core/sound.js';

const soundOf = (t, n) => t.bridge.sim.list().find((b) => b.number === n).sound;
const err = (r) => ({ code: r.error?.code, message: r.error?.message });
const numbers = (t) => t.players().filter((p) => !p.lead).map((p) => p.number);

test('sound.play: a built-in sound for all or some players', async () => {
  const t = await ready({ named: 2, anonymous: 1, lead: 1 });
  const [a, b, c] = numbers(t);
  const lead = t.players().find((p) => p.lead).number;
  assert.ok((await t.run('state.get')).data.gateway.features.includes('sound'));
  assert.deepEqual((await t.run('sound.play', { sound: 'right' })).data, { players: 'all' });
  for (const n of [a, b, c]) assert.equal(soundOf(t, n).sound, 'right');
  assert.equal(soundOf(t, lead), null, 'all leaves out the lead device');
  assert.deepEqual((await t.run('sound.play', { sound: 'boom', target: { players: [b] } })).data, { players: [b] });
  assert.deepEqual([soundOf(t, a).sound, soundOf(t, b).sound], ['right', 'boom']);
});

test('sound.play: notes of the game', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a] = numbers(t);
  const notes = [{ hz: 3000, to: 5000, ms: 200, level: 80, toLevel: 20 }, { hz: 0, ms: 50 }, { hz: 4000, ms: 100, noise: true }];
  assert.deepEqual((await t.run('sound.play', { target: { players: [a] }, notes })).data, { players: [a] });
  assert.deepEqual(soundOf(t, a).notes, notes);
  assert.deepEqual((await t.run('sound.play', { notes: [{ hz: 3000, ms: 10, noise: false }] })).data, { players: 'all' });
  assert.deepEqual(soundOf(t, a).notes, [{ hz: 3000, ms: 10 }], 'noise false is left out');
});

test('sound.play checks its arguments', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const bad = [
    {},
    { sound: 'right', notes: [{ hz: 3000, ms: 10 }] },
    { sound: 'fanfare' },
    { sound: 3 },
    { notes: [] },
    { notes: Array(17).fill({ hz: 3000, ms: 10 }) },
    { notes: [{ hz: 100, ms: 10 }] },
    { notes: [{ hz: 3000, ms: 0 }] },
    { notes: [{ hz: 3000, ms: 5001 }] },
    { notes: [{ hz: 0, to: 3000, ms: 10 }] },
    { notes: [{ hz: 3000, ms: 10, level: 101 }] },
    { notes: [{ hz: 3000, ms: 10, noise: 1 }] },
    { notes: [{ hz: 3000, ms: 10, color: 'red' }] },
    { sound: 'right', target: 'everybody' },
  ];
  for (const args of bad) assert.equal((await t.run('sound.play', args)).error?.code, 'bad_args', JSON.stringify(args));
  assert.equal((await t.run('sound.play', { sound: 'right', target: { players: [999] } })).error.code, 'unknown_player');
  assert.equal(SOUNDS.length, 24);
  for (const s of SOUNDS) assert.ok((await t.run('sound.play', { sound: s })).data, s);
});

test('sound.play needs a session and the gateway feature sound', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  await t.run('session.end');
  await t.tick(2000);
  assert.equal((await t.run('sound.play', { sound: 'right' })).error.code, 'no_session');
  await t.run('session.open', { anonymity: 'secret' });
  await t.tick(2000);
  t.bridge.link.hello.caps = ['lage2', 'scene'];
  assert.deepEqual(err(await t.run('sound.play', { sound: 'right' })), { code: 'unsupported', message: 'the gateway firmware cannot play sounds yet' });
  assert.equal((await t.run('fleet.volume', { level: 3 })).error.code, 'unsupported');
});

test('fleet.volume sets the volume of every buzzer, also in a session', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  assert.deepEqual((await t.run('fleet.volume', { level: 3 })).data, { level: 3 });
  for (const b of t.bridge.sim.list()) assert.equal(b.volume, 3);
  assert.deepEqual((await t.run('fleet.volume', { level: 0 })).data, { level: 0 });
  for (const level of [-1, 11, 2.5, '5', undefined]) assert.equal((await t.run('fleet.volume', { level })).error.code, 'bad_args');
});
