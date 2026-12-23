import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady, setup } from './helpers.js';

test('login admits every buzzer with its own number', async () => {
  const t = await ready({ named: 2, anonymous: 3 });
  assert.equal(t.players().length, 5);
  assert.deepEqual(t.players().map((p) => p.number).sort(), [1, 2, 3, 4, 5]);
  assert.equal(t.events('player.joined').length, 5);
  const state = t.events('session.state').at(-1);
  assert.ok(Number.isInteger(state.id) && state.id > 0, 'the session names its number');
  assert.deepEqual(state, { active: true, id: state.id, login: true, channel: 6, anonymity: 'secret', ask: false, admission: 'auto', fleet: 0, color: 'green', review: false, paused: false, pausedBy: null, shared: 'off' });
});

test('choice: named players by number, anonymous players only as sums after closing', async () => {
  const t = await ready({ named: 2, anonymous: 4 });
  const start = await t.run('round.start', { preset: 'choice', answers: 4 });
  assert.equal(start.data.phase, 'open');
  const named = t.players().filter((p) => p.named).map((p) => p.number);
  const anon = t.players().filter((p) => !p.named).map((p) => p.number);
  t.bridge.sim.press(named[0], 'up');
  t.bridge.sim.press(named[1], 'right');
  for (const n of anon) t.bridge.sim.press(n, 'down');
  await t.tick(50);
  const choices = t.inputs('choice');
  assert.deepEqual(choices.map((c) => c.player).sort(), [...named].sort());
  assert.deepEqual(choices.map((c) => c.key).sort(), ['right', 'up']);
  assert.ok(choices.every((c) => c.orientation === 'upright'));
  let tally = t.events('round.tally').at(-1);
  assert.equal(tally.answered, 6);
  assert.deepEqual(tally.counts, { 1: 1, 2: 1 });
  assert.equal(tally.complete, false);
  assert.deepEqual(tally.anonymous, { scope: 'players', answered: 4, counts: null });

  await t.run('round.set', { open: false });
  await t.tick(50);
  tally = t.events('round.tally').at(-1);
  assert.deepEqual(tally.counts, { 1: 1, 2: 1, 3: 4 });
  assert.equal(tally.complete, true);
  assert.deepEqual(tally.anonymous, { scope: 'players', answered: 4, counts: { 3: 4 } }, 'the sums alone');
  const revealed = await t.run('round.set', { reveal: 'down' });
  assert.equal(revealed.data.correct, 3);
  // Taken back (#589): closed again without a right answer.
  const back = await t.run('round.set', { reveal: null });
  assert.deepEqual([back.data.phase, back.data.correct], ['closed', undefined]);
  assert.equal((await t.run('round.set', { reveal: 'up' })).data.correct, 1);
  // No event names an anonymous player.
  for (const m of t.got) if (m.ev === 'input') assert.ok(!anon.includes(m.data.player));
});

test('anonymous round: no answer of anybody by number', async () => {
  const t = await ready({ named: 3, anonymous: 3 });
  await t.run('round.start', { preset: 'scale', min: 1, max: 5, anonymous: true });
  for (const p of t.players()) t.bridge.sim.press(p.number, 'up');
  await t.tick(50);
  assert.equal(t.inputs('value').length, 0);
  assert.deepEqual(t.events('round.tally').at(-1).counts, {});
  assert.equal(t.events('round.tally').at(-1).answered, 6);
  await t.run('round.set', { open: false });
  await t.tick(50);
  const tally = t.events('round.tally').at(-1);
  assert.deepEqual(tally.counts, { 3: 6 });
  assert.deepEqual(tally.anonymous, { scope: 'round', answered: 6, counts: { 3: 6 } });
});

test('fewer than 3 anonymous players: their answers stay on the gateway', async () => {
  const t = await ready({ named: 3, anonymous: 2 });
  await t.run('round.start', { preset: 'choice' });
  for (const p of t.players()) t.bridge.sim.press(p.number, 'left');
  await t.run('round.set', { open: false });
  await t.tick(50);
  const tally = t.events('round.tally').at(-1);
  assert.equal(tally.answered, 3);
  assert.deepEqual(tally.counts, { 4: 3 });
  assert.equal(tally.anonymous, null);
});

test('buzz: anonymous players under a pseudonym that winner and answering take', async () => {
  const t = await ready({ named: 2, anonymous: 3 });
  await t.run('round.start', { preset: 'buzz', answers: 4 });
  const anon = t.numberOf(false);
  const named = t.numberOf(true);
  t.bridge.sim.press(anon, 'buzz');
  await t.tick(20);
  t.bridge.sim.press(named, 'buzz');
  await t.tick(50);
  const [first, second] = t.inputs('buzz');
  assert.ok(first.player >= 1000 && first.player <= 9999);
  assert.equal(first.anonymous, true);
  assert.equal(first.rank, 1);
  assert.equal(first.orientation, undefined, 'no orientation with a pseudonym');
  assert.deepEqual([second.player, second.rank, second.anonymous, second.orientation], [named, 2, undefined, 'upright']);

  const answering = await t.run('round.set', { answering: first.player, seconds: 10 });
  assert.equal(answering.data.answering, first.player);
  t.bridge.sim.press(anon, 'left');
  await t.tick(50);
  const answer = t.inputs('answer').at(-1);
  assert.deepEqual([answer.player, answer.answer, answer.key, answer.anonymous], [first.player, 4, 'left', true]);

  const win = await t.run('round.set', { winner: first.player, verdict: 'wrong' });
  assert.equal(win.data.winner, first.player);
  assert.equal(t.bridge.sim.round.winner, anon);
  const bad = await t.run('round.set', { winner: 4242 });
  assert.equal(bad.error.code, 'bad_field');
});

test('move: key presses, anonymous ones under a pseudonym', async () => {
  const t = await ready({ named: 1, anonymous: 3 });
  await t.run('round.start', { preset: 'move' });
  t.bridge.sim.press(t.numberOf(true), 'up');
  t.bridge.sim.press(t.numberOf(false), 'left');
  await t.tick(50);
  const keys = t.inputs('key');
  assert.equal(keys.length, 2);
  assert.deepEqual(keys.find((k) => !k.anonymous), { round: keys[0].round, player: t.numberOf(true), key: 'up', orientation: 'upright' });
  const anon = keys.find((k) => k.anonymous);
  assert.ok(anon.player >= 1000);
  assert.equal(anon.orientation, undefined);
});

test('move: anonymous round, every player but the lead under a pseudonym with a colour mark', async () => {
  const t = await ready({ named: 3, anonymous: 2, lead: 1 });
  const start = await t.run('round.start', { preset: 'move', anonymous: true });
  assert.equal(start.error, undefined);
  const lead = t.players().find((p) => p.lead).number;
  for (const p of t.players()) t.bridge.sim.press(p.number, 'up');
  await t.tick(50);
  const players = t.inputs('key');
  assert.equal(players.length, 5);
  assert.ok(players.every((k) => k.anonymous && k.player >= 1000 && k.orientation === undefined));
  const marks = players.map((k) => k.mark.join('+'));
  assert.equal(new Set(marks).size, 5, 'one mark each');
  assert.ok(players.every((k) => k.mark.length === 1), 'one colour each while they last');
  const led = t.inputs('key', 'lead');
  assert.deepEqual(led.map((k) => [k.player, k.anonymous, k.mark]), [[lead, undefined, undefined]]);
  // Not anonymous: only the players who chose anonymous carry a mark.
  await t.run('round.start', { preset: 'move' });
  for (const p of t.players()) t.bridge.sim.press(p.number, 'left');
  await t.tick(50);
  const next = t.inputs('key').slice(5);
  assert.deepEqual(next.filter((k) => k.mark).length, 2);
  assert.ok(next.filter((k) => k.mark).every((k) => k.anonymous));
});

test('anonymous only for choice, scale and move', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const r = await t.run('round.start', { preset: 'buzz', anonymous: true });
  assert.equal(r.error.code, 'bad_args');
});

test('lead device: held keys arrive as actions, never the centre key', async () => {
  const t = await ready({ named: 1, anonymous: 0, lead: 1 });
  const lead = t.players().find((p) => p.lead);
  assert.ok(lead);
  t.bridge.sim.press(lead.number, 'right', { hold: true });
  t.bridge.sim.press(lead.number, 'enter', { hold: true });
  await t.tick(50);
  assert.deepEqual(t.inputs('action', 'lead'), [{ player: lead.number, key: 'right', hold: true }]);
  // A key the running round uses held stays the round's: buzz in a letgo.
  await t.run('round.start', { preset: 'letgo' });
  t.bridge.sim.press(lead.number, 'buzz', { hold: true });
  await t.tick(50);
  assert.equal(t.inputs('action', 'lead').length, 1);
});

test('lead device plays in rounds and counts nowhere', async () => {
  const t = await ready({ named: 2, anonymous: 0, lead: 1 });
  const lead = t.players().find((p) => p.lead).number;
  const [a, b] = t.players().filter((p) => !p.lead).map((p) => p.number);
  await t.run('round.start', { preset: 'choice', answers: 4 });
  t.bridge.sim.press(lead, 'up');
  t.bridge.sim.press(a, 'right');
  await t.tick(50);
  assert.equal(t.inputs('action', 'lead').length, 0, 'a short press is an answer');
  assert.deepEqual(t.inputs('choice', 'lead').map((c) => c.player), [lead]);
  assert.deepEqual(t.inputs('choice').map((c) => c.player), [a]);
  let tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.answered, tally.players, tally.counts], [1, 2, { 2: 1 }]);
  await t.run('round.set', { open: false });
  await t.tick(50);
  tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.answered, tally.counts, tally.complete], [1, { 2: 1 }, true]);
  // A race: the lead device buzzes without a place, the players keep theirs.
  await t.run('round.start', { preset: 'buzz' });
  t.bridge.sim.press(lead, 'buzz');
  t.bridge.sim.press(b, 'buzz');
  await t.tick(50);
  const buzzes = t.events('input').filter((x) => x.type === 'buzz');
  assert.deepEqual(buzzes.map((x) => [x.player, x.rank, x.source]), [[lead, null, 'lead'], [b, 1, 'buzzer']]);
});

test('lead device under a pseudonym: arr 0 marks it', async () => {
  const t = await scriptedReady();
  await t.run('session.open');
  const r = await t.run('round.start', { preset: 'buzz' });
  const round = t.sent('game', 'round').at(-1).round;
  t.push(
    { ns: 'game', ev: 'value', n: 4711, anon: true, round, v: 1, vseq: 1, t: 300, arr: 0, late: false },
    { ns: 'game', ev: 'value', n: 4712, anon: true, round, v: 1, vseq: 1, t: 350, arr: 1, late: false },
  );
  await t.tick(50);
  assert.equal(r.data.preset, 'buzz');
  const buzzes = t.events('input').filter((x) => x.type === 'buzz');
  assert.deepEqual(buzzes.map((x) => [x.player, x.rank, x.source]), [[4711, null, 'lead'], [4712, 1, 'buzzer']]);
});

test('round.start checks its arguments', async () => {
  const t = await ready();
  const cases = [
    [{ preset: 'quiz' }, 'preset'],
    [{ preset: 'choice', answers: 6 }, 'answers'],
    [{ preset: 'choice', answers: ['up', 'up'] }, 'answers'],
    [{ preset: 'buzz', anonymous: true }, 'anonymous'],
    [{ preset: 'scale', min: 0, max: 41 }, '41 values'],
    [{ preset: 'move', answers: 2 }, 'answers'],
  ];
  for (const [args, word] of cases) {
    const r = await t.run('round.start', args);
    assert.equal(r.error?.code, 'bad_args', JSON.stringify(args));
    assert.match(r.error.message, new RegExp(word));
  }
});

test('session.end releases everybody', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  await t.run('session.end');
  await t.tick(5200);
  assert.equal(t.players().length, 0);
  assert.equal(t.events('player.left').length, 2);
  assert.deepEqual(t.events('session.state').at(-1), { active: false, id: null, login: false, channel: null, anonymity: null, ask: false, admission: null, fleet: null, color: null, review: false, paused: false, pausedBy: null, shared: 'off' });
});

test('api: hello, roles and the one controlling client', async () => {
  const t = setup();
  await t.tick(50);
  const other = { name: 'screen', send: () => {} };
  t.bridge.host.attach(other);
  assert.equal((await t.run('state.get')).error.code, 'no_hello');
  assert.equal((await t.run('hello', { api: 2 })).error.code, 'version');
  const hello = await t.run('hello', { api: 1, client: 'game', role: 'control' });
  assert.equal(hello.data.role, 'control');
  assert.equal(hello.data.simulator, true);
  assert.equal((await t.run('hello', { role: 'view' }, other)).data.role, 'view');
  assert.equal((await t.run('session.open', {}, other)).error.code, 'not_allowed');
  assert.equal((await t.run('hello', { role: 'control' }, other)).error.code, 'control_taken');
  assert.equal((await t.run('hello', { role: 'control', force: true }, other)).data.gateway.control, 'screen');
  assert.equal((await t.run('session.open')).error.code, 'control_taken');
  assert.equal((await t.run('nope')).error.code, 'unknown_cmd');
  t.bridge.host.detach(other);
  assert.equal((await t.run('hello', { role: 'control' })).data.gateway.control, 'game');
  assert.equal((await t.run('round.start', { preset: 'choice' })).error.code, 'no_session');
});

test('letgo: holding, letting go after the start, under a pseudonym when anonymous', async () => {
  const t = await ready({ named: 1, anonymous: 3 });
  await t.run('round.start', { preset: 'letgo', announce: true });
  const named = t.numberOf(true);
  const anon = t.numberOf(false);
  t.bridge.sim.press(named, 'buzz');
  t.bridge.sim.press(anon, 'buzz');
  await t.tick(50);
  await t.run('round.set', { open: true });
  await t.tick(300);
  t.bridge.sim.press(named, 'buzz');
  await t.tick(50);
  const holds = t.inputs('hold');
  assert.deepEqual(holds.filter((h) => h.player === named).map((h) => h.state), ['holding', 'released']);
  const a = holds.find((h) => h.anonymous);
  assert.ok(a.player >= 1000);
  assert.equal(a.state, 'holding');
  assert.ok(holds.at(-1).ms >= 300);
});

test('scale options: tilt and start value', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  assert.equal((await t.run('round.start', { preset: 'scale', via: 'tilt', start: 3 })).error.code, 'bad_args');
  await t.run('round.start', { preset: 'choice' }); // the round the bridge asks the gateway with
  const scale = await t.run('round.start', { preset: 'scale', min: 0, max: 10, start: 0 });
  assert.equal(scale.data.scale.start, 0);
  t.bridge.sim.press(t.numberOf(true), 'up');
  await t.tick(50);
  assert.equal(t.inputs('value').at(-1).value, 1);
  const tilt = await t.run('round.start', { preset: 'scale', via: 'tilt', display: 'rainbow' });
  assert.equal(tilt.data.scale.via, 'tilt');
  assert.equal((await t.run('session.set', { review: true })).data.review, true);
});

test('hidden anonymity: anonymous players by number with hidden, from the next round on', async () => {
  const t = await ready({ named: 2, anonymous: 3 });
  const anon = t.numberOf(false);
  await t.run('round.start', { preset: 'buzz' });
  const mode = await t.run('session.set', { anonymity: 'hidden' });
  assert.equal(mode.data.anonymity, 'hidden');
  t.bridge.sim.press(anon, 'buzz');
  await t.tick(50);
  assert.ok(t.inputs('buzz').at(-1).player >= 1000, 'the running round keeps secret');

  await t.run('round.start', { preset: 'choice', answers: 4 });
  t.bridge.sim.press(anon, 'down');
  await t.tick(50);
  const choice = t.inputs('choice').at(-1);
  assert.deepEqual([choice.player, choice.hidden, choice.answer], [anon, true, 3]);
  let tally = t.events('round.tally').at(-1);
  assert.deepEqual(tally.counts, {}, 'a hidden answer counts only in answered while open');
  assert.deepEqual([tally.answered, tally.anonymous], [1, { scope: 'players', answered: 1, counts: null }]);
  await t.run('round.set', { open: false });
  await t.tick(50);
  tally = t.events('round.tally').at(-1);
  assert.deepEqual([tally.counts, tally.complete], [{ 3: 1 }, true]);
  assert.deepEqual(tally.anonymous.counts, {}, 'hidden answers came as inputs, not as sums');

  await t.run('round.start', { preset: 'scale', min: 1, max: 5, anonymous: true });
  t.bridge.sim.press(anon, 'up');
  await t.tick(50);
  assert.equal(t.inputs('value').length, 0, 'an anonymous question stays summed');

  const bad = await t.run('session.set', { anonymity: 'strict' });
  assert.equal(bad.error.code, 'bad_args');
  assert.equal(t.events('session.state').at(-1).anonymity, 'hidden');
});

test('visible by default; players choose only while the session asks', async () => {
  const t = await ready({ named: 3, anonymous: 0, anonymity: null });
  const id = t.events('session.state').at(-1).id;
  assert.deepEqual(t.events('session.state').at(-1), { active: true, id, login: true, channel: 6, anonymity: 'hidden', ask: false, admission: 'auto', fleet: 0, color: 'green', review: false, paused: false, pausedBy: null, shared: 'off' });
  assert.ok(t.players().every((p) => p.named && !p.chosen), 'everybody plays visibly without a choice');
  const [a, b] = t.players().map((p) => p.number);
  t.bridge.sim.press(a, 'down');
  await t.tick(50);
  assert.equal(t.events('player.changed').length, 0, 'no choice without asking');

  await t.run('session.set', { login: false });
  const ask = await t.run('session.set', { ask: true });
  assert.deepEqual(ask.data, { active: true, id, login: true, channel: 6, anonymity: 'hidden', ask: true, admission: 'auto', fleet: 0, color: 'green', review: false, paused: false, pausedBy: null, shared: 'off' }, 'asking opens login');
  t.bridge.sim.press(a, 'down');
  t.bridge.sim.press(b, 'up');
  await t.tick(50);
  const changed = t.events('player.changed');
  assert.deepEqual(changed.find((c) => c.number === a), { number: a, named: false, chosen: true });
  assert.deepEqual(changed.find((c) => c.number === b), { number: b, chosen: true });

  await t.run('round.start', { preset: 'choice', answers: 4 });
  t.bridge.sim.press(a, 'left');
  await t.tick(50);
  assert.equal(t.inputs('choice').at(-1).hidden, true);

  assert.equal((await t.run('session.set', { ask: false })).data.ask, false);
  assert.equal((await t.run('session.set', { ask: 'yes' })).error.code, 'bad_args');
  await t.run('session.set', { ask: true });
  assert.equal((await t.run('session.set', { login: false })).data.ask, false, 'closing login stops asking');
});
