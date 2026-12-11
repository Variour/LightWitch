// Roles of a player for the session (player.role).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ApiError } from '../src/index.js';
import { session, until } from './helpers.js';

const playerOf = (hub, n) => hub.state.players.find((p) => p.number === n);

test('setRole: operator and kid arrive in state.players', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  assert.equal(playerOf(hub, a).operator, false);
  assert.deepEqual(await hub.setRole(a, { operator: true }), { player: a, operator: true, kid: false });
  assert.deepEqual(await hub.setRole(b, { kid: true }), { player: b, operator: false, kid: true });
  await until(hub, () => playerOf(hub, a).operator === true && playerOf(hub, b).kid === true);
  await assert.rejects(hub.setRole(a, {}), (e) => e instanceof ApiError && e.code === 'bad_args');
});
