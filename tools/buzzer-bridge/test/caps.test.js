import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';
import { BOARD_CAPS, LEGACY_CAPS, requireCaps } from '../src/core/index.js';
import { capsFromMask, maskFromCaps } from '../src/core/caps.js';

test('players carry version, board and caps; sim.add takes board and caps', async () => {
  const t = await ready({ named: 1, anonymous: 0, anonymity: null });
  const [p] = t.players();
  assert.equal(p.board, 'sim');
  assert.equal(p.version, '1.0.0-dev');
  assert.deepEqual(p.caps, BOARD_CAPS.sim);
  assert.ok(!p.caps.includes('side'), 'a simulated buzzer has no side keys by default');

  assert.deepEqual((await t.run('sim.add', { board: 'buzzerboard-rev2' })).data, { added: 1 });
  assert.deepEqual((await t.run('sim.add', { board: 'buzzerboard-rev1', caps: ['side', 'keys', 'buzz', 'side'] })).data, { added: 1 });
  assert.equal((await t.run('sim.add', { board: 'rev3' })).error.code, 'bad_args');
  assert.equal((await t.run('sim.add', { caps: ['wings'] })).error.code, 'bad_args');
  await t.tick(3000);
  const byBoard = Object.fromEntries(t.players().map((x) => [x.board + (x.caps.length < 4 ? '-few' : ''), x]));
  assert.ok(byBoard['buzzerboard-rev2'].caps.includes('hall'));
  assert.ok(byBoard['buzzerboard-rev2'].caps.includes('sound'));
  assert.deepEqual(byBoard['buzzerboard-rev1-few'].caps, ['keys', 'buzz', 'side'], 'caps come in registry order');
  const joined = t.events('player.joined').at(-1);
  assert.ok(Array.isArray(joined.caps) && typeof joined.board === 'string' && typeof joined.version === 'string');
  const st = (await t.run('state.get')).data;
  assert.ok(st.players.every((x) => Array.isArray(x.caps)));
});

test('a change of caps comes as player.changed, an unchanged list does not', async () => {
  const t = await ready({ named: 1, anonymous: 0, anonymity: null });
  const sim = t.bridge.sim;
  const [d] = sim.devices;
  const before = t.events('player.changed').length;
  sim._deviceLine(d);
  await t.tick(50);
  assert.equal(t.events('player.changed').filter((c) => 'caps' in c).length, 0);
  d.caps = [...d.caps, 'side'];
  sim._deviceLine(d);
  await t.tick(50);
  const changed = t.events('player.changed').slice(before).filter((c) => 'caps' in c);
  assert.equal(changed.length, 1);
  assert.ok(changed[0].caps.includes('side'));
});

test('requireCaps: players without caps count as rev 1 without side keys', () => {
  assert.doesNotThrow(() => requireCaps({ number: 1, caps: ['keys', 'side'] }, ['side']));
  assert.throws(() => requireCaps({ number: 2, caps: ['keys'] }, ['side', 'sound'], 'beat'), (e) => e.code === 'unsupported' && /player 2 has no side, sound for beat/.test(e.message));
  assert.doesNotThrow(() => requireCaps({ number: 3, caps: null }, LEGACY_CAPS));
  assert.throws(() => requireCaps({ number: 3 }, ['side']), (e) => e.code === 'unsupported');
  assert.deepEqual(capsFromMask(maskFromCaps(['motor', 'keys'])), ['keys', 'motor']);
  assert.deepEqual(capsFromMask(0x2000), ['motor']);
});
