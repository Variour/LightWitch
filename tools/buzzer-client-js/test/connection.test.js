import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { ApiError, Hub } from '../src/index.js';
import { WsWebSocket, joined, open, session, startBridge } from './helpers.js';

test('connect: hello gives the state, the role and the one controlling client', async (t) => {
  const bridge = await startBridge('--simulate', '0');
  t.after(() => bridge.stop());
  const hub = await open(bridge.url, { client: 'game' });
  t.after(() => hub.close());
  assert.ok(hub instanceof Hub);
  assert.equal(hub.state.api, 1);
  assert.equal(hub.state.role, 'control');
  assert.equal(hub.state.gateway.control, 'game');
  assert.equal(hub.state.simulator, true);
  assert.equal(hub.state.gateway.connected, true);
  assert.equal(hub.state.gateway.simulated, true);
  assert.deepEqual(hub.state.session, { active: false, id: null, login: false, channel: null, anonymity: null, ask: false, admission: null, review: false, paused: false, pausedBy: null, shared: 'off', fleet: null, color: null });
  assert.deepEqual(hub.state.players, []);
  assert.equal(hub.state.round, null);

  const screen = await open(bridge.url, { client: 'screen', role: 'view' });
  t.after(() => screen.close());
  assert.equal(screen.state.role, 'view');
  assert.equal(screen.state.gateway.control, 'game');

  await assert.rejects(open(bridge.url, { client: 'other' }), (err) => err instanceof ApiError && err.code === 'control_taken');
  const taken = (d) => d.control === 'other';
  const seenByScreen = screen.waitFor('bridge.status', taken, 2000);
  const seenByHub = hub.waitFor('bridge.status', taken, 2000);
  const other = await open(bridge.url, { client: 'other', force: true });
  t.after(() => other.close());
  await seenByScreen;
  await seenByHub;
  assert.equal(screen.state.gateway.control, 'other');
  assert.equal(hub.state.gateway.control, 'other');
  await assert.rejects(hub.openSession(), { code: 'control_taken' });
});

test('errors arrive as ApiError with the bridge code', async (t) => {
  const bridge = await startBridge('--simulate', '0');
  t.after(() => bridge.stop());
  const hub = await open(bridge.url);
  t.after(() => hub.close());
  const fails = (promise, code, message) =>
    assert.rejects(promise, (err) => {
      assert.ok(err instanceof ApiError);
      assert.ok(err instanceof Error);
      assert.equal(err.code, code);
      if (message) assert.match(err.message, message);
      return true;
    });
  await fails(hub.cmd('nope'), 'unknown_cmd');
  await fails(hub.startChoice(), 'no_session');
  await hub.sim.add({ count: 1, named: true });
  await hub.openSession();
  await joined(hub, 1);
  await fails(hub.startRound({ preset: 'quiz' }), 'bad_args', /preset/);
  await fails(hub.startChoice(6), 'bad_args', /answers/);
  await fails(hub.sim.press(99, 'up'), 'unknown_player');
  const round = await hub.startChoice(3);
  await fails(round.winner(1), 'bad_round');
  await fails(round.open(), 'bad_phase');
  await fails(round.countdown(99), 'bad_args');
  assert.equal((await round.countdown(5)).round, round.id);
  const pause = await round.end();
  assert.equal(pause.preset, 'pause');
  assert.equal(round.data.phase, 'ended');
  await fails(round.close(), 'no_round');
});

test('waits run out; closing rejects pending commands and waits', async (t) => {
  const { hub } = await session(t, { named: 1 });
  await assert.rejects(hub.waitFor('player.joined', null, 100), { code: 'timeout' });
  const round = await hub.startChoice(4);
  await assert.rejects(round.waitClosed(100), { code: 'timeout' });
  await assert.rejects(round.result(100), { code: 'timeout' });

  const ending = hub.endSession(); // the gateway confirms after about 5 s
  const waiting = hub.waitFor('session.state');
  const closing = round.waitClosed();
  await hub.close();
  await assert.rejects(ending, { code: 'closed' });
  await assert.rejects(waiting, { code: 'closed' });
  await assert.rejects(closing, { code: 'closed' });
  await assert.rejects(hub.cmd('state.get'), { code: 'closed' });
  await assert.rejects(hub.waitFor('session.state'), { code: 'closed' });
});

test('token, and the WebSocket option for Node 20', async (t) => {
  const bridge = await startBridge('--simulate', '0', '--token', 's3cret');
  t.after(() => bridge.stop());
  await assert.rejects(open(bridge.url), { code: 'closed' });
  const hub = await open(bridge.url, { token: 's3cret', WebSocket: WsWebSocket });
  t.after(() => hub.close());
  assert.equal(hub.state.role, 'control');
  assert.equal((await hub.cmd('state.get')).api, 1);
});

test('setMarker: goes into the diagnostic file of the bridge', async (t) => {
  const dir = await mkdtemp(join(tmpdir(), 'marker-'));
  t.after(() => rm(dir, { recursive: true }));
  const bridge = await startBridge('--simulate', '0', '--diagnose', dir);
  t.after(() => bridge.stop());
  const hub = await open(bridge.url, { client: 'game' });
  t.after(() => hub.close());
  assert.deepEqual(await hub.setMarker('test-1'), { seq: 1, file: true, hub: false });
  assert.equal((await hub.setMarker()).seq, 2);
  await assert.rejects(hub.setMarker('no spaces'), { code: 'bad_args' });
});
