import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

const COMMANDS = [
  'hello', 'state.get', 'session.open', 'session.set', 'session.end', 'player.admit', 'player.set', 'player.release',
  'round.start', 'round.set', 'round.correct', 'round.strike', 'show', 'sound.play', 'direct.set', 'device.set', 'device.do', 'network.offer', 'network.pair',
  'mesh.test', 'marker.set', 'hub.question', 'hub.round', 'hub.settings', 'hub.flow', 'hub.flowText', 'breakout.set', 'breakout.end', 'breakout.report',
  'sim.add', 'sim.key', 'sim.pose', 'sim.power', 'sim.crowd', 'sim.list',
];

test('API 1.0: 35 commands, the commands of API 0 are gone', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  assert.deepEqual(Object.keys(t.bridge.host.commands).sort(), [...COMMANDS].sort());
  const old = ['control.take', 'session.close', 'session.anonymity', 'round.end', 'round.open', 'round.reveal', 'scene.set', 'effect.play', 'direct.begin', 'direct.leds', 'fleet.off', 'gateway.config', 'network.status', 'sim.press', 'sim.turn'];
  for (const cmd of old) assert.equal((await t.run(cmd)).error.code, 'unknown_cmd', cmd);
});

test('show takes one form at a time', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const code = async (args) => (await t.run('show', args)).error?.code;
  assert.equal(await code({}), 'bad_args');
  assert.equal(await code({ layers: null, flash: {} }), 'bad_args');
  assert.equal(await code({ flash: {}, player: 1 }), 'bad_args');
  assert.equal(await code({ pixels: { dot: 'red' }, target: 'all' }), 'bad_args');
  assert.equal(await code({ flash: { effect: 'boom' } }), 'bad_args');
  assert.equal(await code({ flash: 'red' }), 'bad_args');
  assert.equal(await code({ looks: {}, target: 'all' }), 'bad_args');
  assert.equal(await code({ flash: { color: 'red', ms: 200 } }), undefined);
});

test('round.set: close and reveal in one, the fields that go together', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a] = t.players().map((p) => p.number);
  await t.run('round.start', { preset: 'choice', answers: 4 });
  t.bridge.sim.press(a, 'up');
  await t.tick(50);
  const r = await t.run('round.set', { open: false, reveal: 'up' });
  assert.deepEqual([r.data.phase, r.data.correct], ['closed', 1]);
  const code = async (args) => (await t.run('round.set', args)).error?.code;
  assert.equal(await code({}), 'bad_args');
  assert.equal(await code({ startInMs: 100 }), 'bad_args');
  assert.equal(await code({ verdict: 'right' }), 'bad_args');
  assert.equal(await code({ seconds: 5 }), 'bad_args');
  assert.equal(await code({ ended: true }), 'bad_args');
  assert.equal(await code({ open: true }), 'bad_phase');
});

test('session.set: one session line for anonymity, ask and login together', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  const before = t.sent('game', 'session').length;
  const s = await t.run('session.set', { anonymity: 'secret', ask: true, admission: 'manual', review: true });
  assert.deepEqual([s.data.anonymity, s.data.ask, s.data.login, s.data.admission, s.data.review], ['secret', true, true, 'manual', true]);
  const lines = t.sent('game', 'session').slice(before);
  assert.equal(lines.length, 1);
  assert.deepEqual([lines[0].anonymity, lines[0].ask, lines[0].login], ['secret', true, true]);
  assert.deepEqual(t.sent('game', 'review').map((c) => c.on), [true]);
  assert.equal((await t.run('session.set', { login: false, ask: true })).error.code, 'bad_args');
  assert.equal((await t.run('session.set', { color: 'red' })).error.code, 'bad_args');
  assert.equal((await t.run('session.set', { login: false })).data.ask, false, 'closing login stops asking');
});

// Three players on a scripted gateway with direct mode; `direct` answers
// the gateway's `game direct` lines.
async function directGateway(direct) {
  const t = await scriptedReady({ hello: { caps: ['direct'] }, answer: (c) => (c.ns === 'game' && c.cmd === 'direct' ? direct(c) : undefined) });
  await t.run('session.open');
  for (const n of [1, 2, 3]) {
    t.push({ ns: 'game', ev: 'join', mac: `02:00:00:00:00:0${n}`, n, fw: 'f00d0001', proto: 2, fleet: 0, bat: 70, chg: false, rssi: -40, pressed: true, rejoin: false, named: true, chosen: false });
  }
  await t.tick(50);
  assert.equal(t.players().length, 3);
  return t;
}
const LAYOUT = { column: 21, ring: 8, dot: 1, keys: ['up', 'right', 'down', 'left', 'enter'] };
const listReply = (c, failed, count = c.n.length - failed.length) => [{ ns: 'game', ev: 'direct', id: c.id, on: c.on, failed, count, layout: LAYOUT }];
const oneReply = (c) => [{ ns: 'game', ev: 'direct', id: c.id, n: c.n, on: c.on, layout: LAYOUT }];
const refuse = (c, code, field) => [{ ns: 'link', ev: 'error', id: c.id, code, refNs: 'game', refCmd: 'direct', ...(field ? { field } : {}), msg: code }];

test('direct.set: many players in one gateway line, the refused ones in failed', async () => {
  const t = await directGateway((c) => (Array.isArray(c.n) ? listReply(c, c.on ? [{ n: 2, code: 'busy' }] : []) : oneReply(c)));
  const r = await t.run('direct.set', { players: [1, 2, 3], on: true });
  assert.deepEqual(r.data, { players: [1, 3], layout: { ...LAYOUT, keys: ['up', 'right', 'down', 'left', 'center'] }, failed: [{ player: 2, code: 'busy' }] });
  assert.deepEqual(t.sent('game', 'direct').map((c) => [c.n, c.on]), [[[1, 2, 3], true]]);
  assert.deepEqual(t.events('player.changed').filter((e) => 'direct' in e), [{ number: 1, direct: true }, { number: 3, direct: true }]);
  const off = await t.run('direct.set', { on: false });
  assert.deepEqual(off.data, { players: [], layout: off.data.layout });
  assert.deepEqual(t.sent('game', 'direct').at(-1).n, [1, 3], 'one line to end both');
});

test('direct.set: a gateway without the list form gets one line each', async () => {
  const t = await directGateway((c) => (Array.isArray(c.n) ? refuse(c, 'bad_field', 'n') : oneReply(c)));
  const ok = await t.run('direct.set', { players: [1, 2, 3], on: true });
  assert.deepEqual(ok.data.players, [1, 2, 3]);
  assert.equal(ok.data.failed, undefined);
  assert.deepEqual(t.sent('game', 'direct').slice(-4).map((c) => c.n), [[1, 2, 3], 1, 2, 3]);
});

test('direct.set: a list reply that cannot name every refusal; the rest goes again one by one', async () => {
  const t = await directGateway((c) => {
    if (Array.isArray(c.n)) return listReply(c, [], 0);
    return c.n === 2 ? refuse(c, 'anonymous') : oneReply(c);
  });
  const r = await t.run('direct.set', { players: [1, 2, 3], on: true });
  assert.deepEqual([r.data.players, r.data.failed], [[1, 3], [{ player: 2, code: 'anonymous' }]]);
  assert.deepEqual(t.sent('game', 'direct').map((c) => c.n), [[1, 2, 3], 1, 2, 3]);
});

test('one event input: its type and its source', async () => {
  const t = await ready({ named: 1, anonymous: 0, lead: 1 });
  const lead = t.players().find((p) => p.lead).number;
  const player = t.players().find((p) => !p.lead).number;
  await t.run('round.start', { preset: 'choice' });
  t.bridge.sim.press(player, 'up');
  t.bridge.sim.press(lead, 'down');
  t.bridge.sim.press(lead, 'right', { hold: true });
  await t.tick(100);
  const inputs = t.events('input').map((e) => [e.type, e.source, e.player]);
  assert.deepEqual(inputs.filter(([type]) => type === 'choice'), [['choice', 'buzzer', player], ['choice', 'lead', lead]]);
  assert.deepEqual(inputs.filter(([type]) => type === 'action'), [['action', 'lead', lead]], 'a held key of the lead device');
  assert.ok(t.got.every((m) => !m.ev?.startsWith('input.')), 'no event input.*');
  assert.ok(t.events('input').every((e) => !('lead' in e)), 'the source names the lead device');
});
