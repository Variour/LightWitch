import { test } from 'node:test';
import assert from 'node:assert/strict';
import { scriptedReady } from './helpers.js';

// bridge.status names a restart of the gateway once.
const restarts = (t) => t.events('bridge.status').filter((s) => s.restarted).map((s) => s.restarted);

// The gateway comes back after the bridge lost it: a hub that restarted and
// resumed the session, a hub that ended the session meanwhile, a hub that
// closed the link at its screen (owner, 2026-12-08).

const MAC = (i) => `02:00:00:00:00:${i.toString(16).padStart(2, '0')}`;
const join = (i) => ({ ns: 'game', ev: 'join', mac: MAC(i), n: i, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: true, rejoin: false });
const hub = (fields) => ({ ns: 'game', ev: 'hub', ...fields });
const NO_SESSION = { ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false };
// The bridge's session as the gateway replays it.
const sessionLine = (s) => ({ ns: 'game', ev: 'session', session: s.id, channel: s.channel, fleet: s.fleet, login: s.login, active: true, anonymity: s.anonymity, ask: s.ask });
const IDLE = { ns: 'game', ev: 'state', round: 0, seq: 0, type: 'idle', phase: null, changed: false };

// A session with one player, a buzz round and the review on.
async function running() {
  const t = await scriptedReady();
  await t.run('session.open');
  t.push(join(1));
  await t.tick(100);
  const round = (await t.run('round.start', { preset: 'buzz' })).data.round;
  await t.run('session.set', { review: true });
  await t.tick(2500); // a ping: the bridge knows the gateway's uptime (5000)
  return { t, sid: t.bridge.core.session.id, s: { ...t.bridge.core.session }, round };
}

// The port goes and comes back; the gateway's hello replays `replay`.
async function reconnect(t, replay, hello = {}) {
  t.g.replay = replay;
  t.g.hello = hello;
  t.transport.emit('close');
  await t.tick(20);
  t.transport.emit('open', { path: 'scripted' });
  await t.tick(700);
}

test('a hub that restarted and resumed the session: a restart in bridge.status, session and review again, the round once', async () => {
  const { t, s, round } = await running();
  const before = t.writes.length;
  await reconnect(t, [sessionLine(s), IDLE], { uptimeMs: 800 });
  const after = t.writes.slice(before).flat().filter((c) => c.ns === 'game');
  assert.equal(after.filter((c) => c.cmd === 'session').length, 1, 'the session went out: the hub keeps it');
  assert.equal(after.filter((c) => c.cmd === 'round' && c.round === round).length, 1, 'the round once');
  assert.equal(after.filter((c) => c.cmd === 'review' && c.on).length, 1);
  assert.deepEqual(restarts(t), [{ round }]);
  assert.equal(t.players().length, 1, 'the players stay');
});

test('a hello again without a restart: no restart in bridge.status, nothing sent again', async () => {
  const { t, s, round } = await running();
  const before = t.writes.length;
  await reconnect(t, [sessionLine(s), { ...IDLE, round, type: 'race', phase: 'open' }], { uptimeMs: 9000 });
  const after = t.writes.slice(before).flat().filter((c) => c.ns === 'game');
  assert.equal(after.filter((c) => c.cmd === 'session').length, 0);
  assert.equal(after.filter((c) => c.cmd === 'review').length, 0);
  assert.equal(restarts(t).length, 0);
});

test('the hub ended the session while the bridge was away: the bridge ends it too', async () => {
  const { t, sid } = await running();
  const before = t.writes.length;
  await reconnect(t, [hub({ did: 'end', session: sid }), NO_SESSION], { uptimeMs: 9000 });
  const after = t.writes.slice(before).flat().filter((c) => c.ns === 'game');
  assert.equal(after.filter((c) => c.cmd === 'session').length, 0, 'the session is not opened again');
  assert.equal(restarts(t).length, 0);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'end', done: true });
  assert.equal(t.events('session.state').at(-1).active, false);
  assert.equal(t.bridge.core.snapshot().session.active, false);
  assert.equal(t.players().length, 0);
  assert.equal(t.events('bridge.status').at(-1).connected, true);
});

test('the end of another session after the hello is not this one: the bridge keeps its own', async () => {
  const { t, sid } = await running();
  const before = t.writes.length;
  await reconnect(t, [hub({ did: 'end', session: sid ^ 1 }), NO_SESSION], { uptimeMs: 9000 });
  const after = t.writes.slice(before).flat().filter((c) => c.ns === 'game');
  assert.equal(after.filter((c) => c.cmd === 'session').length, 1, 'the bridge sends its session again');
  assert.equal(t.events('hub.action').length, 0);
  assert.equal(t.bridge.core.snapshot().session.active, true);
});

test('the hub ended the session and runs one of its own: the bridge ends its session at once', async () => {
  const { t, sid } = await running();
  const before = t.writes.length;
  await reconnect(t, [hub({ local: true }), hub({ did: 'end', session: sid }), NO_SESSION], { uptimeMs: 9000 });
  assert.equal(t.events('bridge.status').at(-1).hubLocal, true);
  assert.equal(t.bridge.core.snapshot().session.active, false);
  // The hub's own session ends: the bridge has none to send again.
  t.push(hub({ local: false }), NO_SESSION);
  await t.tick(100);
  const after = t.writes.slice(before).flat().filter((c) => c.ns === 'game');
  assert.equal(after.filter((c) => c.cmd === 'session').length, 0);
  assert.equal(restarts(t).length, 0);
});

test('the hub ends the session live: the hub names it, the bridge ends with the session line', async () => {
  const { t, sid } = await running();
  t.push(hub({ did: 'end', session: sid }));
  await t.tick(50);
  assert.equal(t.bridge.core.snapshot().session.active, true, 'until the session line');
  t.push(NO_SESSION);
  await t.tick(50);
  assert.equal(t.bridge.core.snapshot().session.active, false);
  assert.equal(restarts(t).length, 0);
});

test('the hello names the program; a hub that closed the link shows in detail until it takes the hello again', async () => {
  const closed = { on: false };
  const t = await scriptedReady({
    answer: (c) => (c.ns === 'link' && c.cmd === 'hello' && closed.on
      ? [{ ns: 'link', ev: 'error', id: c.id, code: 'link_closed', refNs: 'link', refCmd: 'hello', msg: 'the link was closed at the hub; it opens in 60 s' }]
      : undefined),
  });
  const hello = t.sent('link', 'hello');
  assert.equal(hello.at(-1).client, 'buzzer-bridge');
  closed.on = true;
  t.transport.emit('close');
  await t.tick(20);
  t.transport.emit('open', { path: 'scripted' });
  await t.tick(100);
  assert.equal(t.bridge.core.status().connected, false);
  assert.match(t.bridge.core.status().detail, /closed at the hub/);
  closed.on = false;
  await t.tick(2500); // the hello again
  assert.equal(t.bridge.core.status().connected, true);
  assert.doesNotMatch(t.bridge.core.status().detail ?? '', /closed at the hub/);
});
