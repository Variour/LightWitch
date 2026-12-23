import { test } from 'node:test';
import assert from 'node:assert/strict';
import { scriptedReady } from './helpers.js';

// bridge.status names a restart of the gateway once.
const restarts = (t) => t.events('bridge.status').filter((s) => s.restarted).map((s) => s.restarted);

// The hub acts from its own menu (game hub): `did` reports what it did, the
// bridge takes the new state and keeps the gateway's round; `do` wishes the
// client's next or previous step.

const MAC = (i) => `02:00:00:00:00:${i.toString(16).padStart(2, '0')}`;
const join = (i, extra = {}) => ({ ns: 'game', ev: 'join', mac: MAC(i), n: i, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: false, rejoin: false, ...extra });
const hub = (fields) => ({ ns: 'game', ev: 'hub', ...fields });

async function withPlayers() {
  const t = await scriptedReady();
  await t.run('session.open');
  t.push(join(1, { pressed: true }), join(2, { pressed: true }));
  await t.tick(100);
  assert.equal(t.players().length, 2);
  return t;
}

test('hub did close and correct: the bridge takes them and sends no round again', async () => {
  const t = await withPlayers();
  const start = await t.run('round.start', { preset: 'choice', answers: 4 });
  const id = start.data.round;
  const rounds = t.sent('game', 'round').length;
  t.push(hub({ did: 'close', round: id }), { ns: 'game', ev: 'state', round: id, seq: 2, type: 'choice', phase: 'closed', changed: true, sinceOpenMs: 4000, closedAtMs: 0 });
  await t.tick(50);
  assert.equal(t.events('round.state').at(-1).phase, 'closed');
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'close', done: true, round: id });
  t.push(hub({ did: 'correct', round: id, correct: 2 }));
  await t.tick(50);
  assert.equal(t.events('round.state').at(-1).correct, 2);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'correct', done: true, round: id, correct: 2 });
  assert.equal(t.sent('game', 'round').length, rounds, 'no round went out again');
  // Another round number: dropped.
  t.push(hub({ did: 'close', round: id + 50 }));
  await t.tick(50);
  assert.equal(t.events('hub.action').length, 2);
});

test('hub did: the client hears the action before the state it changed', async () => {
  const t = await withPlayers();
  const start = await t.run('round.start', { preset: 'choice', answers: 4 });
  const from = t.got.length;
  t.push(hub({ did: 'correct', round: start.data.round, correct: 2 }), hub({ did: 'login', on: false }), hub({ did: 'release', n: 2, mac: MAC(2) }), hub({ did: 'start', round: 7002, preset: 'buzz' }));
  await t.tick(50);
  const order = t.got.slice(from)
    .filter((m) => ['hub.action', 'round.state', 'session.state', 'player.left'].includes(m.ev))
    .map((m) => (m.ev === 'hub.action' ? m.data.action : m.ev));
  assert.deepEqual(order, ['correct', 'round.state', 'login', 'session.state', 'release', 'player.left', 'start', 'round.state']);
});

test('hub did verdict, release, login, mode, end; do next and back', async () => {
  const t = await withPlayers();
  const start = await t.run('round.start', { preset: 'buzz' });
  const id = start.data.round;
  t.push(hub({ did: 'verdict', round: id, n: 1, verdict: 'wrong' }));
  await t.tick(50);
  const st = t.events('round.state').at(-1);
  assert.deepEqual([st.winner, st.verdict], [1, 'wrong']);
  t.push(hub({ did: 'release', n: 2, mac: MAC(2) }));
  await t.tick(50);
  assert.deepEqual(t.events('player.left').at(-1), { number: 2 });
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'release', done: true, player: 2, buzzer: MAC(2) });
  for (const line of [hub({ did: 'login', on: false }), hub({ did: 'mode', anonymity: 'secret' }), hub({ do: 'next' }), hub({ do: 'back' }), hub({ did: 'end' })]) t.push(line);
  await t.tick(50);
  assert.deepEqual(t.events('hub.action').slice(-5), [
    { action: 'login', done: true, on: false },
    { action: 'mode', done: true, anonymity: 'secret' },
    { action: 'next', done: false },
    { action: 'back', done: false },
    { action: 'end', done: true },
  ]);
  assert.equal(t.sent('game', 'release').length, 0, 'the hub released it already');
});

test('hub did login, mode and end: the bridge keeps the session of the hub, sends none over it', async () => {
  const t = await withPlayers();
  const sessions = t.sent('game', 'session').length;
  const line = (fields) => ({ ns: 'game', ev: 'session', session: t.bridge.core.session.id, channel: t.bridge.core.session.channel, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false, ...fields });
  t.push(hub({ did: 'login', on: false }), line({ login: false }));
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).login, false);
  t.push(hub({ did: 'mode', anonymity: 'secret' }), line({ login: false, anonymity: 'secret' }));
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).anonymity, 'secret');
  t.push(hub({ did: 'ask', on: true }), line({ login: true, anonymity: 'secret', ask: true }));
  await t.tick(50);
  assert.deepEqual([t.events('session.state').at(-1).ask, t.events('session.state').at(-1).login], [true, true], 'asking opens login');
  assert.equal(t.sent('game', 'session').length, sessions, 'no session went out again');
  t.push(hub({ did: 'end' }), { ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false });
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).active, false);
  assert.equal(t.sent('game', 'session').length, sessions, 'the ended session was not sent again');
});

test('the hub changes its room colour: session.state names it, no session goes out again', async () => {
  const t = await withPlayers();
  const sessions = t.sent('game', 'session').length;
  assert.equal(t.bridge.core.session.color, null, 'a gateway line without the colour');
  const line = (fields) => ({ ns: 'game', ev: 'session', session: t.bridge.core.session.id, channel: t.bridge.core.session.channel, fleet: 0, login: t.bridge.core.session.login, active: true, anonymity: t.bridge.core.session.anonymity, ask: false, ...fields });
  t.push(line({ color: 'yellow' }));
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).color, 'yellow');
  t.push(line({ color: 'violet' }));
  await t.tick(50);
  assert.equal(t.events('session.state').at(-1).color, null, 'an unknown colour is none');
  assert.equal(t.sent('game', 'session').length, sessions, 'the colour is the hub\'s');
});

test('hub did start: the hub round runs, a join from the hub is admitted with login closed', async () => {
  const t = await withPlayers();
  t.push(hub({ did: 'start', round: 7000, preset: 'scale', anonymous: true, seconds: 20 }));
  await t.tick(50);
  const sc = t.events('round.state').at(-1);
  assert.deepEqual([sc.preset, sc.anonymous, sc.scale.min, sc.scale.max, sc.scale.colors, sc.scale.show], ['scale', true, 1, 10, null, 'mark']);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'start', done: true, round: 7000, preset: 'scale', anonymous: true, seconds: 20 });
  await t.run('round.start', { preset: 'pause' });
  t.push(hub({ did: 'start', round: 7001, preset: 'choice', answers: 3 }), { ns: 'game', ev: 'state', round: 7001, seq: 1, type: 'choice', phase: 'open', changed: true, sinceOpenMs: 0, closedAtMs: null });
  await t.tick(50);
  const st = t.events('round.state').at(-1);
  assert.deepEqual([st.round, st.preset, st.phase, st.answers, st.hub, st.adopted], [7001, 'choice', 'open', ['up', 'right', 'down'], true, true]);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'start', done: true, round: 7001, preset: 'choice', answers: ['up', 'right', 'down'] });
  assert.equal(t.sent('game', 'round').filter((c) => c.round !== 7001 && c.type !== 'idle').length, 0, 'no round of the bridge over it');
  // A value in the hub's round counts like any.
  t.push({ ns: 'game', ev: 'value', n: 1, round: 7001, v: 2, vseq: 1, t: 900, arr: 1, late: false, rssi: -50, bat: 80 });
  await t.tick(50);
  assert.equal(t.inputs('choice').at(-1).answer, 2);
  // Login closed, a buzzer the hub took in: admitted.
  assert.equal((await t.run('session.set', { login: false })).error, undefined);
  t.push(join(3, { hub: true }));
  await t.tick(100);
  assert.ok(t.players().some((p) => p.number === 3));
  t.push(join(4));
  await t.tick(100);
  assert.ok(!t.players().some((p) => p.number === 4), 'without hub: not with login closed');
});

test('hub did start with multi, then correct as a list: several right answers', async () => {
  const t = await withPlayers();
  t.push(hub({ did: 'start', round: 7003, preset: 'choice', answers: 4, multi: true }), { ns: 'game', ev: 'state', round: 7003, seq: 1, type: 'choice', phase: 'open', changed: true, sinceOpenMs: 0, closedAtMs: null });
  await t.tick(50);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'start', done: true, round: 7003, preset: 'choice', answers: ['up', 'right', 'down', 'left'], multi: true });
  t.push(hub({ did: 'correct', round: 7003, correct: [1, 3] }));
  await t.tick(50);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'correct', done: true, round: 7003, correct: [1, 3] });
  const st = t.events('round.state').at(-1);
  assert.deepEqual([st.phase, st.correct], ['closed', [1, 3]]);
});

// The hub as the bridge: catalog questions for its log, the group picked at
// the hub (namespace `hub`).
test('hub.question goes to a hub within 512 bytes; the group in bridge.status follows the hub', async () => {
  const known = new Set(['z-t-002']);
  const t = await scriptedReady({
    hello: { spaces: { link: 0, game: 0, hub: 0 }, caps: ['hub'] },
    replay: [{ ns: 'hub', ev: 'group', name: 'Schule/5A' }, { ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false }],
    answer: (c) => (c.ns === 'hub' && c.cmd === 'question' ? [{ ns: 'hub', ev: 'question', id: c.id, round: c.round, known: known.has(c.qid) }] : undefined),
  });
  await t.tick(2000);
  const status = (await t.run('state.get')).data.gateway;
  assert.equal(status.group, 'Schule/5A');
  assert.equal(t.events('bridge.status').at(-1).group, 'Schule/5A');
  let res = await t.run('hub.question', { round: 51234, qid: 'z-t-001', question: 'Frage eins?', answers: ['A', 'B', 'C'], correct: 2, category: 'Test', solution: 'Weil.' });
  assert.deepEqual(res.data, { round: 51234, known: false });
  assert.deepEqual(t.sent('hub', 'question').at(-1), { ns: 'hub', cmd: 'question', id: t.sent('hub', 'question').at(-1).id, round: 51234, qid: 'z-t-001', question: 'Frage eins?', answers: ['A', 'B', 'C'], correct: 2, category: 'Test', solution: 'Weil.' });
  // Long texts: cut to what the hub keeps, without the solution, within 512 bytes.
  const long = 'ä'.repeat(300);
  res = await t.run('hub.question', { round: 51235, qid: 'z-t-002', question: long, answers: [long, long, long, long], correct: 1, solution: long });
  assert.equal(res.data.known, true);
  const line = t.sent('hub', 'question').at(-1);
  assert.equal(line.solution, undefined);
  assert.ok(new TextEncoder().encode(JSON.stringify(line)).length <= 512);
  assert.ok(new TextEncoder().encode(line.question).length <= 203);
  assert.equal(line.answers.length, 4);
  assert.equal((await t.run('hub.question', { round: 51236, qid: 'x', question: 'F?', answers: ['nur eine'] })).error.code, 'bad_args');
  // An estimate: no answers, no correct.
  res = await t.run('hub.question', { round: 51237, qid: 'z-t-003', question: 'Wie viele?', solution: '42' });
  assert.deepEqual(res.data, { round: 51237, known: false });
  const estimate = t.sent('hub', 'question').at(-1);
  assert.deepEqual([estimate.answers, estimate.correct, estimate.solution], [undefined, undefined, '42']);
  assert.equal((await t.run('hub.question', { round: 51238, qid: 'x', question: 'F?', correct: 1 })).error.code, 'bad_args');
  t.push({ ns: 'hub', ev: 'group', name: null });
  await t.tick(50);
  assert.equal(t.events('bridge.status').at(-1).group, null);
  assert.equal((await t.run('state.get')).data.gateway.group, null);
});

// An Abstimmung of the client (owner, 2026-12-17): the hub shows result bars.
test('hub.round marks an Abstimmung at a hub with the feature poll', async () => {
  const t = await scriptedReady({
    hello: { spaces: { link: 0, game: 0, hub: 0 }, caps: ['hub', 'poll'] },
    answer: (c) => (c.ns === 'hub' && c.cmd === 'round' ? [{ ns: 'hub', ev: 'round', id: c.id, round: c.round, poll: c.poll }] : undefined),
  });
  await t.tick(2000);
  const res = await t.run('hub.round', { round: 812, poll: true });
  assert.deepEqual(res.data, { round: 812, poll: true });
  const line = t.sent('hub', 'round').at(-1);
  assert.deepEqual(line, { ns: 'hub', cmd: 'round', id: line.id, round: 812, poll: true });
  assert.equal((await t.run('hub.round', { round: 812 })).error.code, 'bad_args');
  assert.equal((await t.run('hub.round', { round: 0, poll: true })).error.code, 'bad_args');
});

test('hub.round needs the feature poll', async () => {
  const t = await scriptedReady({ hello: { spaces: { link: 0, game: 0, hub: 0 }, caps: ['hub'] } });
  await t.tick(2000);
  assert.equal((await t.run('hub.round', { round: 1, poll: true })).error.code, 'unsupported');
});

test('hub.question needs a hub', async () => {
  const t = await scriptedReady();
  await t.tick(2000);
  assert.equal((await t.run('hub.question', { round: 1, qid: 'a', question: 'F?', answers: ['A', 'B'] })).error.code, 'unsupported');
  assert.equal((await t.run('state.get')).data.gateway.group, undefined);
});

// A session started at the hub (`local`, owner 2026-12-08): the gateway
// refuses game commands until it ends there, then takes the bridge's again.
const NO_SESSION = { ns: 'game', ev: 'session', session: 0, channel: 0, fleet: 0, login: false, active: false, anonymity: 'hidden', ask: false };
const refuseWhileLocal = (local) => (c) =>
  local.on && (c.ns === 'game' || c.ns === 'hub')
    ? [{ ns: 'link', ev: 'error', id: c.id, code: 'hub_local', refNs: c.ns, refCmd: c.cmd, msg: 'the hub runs a session of its own; end it at the hub' }]
    : undefined;

test('hub local after the hello: connected with hubLocal, no session taken, session.open refused', async () => {
  const local = { on: true };
  const t = await scriptedReady({ replay: [hub({ local: true }), NO_SESSION], answer: refuseWhileLocal(local) });
  const status = t.events('bridge.status').at(-1);
  assert.equal(status.connected, true);
  assert.equal(status.hubLocal, true);
  assert.equal(t.bridge.core.snapshot().session.active, false);
  const err = (await t.run('session.open')).error;
  assert.equal(err.code, 'hub_local');
  // The hub's session ends: the gateway is free again.
  local.on = false;
  t.push(hub({ local: false }), NO_SESSION);
  await t.tick(50);
  assert.equal(t.events('bridge.status').at(-1).hubLocal, undefined);
  assert.equal((await t.run('session.open')).error, undefined);
});

test('hub local during the bridge session: it waits, then goes out again with its round', async () => {
  const local = { on: false };
  const t = await scriptedReady({ answer: refuseWhileLocal(local) });
  await t.run('session.open');
  const start = await t.run('round.start', { preset: 'choice', answers: 3 });
  const sessions = t.sent('game', 'session').length;
  const rounds = t.sent('game', 'round').length;
  // The gateway lost the session and the hub started one of its own.
  local.on = true;
  t.push(hub({ local: true }), NO_SESSION);
  await t.tick(50);
  assert.equal(t.events('bridge.status').at(-1).hubLocal, true);
  assert.equal(t.sent('game', 'session').length, sessions, 'nothing sent while the hub plays');
  assert.equal(t.bridge.core.snapshot().session.active, true, 'the bridge keeps its session');
  local.on = false;
  t.push(hub({ local: false }), NO_SESSION);
  await t.tick(50);
  assert.equal(t.sent('game', 'session').length, sessions + 1, 'the session went out again');
  assert.equal(t.sent('game', 'round').length, rounds + 1, 'and its round');
  assert.equal(t.sent('game', 'round').at(-1).round, start.data.round);
  assert.equal(t.events('bridge.status').at(-1).hubLocal, undefined);
  assert.equal(restarts(t).length, 0, 'the gateway did not restart');
  // A real restart later still says so.
  t.push(NO_SESSION);
  await t.tick(50);
  assert.equal(restarts(t).length, 1);
});

test('hub did start raise and did call: the hand line and the turn from the hub', async () => {
  const t = await withPlayers();
  t.push(hub({ did: 'start', round: 7100, preset: 'raise' }), { ns: 'game', ev: 'state', round: 7100, seq: 1, type: 'race', raise: true, phase: 'open', changed: true, sinceOpenMs: 0, closedAtMs: null });
  await t.tick(50);
  const st = t.events('round.state').at(-1);
  assert.deepEqual([st.round, st.preset, st.answering, st.hub], [7100, 'raise', null, true]);
  t.push({ ns: 'game', ev: 'value', n: 2, round: 7100, v: 1, vseq: 1, t: 900, arr: 1, late: false, rssi: -50, bat: 80 });
  await t.tick(50);
  assert.deepEqual(t.inputs('raise').map((i) => [i.player, i.rank]), [[2, 1]]);
  t.push(hub({ did: 'call', round: 7100, n: 2 }), { ns: 'game', ev: 'value', n: 2, round: 7100, v: null, vseq: 2, t: 900, arr: 0, late: false, rssi: -50, bat: 80 });
  await t.tick(50);
  assert.deepEqual(t.events('hub.action').at(-1), { action: 'call', done: true, round: 7100, player: 2 });
  assert.equal(t.events('round.state').at(-1).answering, 2);
  assert.deepEqual(t.inputs('release').map((i) => i.player), [2]);
});

test('help key: a game help line and a fleet status with help, each number once', async () => {
  const t = await withPlayers();
  t.push({ ns: 'game', ev: 'help', n: 1, mac: MAC(1), seq: 9 }, { ns: 'game', ev: 'help', n: 1, mac: MAC(1), seq: 9 });
  t.push({ ns: 'fleet', ev: 'status', mac: MAC(7), n: null, state: 'active', bat: 50, help: 3 }, { ns: 'fleet', ev: 'status', mac: MAC(7), n: null, state: 'active', bat: 50, help: 3 });
  t.push({ ns: 'fleet', ev: 'status', mac: MAC(8), n: null, state: 'active', bat: 50, help: 0 });
  await t.tick(50);
  assert.deepEqual(t.inputs('help'), [{ buzzer: MAC(1), player: 1, seq: 9 }, { buzzer: MAC(7), player: null, seq: 3 }]);
});
