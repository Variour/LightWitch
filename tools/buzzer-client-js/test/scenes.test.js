// Level 2 scenes and level 3 direct mode. These need a bridge whose gateway
// has the features "scene" and "direct" (the simulator announces both).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { collect, session, until } from './helpers.js';

const LAYOUT = { column: 24, ring: 4, dot: 1, keys: ['up', 'right', 'down', 'left', 'center'] };

test('the simulated gateway has the features scene and direct', async (t) => {
  const { hub } = await session(t, { named: 1 });
  const features = hub.state.gateway.features;
  assert.ok(Array.isArray(features), 'state.gateway.features is a list');
  assert.deepEqual(features, [...features].sort());
  assert.ok(features.includes('scene'));
  assert.ok(features.includes('direct'));
});

test('scene round: choose with show, result and reveal', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a, b] = named;
  const scene = {
    inputs: { left: { do: 'choose' }, right: { do: 'choose' }, center: { do: 'release' } },
    show: {
      open: [{ zone: 'keys', pattern: 'fill', color: '$key' }],
      chosen: [
        { zone: 'ring', pattern: 'fill', color: '$choice' },
        { zone: 'column', pattern: 'timer', color: 'white' },
      ],
      closed: [{ zone: 'ring', pattern: 'pulse', color: '$choice' }],
      right: [{ zone: 'all', pattern: 'blink', color: 'green' }],
      wrong: [{ zone: 'column', pattern: 'fill', color: 'red' }],
    },
  };
  const round = await hub.startScene(scene);
  assert.equal(round.data.preset, 'scene');
  assert.deepEqual(round.data.scene, scene);
  assert.equal(round.data.answers, null);

  const choices = collect(round, 'input.choice');
  await hub.sim.press(a, 'left');
  await hub.sim.press(b, 'right');
  await until(hub, () => choices.length === 2);
  assert.deepEqual(
    choices.map((x) => [x.player, x.answer, x.key]),
    [
      [a, 4, 'left'],
      [b, 2, 'right'],
    ],
  );
  await round.close();
  const result = await round.result(2000);
  assert.equal(result.preset, 'scene');
  assert.deepEqual(result.counts, { 2: 1, 4: 1 });
  assert.equal(result.inputs.length, 2);

  assert.equal((await round.reveal('left')).correct, 4);
  const looks = Object.fromEntries((await hub.sim.list()).map((x) => [x.number, x.look]));
  assert.deepEqual([looks[a].source, looks[a].state], ['scene-round', 'right']);
  assert.deepEqual([looks[b].source, looks[b].state], ['scene-round', 'wrong']);
});

test('scene round: adjust with confirm counts like a scale', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  const [a] = named;
  const round = await hub.startScene({
    inputs: { up: { do: 'adjust', by: 1 }, down: { do: 'adjust', by: -1 }, center: { do: 'confirm' } },
    value: { min: 0, max: 10, start: 5 },
    show: { open: [{ zone: 'column', pattern: 'bar', level: '$value', color: 'cyan' }] },
  });
  const values = collect(round, 'input.value');
  for (const key of ['up', 'up', 'center']) await hub.sim.press(a, key);
  await until(hub, () => values.length === 1);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(result.counts, { [values[0].value]: 1 });
  assert.deepEqual(
    result.inputs.map((x) => [x.ev, x.player]),
    [['input.value', a]],
  );
});

test('scene.set and scene.clear between rounds', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a] = named;
  const show = [
    { zone: 'column', pattern: 'fill', color: 'blue' },
    { zone: 'dot', pattern: 'pulse', color: '#ff8800' },
  ];
  let state = hub.waitFor('scene.state', null, 2000);
  await hub.setScene({ show });
  const set = await state;
  assert.equal(set.players, 'all');
  assert.equal(set.show.length, 2);

  state = hub.waitFor('scene.state', null, 2000);
  await hub.clearScene();
  assert.deepEqual(await state, { players: 'all', show: null });

  state = hub.waitFor('scene.state', null, 2000);
  await hub.setScene({ target: { players: [a] }, show });
  assert.deepEqual((await state).players, [a]);
  state = hub.waitFor('scene.state', null, 2000);
  await hub.clearScene({ players: [a] });
  assert.deepEqual(await state, { players: [a], show: null });

  await assert.rejects(hub.setScene({ target: { players: [999] }, show }), { code: 'unknown_player' });
  const round = await hub.startChoice(2);
  await assert.rejects(hub.setScene({ show }), { code: 'bad_phase' });
  await round.end();
  await hub.setScene({ show });
});

test('flash', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  assert.deepEqual(await hub.flash(), {});
  assert.deepEqual(await hub.flash({ target: { players: named }, color: 'red', ms: 500 }), {});
  await assert.rejects(hub.flash({ ms: 50 }), { code: 'bad_args' });
});

test('direct mode: begin, leds, raw keys, orientation, end', async (t) => {
  const { hub, named, anonymous } = await session(t, { named: 2, anonymous: 1 });
  const [a, b] = named;
  await assert.rejects(hub.beginDirect([anonymous[0]]), { code: 'anonymous' });

  const entered = hub.waitFor('direct.state', (d) => d.players.includes(a), 2000);
  assert.deepEqual(await hub.beginDirect([a]), { players: [a], layout: LAYOUT });
  await entered;
  assert.deepEqual(hub.state.direct, [a]);

  const zones = { fill: '#000000', column: 'red', ring: ['red', 'green', 'blue', 'white'], dot: 'cyan', keys: { up: 'green', center: '#ff2896' } };
  assert.deepEqual(await hub.leds(a, zones), {});
  await assert.rejects(hub.leds(b, { fill: 'red' }), { code: 'bad_phase' });

  const raw = collect(hub, 'input.raw');
  await hub.sim.press(a, 'up');
  await until(hub, () => raw.length === 2);
  assert.deepEqual(raw, [
    { player: a, key: 'up', edge: 'down' },
    { player: a, key: 'up', edge: 'up' },
  ]);

  const sensor = hub.waitFor('input.sensor', null, 2000);
  await hub.sim.orient(a, 'sideways');
  assert.deepEqual(await sensor, { player: a, orientation: 'sideways' });

  const left = hub.waitFor('direct.state', (d) => d.players.length === 0, 2000);
  await hub.endDirect();
  await left;
  assert.deepEqual(hub.state.direct, []);
});
