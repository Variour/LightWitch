import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

test('round.open with startInMs: the shared start after the open', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  await t.run('round.start', { preset: 'letgo', announce: true });
  assert.equal((await t.run('round.set', { open: true, startInMs: 6000 })).error.code, 'bad_args');
  const open = await t.run('round.set', { open: true, startInMs: 300 });
  assert.equal(open.data.phase, 'open');
  const cmd = t.sent('game', 'round').at(-1);
  assert.deepEqual([cmd.phase, cmd.openInMs], ['open', 300]);
});

test('pause and round.end with ended', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  const pause = await t.run('round.start', { preset: 'pause', ended: true });
  assert.equal(pause.data.ended, true);
  let cmd = t.sent('game', 'round').at(-1);
  assert.deepEqual(cmd, { ns: 'game', cmd: 'round', round: pause.data.round, type: 'idle', ended: true, id: cmd.id });
  const end = await t.run('round.start', { preset: 'pause', ended: true });
  assert.equal(end.data.ended, true);
  assert.equal((await t.run('round.start', { preset: 'pause' })).data.ended, undefined);
  cmd = t.sent('game', 'round').at(-1);
  assert.equal(cmd.ended, undefined);
  assert.equal((await t.run('round.start', { preset: 'pause', ended: 'yes' })).error.code, 'bad_args');
  assert.equal((await t.run('round.start', { preset: 'choice', ended: true })).error.code, 'bad_args');
});

test('scale start: a gateway that knows the field gets it', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  await t.run('round.start', { preset: 'buzz' });
  const scale = await t.run('round.start', { preset: 'scale', min: 0, max: 10, start: 4 });
  assert.equal(scale.data.scale.start, 4);
  assert.equal(t.bridge.sim.round.start, 4);
  t.bridge.sim.press(t.numberOf(true), 'down');
  await t.tick(50);
  assert.equal(t.inputs('value').at(-1).value, 3);
});

test('scale start: goes to the gateway with the first round', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  const scale = await t.run('round.start', { preset: 'scale', start: 5 });
  assert.equal(scale.data.scale.start, 5);
  assert.equal(t.sent('game', 'round').at(-1).start, 5);
});

test('move: each key press once by its kseq, from 1 again after a join', async () => {
  const t = await scriptedReady();
  await t.tick(50);
  await t.run('session.open');
  const mac = '02:00:00:00:00:31';
  t.push({ ns: 'game', ev: 'join', mac, n: 2, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: true, rejoin: false, named: true, chosen: false });
  await t.tick(50);
  const r = (await t.run('round.start', { preset: 'move' })).data.round;
  const key = (kseq, k = 'up') => ({ ns: 'game', ev: 'key', n: 2, round: r, key: k, kseq, lage: 'hochkant' });
  t.push(key(1), key(2), key(2), key(1), key(3, 'left'));
  await t.tick(50);
  assert.deepEqual(t.inputs('key').map((e) => e.key), ['up', 'up', 'left'], 'repeats of 2 and 1 dropped');
  t.push({ ns: 'game', ev: 'join', mac, n: 2, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: false, rejoin: true, named: true, chosen: false });
  t.push(key(1, 'down'));
  await t.tick(50);
  assert.equal(t.inputs('key').at(-1).key, 'down', 'after a join the counter starts again');
  t.push({ ns: 'game', ev: 'key', n: 2, round: r, key: 'right', lage: 'hochkant' });
  await t.tick(50);
  assert.equal(t.inputs('key').at(-1).key, 'right', 'a line without kseq passes');
});

test('round.answering: a turn with its time, the end of the turn with 0', async () => {
  const t = await scriptedReady({ answer: (c) => (c.cmd === 'answering' ? [{ ns: 'game', ev: 'answering', id: c.id, n: c.n }] : undefined) });
  await t.tick(50);
  await t.run('session.open');
  await t.run('round.start', { preset: 'buzz', answers: 4 });
  await t.run('round.set', { answering: 3, seconds: 0 });
  await t.run('round.set', { answering: null });
  assert.deepEqual(t.sent('game', 'answering').map(({ n, ms }) => ({ n, ms })), [{ n: 3, ms: 0 }, { n: 0, ms: 0 }]);
});

test('scale look: colors, show and gaps go to the gateway; red and green are gone', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const colors = [{ from: 0, to: 4, color: ['red', '#00FF00'] }, { from: 5, to: 5, color: 'answer.up' }];
  const scale = await t.run('round.start', { preset: 'scale', min: 0, max: 10, colors, gaps: true });
  assert.deepEqual(scale.data.scale, {
    min: 0, max: 10, show: 'fill', gaps: true, rainbow: false, start: null,
    colors: [{ from: 0, to: 4, color: ['#ff0000', '#00ff00'] }, { from: 5, to: 5, color: '#00ff00' }],
  });
  const f = t.bridge.core.round.fields;
  assert.deepEqual([f.colors, f.gaps, f.mark], [scale.data.scale.colors, true, undefined]);
  assert.deepEqual(t.bridge.sim.round.fixed.includes('"gaps":true'), true);

  // From 1 the default is mark; show sets it either way.
  assert.equal((await t.run('round.start', { preset: 'scale', min: 1, max: 41 })).data.scale.show, 'mark');
  assert.equal(t.bridge.core.round.fields.mark, undefined);
  await t.run('round.start', { preset: 'scale', min: 1, max: 5, show: 'fill' });
  assert.equal(t.bridge.core.round.fields.mark, false);
  assert.equal((await t.run('round.start', { preset: 'scale', display: 'rainbow', show: 'fill' })).data.scale.show, 'fill');

  const code = async (args) => (await t.run('round.start', { preset: 'scale', ...args })).error?.code;
  assert.equal(await code({ min: 0, max: 41 }), 'bad_args');
  assert.equal(await code({ red: 3 }), 'bad_args');
  assert.equal(await code({ show: 'bar' }), 'bad_args');
  assert.equal(await code({ gaps: 1 }), 'bad_args');
  assert.equal(await code({ min: 0, max: 10, colors: [{ from: 0, to: 5, color: 'red' }, { from: 5, to: 10, color: 'green' }] }), 'bad_args');
  assert.equal(await code({ min: 0, max: 10, colors: [{ from: 0, to: 11, color: 'red' }] }), 'bad_args');
  assert.equal(await code({ min: 0, max: 10, colors: [{ from: 0, to: 3, color: 'lila' }] }), 'bad_args');
  assert.equal(await code({ display: 'rainbow', colors: [{ from: 1, to: 3, color: 'red' }] }), 'bad_args');
});

test('reveal: several right answers of a choice as a list (mehrere richtige)', async () => {
  const t = await ready({ named: 4, anonymous: 0 });
  await t.run('round.start', { preset: 'choice', answers: 4 });
  const [a, b, c, d] = t.players().map((p) => p.number);
  t.bridge.sim.press(a, 'up');
  t.bridge.sim.press(b, 'down');
  t.bridge.sim.press(c, 'right');
  t.bridge.sim.press(d, 'down');
  await t.tick(50);
  const two = await t.run('round.set', { reveal: ['down', 1, 'up'] });
  assert.deepEqual([two.data.phase, two.data.correct], ['closed', [1, 3]]);
  assert.deepEqual(t.bridge.sim.round.correct, [1, 3]);
  // One answer in the list is a plain reveal.
  assert.equal((await t.run('round.set', { reveal: ['right'] })).data.correct, 2);
  assert.equal(t.bridge.sim.round.correct, 2);
  assert.equal((await t.run('round.set', { reveal: [] })).error.code, 'bad_args');
  assert.equal((await t.run('round.set', { reveal: ['up', 'enter'] })).error.code, 'bad_args');
});
