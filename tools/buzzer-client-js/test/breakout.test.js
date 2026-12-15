// Breakouts: the room plan, a client bound to a room, its results.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { open, session, until } from './helpers.js';

test('breakout: plan in the state, a room client sees its room, report and end', async (t) => {
  const { bridge, hub, named } = await session(t, { named: 3 });
  const [a, b, c] = named;
  assert.deepEqual(hub.state.breakout, { active: false, rooms: [] });

  const plan = await hub.setBreakout({ rooms: [{ id: 'red', name: 'Rot', players: [a, b] }, { id: 'blue', players: [c] }] });
  assert.deepEqual(
    plan.rooms.map((r) => [r.id, r.players]),
    [
      ['red', [a, b]],
      ['blue', [c]],
    ],
  );
  await until(hub, () => hub.state.breakout.active);
  assert.deepEqual(hub.state.breakout, plan);

  const red = await open(bridge.url, { client: 'red game', room: 'red' });
  t.after(() => red.close());
  assert.equal(red.state.room, 'red');
  await until(hub, () => hub.state.breakout.rooms[0].control === 'red game');

  // The room's client acts on its room only and gets its inputs only.
  const own = [];
  const all = [];
  red.on('input', (x) => x.type === 'key' && x.edge === 'down' && own.push(x));
  hub.on('input', (x) => x.type === 'key' && x.edge === 'down' && all.push(x));
  assert.deepEqual((await red.setDirect({ players: [a, b], on: true })).players, [a, b]);
  await assert.rejects(red.setDirect({ players: [c], on: true }), { code: 'not_in_room' });
  await assert.rejects(red.startChoice(), { code: 'not_allowed' });
  await hub.setDirect({ players: [c], on: true });
  await hub.sim.press(a, 'up');
  await hub.sim.press(c, 'down');
  await until(hub, () => all.length === 2);
  await until(red, () => own.length === 1);
  assert.deepEqual([own[0].player, own[0].room], [a, 'red']);

  // A move keeps direct mode: room blue gets a as it is.
  await hub.setBreakout({ player: a, room: 'blue' });
  await until(red, () => red.state.breakout.rooms[1].players.includes(a));
  assert.deepEqual((await red.cmd('state.get')).direct, [b]);

  assert.deepEqual(await red.reportRoom({ points: 7 }), { room: 'red' });
  await until(hub, () => hub.state.breakout.rooms[0].report !== null);
  assert.deepEqual(hub.state.breakout.rooms[0].report, { points: 7 });
  const end = await hub.endBreakout();
  assert.deepEqual(end.ended.find((r) => r.id === 'red').report, { points: 7 });
  await until(red, () => !red.state.breakout.active);
  assert.deepEqual(red.state.breakout, { active: false, rooms: [] });
});
