import { test } from 'node:test';
import assert from 'node:assert/strict';
import { Round } from '../src/index.js';
import { collect, session, until } from './helpers.js';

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

  const choices = collect(round, 'input.choice');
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
  assert.deepEqual(result.inputs, [
    { ev: 'input.choice', ...choices[0] },
    { ev: 'input.choice', ...choices[1] },
    { ev: 'input.choice', ...choices[2] },
  ]);
  assert.ok(result.inputs.every((x) => x.round === round.id));
  assert.equal(hub.state.tally.complete, true);

  const revealed = await round.reveal('right');
  assert.equal(revealed.correct, 2);
  assert.equal(round.data.correct, 2);
  assert.equal(hub.state.round.correct, 2);
  assert.equal((await round.waitClosed(1000)).phase, 'closed');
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
  const inputs = collect(round, '*');
  for (const key of ['up', 'center', 'down']) await hub.sim.press(a, key);
  await until(hub, () => inputs.filter((d) => d.player === a).length === 3);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(result.counts, { 3: 1 });
  assert.deepEqual(
    result.inputs.map((x) => [x.ev, x.answer ?? null, x.key ?? null]),
    [
      ['input.choice', 1, 'up'],
      ['input.release', null, null],
      ['input.choice', 3, 'down'],
    ],
  );
});

test('scale round: values and counts', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  const round = await hub.startScale({ min: 1, max: 5, start: 3 });
  assert.deepEqual(round.data.scale, { min: 1, max: 5, red: 1, green: 5, rainbow: false, start: 3 });
  const values = collect(round, 'input.value');
  await hub.sim.press(a, 'up');
  await hub.sim.press(b, 'down');
  await hub.sim.press(b, 'down');
  await until(hub, () => values.length === 3);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(result.counts, { 1: 1, 4: 1 });
  assert.deepEqual(
    result.inputs.map((x) => [x.ev, x.player, x.value]),
    [
      ['input.value', a, 4],
      ['input.value', b, 2],
      ['input.value', b, 1],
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
  const buzzes = collect(round, 'input.buzz');
  await hub.sim.press(b, 'buzz');
  await hub.sim.press(a, 'buzz');
  await until(hub, () => buzzes.length === 2);

  const answering = await round.answering(b, 10);
  assert.equal(answering.answering, b);
  const answered = hub.waitFor('input.answer', null, 2000);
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
    result.inputs.map((x) => [x.ev, x.player, x.rank ?? x.answer]),
    [
      ['input.buzz', b, 1],
      ['input.buzz', a, 2],
      ['input.answer', b, 4],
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
  const firstChoices = collect(first, 'input.choice');
  await hub.sim.press(a, 'up');
  await until(hub, () => firstChoices.length === 1);

  const second = await hub.startChoice(2);
  assert.equal(first.data.phase, 'ended');
  assert.notEqual(second.id, first.id);
  const secondChoices = collect(second, 'input.choice');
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
  assert.ok(all.some((m) => m.ev === 'input.choice' && m.data.round === first.id));
  assert.ok(all.some((m) => m.ev === 'input.choice' && m.data.round === second.id));
  assert.ok(all.every((m) => typeof m.t === 'number' && typeof m.ev === 'string'));

  stopAll();
  const count = all.length;
  await second.close();
  await second.result(1000);
  assert.equal(all.length, count, 'unsubscribed');
});
