import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

const sim = (t, n) => t.bridge.sim.list().find((b) => b.number === n);
const numbers = (t) => t.players().filter((p) => !p.lead).map((p) => p.number).sort((x, y) => x - y);
const err = (r) => r.error?.code;

test('round.start pick: frames, moves, Enter takes, the first one wins', async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  const [a, b, c] = numbers(t);
  const start = await t.run('round.start', { preset: 'pick', count: 6, cols: 3 });
  assert.equal(start.data.preset, 'pick');
  assert.deepEqual(start.data.pick, { count: 6, cols: 3 });
  const gw = t.bridge.sim.round;
  assert.deepEqual([gw.type, gw.pick], ['pick', { count: 6, cols: 3 }]);
  await t.tick(50);
  const first = t.events('input.pick');
  assert.deepEqual(first.map((x) => [x.player, x.at, x.avatar]).sort((x, y) => x[0] - y[0]), [[a, 1, null], [b, 2, null], [c, 3, null]], 'each frame on its own free avatar');
  assert.ok(first.every((x) => Array.isArray(x.mark)), 'every frame has a colour mark');
  assert.equal(new Set(first.map((x) => x.mark.join('+'))).size, 3);

  t.bridge.sim.press(a, 'down');
  t.bridge.sim.press(a, 'right');
  t.bridge.sim.press(a, 'right');
  t.bridge.sim.press(a, 'right');
  await t.tick(50);
  assert.deepEqual(t.events('input.pick').slice(-3).map((x) => x.at), [4, 5, 6], 'the frame stops at the edge');
  t.bridge.sim.press(a, 'enter');
  await t.tick(50);
  assert.deepEqual(t.events('input.pick').at(-1), { round: start.data.round, player: a, at: 6, avatar: 6, mark: first.find((x) => x.player === a).mark });
  assert.deepEqual(t.events('player.changed').filter((x) => 'avatar' in x), [{ number: a, avatar: 6 }]);
  assert.equal(t.bridge.core.players.get(a).avatar, 6);

  // b goes to 6 too: Enter does nothing, then 5 is free.
  t.bridge.sim.press(b, 'down');
  t.bridge.sim.press(b, 'right');
  t.bridge.sim.press(b, 'right');
  t.bridge.sim.press(b, 'enter');
  await t.tick(50);
  assert.equal(t.bridge.core.players.get(b).avatar, null, 'avatar 6 belongs to a');
  t.bridge.sim.press(b, 'left');
  t.bridge.sim.press(b, 'enter');
  await t.tick(50);
  assert.equal(t.bridge.core.players.get(b).avatar, 5);
  // Enter on another free avatar swaps it.
  t.bridge.sim.press(b, 'up');
  t.bridge.sim.press(b, 'enter');
  await t.tick(50);
  assert.equal(t.bridge.core.players.get(b).avatar, 2);
  const state = await t.run('state.get');
  assert.deepEqual(state.data.players.filter((p) => !p.lead).map((p) => [p.number, p.avatar]), [[a, 6], [b, 2], [c, null]]);
  assert.deepEqual(sim(t, b).avatar, 2);
});

test('the avatar stays for the session; a new pick round starts each frame on it', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = numbers(t);
  assert.deepEqual(await t.run('player.avatar', { player: a, avatar: 4 }), { data: { player: a, avatar: 4 } });
  assert.deepEqual(t.events('player.changed').at(-1), { number: a, avatar: 4 });
  await t.run('round.start', { preset: 'choice' });
  await t.run('round.start', { preset: 'pick', count: 5, cols: 5 });
  await t.tick(50);
  assert.deepEqual(t.events('input.pick').map((x) => [x.player, x.at, x.avatar]).sort((x, y) => x[0] - y[0]), [[a, 4, 4], [b, 1, null]]);
  const taken = await t.run('player.avatar', { player: b, avatar: 4 });
  assert.deepEqual([taken.error.code, taken.error.field], ['taken', 'avatar']);
  assert.deepEqual(await t.run('player.avatar', { player: a, avatar: null }), { data: { player: a, avatar: null } });
  assert.equal(t.bridge.core.players.get(a).avatar, null);
  assert.equal(sim(t, a).avatar, null);
  await t.run('player.release', { player: b });
  assert.equal(t.bridge.core.avatars.size, 0);
});

test('pick checks its arguments and needs the feature avatar', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  assert.equal(err(await t.run('round.start', { preset: 'pick', count: 0, cols: 2 })), 'bad_args');
  assert.equal(err(await t.run('round.start', { preset: 'pick', count: 101, cols: 2 })), 'bad_args');
  assert.equal(err(await t.run('round.start', { preset: 'pick', count: 10 })), 'bad_args', 'cols is needed');
  assert.equal(err(await t.run('round.start', { preset: 'pick', count: 10, cols: 21 })), 'bad_args');
  assert.equal(err(await t.run('round.start', { preset: 'pick', count: 10, cols: 4, anonymous: true })), 'bad_args');
  assert.equal(err(await t.run('player.avatar', { player: 1, avatar: 251 })), 'bad_args');
  assert.equal(err(await t.run('player.avatar', { player: 0, avatar: 1 })), 'bad_args');
  assert.equal(err(await t.run('avatar.looks', { looks: { 0: null } })), 'bad_args');
  assert.equal(err(await t.run('avatar.looks', { looks: { 1: { a: '#ff0000', b: '#00ff00', pattern: 'spin' } } })), 'bad_args');
  assert.equal(err(await t.run('avatar.looks', { looks: { 1: { a: 'red', b: '#00ff00', pattern: 'breathe' } } })), 'bad_args');
  t.bridge.link.hello.caps = ['lage2', 'scene'];
  assert.equal(err(await t.run('round.start', { preset: 'pick', count: 10, cols: 4 })), 'unsupported');
  assert.equal(err(await t.run('player.avatar', { player: 1, avatar: 1 })), 'unsupported');
  assert.equal(err(await t.run('avatar.looks', { looks: {} })), 'unsupported');
});

test('avatar.looks: lines of neighbouring avatars, null drops one', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const [a] = numbers(t);
  const look = (c) => ({ a: c, b: '#FFFFFF', pattern: 'breathe' });
  const looks = Object.fromEntries([1, 2, 3, 4, 5, 6, 7, 8, 20].map((n) => [n, look(`#0000${String(n).padStart(2, '0')}`)]));
  assert.deepEqual(await t.run('avatar.looks', { looks }), { data: { looks: 9 } });
  assert.equal(t.bridge.sim.looks.size, 9);
  assert.deepEqual(t.bridge.sim.looks.get(20), { a: '#000020', b: '#ffffff', pattern: 'breathe', tempo: 'medium' });
  assert.deepEqual(await t.run('avatar.looks', { looks: { 20: null, 3: { a: '#123456', b: '#654321', pattern: 'wave', tempo: 'fast' } } }), { data: { looks: 8 } });
  assert.equal(t.bridge.sim.looks.has(20), false);
  assert.deepEqual(t.bridge.sim.looks.get(3), { a: '#123456', b: '#654321', pattern: 'wave', tempo: 'fast' });
  await t.run('player.avatar', { player: a, avatar: 3 });
  assert.deepEqual(sim(t, a).avatarLook, { a: '#123456', b: '#654321', pattern: 'wave', tempo: 'fast' });
  await t.run('round.start', { preset: 'pick', count: 8, cols: 4 });
  await t.tick(50);
  t.bridge.sim.press(a, 'right');
  await t.tick(50);
  assert.equal(sim(t, a).at, 4);
  assert.deepEqual(sim(t, a).avatarLook, t.bridge.sim.looks.get(4), 'in a pick round the look under the frame');
});

test('scripted gateway: looks go in lines of six, avatars and looks come back after a restart', async () => {
  const session = { ns: 'game', ev: 'session', session: 5, channel: 6, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false };
  const t = await scriptedReady({
    hello: { caps: ['lage2', 'avatar'] },
    replay: [session],
    answer: (c) => {
      if (c.cmd === 'looks') return [{ ns: 'game', ev: 'looks', id: c.id, first: c.first, count: c.looks.length }];
      if (c.cmd === 'avatar') return [{ ns: 'game', ev: 'avatar', id: c.id, n: c.n, avatar: c.avatar }];
      return undefined;
    },
  });
  const looks = Object.fromEntries([1, 2, 3, 4, 5, 6, 7, 9].map((n) => [n, { a: '#ff0000', b: '#00ff00', pattern: 'hop', tempo: 'slow' }]));
  await t.run('avatar.looks', { looks });
  assert.deepEqual(t.sent('game', 'looks').map((c) => [c.first, c.looks.length]), [[1, 6], [7, 1], [9, 1]]);
  await t.run('player.avatar', { player: 7, avatar: 2 });
  assert.deepEqual(t.sent('game', 'avatar').map((c) => [c.n, c.avatar]), [[7, 2]], 'a number that has not joined yet');

  // The gateway restarts: hello and a replay without a session.
  const writes = t.writes.length;
  t.g.replay = [{ ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false }];
  t.transport.emit('close');
  await t.tick(20);
  t.transport.emit('open', { path: 'scripted' });
  await t.tick(1000);
  const after = t.writes.slice(writes).flat();
  const order = after.filter((c) => c.ns === 'game').map((c) => c.cmd);
  assert.ok(order.indexOf('session') < order.indexOf('avatar'), 'the avatars after the session');
  assert.deepEqual(after.filter((c) => c.cmd === 'avatar').map((c) => [c.n, c.avatar]), [[7, 2]]);
  assert.deepEqual(after.filter((c) => c.cmd === 'looks').map((c) => [c.first, c.looks.length]), [[1, 6], [7, 1], [9, 1]]);
});

test('a gateway refusal of an avatar another device has: taken', async () => {
  const session = { ns: 'game', ev: 'session', session: 5, channel: 6, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false };
  const t = await scriptedReady({
    hello: { caps: ['avatar'] },
    replay: [session],
    answer: (c) =>
      c.cmd === 'avatar'
        ? [{ ns: 'link', ev: 'error', id: c.id, code: 'bad_field', refNs: 'game', refCmd: 'avatar', field: 'avatar', msg: 'another device has this avatar' }]
        : undefined,
  });
  const r = await t.run('player.avatar', { player: 3, avatar: 9 });
  assert.deepEqual([r.error.code, r.error.field], ['taken', 'avatar']);
});
