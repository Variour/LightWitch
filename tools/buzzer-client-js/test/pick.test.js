// Pick rounds and avatars. These need a bridge whose gateway has the feature
// "avatar" (the simulator announces it).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ApiError } from '../src/index.js';
import { collect, session, until } from './helpers.js';

const avatarOf = (hub, n) => hub.state.players.find((p) => p.number === n)?.avatar;

test('pick round: frames, Enter takes an avatar, state.players carries it', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  assert.deepEqual(await hub.show({ looks: { 1: { a: '#ff7000', b: '#ffd000', pattern: 'breathe', tempo: 'slow' }, 2: { a: '#0030ff', b: '#00a0ff', pattern: 'dash' } } }), { looks: 2 });

  const picks = [];
  hub.on('input', (x) => x.type === 'pick' && picks.push(x));
  const round = await hub.startPick(4, 2);
  assert.equal(round.data.preset, 'pick');
  assert.deepEqual(round.data.pick, { count: 4, cols: 2 });
  await until(hub, () => picks.length >= 2);
  assert.deepEqual(picks.map((x) => x.at).sort(), [1, 2], 'each frame on a free avatar of the first row');
  assert.ok(picks.every((x) => x.avatar === null && Array.isArray(x.mark)));

  const own = collect(round, 'input');
  const below = picks.find((x) => x.player === a).at + 2;
  await hub.sim.press(a, 'down');
  await hub.sim.press(a, 'center');
  await until(hub, () => avatarOf(hub, a) === below);
  assert.deepEqual(own.map((x) => [x.player, x.at, x.avatar]), [[a, below, null], [a, below, below]]);

  await assert.rejects(hub.setPlayer(b, { avatar: below }), (e) => e instanceof ApiError && e.code === 'taken');
  assert.deepEqual(await hub.setPlayer(b, { avatar: 7 }), { player: b, avatar: 7, operator: false, kid: false });
  await until(hub, () => avatarOf(hub, b) === 7);
  assert.deepEqual(await hub.setPlayer(b, { avatar: null }), { player: b, avatar: null, operator: false, kid: false });
  await until(hub, () => avatarOf(hub, b) === null);
});
