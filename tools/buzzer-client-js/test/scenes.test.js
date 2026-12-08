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
      chosen: [{ zone: 'ring', pattern: 'fill', color: '$choice' }],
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

test('sounds and volume', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  assert.ok(hub.state.gateway.features.includes('sound'));
  assert.deepEqual(await hub.playSound({ sound: 'right' }), { players: 'all' });
  assert.deepEqual(await hub.playSound({ target: { players: named }, notes: [{ hz: 3000, ms: 80 }, { hz: 0, ms: 40 }] }), { players: named });
  await assert.rejects(hub.playSound({ sound: 'fanfare' }), { code: 'bad_args' });
  assert.deepEqual(await hub.setVolume(4), { level: 4 });
  await assert.rejects(hub.setVolume(11), { code: 'bad_args' });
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
  await hub.sim.turn(a, 'sideways');
  assert.deepEqual(await sensor, { player: a, orientation: 'sideways' });

  const left = hub.waitFor('direct.state', (d) => d.players.length === 0, 2000);
  await hub.endDirect();
  await left;
  assert.deepEqual(hub.state.direct, []);
});

test('direct mode: beat, hold, key edges and input.beat', async (t) => {
  const { hub, named } = await session(t, { named: 2, board: 'buzzerboard-rev2' });
  const [a, b] = named;
  assert.ok(hub.state.gateway.features.includes('beat'));
  await hub.beginDirect([a]);
  await assert.rejects(hub.beat(b, { period: 600, color: 'cyan', perfect: 50, good: 150 }), { code: 'bad_phase' });
  await assert.rejects(hub.beat(a, { period: 100, color: 'cyan', perfect: 50, good: 150 }), { code: 'bad_args' });
  assert.deepEqual(await hub.beat(a, { period: 600, color: 'cyan', perfect: 50, good: 150, keys: ['r1'], restart: true }), {});
  assert.deepEqual(await hub.hold(a, { key: 'center', ms: 1000 }), {});

  const raw = collect(hub, 'input.raw');
  const beats = collect(hub, 'input.beat');
  await hub.sim.key(a, 'r1', 'down');
  await hub.sim.key(a, 'r1', 'up');
  await hub.sim.press(a, 'buzz'); // not a key of the beat
  await until(hub, () => raw.length === 4 && beats.length === 1);
  assert.deepEqual(
    raw.map((r) => [r.key, r.edge]),
    [
      ['r1', 'down'],
      ['r1', 'up'],
      ['buzz', 'down'],
      ['buzz', 'up'],
    ],
  );
  const [beat] = beats;
  assert.equal(beat.player, a);
  assert.equal(beat.key, 'r1');
  assert.equal(beat.n, 1, 'a press before the first full moment belongs to it');
  assert.equal(beat.period, 600);
  assert.ok(beat.offset < 0 && beat.offset >= -600, `early: ${beat.offset}`);
  assert.ok(['perfect', 'good', 'miss'].includes(beat.rating));

  assert.deepEqual(await hub.hold(a, { ms: null }), {});
  assert.deepEqual(await hub.beat(a, { period: null }), {});
  await hub.endDirect();
});

test('direct mode: tilt', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  const [a] = named;
  assert.ok(hub.state.gateway.features.includes('tilt'));
  await hub.beginDirect([a]);
  await assert.rejects(hub.tilt(a, { hz: 50 }), { code: 'bad_args' });
  await hub.sim.tilt(a, 10, 10);
  const tilts = collect(hub, 'input.tilt');
  assert.deepEqual(await hub.tilt(a, { hz: 20 }), {});
  await until(hub, () => tilts.length === 1);
  assert.deepEqual(tilts[0], { player: a, x: 0, y: 0 }, 'the posture at the start is zero');
  await hub.sim.tilt(a, 40, -20);
  await until(hub, () => tilts.length === 2);
  assert.deepEqual(tilts[1], { player: a, x: 30, y: -30 });
  assert.deepEqual(await hub.tilt(a, { hz: null }), {});
  await hub.endDirect();
});
