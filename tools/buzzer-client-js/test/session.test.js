import { test } from 'node:test';
import assert from 'node:assert/strict';
import { joined, open, startBridge } from './helpers.js';

test('session: players join and hub.state follows the events', async (t) => {
  const bridge = await startBridge('--simulate', '0');
  t.after(() => bridge.stop());
  const hub = await open(bridge.url);
  t.after(() => hub.close());
  assert.deepEqual(await hub.sim.add({ count: 3, named: true }), { added: 3 });
  const opened = await hub.openSession({ channel: 3 });
  const id = opened.id;
  assert.ok(Number.isInteger(id) && id > 0, 'the session names its number');
  assert.deepEqual(opened, { active: true, id, login: true, channel: 3, anonymity: 'hidden', ask: false, admission: 'auto', review: false, paused: false, pausedBy: null, shared: 'off', fleet: 0, color: 'green' });
  assert.deepEqual(hub.state.session, opened);
  const players = await joined(hub, 3);
  assert.deepEqual(
    players.map((p) => p.number),
    [1, 2, 3],
  );
  assert.ok(players.every((p) => p.named && !p.chosen && !p.lead));
  assert.equal((await hub.sim.list()).length, 3);

  assert.equal((await hub.setSession({ login: false })).login, false);
  assert.equal(hub.state.session.login, false);
  assert.equal((await hub.setSession({ anonymity: 'secret' })).anonymity, 'secret');
  assert.equal(hub.state.session.anonymity, 'secret');
  assert.deepEqual(await hub.setSession({ ask: true }), { active: true, id, login: true, channel: 3, anonymity: 'secret', ask: true, admission: 'auto', review: false, paused: false, pausedBy: null, shared: 'off', fleet: 0, color: 'green' });
  const changed = hub.waitFor('player.changed', (d) => d.number === 2, 2000);
  await hub.sim.press(2, 'down');
  assert.deepEqual(await changed, { number: 2, named: false, chosen: true });
  assert.deepEqual(
    hub.state.players.find((p) => p.number === 2),
    { ...players[1], named: false, chosen: true },
  );
  await hub.setSession({ ask: false });

  const left = hub.waitFor('player.left', null, 2000);
  await hub.releasePlayer(3);
  assert.deepEqual(await left, { number: 3 });
  assert.deepEqual(
    hub.state.players.map((p) => p.number),
    [1, 2],
  );

  const over = hub.waitFor('session.state', (d) => !d.active, 8000);
  await hub.endSession();
  await over;
  assert.equal(hub.state.session.active, false);
  assert.deepEqual(hub.state.players, []);
});
