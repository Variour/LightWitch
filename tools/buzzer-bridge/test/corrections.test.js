import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

// Corrections of earlier rounds (docs/glossary.md, "Corrections"):
// round.correct, round.strike and the event round.corrected.

const MAC = (i) => `02:00:00:00:00:${i.toString(16).padStart(2, '0')}`;
const join = (i) => ({ ns: 'game', ev: 'join', mac: MAC(i), n: i, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: true, rejoin: false });
const press = (round, n, arr) => ({ ns: 'game', ev: 'value', n, round, v: 5, vseq: 1, t: 400 + arr, late: false, answer: false, arr });
const code = async (t, cmd, args) => (await t.run(cmd, args)).error?.code;

test('an earlier choice: other right answers, none, struck and back', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const first = (await t.run('round.start', { preset: 'choice', answers: 4 })).data.round;
  await t.run('round.set', { reveal: 'up' });
  const second = (await t.run('round.start', { preset: 'choice', answers: 2 })).data.round;
  const states = t.events('round.state').length;

  assert.deepEqual((await t.run('round.correct', { round: first, correct: 'left' })).data, { round: first, correct: 4, struck: false });
  assert.deepEqual(t.events('round.corrected').at(-1), { round: first, correct: 4, struck: false, source: 'api' });
  assert.deepEqual((await t.run('round.correct', { round: first, correct: [3, 'up'] })).data.correct, [1, 3]);
  assert.equal((await t.run('round.correct', { round: first, correct: null })).data.correct, null);
  assert.equal(t.events('round.corrected').length, 3);
  // The same again changes nothing.
  await t.run('round.correct', { round: first, correct: null });
  assert.equal(t.events('round.corrected').length, 3);

  assert.deepEqual((await t.run('round.strike', { round: first, on: true })).data, { round: first, correct: null, struck: true });
  assert.equal(await code(t, 'round.correct', { round: first, correct: 1 }), 'bad_round');
  assert.deepEqual((await t.run('round.strike', { round: first, on: false })).data, { round: first, correct: null, struck: false });
  assert.equal(t.events('round.state').length, states, 'the running round and the buzzers hear nothing');

  assert.equal(await code(t, 'round.correct', { round: second, correct: 1 }), 'bad_round');
  assert.equal(await code(t, 'round.strike', { round: second, on: true }), 'bad_round');
  assert.equal(await code(t, 'round.correct', { round: 61234, correct: 1 }), 'no_round');
  assert.equal(await code(t, 'round.correct', { round: first, correct: 5 }), 'bad_args');
  assert.equal(await code(t, 'round.correct', { round: first }), 'bad_args');
  assert.equal(await code(t, 'round.correct', { round: first, correct: 1, player: 1 }), 'bad_args');
  assert.equal(await code(t, 'round.correct', { round: first, player: 1, verdict: 'right' }), 'bad_round');
  assert.equal(await code(t, 'round.strike', { round: first }), 'bad_args');
});

test('an earlier buzz round: the verdict on any player; one player wins it', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  t.push(join(1), join(2), join(3));
  await t.tick(100);
  const id = (await t.run('round.start', { preset: 'buzz' })).data.round;
  t.push(press(id, 2, 1), press(id, 1, 2));
  await t.tick(50);
  await t.run('round.set', { open: false, winner: 2, verdict: 'wrong' });
  await t.run('round.set', { winner: 1, verdict: 'right' });
  await t.run('round.start', { preset: 'pause' });

  assert.deepEqual((await t.run('round.correct', { round: id, player: 2, verdict: 'right' })).data, { round: id, verdicts: [{ player: 2, verdict: 'right' }], struck: false });
  assert.deepEqual((await t.run('round.correct', { round: id, player: 1, verdict: 'wrong' })).data.verdicts, [{ player: 2, verdict: 'right' }, { player: 1, verdict: 'wrong' }]);
  assert.deepEqual((await t.run('round.correct', { round: id, player: 2, verdict: null })).data.verdicts, [{ player: 1, verdict: 'wrong' }]);
  assert.equal(await code(t, 'round.correct', { round: id, player: 3, verdict: 'right' }), 'bad_args');
  assert.equal(await code(t, 'round.correct', { round: id, player: 1, verdict: 'maybe' }), 'bad_args');
  assert.equal(await code(t, 'round.correct', { round: id, correct: 1 }), 'bad_args');
  assert.equal(t.sent('hub').length, 0, 'a gateway without the feature gets nothing');
});

const hubWith = (caps, refuse = null) => ({
  hello: { spaces: { link: 0, game: 0, hub: 0 }, caps },
  answer: (c) => {
    if (c.ns !== 'hub') return undefined;
    if (refuse) return [{ ns: 'link', ev: 'error', id: c.id, code: refuse, refNs: 'hub', refCmd: c.cmd, msg: 'no' }];
    return [{ ...c, ev: c.cmd, cmd: undefined }];
  },
});

test('a hub with the feature corrections gets the correction for its points and log', async () => {
  const t = await scriptedReady(hubWith(['hub', 'corrections']));
  await t.tick(2000);
  await t.run('session.open');
  t.push(join(1));
  await t.tick(100);
  const choice = (await t.run('round.start', { preset: 'choice', answers: 4 })).data.round;
  const buzz = (await t.run('round.start', { preset: 'buzz' })).data.round;
  t.push(press(buzz, 1, 1));
  await t.tick(50);
  await t.run('round.start', { preset: 'pause' });
  await t.run('round.correct', { round: choice, correct: 'right' });
  await t.run('round.correct', { round: choice, correct: null });
  await t.run('round.strike', { round: choice, on: true });
  await t.run('round.correct', { round: buzz, player: 1, verdict: 'right' });
  const lines = t.sent('hub').map(({ id, ...line }) => (assert.ok(id), line));
  assert.deepEqual(lines, [
    { ns: 'hub', cmd: 'correct', round: choice, correct: 2 },
    { ns: 'hub', cmd: 'correct', round: choice, correct: null },
    { ns: 'hub', cmd: 'strike', round: choice, on: true },
    { ns: 'hub', cmd: 'correct', round: buzz, n: 1, verdict: 'right' },
  ]);
});

test('a hub without the round leaves it to the bridge, another refusal stands', async () => {
  for (const [refusal, answer] of [['unknown_round', undefined], ['bad_field', 'bad_field']]) {
    const t = await scriptedReady(hubWith(['hub', 'corrections'], refusal));
    await t.tick(2000);
    await t.run('session.open');
    const id = (await t.run('round.start', { preset: 'choice', answers: 4 })).data.round;
    await t.run('round.start', { preset: 'pause' });
    assert.equal(await code(t, 'round.strike', { round: id, on: true }), answer);
    assert.equal(t.events('round.corrected').length, answer ? 0 : 1);
  }
});

test('corrections at the hub reach every client, with who made them', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  const id = (await t.run('round.start', { preset: 'choice', answers: 4 })).data.round;
  await t.run('round.start', { preset: 'pause' });
  const hub = (fields) => ({ ns: 'game', ev: 'hub', did: 'corrected', ...fields });
  t.push(hub({ round: id, correct: [1, 3], struck: false, src: 'teacher' }), hub({ round: id, correct: null, struck: true, src: 'hub' }), hub({ round: 7001, verdicts: [[4, 0], [9, 1]], struck: false, src: 'tutor' }));
  await t.tick(50);
  assert.deepEqual(t.events('round.corrected'), [
    { round: id, correct: [1, 3], struck: false, source: 'teacher' },
    { round: id, correct: null, struck: true, source: 'hub' },
    { round: 7001, verdicts: [{ player: 4, verdict: 'wrong' }, { player: 9, verdict: 'right' }], struck: false, source: 'tutor' },
  ]);
  // The bridge goes on from there.
  assert.equal((await t.run('round.strike', { round: id, on: false })).data.struck, false);
  assert.equal(t.events('hub.action').length, 0);
});

test('the game console is named as the source; the session end clears the rounds', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  await t.run('hello', { api: 1, client: 'game-console', role: 'control' });
  const id = (await t.run('round.start', { preset: 'choice', answers: 2 })).data.round;
  await t.run('round.start', { preset: 'pause' });
  await t.run('round.strike', { round: id, on: true });
  assert.equal(t.events('round.corrected').at(-1).source, 'console');
  await t.run('session.end');
  await t.tick(3000);
  assert.equal(await code(t, 'round.strike', { round: id, on: false }), 'no_session');
  await t.run('session.open');
  assert.equal(await code(t, 'round.strike', { round: id, on: false }), 'no_round');
});

test('the running round: the hub takes the Auflösung and verdicts back', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  t.push(join(1), join(2));
  await t.tick(100);
  const hub = (fields) => ({ ns: 'game', ev: 'hub', ...fields });
  const last = () => t.events('round.state').at(-1);
  const id = (await t.run('round.start', { preset: 'choice', answers: 4 })).data.round;
  t.push(hub({ did: 'correct', round: id, correct: 2 }), hub({ did: 'correct', round: id, correct: null }));
  await t.tick(50);
  assert.deepEqual([last().phase, last().correct], ['closed', undefined]);
  assert.equal(t.events('hub.action').at(-1).correct, null);

  const buzz = (await t.run('round.start', { preset: 'buzz' })).data.round;
  const did = (n, verdict) => t.push(hub({ did: 'verdict', round: buzz, n, verdict }));
  did(1, 'wrong');
  did(2, 'right');
  await t.tick(50);
  assert.deepEqual([last().winner, last().verdict], [2, 'right']);
  did(2, null);
  await t.tick(50);
  assert.deepEqual([last().winner, last().verdict], [1, 'wrong']);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'verdict', done: true, round: buzz, player: 2, verdict: null });
  did(0, null);
  await t.tick(50);
  assert.equal(last().winner, null);
});

test('a scale the hub starts comes with its range', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  t.push({ ns: 'game', ev: 'hub', did: 'start', round: 7100, preset: 'scale', min: 0, max: 10 });
  await t.tick(50);
  const s = t.events('round.state').at(-1).scale;
  assert.deepEqual([s.min, s.max], [0, 10]);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'start', done: true, round: 7100, preset: 'scale', min: 0, max: 10 });
});
