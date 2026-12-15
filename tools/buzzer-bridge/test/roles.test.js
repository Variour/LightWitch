import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const err = (r) => r.error?.code;
const visible = (t) => t.players().filter((p) => p.named && !p.lead).map((p) => p.number).sort((x, y) => x - y);

test('player.set roles: operator and kid reach every client and stay for the session', async () => {
  const t = await ready({ named: 2, anonymous: 1, anonymity: 'hidden' });
  const [a, b] = visible(t);
  assert.deepEqual(t.events('player.joined').map((p) => [p.operator, p.kid]).filter(([o, k]) => o || k), [], 'nobody has a role at first');

  assert.deepEqual(await t.run('player.set', { player: a, operator: true }), { data: { player: a, avatar: null, operator: true, kid: false } });
  assert.deepEqual(t.events('player.changed').at(-1), { number: a, operator: true });
  assert.deepEqual(await t.run('player.set', { player: b, kid: true }), { data: { player: b, avatar: null, operator: false, kid: true } });
  assert.deepEqual(t.events('player.changed').at(-1), { number: b, kid: true });

  const changes = t.events('player.changed').length;
  assert.deepEqual(await t.run('player.set', { player: b, kid: true }), { data: { player: b, avatar: null, operator: false, kid: true } });
  assert.equal(t.events('player.changed').length, changes, 'no event without a change');

  const snap = await t.run('state.get');
  const of = (n) => snap.data.players.find((p) => p.number === n);
  assert.deepEqual([of(a).operator, of(a).kid, of(b).operator, of(b).kid], [true, false, false, true]);

  // A new number keeps the roles.
  await t.run('player.set', { player: a, number: 40 });
  assert.deepEqual(t.events('player.joined').at(-1).number, 40);
  assert.equal(t.events('player.joined').at(-1).operator, true);

  // The session end forgets them.
  await t.run('session.end');
  await t.tick(200);
  assert.equal(t.bridge.core.roles.size, 0);
});

test('player.set roles: only a visible player operates, the lead device never gets the role', async () => {
  const t = await ready({ named: 1, anonymous: 1, lead: 1, anonymity: 'hidden' });
  const [a] = visible(t);
  const anon = t.players().find((p) => !p.named).number;
  const lead = t.players().find((p) => p.lead).number;
  assert.equal(err(await t.run('player.set', { player: anon, operator: true })), 'anonymous');
  assert.deepEqual((await t.run('player.set', { player: anon, kid: true })).data, { player: anon, avatar: null, operator: false, kid: true }, 'a child may play anonymously');
  assert.equal(err(await t.run('player.set', { player: lead, operator: true })), 'bad_args');
  assert.equal(err(await t.run('player.set', { player: a })), 'bad_args');
  assert.equal(err(await t.run('player.set', { player: a, operator: 'yes' })), 'bad_args');
  assert.equal(err(await t.run('player.set', { player: 999, kid: true })), 'unknown_player');

  // A player who turns anonymous stops operating.
  await t.run('player.set', { player: a, operator: true });
  const p = t.bridge.core.players.get(a);
  t.bridge.sim._out({ ns: 'game', ev: 'device', n: a, mac: p.mac, fw: p.firmware, proto: 2, bat: 80, chg: false, rssi: -50, round: 0, seq: 1, named: false, chosen: true });
  await t.tick(50);
  const last = t.events('player.changed').filter((c) => c.number === a).at(-1);
  assert.deepEqual([last.named, last.operator], [false, false]);
  assert.equal(t.bridge.core.roles.has(p.mac), false);
});

test('player.set roles: a player who leaves loses the roles, also when the buzzer comes back', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const [a] = visible(t);
  await t.run('player.set', { player: a, operator: true, kid: true });
  await t.run('player.release', { player: a });
  assert.equal(t.bridge.core.roles.size, 0);
  await t.tick(7000);
  const back = t.events('player.joined').at(-1);
  assert.deepEqual([back.operator, back.kid], [false, false]);
});

test('player.set roles: the gateway keeps them, and roles set at the hub reach every client (#573)', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = visible(t);
  await t.run('player.set', { player: a, operator: true });
  assert.deepEqual(t.bridge.sim.roles.get(a), { operator: true, kid: false }, 'the gateway has the role');
  // The hub sets a role at its screen: the device line names it.
  t.bridge.sim._cmdRole({ ns: 'game', cmd: 'role', n: b, kid: true });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: b, kid: true });
  assert.equal(t.bridge.core.players.get(b).kid, true);
  // The hub takes the role away.
  t.bridge.sim._cmdRole({ ns: 'game', cmd: 'role', n: a, operator: false });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: a, operator: false });
  assert.equal(t.bridge.core.roles.has(t.bridge.core.players.get(a).mac), false);
  // A new number keeps them on the gateway too.
  await t.run('player.set', { player: b, number: 41 });
  await t.tick(50);
  assert.equal(t.bridge.core.players.get(41).kid, true);
});
