// Scenes, show and direct mode. These need a bridge whose gateway has the
// features "scene" and "direct" (the simulator announces both).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { inputs, session, until } from './helpers.js';

const LAYOUT = { column: 21, ring: 8, dot: 1, keys: ['up', 'right', 'down', 'left', 'center'] };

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

  const choices = inputs(round, 'choice');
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
  const values = inputs(round, 'value');
  for (const key of ['up', 'up', 'center']) await hub.sim.press(a, key);
  await until(hub, () => values.length === 1);
  await round.close();
  const result = await round.result(2000);
  assert.deepEqual(result.counts, { [values[0].value]: 1 });
  assert.deepEqual(
    result.inputs.map((x) => [x.type, x.player]),
    [['value', a]],
  );
});

test('show with layers between rounds, and a flash', async (t) => {
  const { hub, named } = await session(t, { named: 2 });
  const [a] = named;
  const layers = [
    { zone: 'column', pattern: 'fill', color: 'blue' },
    { zone: 'dot', pattern: 'pulse', color: '#ff8800' },
  ];
  let state = hub.waitFor('show.state', null, 2000);
  await hub.show({ layers });
  const set = await state;
  assert.equal(set.players, 'all');
  assert.equal(set.layers.length, 2);

  state = hub.waitFor('show.state', null, 2000);
  await hub.show({ layers: null });
  assert.deepEqual(await state, { players: 'all', layers: null });

  state = hub.waitFor('show.state', null, 2000);
  await hub.show({ target: { players: [a] }, layers });
  assert.deepEqual((await state).players, [a]);
  state = hub.waitFor('show.state', null, 2000);
  await hub.show({ target: { players: [a] }, layers: null });
  assert.deepEqual(await state, { players: [a], layers: null });

  await assert.rejects(hub.show({ target: { players: [999] }, layers }), { code: 'unknown_player' });
  const round = await hub.startChoice(2);
  await assert.rejects(hub.show({ layers }), { code: 'bad_phase' });
  await round.end();
  await hub.show({ layers });

  assert.deepEqual(await hub.show({ flash: {} }), {});
  assert.deepEqual(await hub.show({ target: { players: named }, flash: { color: 'red', ms: 500 } }), {});
  await assert.rejects(hub.show({ flash: { ms: 50 } }), { code: 'bad_args' });
});

test('sounds and volume', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  assert.deepEqual(await hub.playSound({ sound: 'right' }), { players: 'all' });
  assert.deepEqual(await hub.playSound({ target: { players: named }, notes: [{ hz: 3000, ms: 80 }, { hz: 0, ms: 40 }] }), { players: named });
  await assert.rejects(hub.playSound({ sound: 'fanfare' }), { code: 'bad_args' });
  assert.deepEqual(await hub.setDevices('all', { volume: 4 }), { volume: 4 });
  await assert.rejects(hub.setDevices('all', { volume: 11 }), { code: 'bad_args' });
});

test('direct mode: on, pixels, key edges, orientation, off', async (t) => {
  const { hub, named, anonymous } = await session(t, { named: 2, anonymous: 1 });
  const [a, b] = named;
  await assert.rejects(hub.setDirect({ players: [anonymous[0]], on: true }), { code: 'anonymous' });

  const entered = hub.waitFor('player.changed', (d) => d.number === a && d.direct === true, 2000);
  assert.deepEqual(await hub.setDirect({ players: [a], on: true }), { players: [a], layout: LAYOUT });
  await entered;
  assert.deepEqual(hub.state.direct, [a]);

  const zones = { fill: '#000000', column: 'red', ring: ['red', 'green', 'blue', 'white'], dot: 'cyan', keys: { up: 'green', center: '#ff2896' } };
  assert.deepEqual(await hub.show({ player: a, pixels: zones }), {});
  await assert.rejects(hub.show({ player: b, pixels: { fill: 'red' } }), { code: 'bad_phase' });

  const raw = inputs(hub, 'key');
  await hub.sim.press(a, 'up');
  await until(hub, () => raw.length === 2);
  assert.deepEqual(raw, [
    { type: 'key', source: 'buzzer', player: a, key: 'up', edge: 'down' },
    { type: 'key', source: 'buzzer', player: a, key: 'up', edge: 'up' },
  ]);

  const turned = hub.waitFor('player.changed', (d) => d.number === a && d.orientation === 'sideways', 2000);
  await hub.sim.pose(a, { orientation: 'sideways' });
  await turned;
  assert.equal(hub.state.players.find((p) => p.number === a).orientation, 'sideways');

  const left = hub.waitFor('player.changed', (d) => d.number === a && d.direct === false, 2000);
  await hub.setDirect({ on: false });
  await left;
  assert.deepEqual(hub.state.direct, []);
});

test('direct mode: beat, hold, key edges and the input beat', async (t) => {
  const { hub, named } = await session(t, { named: 2, board: 'buzzerboard-rev2' });
  const [a, b] = named;
  await hub.setDirect({ players: [a], on: true });
  await assert.rejects(hub.setDirect({ players: [b], beat: { period: 600, color: 'cyan', perfect: 50, good: 150 } }), { code: 'bad_phase' });
  await assert.rejects(hub.setDirect({ players: [a], beat: { period: 100, color: 'cyan', perfect: 50, good: 150 } }), { code: 'bad_args' });
  await hub.setDirect({ players: [a], beat: { period: 600, color: 'cyan', perfect: 50, good: 150, keys: ['r1'], restart: true }, hold: { key: 'center', ms: 1000 } });

  const raw = inputs(hub, 'key');
  const beats = inputs(hub, 'beat');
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

  assert.deepEqual((await hub.setDirect({ players: [a], hold: null, beat: null })).players, [a]);
  await hub.setDirect({ on: false });
});

test('direct mode: tilt', async (t) => {
  const { hub, named } = await session(t, { named: 1 });
  const [a] = named;
  await hub.setDirect({ players: [a], on: true });
  await assert.rejects(hub.setDirect({ players: [a], tilt: { hz: 50 } }), { code: 'bad_args' });
  await hub.sim.pose(a, { x: 10, y: 10 });
  const tilts = inputs(hub, 'tilt');
  await hub.setDirect({ players: [a], tilt: { hz: 20 } });
  await until(hub, () => tilts.length === 1);
  assert.deepEqual([tilts[0].player, tilts[0].x, tilts[0].y], [a, 0, 0], 'the posture at the start is zero');
  await hub.sim.pose(a, { x: 40, y: -20 });
  await until(hub, () => tilts.length === 2);
  assert.deepEqual([tilts[1].player, tilts[1].x, tilts[1].y], [a, 30, -30]);
  await hub.setDirect({ players: [a], tilt: null });
  await hub.setDirect({ on: false });
});
