import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, withoutKind } from './helpers.js';

const named = (t) => t.players().filter((p) => !p.lead).map((p) => p.number).sort((a, b) => a - b);

// A second client on the same bridge, with what it got.
async function client(t, name, hello) {
  const got = [];
  const c = { name, send: (m) => got.push(m) };
  t.bridge.host.attach(c);
  const reply = await t.run('hello', { api: 1, client: name, ...hello }, c);
  const events = (ev) => got.filter((m) => m.ev === ev).map((m) => m.data);
  const inputs = (type) => events('input').filter((d) => d.type === type).map(withoutKind);
  return { c, got, reply, events, inputs, run: (cmd, args = {}) => t.run(cmd, args, c) };
}

test('breakout: rooms from a list, tags on events, tally per room, end with reports', async () => {
  const t = await ready({ named: 6, anonymous: 0, lead: 1, anonymity: null });
  const [p1, p2, p3, p4, p5, p6] = named(t);
  const lead = t.players().find((p) => p.lead).number;

  assert.deepEqual((await t.run('state.get')).data.breakout, { active: false, rooms: [] });
  const start = await t.run('breakout.set', { rooms: [{ id: 'a', name: 'Raum A', players: [p1, p2] }, { id: 'b', players: [p3, p4] }] });
  const plan = {
    active: true,
    rooms: [
      { id: 'a', name: 'Raum A', players: [p1, p2], control: null, report: null },
      { id: 'b', name: null, players: [p3, p4], control: null, report: null },
    ],
  };
  assert.deepEqual(start.data, plan);
  assert.deepEqual(t.events('breakout.changed').at(-1), plan);
  assert.deepEqual((await t.run('state.get')).data.breakout, plan);

  // The same round for everybody, counted per room as well.
  await t.run('round.start', { preset: 'choice' });
  await t.tick(100);
  t.bridge.sim.press(p1, 'up');
  t.bridge.sim.press(p2, 'right');
  t.bridge.sim.press(p3, 'up');
  t.bridge.sim.press(p5, 'down');
  t.bridge.sim.press(lead, 'left');
  await t.tick(300);
  const choices = t.inputs('choice');
  assert.deepEqual(choices.map((c) => [c.player, c.room]).sort((x, y) => x[0] - y[0]), [[p1, 'a'], [p2, 'a'], [p3, 'b'], [p5, null]]);
  assert.equal(t.inputs('choice', 'lead')[0].room, null, 'the lead device is in the plenum');
  const tally = t.events('round.tally').at(-1);
  assert.deepEqual(tally.counts, { 1: 2, 2: 1, 3: 1 });
  assert.deepEqual(tally.rooms, { a: { answered: 2, players: 2, counts: { 1: 1, 2: 1 } }, b: { answered: 1, players: 2, counts: { 1: 1 } } });
  assert.equal(t.events('player.changed').filter((e) => e.number === p6).every((e) => e.room === null), true);

  // Reports stay with the room and come with the end.
  assert.deepEqual((await t.run('breakout.report', { room: 'a', data: { winner: p2 } })).data, { room: 'a' });
  assert.deepEqual(t.events('breakout.changed').at(-1).rooms[0].report, { winner: p2 });
  assert.equal((await t.run('breakout.report', { room: 'z', data: 1 })).error.code, 'bad_args');
  const end = await t.run('breakout.end');
  assert.deepEqual(end.data.ended[0].report, { winner: p2 });
  assert.deepEqual(t.events('breakout.changed').at(-1), { active: false, rooms: [], ended: end.data.ended });
  assert.equal((await t.run('state.get')).data.breakout.active, false);
  t.bridge.sim.press(p4, 'down');
  await t.tick(200);
  assert.equal(t.inputs('choice').at(-1).player, p4);
  assert.equal('room' in t.inputs('choice').at(-1), false, 'no room without a breakout');
  assert.equal('rooms' in t.events('round.tally').at(-1), false);
});

test('breakout: arguments', async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  const [p1, p2] = named(t);
  const code = async (args) => (await t.run('breakout.set', args)).error?.code;
  assert.equal(await code({}), 'bad_args');
  assert.equal(await code({ rooms: [], split: { count: 2 } }), 'bad_args');
  assert.equal(await code({ rooms: [] }), 'bad_args');
  assert.equal(await code({ rooms: Array.from({ length: 9 }, (_, i) => ({ id: `r${i}` })) }), 'bad_args');
  assert.equal(await code({ rooms: [{ id: 'a b' }] }), 'bad_args');
  assert.equal(await code({ rooms: [{ id: 'a' }, { id: 'a' }] }), 'bad_args');
  assert.equal(await code({ rooms: [{ id: 'a', players: [p1] }, { id: 'b', players: [p1] }] }), 'bad_args');
  assert.equal(await code({ rooms: [{ id: 'a', players: [0] }] }), 'bad_args');
  assert.equal(await code({ rooms: [{ id: 'a', name: 'x'.repeat(41) }] }), 'bad_args');
  assert.equal(await code({ split: { count: 0 } }), 'bad_args');
  assert.equal(await code({ split: { count: 9 } }), 'bad_args');
  // A number that has not joined (yet) may stand in the plan.
  assert.equal((await t.run('breakout.set', { rooms: [{ id: 'a', players: [p1, 700] }] })).data.rooms[0].players.join(), `${p1},700`);
  assert.equal((await t.run('breakout.set', { player: p2, room: 'z' })).error.code, 'bad_args');
  assert.equal((await t.run('breakout.set', { player: p2 })).error.code, 'bad_args');
  assert.equal((await t.run('breakout.report', { room: 'a', data: 'x'.repeat(17000) })).error.code, 'bad_args');
  assert.equal((await t.run('breakout.report', { room: 'a' })).error.code, 'bad_args');
});

test('breakout: split deals every player but the lead device into rooms of equal size', async () => {
  const t = await ready({ named: 7, anonymous: 0, lead: 1 });
  const players = named(t);
  const { data } = await t.run('breakout.set', { split: { count: 3 } });
  assert.deepEqual(data.rooms.map((r) => r.id), ['1', '2', '3']);
  assert.deepEqual(data.rooms.map((r) => r.players.length), [3, 2, 2]);
  assert.deepEqual(data.rooms.flatMap((r) => r.players).sort((a, b) => a - b), players);
  const some = await t.run('breakout.set', { split: { count: 2, players: players.slice(0, 4) } });
  assert.deepEqual(some.data.rooms.flatMap((r) => r.players).sort((a, b) => a - b), players.slice(0, 4));
});

test('breakout: a room client acts on its room only and gets its events', async () => {
  const t = await ready({ named: 4, anonymous: 0, lead: 1 });
  const [p1, p2, p3, p4] = named(t);
  await t.run('breakout.set', { rooms: [{ id: 'a', players: [p1, p2] }, { id: 'b', players: [p3] }] });
  const a = await client(t, 'game a', { role: 'control', room: 'a' });
  assert.equal(a.reply.data.room, 'a');
  assert.equal(a.reply.data.breakout.rooms[0].control, 'game a');
  assert.equal(t.events('breakout.changed').at(-1).rooms[0].control, 'game a');
  assert.equal((await t.run('state.get')).data.gateway.control, 'test', 'the controlling client keeps the bridge');

  // Direct mode for its own players.
  assert.deepEqual((await a.run('direct.set', { players: [p1, p2], on: true })).data.players, [p1, p2]);
  assert.equal((await a.run('direct.set', { players: [p3], on: true })).error.code, 'not_in_room');
  assert.equal((await a.run('show', { player: p4, pixels: { dot: 'red' } })).error.code, 'not_in_room');
  assert.deepEqual((await a.run('show', { player: p1, pixels: { dot: 'red' } })).data, {});
  await t.run('direct.set', { players: [p3], on: true });
  assert.deepEqual(a.events('player.changed').filter((e) => e.direct).map((e) => e.number), [p1, p2, p3]);
  assert.deepEqual((await a.run('state.get')).data.direct, [p1, p2], 'it sees its own players in direct mode');

  // Its events: inputs of its players, nothing of the others.
  t.bridge.sim.key(p1, 'up', 'down');
  t.bridge.sim.key(p3, 'up', 'down');
  await t.tick(50);
  assert.deepEqual(a.inputs('key').map((e) => [e.player, e.room]), [[p1, 'a']]);
  assert.deepEqual(t.inputs('key').map((e) => [e.player, e.room]).sort(), [[p1, 'a'], [p3, 'b']].sort());

  // What belongs to the controlling client stays there.
  for (const cmd of ['round.start', 'session.set', 'breakout.end', 'player.release', 'device.do']) {
    assert.equal((await a.run(cmd, { preset: 'choice' })).error.code, 'not_allowed', cmd);
  }

  // "all" is the room; a scene and a flash reach its players.
  await a.run('direct.set', { on: false });
  assert.deepEqual(t.bridge.core.direct.list(), [p3], 'direct.end without players ends its room');
  const scene = await a.run('show', { layers: [{ zone: 'all', pattern: 'fill', color: 'blue' }] });
  assert.deepEqual(scene.data.players, [p1, p2]);
  assert.equal((await a.run('show', { target: { players: [p3] }, layers: [] })).error.code, 'not_in_room');
  assert.deepEqual((await a.run('show', { flash: {} })).data, {});
  assert.deepEqual((await a.run('sim.key', { player: p1, key: 'up' })).data, {});
  assert.equal((await a.run('sim.key', { player: p3, key: 'up' })).error.code, 'not_in_room');

  // One client per room; force takes it over.
  const other = await client(t, 'game x', { role: 'control', room: 'a' });
  assert.equal(other.reply.error.code, 'room_taken');
  const a2 = await client(t, 'game a2', { role: 'view', room: 'a' });
  assert.equal((await a2.run('hello', { role: 'control', room: 'a' })).error.code, 'room_taken');
  const take = await a2.run('hello', { role: 'control', room: 'a', force: true });
  assert.equal(take.data.room, 'a');
  assert.equal(take.data.breakout.rooms[0].control, 'game a2');
  assert.equal((await a.run('show', { flash: {} })).error.code, 'room_taken');

  // Its result reaches everybody.
  assert.deepEqual((await a2.run('breakout.report', { data: { done: true } })).data, { room: 'a' });
  assert.deepEqual(t.events('breakout.changed').at(-1).rooms[0].report, { done: true });
  assert.equal((await a2.run('breakout.report', { room: 'b', data: 1 })).error.code, 'not_in_room');

  // After the end its players are in the plenum; a new plan with room a
  // gives it its room again.
  await t.run('breakout.end');
  assert.equal((await a2.run('show', { target: { players: [p1] }, flash: {} })).error.code, 'not_in_room');
  const again = await t.run('breakout.set', { rooms: [{ id: 'a', players: [p4] }] });
  assert.equal(again.data.rooms[0].control, 'game a2');
  assert.deepEqual((await a2.run('show', { flash: {} })).data, {});
});

test('breakout: an empty room answers without the gateway', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  await t.run('breakout.set', { rooms: [{ id: 'a' }] });
  const a = await client(t, 'game a', { role: 'control', room: 'a' });
  assert.deepEqual((await a.run('show', { layers: null })).data, { players: [], layers: null });
  assert.deepEqual((await a.run('show', { flash: {} })).data, {});
  assert.deepEqual((await a.run('direct.set', { on: false })).data, { players: [], layout: null });
});

test('breakout: direct mode stays on through room changes; back to the controlling client it ends', async () => {
  const t = await ready({ named: 5, anonymous: 0 });
  const [p1, p2, p3, p4, p5] = named(t);
  await t.run('breakout.set', { rooms: [{ id: 'a', players: [p1, p2] }, { id: 'b', players: [p3] }, { id: 'c', players: [p5] }] });
  const a = await client(t, 'game a', { role: 'control', room: 'a' });
  const b = await client(t, 'game b', { role: 'control', room: 'b' });
  await a.run('direct.set', { players: [p1, p2], on: true });
  await b.run('direct.set', { players: [p3], on: true });
  await t.run('direct.set', { players: [p4, p5], on: true });

  // p2 moves from room a to room b: still in direct mode, and room b's
  // client gets it in its list.
  await t.run('breakout.set', { player: p2, room: 'b' });
  assert.deepEqual(t.bridge.core.direct.list(), [p1, p2, p3, p4, p5]);
  assert.deepEqual((await b.run('state.get')).data.direct, [p2, p3]);
  assert.deepEqual((await a.run('state.get')).data.direct, [p1]);

  // Moves the controlling client draws before and after keep it as well:
  // room c has no client of its own.
  await t.run('breakout.set', { player: p5, room: null });
  await t.run('breakout.set', { player: p4, room: 'c' });
  assert.deepEqual(t.bridge.core.direct.list(), [p1, p2, p3, p4, p5]);

  // p2 leaves room b for the plenum: its direct mode ends before the plan
  // changes.
  const n = t.got.length;
  await t.run('breakout.set', { player: p2, room: null });
  assert.deepEqual(t.bridge.core.direct.list(), [p1, p3, p4, p5]);
  const order = t.got.slice(n).filter((m) => (m.ev === 'player.changed' && 'direct' in m.data) || m.ev === 'breakout.changed');
  assert.deepEqual(order.map((m) => [m.ev, m.data.direct]), [['player.changed', false], ['breakout.changed', undefined]]);

  // Room a's client leaves: only p1 goes back to the session.
  t.bridge.host.detach(a.c);
  await t.tick(50);
  assert.deepEqual(t.bridge.core.direct.list(), [p3, p4, p5]);
  assert.equal(t.events('breakout.changed').at(-1).rooms[0].control, null);

  // The controlling client leaves: p5 (plenum) and p4 (room c) go, room b
  // keeps p3.
  t.bridge.host.detach(t.client);
  await t.tick(50);
  assert.deepEqual(t.bridge.core.direct.list(), [p3]);

  // The end brings p3 from room b back into the plenum: its direct mode ends.
  assert.equal((await t.run('hello', { role: 'control' })).data.gateway.control, t.client.name);
  await t.run('breakout.end');
  assert.deepEqual(t.bridge.core.direct.list(), []);
});

test('breakout: a renumbered player keeps its room; the plan ends with the session', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [p1] = named(t);
  await t.run('breakout.set', { rooms: [{ id: 'a', players: [p1] }] });
  await t.run('player.set', { player: p1, number: 50 });
  await t.tick(100);
  assert.deepEqual((await t.run('state.get')).data.breakout.rooms[0].players, [50]);
  assert.equal(t.events('player.joined').at(-1).room, 'a');
  await t.run('session.end');
  await t.tick(6000);
  assert.deepEqual(t.events('breakout.changed').at(-1).active, false);
  assert.equal((await t.run('breakout.set', { rooms: [{ id: 'a' }] })).error.code, 'no_session');
});

test('breakout: a player who leaves the session leaves its room', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [p1, p2] = named(t);
  await t.run('breakout.set', { rooms: [{ id: 'a', players: [p1, p2] }] });
  await t.run('player.release', { player: p1 });
  await t.tick(100);
  assert.deepEqual(t.events('player.left').at(-1), { number: p1, room: 'a' });
  assert.deepEqual((await t.run('state.get')).data.breakout.rooms[0].players, [p2]);
  assert.deepEqual(t.events('breakout.changed').at(-1).rooms[0].players, [p2]);
});

test('breakout: a client that views a room gets its tally', async () => {
  const t = await ready({ named: 3, anonymous: 0, anonymity: null });
  const [p1, p2, p3] = named(t);
  await t.run('breakout.set', { rooms: [{ id: 'a', players: [p1, p2] }] });
  const screen = await client(t, 'screen a', { role: 'view', room: 'a' });
  await t.run('round.start', { preset: 'choice' });
  await t.tick(100);
  t.bridge.sim.press(p1, 'up');
  t.bridge.sim.press(p3, 'up');
  await t.tick(300);
  assert.deepEqual(screen.events('round.tally').at(-1), { round: t.events('round.state').at(-1).round, room: 'a', answered: 1, players: 2, counts: { 1: 1 }, complete: false });
  assert.deepEqual(screen.inputs('choice').map((e) => e.player), [p1]);
  assert.equal(screen.events('round.state').length > 0, true);
  assert.equal((await screen.run('direct.set', { players: [p1], on: true })).error.code, 'not_allowed');
});
