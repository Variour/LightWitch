import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Round } from '../src/index.js';
import { collect, inputs, session, until } from './helpers.js';

test('choice round end to end: presses, close, result, reveal', async (t) => {
  const { hub, named } = await session(t, { named: 3 });
  const [a, b, c] = named;
  const round = await hub.startChoice(4);
  assert.ok(round instanceof Round);
  assert.equal(round.data.round, round.id);
  assert.equal(round.data.preset, 'choice');
  assert.equal(round.data.phase, 'open');
  assert.deepEqual(round.data.answers, ['up', 'right', 'down', 'left']);
  assert.equal(hub.state.round.round, round.id);

  const choices = inputs(round, 'choice');
  await hub.sim.press(a, 'up');
  await hub.sim.press(b, 'right');
  await hub.sim.press(c, 'right');
  await until(hub, () => choices.length === 3 && hub.state.tally?.answered === 3);
  assert.deepEqual(
    choices.map((x) => [x.player, x.answer, x.key]),
    [
      [a, 1, 'up'],
      [b, 2, 'right'],
      [c, 2, 'right'],
    ],
  );
  assert.equal(hub.state.tally.round, round.id);
  assert.equal(hub.state.tally.complete, false);

  const closed = await round.close();
  assert.equal(closed.phase, 'closed');
  const result = await round.result(2000);
  assert.deepEqual(
    { ...result, inputs: undefined },
    { round: round.id, preset: 'choice', counts: { 1: 1, 2: 2 }, answered: 3, players: 3, anonymous: null, inputs: undefined },
  );
  assert.deepEqual(result.inputs, choices);
  assert.ok(result.inputs.every((x) => x.type === 'choice' && x.source === 'buzzer'));
  assert.ok(result.inputs.every((x) => x.round === round.id));
  assert.equal(hub.state.tally.complete, true);

  const revealed = await round.reveal('right');
  assert.equal(revealed.correct, 2);
  assert.equal(round.data.correct, 2);
  assert.equal(hub.state.round.correct, 2);
  assert.equal((await round.waitClosed(1000)).phase, 'closed');
});

test('an earlier round: corrected, struck and back, every client hears it', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const heard = [];
  hub.on('round.corrected', (data) => heard.push(data));
  const round = await hub.startChoice(4);
  await round.reveal('right');
  assert.equal((await round.reveal(null)).correct, undefined);
  const buzz = await hub.startBuzz();
  await hub.sim.press(named[0], 'buzz');
  await until(hub, () => buzz._inputs.length === 1);
  await buzz.end();
  assert.deepEqual(await hub.correctRound(round.id, ['down', 'up']), { round: round.id, correct: [1, 3], struck: false });
  assert.deepEqual(await hub.strikeRound(round.id), { round: round.id, correct: [1, 3], struck: true });
  assert.equal((await hub.strikeRound(round.id, false)).struck, false);
  assert.deepEqual((await hub.correctVerdict(buzz.id, named[0], 'right')).verdicts, [{ player: named[0], verdict: 'right' }]);
  assert.deepEqual(heard.map((d) => [d.round, d.struck, d.source]), [
    [round.id, false, 'api'], [round.id, true, 'api'], [round.id, false, 'api'], [buzz.id, false, 'api'],
  ]);
});

test('votes round: every change of the votes, the votes per answer in the result', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  const round = await hub.startVotes(3, 4);
  assert.deepEqual([round.data.preset, round.data.votes], ['votes', 3]);
  const votes = inputs(round, 'votes');
  for (const key of ['up', 'up', 'left']) await hub.sim.press(a, key);
  await hub.sim.press(b, 'down');
  await until(hub, () => votes.length === 4 && hub.state.tally?.answered === 2);
  assert.deepEqual(votes.at(-2).votes, [2, 0, 0, 1]);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual([result.counts, result.answered], [{ 1: 2, 3: 1, 4: 1 }, 2]);
});

test('custom round: an answer, its release and a new answer, in order', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  const [a] = named;
  const round = await hub.startRound({
    preset: 'custom',
    type: 'choice',
    keys: ['up', 'right', 'down', 'center'],
    input: { mode: 'pick', values: { up: 1, right: 2, down: 3 }, release: true },
  });
  assert.equal(round.data.preset, 'custom');
  const events = collect(round, '*');
  for (const key of ['up', 'center', 'down']) await hub.sim.press(a, key);
  await until(hub, () => events.filter((d) => d.player === a).length === 3);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(result.counts, { 3: 1 });
  assert.deepEqual(
    result.inputs.map((x) => [x.type, x.answer ?? null, x.key ?? null]),
    [
      ['choice', 1, 'up'],
      ['release', null, null],
      ['choice', 3, 'down'],
    ],
  );
});

test('scale round: values and counts', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  const round = await hub.startScale({ min: 1, max: 5, start: 3 });
  assert.deepEqual(round.data.scale, { min: 1, max: 5, colors: null, show: 'mark', gaps: false, rainbow: false, start: 3 });
  const values = inputs(round, 'value');
  await hub.sim.press(a, 'up');
  await hub.sim.press(b, 'down');
  await hub.sim.press(b, 'down');
  await until(hub, () => values.length === 3);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(result.counts, { 1: 1, 4: 1 });
  assert.deepEqual(
    result.inputs.map((x) => [x.type, x.player, x.value]),
    [
      ['value', a, 4],
      ['value', b, 2],
      ['value', b, 1],
    ],
  );
});

test('anonymity: no numbers of anonymous players, counts once closed', async (t) => {
  const { hub, named, anonymous } = await session(t, { named: 2, anonymous: 3, anonymity: 'secret' });
  assert.equal(named.length, 2);
  assert.equal(anonymous.length, 3);
  const all = collect(hub, '*');

  let round = await hub.startChoice(4);
  for (const n of named) await hub.sim.press(n, 'up');
  for (const n of anonymous) await hub.sim.press(n, 'down');
  await until(hub, () => hub.state.tally?.round === round.id && hub.state.tally.answered === 5);
  assert.deepEqual(hub.state.tally.counts, { 1: 2 }, 'while open only the visible answers count');
  await round.close();
  let result = await round.result(2000);
  assert.deepEqual(result.counts, { 1: 2, 3: 3 });
  assert.equal(result.answered, 5);
  assert.deepEqual(result.anonymous, { scope: 'players', answered: 3, counts: { 3: 3 } });
  assert.deepEqual(result.inputs.map((x) => x.player).sort(), [...named].sort());

  round = await hub.startChoice(2, { anonymous: true });
  assert.equal(round.data.anonymous, true);
  assert.deepEqual(round.data.answers, ['up', 'down']);
  for (const n of [...named, ...anonymous]) await hub.sim.press(n, 'up');
  await until(hub, () => hub.state.tally?.round === round.id && hub.state.tally.answered === 5);
  await round.close();
  result = await round.result(2000);
  assert.deepEqual(result.counts, { 1: 5 });
  assert.deepEqual(result.anonymous, { scope: 'round', answered: 5, counts: { 1: 5 } });
  assert.deepEqual(result.inputs, []);

  for (const d of all) if (d.player !== undefined) assert.ok(!anonymous.includes(d.player), JSON.stringify(d));
});

test('buzz round: ranks, answering and the winner', async (t) => {
  const { hub, named } = await session(t, { named: 3 });
  const [a, b] = named;
  const round = await hub.startBuzz({ answers: 4 });
  assert.equal(round.data.preset, 'buzz');
  assert.equal(round.data.winner, null);
  const buzzes = inputs(round, 'buzz');
  await hub.sim.press(b, 'buzz');
  await hub.sim.press(a, 'buzz');
  await until(hub, () => buzzes.length === 2);

  const answering = await round.answering(b, 10);
  assert.equal(answering.answering, b);
  const answered = hub.waitFor('input', (d) => d.type === 'answer', 2000);
  await hub.sim.press(b, 'left');
  const answer = await answered;
  assert.deepEqual([answer.player, answer.answer, answer.key], [b, 4, 'left']);

  const won = await round.winner(b);
  assert.deepEqual([won.winner, won.verdict], [b, 'right']);
  assert.equal(round.data.winner, b);
  const wrong = await round.winner(b, 'wrong');
  assert.equal(wrong.verdict, 'wrong');

  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(
    { ...result, inputs: undefined },
    { round: round.id, preset: 'buzz', counts: null, answered: null, players: 3, anonymous: null, inputs: undefined },
  );
  assert.deepEqual(
    result.inputs.map((x) => [x.type, x.player, x.rank ?? x.answer]),
    [
      ['buzz', b, 1],
      ['buzz', a, 2],
      ['answer', b, 4],
    ],
  );
});

test('events: each round gets only its own, the hub gets all', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  const all = [];
  const stopAll = hub.on('*', (data, message) => all.push(message));
  const first = await hub.startChoice(4);
  const firstEvents = collect(first, '*');
  const firstChoices = inputs(first, 'choice');
  await hub.sim.press(a, 'up');
  await until(hub, () => firstChoices.length === 1);

  const second = await hub.startChoice(2);
  assert.equal(first.data.phase, 'ended');
  assert.notEqual(second.id, first.id);
  const secondChoices = inputs(second, 'choice');
  await hub.sim.press(a, 'down');
  await hub.sim.press(b, 'up');
  await until(hub, () => secondChoices.length === 2);

  const firstResult = await first.result(1000);
  assert.deepEqual(
    firstResult.inputs.map((x) => [x.player, x.answer]),
    [[a, 1]],
  );
  assert.equal((await first.waitClosed(1000)).phase, 'ended');
  assert.ok(firstEvents.length >= 2);
  assert.ok(firstEvents.every((d) => d.round === first.id));
  assert.deepEqual(
    secondChoices.map((x) => [x.player, x.answer]),
    [
      [a, 3],
      [b, 1],
    ],
  );
  assert.ok(all.some((m) => m.ev === 'input' && m.data.type === 'choice' && m.data.round === first.id));
  assert.ok(all.some((m) => m.ev === 'input' && m.data.type === 'choice' && m.data.round === second.id));
  assert.ok(all.every((m) => typeof m.t === 'number' && typeof m.ev === 'string'));

  stopAll();
  const count = all.length;
  await second.close();
  await second.result(1000);
  assert.equal(all.length, count, 'unsubscribed');
});

test('raise round: hands up in line, a player called on puts the hand down', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  const round = await hub.startRaise();
  assert.equal(round.data.preset, 'raise');
  const raised = inputs(round, 'raise');
  await hub.sim.press(b, 'buzz');
  await hub.sim.press(a, 'buzz');
  await until(hub, () => raised.length === 2);
  assert.deepEqual(raised.map((x) => x.player), [b, a]);
  const released = hub.waitFor('input', (d) => d.type === 'release' && d.player === b, 2000);
  const called = await round.answering(b);
  assert.equal(called.answering, b);
  await released;
});
