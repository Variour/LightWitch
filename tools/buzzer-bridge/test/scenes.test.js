import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const lookOf = (t, n) => t.bridge.sim.list().find((b) => b.number === n).look;
const err = (r) => ({ code: r.error?.code, message: r.error?.message });
const numbers = (t, named) => t.players().filter((p) => !p.lead && p.named === named).map((p) => p.number);

test('gateway.features: namespaces, radio proto and the link hello caps', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  assert.deepEqual((await t.run('state.get')).data.gateway.features, t.bridge.core.features());
  assert.deepEqual(t.bridge.core.features(), ['avatar', 'beat', 'config', 'core', 'count', 'countdown', 'direct', 'fleet', 'lage2', 'latejoin', 'mesh', 'raise', 'role', 'room', 'scene', 'sound', 'tilt', 'verdict']);
  t.bridge.link.hello.caps = ['scene', 'direct', 'scene', 7];
  assert.deepEqual(t.bridge.core.features(), ['config', 'core', 'countdown', 'direct', 'fleet', 'mesh', 'scene', 'verdict']);
  delete t.bridge.link.hello.caps;
  assert.deepEqual(t.bridge.core.features(), ['config', 'core', 'countdown', 'fleet', 'mesh', 'verdict']);
  t.bridge.link.hello.caps = ['scene'];
  await t.bridge.sim.stop();
  assert.deepEqual(t.bridge.core.features(), [], 'none while the gateway is not connected');
});

test('scene choose: show, release, reveal and each buzzer look', async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  const [a, b, c] = numbers(t, true);
  const scene = {
    inputs: { left: { do: 'choose' }, right: { do: 'choose' }, center: { do: 'release' }, up: { do: 'none' } },
    show: {
      open: [{ zone: 'keys', pattern: 'fill', color: '$key' }],
      chosen: [{ zone: 'ring', pattern: 'fill', color: '$choice' }],
      right: [{ zone: 'all', pattern: 'blink', color: 'green' }],
      wrong: [{ zone: 'column', pattern: 'fill', color: '#FF0000' }],
    },
  };
  const start = await t.run('round.start', { preset: 'scene', scene });
  assert.equal(start.data.preset, 'scene');
  assert.deepEqual(start.data.scene, scene);
  assert.equal(start.data.answers, null);
  const gw = t.bridge.sim.round;
  assert.deepEqual([gw.type, gw.keys, gw.input], ['choice', { left: 'white', right: 'white', enter: 'white' }, { mode: 'pick', values: { left: 4, right: 2 }, release: true }]);
  assert.deepEqual(gw.show.right, [{ zone: 'all', pattern: 'blink', color: '#00ff00' }]);
  assert.equal(gw.show.wrong[0].color, '#ff0000');

  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'open', layers: [{ zone: 'keys', pattern: 'fill', keys: { right: '#0028ff', left: '#ffaa00', center: '#ff2896' } }] });
  t.bridge.sim.press(a, 'left');
  await t.tick(50);
  t.bridge.sim.press(a, 'right');
  await t.tick(50);
  assert.deepEqual(t.inputs('choice').map((x) => [x.player, x.answer, x.key]), [[a, 4, 'left']], 'the choice stays until center releases it');
  assert.equal(lookOf(t, a).layers[0].color, '#ffaa00');
  t.bridge.sim.press(a, 'enter');
  await t.tick(50);
  assert.deepEqual(t.inputs('release').at(-1), { round: start.data.round, player: a });
  assert.equal(lookOf(t, a).state, 'open');
  t.bridge.sim.press(a, 'right');
  t.bridge.sim.press(b, 'left');
  t.bridge.sim.press(c, 'up');
  await t.tick(50);
  const { ms, ...choice } = t.inputs('choice').at(-2);
  assert.deepEqual(choice, { round: start.data.round, player: a, late: false, answer: 2, key: 'right', orientation: 'upright' });
  assert.ok(ms > 0);
  assert.equal(t.inputs('choice').length, 3, 'a key bound to none takes no input');
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'chosen', layers: [{ zone: 'ring', pattern: 'fill', color: '#0028ff' }] });
  assert.deepEqual(t.events('round.tally').at(-1).counts, { 2: 1, 4: 1 });

  assert.equal((await t.run('round.set', { reveal: 'up' })).error.code, 'bad_args');
  assert.equal((await t.run('round.set', { reveal: 3 })).error.code, 'bad_args');
  const reveal = await t.run('round.set', { reveal: 'right' });
  assert.deepEqual([reveal.data.phase, reveal.data.correct], ['closed', 2]);
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'right', layers: [{ zone: 'all', pattern: 'blink', keys: { right: '#00ff00', left: '#00ff00', center: '#00ff00' }, color: '#00ff00' }] });
  assert.equal(lookOf(t, b).state, 'wrong');
  assert.deepEqual(lookOf(t, c), { source: 'house', state: 'closed' }, 'a state the scene leaves out shows the house style');
  assert.equal((await t.run('round.set', { winner: a })).error.code, 'bad_round');
});

test('anonymous scene rounds: sums only for choose and adjust, never with buzz', async () => {
  const t = await ready({ named: 2, anonymous: 3 });
  const choose = { inputs: { up: { do: 'choose' }, down: { do: 'choose' } } };
  await t.run('round.start', { preset: 'scene', scene: choose, anonymous: true });
  assert.equal(t.bridge.sim.round.anonymous, true);
  for (const p of t.players()) t.bridge.sim.press(p.number, 'up');
  await t.tick(50);
  assert.equal(t.inputs('choice').length, 0);
  assert.deepEqual([t.events('round.tally').at(-1).answered, t.events('round.tally').at(-1).counts], [5, {}]);
  await t.run('round.set', { open: false });
  await t.tick(50);
  assert.deepEqual(t.events('round.tally').at(-1).counts, { 1: 5 });

  // A round that is not anonymous: in the mode secret only visible players by number.
  const adjust = { inputs: { up: { do: 'adjust', by: 1 }, down: { do: 'adjust', by: -1 } }, value: { min: 1, max: 5 } };
  await t.run('round.start', { preset: 'scene', scene: adjust });
  for (const p of t.players()) t.bridge.sim.press(p.number, 'down');
  await t.tick(50);
  assert.deepEqual(t.inputs('value').map((v) => v.player).sort(), numbers(t, true).sort());
  for (const m of t.got) if (m.ev?.startsWith('input.')) assert.ok(!numbers(t, false).includes(m.data.player));

  const buzz = await t.run('round.start', { preset: 'scene', scene: { inputs: { buzz: { do: 'buzz' } } }, anonymous: true });
  assert.match(buzz.error.message, /anonymous goes with choose, adjust and action/);
});

test('scene action on the big button: every press, chosen for a while after each', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = numbers(t, true);
  const scene = {
    inputs: { buzz: { do: 'action', name: 'frage' } },
    show: {
      open: [{ zone: 'ring', pattern: 'fill', color: '#333333' }],
      chosen: [{ zone: 'ring', pattern: 'fill', color: 'white' }],
      closed: [],
    },
  };
  const start = await t.run('round.start', { preset: 'scene', scene });
  assert.deepEqual([t.bridge.sim.round.type, t.bridge.sim.round.keys], ['move', { buzz: 'white' }]);
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'open', layers: [{ zone: 'ring', pattern: 'fill', color: '#333333' }] });
  t.bridge.sim.press(a, 'buzz');
  await t.tick(20);
  assert.equal(lookOf(t, a).state, 'chosen');
  assert.equal(lookOf(t, a).moving, true, 'the look changes by itself');
  assert.equal(lookOf(t, b).state, 'open');
  t.bridge.sim.press(a, 'buzz');
  t.bridge.sim.press(a, 'buzz');
  await t.tick(700);
  assert.equal(lookOf(t, a).state, 'open', 'back to open after 600 ms');
  assert.deepEqual(t.inputs('action'), [1, 2, 3].map(() => ({ round: start.data.round, player: a, name: 'frage', key: 'buzz' })));
  await t.run('round.set', { open: false });
  await t.tick(50);
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'closed', layers: [] });
});

test('anonymous scene action: every player under a pseudonym, new in every round', async () => {
  const t = await ready({ named: 2, anonymous: 1, lead: 1 });
  const scene = { inputs: { buzz: { do: 'action', name: 'frage' } } };
  const pseudonyms = async () => {
    await t.run('round.start', { preset: 'scene', scene, anonymous: true });
    assert.equal(t.bridge.sim.round.anonymous, true);
    const before = t.inputs('action').length;
    for (const p of t.players()) if (!p.lead) t.bridge.sim.press(p.number, 'buzz');
    await t.tick(50);
    const got = t.inputs('action').slice(before);
    assert.equal(got.length, 3);
    for (const x of got) {
      assert.ok(x.player >= 1000 && x.player <= 9999, 'a pseudonym');
      assert.equal(x.anonymous, true);
      assert.ok(!t.players().some((p) => p.number === x.player));
    }
    return got.map((x) => x.player);
  };
  const first = await pseudonyms();
  const second = await pseudonyms();
  assert.equal(new Set(first).size, 3);
  assert.notDeepEqual(first.sort(), second.sort(), 'new pseudonyms in a new round');
});

test('scene buzz: ranks, turn, winner and the right or wrong look', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = numbers(t, true);
  const scene = {
    inputs: { buzz: { do: 'buzz' } },
    show: {
      chosen: [{ zone: 'ring', pattern: 'fill', color: 'white' }],
      turn: [{ zone: 'column', pattern: 'timer', color: 'green' }],
      right: [{ zone: 'all', pattern: 'fill', color: 'green' }],
      wrong: [{ zone: 'column', pattern: 'fill', color: 'orange' }],
    },
  };
  await t.run('round.start', { preset: 'scene', scene });
  assert.deepEqual([t.bridge.sim.round.type, t.bridge.sim.round.keys, t.bridge.sim.round.input], ['race', { buzz: 'white' }, null]);
  t.bridge.sim.press(a, 'buzz');
  await t.tick(20);
  t.bridge.sim.press(b, 'buzz');
  await t.tick(50);
  assert.deepEqual(t.inputs('buzz').map((x) => [x.player, x.rank]), [[a, 1], [b, 2]]);
  assert.equal(lookOf(t, a).state, 'chosen');

  const turn = await t.run('round.set', { answering: a, seconds: 10 });
  assert.equal(turn.data.answering, a);
  assert.deepEqual(lookOf(t, a).layers, [{ zone: 'column', pattern: 'timer', color: '#00ff00' }]);
  const wrong = await t.run('round.set', { winner: a, verdict: 'wrong' });
  assert.deepEqual([wrong.data.winner, wrong.data.verdict], [a, 'wrong']);
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'wrong', layers: [{ zone: 'column', pattern: 'fill', color: '#ff4600' }] });
  await t.run('round.set', { answering: b });
  await t.run('round.set', { winner: b, verdict: 'right' });
  assert.equal(lookOf(t, b).state, 'right');
  assert.equal(lookOf(t, a).state, 'chosen');
  assert.equal((await t.run('round.set', { reveal: 1 })).error.code, 'bad_round');
  assert.equal((await t.run('round.set', { countdown: 5 })).error.code, 'bad_round');
});

test('scene adjust with confirm: set, confirm, release, the value bar', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a] = numbers(t, true);
  const scene = {
    inputs: { up: { do: 'adjust', by: 1 }, down: { do: 'adjust', by: -1 }, center: { do: 'confirm' } },
    value: { min: 0, max: 10, start: 5 },
    show: { open: [{ zone: 'column', pattern: 'bar', color: 'white', level: '$value' }], chosen: [{ zone: 'ring', pattern: 'fill', color: 'green' }] },
  };
  await t.run('round.start', { preset: 'scene', scene });
  const gw = t.bridge.sim.round;
  assert.deepEqual([gw.type, gw.keys, gw.min, gw.max, gw.start], ['scale', { up: 'white', down: 'white', enter: 'white' }, 0, 10, 5]);
  assert.deepEqual(gw.input, { mode: 'counter', up: 'up', down: 'down', min: 0, max: 10, firstUp: 6, firstDown: 4, repeat: true, sendDelayMs: 150, confirm: 'enter', release: true });

  t.bridge.sim.press(a, 'up');
  t.bridge.sim.press(a, 'up');
  await t.tick(50);
  assert.equal(t.inputs('value').length, 0, 'nothing goes out before the confirm key');
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'open', layers: [{ zone: 'column', pattern: 'bar', level: 8 / 11, color: '#ffffff' }] });
  t.bridge.sim.press(a, 'enter');
  await t.tick(50);
  assert.deepEqual([t.inputs('value').at(-1).player, t.inputs('value').at(-1).value], [a, 7]);
  t.bridge.sim.press(a, 'up');
  await t.tick(50);
  assert.deepEqual(lookOf(t, a), { source: 'scene-round', state: 'chosen', layers: [{ zone: 'ring', pattern: 'fill', color: '#00ff00' }] });
  assert.deepEqual(t.inputs('value').length, 1, 'a confirmed value stays');
  assert.deepEqual(t.events('round.tally').at(-1).counts, { 7: 1 });
  t.bridge.sim.press(a, 'enter');
  await t.tick(50);
  assert.equal(t.inputs('release').at(-1).player, a);
  assert.equal((await t.run('round.set', { countdown: 10 })).data.phase, 'open');
  assert.equal((await t.run('round.set', { reveal: 7 })).error.code, 'bad_round');

  // Without confirm every step counts; firstOnly gives the value 1 s to settle.
  await t.run('round.start', { preset: 'scene', scene: { inputs: { left: { do: 'adjust', by: -1 }, right: { do: 'adjust', by: 1 } }, value: { min: 1, max: 4 } }, firstOnly: true });
  assert.deepEqual(t.bridge.sim.round.input, { mode: 'counter', up: 'right', down: 'left', min: 1, max: 4, firstUp: 3, firstDown: 2, repeat: true, sendDelayMs: 1000 });
  assert.deepEqual([t.bridge.core.round.fields.min, t.bridge.core.round.fields.max, t.bridge.core.round.fields.colors], [1, 4, undefined], 'the default colours');
});

test('the crowd steps and confirms in a scene adjust round', async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  const scene = { inputs: { left: { do: 'adjust', by: -1 }, right: { do: 'adjust', by: 1 }, center: { do: 'confirm' } }, value: { min: 0, max: 10, start: 5 } };
  t.bridge.sim.crowd({ on: true, minMs: 100, maxMs: 300 });
  await t.run('round.start', { preset: 'scene', scene });
  await t.tick(3000);
  const values = t.inputs('value');
  assert.deepEqual(values.map((e) => e.player).sort(), numbers(t, true).sort(), 'each buzzer confirms once');
  assert.ok(values.every((e) => e.value !== 5), 'after at least one step');
});

test('scene action: named actions arrive as input action, anonymous ones under a pseudonym', async () => {
  const t = await ready({ named: 1, anonymous: 3 });
  const named = t.numberOf(true);
  const anon = t.numberOf(false);
  const start = await t.run('round.start', { preset: 'scene', scene: { inputs: { left: { do: 'action', name: 'joker' }, buzz: { do: 'action', name: 'fire' } } } });
  assert.deepEqual([t.bridge.sim.round.type, t.bridge.sim.round.keys, t.bridge.sim.round.input], ['move', { left: 'white', buzz: 'white' }, { mode: 'log', values: { left: 4, buzz: 6 } }]);
  t.bridge.sim.press(named, 'left');
  t.bridge.sim.press(named, 'up');
  t.bridge.sim.press(named, 'buzz');
  t.bridge.sim.press(anon, 'buzz');
  await t.tick(50);
  const actions = t.inputs('action');
  assert.deepEqual(actions.slice(0, 2), [
    { round: start.data.round, player: named, name: 'joker', key: 'left' },
    { round: start.data.round, player: named, name: 'fire', key: 'buzz' },
  ]);
  assert.ok(actions[2].player >= 1000 && actions[2].player <= 9999);
  assert.deepEqual([actions[2].anonymous, actions[2].name, actions.length], [true, 'fire', 3]);
  assert.equal(t.inputs('key').length, 0);
  assert.equal((await t.run('round.start', { preset: 'scene', scene: { inputs: { up: { do: 'action', name: 'go' } } }, firstOnly: true })).error.code, 'bad_args');
});

test('round.start checks a scene', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const layer = { zone: 'ring', pattern: 'fill', color: 'white' };
  const choose = { left: { do: 'choose' }, right: { do: 'choose' } };
  const adjust = { up: { do: 'adjust', by: 1 }, down: { do: 'adjust', by: -1 } };
  const cases = [
    [{ inputs: { left: { do: 'choose' }, buzz: { do: 'buzz' } } }, 'mixes'],
    [{ inputs: { ...adjust, left: { do: 'action', name: 'x' } }, value: { min: 1, max: 5 } }, 'mixes'],
    [{ inputs: { ...choose, up: { do: 'release' } } }, 'center'],
    [{ inputs: { center: { do: 'release' } } }, 'release goes with choose'],
    [{ inputs: { up: { do: 'buzz' } } }, 'buzz key'],
    [{ inputs: { buzz: { do: 'choose' } } }, 'choose goes on up, right, down, left or center'],
    [{ inputs: { up: { do: 'choose', value: 2 } } }, 'does not go with'],
    [{ inputs: { up: { do: 'adjust', by: 1 } }, value: { min: 1, max: 5 } }, 'exactly two keys'],
    [{ inputs: { up: { do: 'adjust', by: 1 }, down: { do: 'adjust', by: 1 } }, value: { min: 1, max: 5 } }, 'exactly two keys'],
    [{ inputs: adjust }, 'scene.value'],
    [{ inputs: adjust, value: { min: 0, max: 41 } }, '41 values'],
    [{ inputs: choose, value: { min: 0, max: 4 } }, 'scene.value goes with adjust'],
    [{ inputs: { ...choose, center: { do: 'confirm' } } }, 'mixes'],
    [{ inputs: { up: { do: 'action', name: 'Joker!' } } }, 'name'],
    [{ inputs: { up: { do: 'none' } } }, 'at least one'],
    [{ inputs: { side1: { do: 'action', name: 'x' } } }, 'unknown key'],
    [{ inputs: { up: { do: 'jump' } } }, 'do must be'],
    [{ inputs: { up: { do: 'choose', by: 1 } } }, 'does not go with'],
    [{ inputs: choose, show: { open: [{ ...layer, color: '$choice' }] } }, '\\$choice'],
    [{ inputs: { buzz: { do: 'buzz' } }, show: { chosen: [{ ...layer, color: '$choice' }] } }, '\\$choice'],
    [{ inputs: choose, show: { open: [{ ...layer, color: '$key' }] } }, '\\$key'],
    [{ inputs: choose, show: { won: [layer] } }, 'unknown state'],
    [{ inputs: choose, show: { open: [layer, layer, layer, layer, layer] } }, '0-4 layers'],
    [{ inputs: choose, show: { open: [{ zone: 'ring', pattern: 'bar', color: 'white', level: 0.5 }] } }, 'zone column'],
    [{ inputs: choose, show: { open: [{ zone: 'column', pattern: 'bar', color: 'white', level: '$value' }] } }, '\\$value'],
    [{ inputs: choose, show: { open: [{ zone: 'column', pattern: 'off', color: 'white' }] } }, 'no color'],
    [{ inputs: choose, show: { open: [{ ...layer, color: 'pink' }] } }, 'palette'],
    [{ inputs: choose, show: {} }, 'scene.show'],
    [{ inputs: choose, react: {} }, 'unknown field'],
  ];
  for (const [scene, word] of cases) {
    const r = await t.run('round.start', { preset: 'scene', scene });
    assert.equal(r.error?.code, 'bad_args', JSON.stringify(scene));
    assert.match(r.error.message, new RegExp(word), JSON.stringify(scene));
  }
  const release = await t.run('round.start', { preset: 'scene', scene: { inputs: { ...choose, center: { do: 'release' } } }, firstOnly: true });
  assert.match(release.error.message, /firstOnly/);
  const third = { zone: 'column', pattern: 'bar', color: 'white', level: 1 / 3 };
  const big = Object.fromEntries(['announced', 'open', 'chosen', 'closed', 'right', 'wrong', 'turn'].map((s) => [s, [third, third, third, third]]));
  assert.match((await t.run('round.start', { preset: 'scene', scene: { inputs: choose, show: big } })).error.message, /bytes on the gateway line/);
  assert.equal(t.bridge.sim.round, null, 'nothing reached the gateway');
});

test('a gateway without the feature scene: inputs run, show and looks are unsupported', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  delete t.bridge.link.hello.caps;
  const inputs = { up: { do: 'choose' }, down: { do: 'choose' } };
  const show = await t.run('round.start', { preset: 'scene', scene: { inputs, show: { open: [{ zone: 'keys', pattern: 'fill', color: '$key' }] } } });
  assert.deepEqual(err(show), { code: 'unsupported', message: 'the gateway firmware cannot draw scenes yet' });
  assert.equal((await t.run('round.start', { preset: 'scene', scene: { inputs } })).data.preset, 'scene');
  await t.run('round.start', { preset: 'pause' });
  assert.equal((await t.run('show', { layers: [{ zone: 'dot', pattern: 'fill', color: 'red' }] })).error.code, 'unsupported');
  assert.equal((await t.run('show', { layers: null })).error.code, 'unsupported');
  assert.equal((await t.run('show', { flash: {} })).error.code, 'unsupported');
  assert.deepEqual(err(await t.run('direct.set', { players: [t.numberOf(true)], on: true })), { code: 'unsupported', message: 'the gateway firmware has no direct mode yet' });
});

test('show with layers: the look at rest, until the next round', async () => {
  const t = await ready({ named: 3, anonymous: 0, lead: 1 });
  const [a, b] = numbers(t, true);
  const lead = t.players().find((p) => p.lead).number;
  const bar = [{ zone: 'column', pattern: 'bar', color: 'cyan', level: 0.5 }];
  const all = await t.run('show', { layers: bar });
  assert.deepEqual(all.data, { players: 'all', layers: bar });
  assert.deepEqual(t.events('show.state').at(-1), { players: 'all', layers: bar });
  assert.deepEqual(lookOf(t, b), { source: 'scene', state: null, layers: [{ zone: 'column', pattern: 'bar', level: 0.5, color: '#00ffff' }] });
  assert.equal(lookOf(t, lead).source, 'rest', 'all leaves out the lead device');
  const keys = [{ zone: 'keys', pattern: 'pulse', color: 'answer.left' }];
  await t.run('show', { target: { players: [a, lead] }, layers: keys });
  assert.deepEqual(t.events('show.state').at(-1), { players: [a, lead], layers: keys });
  assert.deepEqual(lookOf(t, a).layers[0].keys, { up: '#ffaa00', right: '#ffaa00', down: '#ffaa00', left: '#ffaa00', center: '#ffaa00' });

  assert.equal((await t.run('show', { target: { players: [999] }, layers: bar })).error.code, 'unknown_player');
  assert.equal((await t.run('show', { target: 'everybody', layers: bar })).error.code, 'bad_args');
  assert.equal((await t.run('show', { layers: [{ zone: 'keys', pattern: 'fill', color: '$key' }] })).error.code, 'bad_args');
  assert.equal((await t.run('show', { layers: [...bar, ...bar, ...bar, ...bar, ...bar] })).error.code, 'bad_args');
  assert.deepEqual((await t.run('show', { layers: [] })).data, { players: 'all', layers: [] }, '[] keeps the buzzers dark');

  await t.run('round.start', { preset: 'choice' });
  assert.deepEqual(t.events('show.state').at(-1), { players: 'all', layers: null }, 'a round ends every look');
  assert.equal(lookOf(t, b).source, 'house');
  assert.deepEqual(err(await t.run('show', { layers: bar })), { code: 'bad_phase', message: 'end the round first (round.start with preset pause)' });
  await t.run('round.start', { preset: 'pause' });
  assert.equal(lookOf(t, b).source, 'rest');
  await t.run('show', { layers: bar });
  await t.run('round.start', { preset: 'pause' });
  assert.equal(lookOf(t, b).source, 'scene', 'pause keeps the look');
  assert.deepEqual((await t.run('show', { target: { players: [b] }, layers: null })).data, { players: [b], layers: null });
  assert.deepEqual([lookOf(t, a).source, lookOf(t, b).source], ['scene', 'rest']);
  await t.run('show', { layers: null });
  assert.deepEqual(t.events('show.state').at(-1), { players: 'all', layers: null });
  assert.equal(lookOf(t, a).source, 'rest');
});

test('show with flash: its targets flash over what they show', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = numbers(t, true);
  await t.run('round.start', { preset: 'choice' });
  assert.deepEqual((await t.run('show', { target: { players: [a] }, flash: { color: 'magenta', ms: 500 } })).data, {});
  assert.deepEqual(lookOf(t, a), { source: 'house', state: 'open', flash: '#ff00ff' });
  assert.equal(lookOf(t, b).flash, undefined);
  await t.tick(500);
  assert.equal(lookOf(t, a).flash, undefined);
  await t.run('show', { flash: {} });
  assert.deepEqual([lookOf(t, a).flash, lookOf(t, b).flash], ['#ffffff', '#ffffff']);
  await t.tick(300);
  assert.deepEqual([lookOf(t, a).flash, lookOf(t, b).flash], [undefined, undefined], 'a flash lasts 300 ms by default');
  assert.equal((await t.run('show', { flash: { ms: 50 } })).error.code, 'bad_args');
  assert.equal((await t.run('show', { flash: { effect: 'boom' } })).error.code, 'bad_args');
  assert.equal((await t.run('show', { flash: { color: 'pink' } })).error.code, 'bad_args');
});

test('the simulated gateway checks the new lines like the firmware', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a] = numbers(t, true);
  const gw = async (cmd) => {
    const pending = t.bridge.link.request({ ns: 'game', ...cmd }).then(
      (ev) => ({ ev }),
      (e) => ({ code: e.code, field: e.field }),
    );
    await t.tick(20);
    return pending;
  };
  const round = { cmd: 'round', round: 9, type: 'choice', phase: 'open', keys: { up: 'white', down: 'white' } };
  const layer = { zone: 'ring', pattern: 'fill', color: '#ffffff' };
  assert.deepEqual(await gw({ ...round, show: { open: [{ ...layer, color: 'white' }] } }), { code: 'bad_field', field: 'show' });
  assert.deepEqual(await gw({ ...round, show: { open: [{ ...layer, color: '$choice' }] } }), { code: 'bad_field', field: 'show' });
  assert.deepEqual(await gw({ ...round, show: { won: [layer] } }), { code: 'bad_field', field: 'show' });
  assert.deepEqual(await gw({ ...round, show: { chosen: [{ ...layer, color: '$choice' }] } }).then((r) => r.ev.ev), 'state');
  assert.deepEqual(await gw({ ...round, show: { chosen: [layer] } }), { code: 'round_fixed', field: undefined }, 'a round keeps its show');
  assert.deepEqual(await gw({ cmd: 'scene', targets: null, show: [layer] }), { code: 'bad_phase', field: undefined });
  await gw({ cmd: 'round', round: 10, type: 'idle' });
  assert.deepEqual(await gw({ cmd: 'scene', targets: [0], show: [layer] }), { code: 'bad_field', field: 'targets' });
  assert.deepEqual(await gw({ cmd: 'scene', targets: [a], show: [{ ...layer, color: '$key' }] }), { code: 'bad_field', field: 'show' });
  assert.deepEqual((await gw({ cmd: 'scene', targets: [a], show: [layer] })).ev, { ns: 'game', ev: 'scene', id: t.bridge.link.nextId - 1, targets: [a] });
  assert.deepEqual(await gw({ cmd: 'effect', targets: null, effect: 'flash', color: '#ffffff', ms: 3000 }), { code: 'bad_field', field: 'ms' });
  assert.deepEqual(await gw({ cmd: 'leds', n: a, dot: '#ffffff' }), { code: 'bad_phase', field: undefined });
  const on = await gw({ cmd: 'direct', n: a, on: true });
  assert.deepEqual(on.ev.layout, { column: 21, ring: 8, dot: 1, keys: ['up', 'right', 'down', 'left', 'enter'] });
  assert.deepEqual(await gw({ cmd: 'leds', n: a, ring: Array(9).fill('#ffffff') }), { code: 'bad_field', field: 'ring' });
  assert.deepEqual(await gw({ cmd: 'leds', n: a, keys: { center: '#ffffff' } }), { code: 'bad_field', field: 'keys' });
  assert.deepEqual((await gw({ cmd: 'leds', n: a, dot: '#ffffff' })).ev, { ns: 'game', ev: 'leds', id: t.bridge.link.nextId - 1, n: a });

  const errors = [];
  t.bridge.link.on('event', (ev) => ev.ev === 'error' && errors.push(ev));
  t.bridge.sim.write(`${JSON.stringify({ ns: 'game', cmd: 'leds', n: a, pad: 'x'.repeat(2100) })}\n`);
  await t.tick(20);
  assert.deepEqual([errors.at(-1).code, errors.at(-1).id], ['line_too_long', undefined]);
});

test('looks come back after the gateway links again', async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  const [a, b] = numbers(t, true);
  const red = [{ zone: 'ring', pattern: 'fill', color: 'red' }];
  const cyan = [{ zone: 'dot', pattern: 'pulse', color: 'cyan' }];
  await t.run('show', { layers: red });
  await t.run('show', { target: { players: [b] }, layers: cyan });
  // A gateway that restarted has forgotten every look.
  for (const d of t.bridge.sim.devices) d.scene = null;
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.equal(lookOf(t, a).layers[0].color, '#ff0000');
  assert.equal(lookOf(t, b).layers[0].color, '#00ffff');
  // Cleared looks stay cleared.
  await t.run('show', { layers: null });
  for (const d of t.bridge.sim.devices) d.scene = null;
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.equal(lookOf(t, b).source, 'rest');
});
