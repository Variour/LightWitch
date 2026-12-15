import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready } from './helpers.js';

const lookOf = (t, n) => t.bridge.sim.list().find((b) => b.number === n).look;
const named = (t) => t.players().filter((p) => !p.lead && p.named).map((p) => p.number);
const lit = (column) => column.filter((c) => c !== '#000000').length;

// Steps the manual clock to exactly `at` and lets the bridge pass on what came.
async function until(t, at) {
  t.clock.advance(at - t.clock.now());
  for (let i = 0; i < 5; i++) await Promise.resolve();
}

// Gives player n's virtual buzzer side keys (capability `side`).
async function side(t, n) {
  const d = t.bridge.sim.devices.find((x) => x.n === n);
  d.caps = [...d.caps, 'side'];
  t.bridge.sim._deviceLine(d);
  await t.tick(50);
}

async function direct(opts = {}) {
  const t = await ready({ named: 2, anonymous: 0, ...opts });
  const [a, b] = named(t);
  await t.run('direct.set', { players: [a], on: true });
  return { t, a, b };
}

test('sim.key: single edges, in direct mode as input.raw, trigger keys too', async () => {
  const { t, a } = await direct();
  assert.deepEqual((await t.run('sim.key', { player: a, key: 'l1', edge: 'down' })).data, {});
  await t.tick(500);
  assert.deepEqual(t.inputs('key'), [{ player: a, key: 'l1', edge: 'down' }], 'held: no up by itself');
  await t.run('sim.key', { player: a, key: 'l1', edge: 'up' });
  await t.run('sim.key', { player: a, key: 'r2' });
  await t.tick(100);
  assert.deepEqual(t.inputs('key').slice(1), [
    { player: a, key: 'l1', edge: 'up' },
    { player: a, key: 'r2', edge: 'down' },
    { player: a, key: 'r2', edge: 'up' },
  ]);
  assert.equal((await t.run('sim.key', { player: a, key: 'buzz', edge: 'held' })).error.code, 'bad_args');
  assert.equal((await t.run('sim.key', { player: a, key: 'x1', edge: 'down' })).error.code, 'bad_args');
  assert.equal((await t.run('sim.key', { player: 99, key: 'buzz', edge: 'down' })).error.code, 'unknown_player');
});

test('sim.key outside direct mode: down presses, up lets go in a letgo round', async () => {
  const { t, b } = await direct();
  await t.run('round.start', { preset: 'choice' });
  await t.run('sim.key', { player: b, key: 'right', edge: 'down' });
  await t.tick(50);
  assert.deepEqual(t.inputs('choice').map((c) => [c.player, c.key]), [[b, 'right']]);
  await t.run('sim.key', { player: b, key: 'right', edge: 'up' });
  await t.run('round.start', { preset: 'pause' });

  await t.run('round.start', { preset: 'letgo', announce: true });
  await t.run('sim.key', { player: b, key: 'buzz', edge: 'down' });
  await t.run('sim.key', { player: b, key: 'buzz', edge: 'down' });
  await t.tick(50);
  assert.deepEqual(t.inputs('hold').map((h) => h.state), ['holding'], 'a second down changes nothing');
  await t.run('round.set', { open: true });
  await t.tick(300);
  await t.run('sim.key', { player: b, key: 'buzz', edge: 'up' });
  await t.tick(50);
  assert.deepEqual(t.inputs('hold').map((h) => h.state), ['holding', 'released'], 'up lets go');
});

test('direct.set beat: the buzzer fills its column and rates each press against the full moment', async () => {
  const { t, a } = await direct();
  const t0 = t.clock.now();
  const beat = await t.run('direct.set', { players: [a], beat: { period: 1000, color: 'cyan', perfect: 50, good: 120 } });
  assert.deepEqual(beat.data.players, [a]);
  await until(t, t0 + 500);
  const look = lookOf(t, a);
  assert.equal(look.moving, true, 'the look changes by itself');
  assert.equal(lit(look.leds.column), 11, 'half the period: half the column');
  assert.equal(look.leds.column[0], '#00ffff');
  const target = ['#ffffff', '#ffffff', '#000000', '#000000', '#000000', '#000000', '#000000', '#ffffff'];
  assert.deepEqual(look.leds.ring, target, 'the picture below, the places at the top white as the target');

  await until(t, t0 + 1040);
  assert.deepEqual(lookOf(t, a).leds.ring, target, 'no flash at the full moment');

  // Beat 1 is over (late +100 is good); a press before beat 2 rates early.
  await until(t, t0 + 1960);
  t.bridge.sim.key(a, 'buzz', 'down');
  await until(t, t0 + 1970);
  assert.deepEqual(t.inputs('beat'), [{ player: a, key: 'buzz', offset: -40, period: 1000, rating: 'perfect', n: 2 }]);
  assert.deepEqual(t.inputs('key'), [{ player: a, key: 'buzz', edge: 'down' }], 'the edges come as well');
  assert.deepEqual(lookOf(t, a).leds.ring, Array(8).fill('#00ff00'), 'the ring in the rating colour');
  t.bridge.sim.key(a, 'buzz', 'up');
  await until(t, t0 + 2100);
  t.bridge.sim.key(a, 'buzz', 'down');
  await until(t, t0 + 2110);
  assert.deepEqual(t.inputs('beat').at(-1), { player: a, key: 'buzz', offset: 100, period: 1000, rating: 'double', n: 2 }, 'a second press in the window');
  t.bridge.sim.key(a, 'buzz', 'up');
  await until(t, t0 + 2600);
  t.bridge.sim.key(a, 'buzz', 'down');
  await until(t, t0 + 2610);
  assert.deepEqual(t.inputs('beat').at(-1), { player: a, key: 'buzz', offset: -400, period: 1000, rating: 'miss', n: 3 }, 'past the middle: the next full moment');
  t.bridge.sim.key(a, 'buzz', 'up');
  assert.deepEqual(lookOf(t, a).leds.ring, Array(8).fill('#802800'), 'a miss in the orange red of a wrong answer');
  await until(t, t0 + 4100);
  t.bridge.sim.key(a, 'buzz', 'down');
  await until(t, t0 + 4110);
  assert.deepEqual(t.inputs('beat').at(-1), { player: a, key: 'buzz', offset: 100, period: 1000, rating: 'good', n: 4 });
  t.bridge.sim.key(a, 'buzz', 'up');
  t.bridge.sim.key(a, 'up', 'down');
  await until(t, t0 + 4500);
  assert.equal(t.inputs('beat').length, 4, 'only the keys of the beat rate');
});

test('direct.set beat: a new period from the next full moment on, restart, keys, the end', async () => {
  const { t, a } = await direct();
  await side(t, a);
  const t0 = t.clock.now();
  await t.run('direct.set', { players: [a], beat: { period: 1000, color: 'white', perfect: 50, good: 120 } });
  await until(t, t0 + 300);
  await t.run('direct.set', { players: [a], beat: { period: 500, color: 'white', perfect: 50, good: 120 } });
  await until(t, t0 + 600);
  assert.equal(lit(lookOf(t, a).leds.column), 13, 'the filling column keeps its period');
  await until(t, t0 + 1250);
  assert.equal(lit(lookOf(t, a).leds.column), 11, 'the next one takes the new period');
  t.bridge.sim.key(a, 'buzz', 'down');
  await until(t, t0 + 1490);
  assert.deepEqual(t.inputs('beat').at(-1), { player: a, key: 'buzz', offset: -250, period: 500, rating: 'miss', n: 2 });
  t.bridge.sim.key(a, 'buzz', 'up');

  const t1 = t.clock.now();
  await t.run('direct.set', { players: [a], beat: { period: 400, color: 'red', perfect: 30, good: 80, keys: ['l1', 'r1'], restart: true } });
  await until(t, t1 + 200);
  assert.equal(lit(lookOf(t, a).leds.column), 11, 'restart: the column starts again now');
  assert.equal(lookOf(t, a).leds.column[0], '#ff0000');
  t.bridge.sim.key(a, 'buzz', 'down');
  t.bridge.sim.key(a, 'buzz', 'up');
  await until(t, t1 + 390);
  t.bridge.sim.key(a, 'r1', 'down');
  await until(t, t1 + 400);
  assert.deepEqual(t.inputs('beat').at(-1), { player: a, key: 'r1', offset: -10, period: 400, rating: 'perfect', n: 1 }, 'n counts from the restart');
  t.bridge.sim.key(a, 'r1', 'up');

  assert.deepEqual((await t.run('direct.set', { players: [a], beat: null })).data.players, [a]);
  await t.tick(50);
  assert.equal(lookOf(t, a).moving, undefined);
  assert.equal(lit(lookOf(t, a).leds.column), 0, 'the picture again');
  const count = t.inputs('beat').length;
  t.bridge.sim.key(a, 'r1', 'down');
  await t.tick(50);
  assert.equal(t.inputs('beat').length, count);
});

test('direct.set beat: base and fill to the middle for a buzzer held sideways', async () => {
  const { t, a } = await direct();
  const lines = [];
  const send = t.bridge.core.link.send.bind(t.bridge.core.link);
  t.bridge.core.link.send = (c) => (lines.push(c), send(c));
  await t.run('direct.set', { players: [a], beat: { period: 1000, color: 'cyan', perfect: 50, good: 120, base: 25 } });
  const t0 = t.bridge.sim.devices.find((d) => d.n === a).beat.startAt;
  assert.deepEqual(lines.filter((c) => c.cmd === 'beat').at(-1), { ns: 'game', cmd: 'beat', n: a, period: 1000, color: '#00ffff', perfect: 50, good: 120, keys: ['buzz'], base: 25 });
  // the base travels in 1/31 of the column: 25 % is 8/31, 5.4 of 21 places, just after the start 6
  assert.equal(lit(lookOf(t, a).leds.column), 6, 'the base stays lit from the start');
  await until(t, t0 + 500);
  assert.equal(lit(lookOf(t, a).leds.column), 13, 'half the period: halfway from the base to full');
  await until(t, t0 + 1010);
  assert.equal(lit(lookOf(t, a).leds.column), 6, 'the next period starts at the base again');

  const t1 = t.clock.now();
  await t.run('direct.set', { players: [a], beat: { period: 1000, color: 'cyan', perfect: 50, good: 120, fill: 'center', restart: true } });
  assert.equal(lines.filter((c) => c.cmd === 'beat').at(-1).fill, 'center');
  await until(t, t1 + 10);
  let look = lookOf(t, a);
  assert.equal(look.leds.column[10], '#ffffff', 'the middle is the target');
  assert.equal(look.leds.column[11], '#000000');
  assert.deepEqual(look.leds.ring, Array(8).fill('#000000'), 'the ring keeps the picture');
  await until(t, t1 + 500);
  look = lookOf(t, a);
  assert.deepEqual(look.leds.column.slice(0, 6), Array(6).fill('#00ffff'), 'from the one end');
  assert.deepEqual(look.leds.column.slice(15), Array(6).fill('#00ffff'), 'and from the other');
  assert.equal(look.leds.column[8], '#000000');
  await until(t, t1 + 990);
  assert.equal(lit(lookOf(t, a).leds.column), 21, 'full at the full moment');
  await until(t, t1 + 1000);
  t.bridge.sim.key(a, 'buzz', 'down');
  await until(t, t1 + 1010);
  assert.equal(t.inputs('beat').at(-1).rating, 'perfect', 'rated as always');
});

test('direct.set beat checks its arguments and needs the feature beat', async () => {
  const { t, a, b } = await direct();
  const beat = (args, players = [a]) => t.run('direct.set', { players, beat: { period: 500, color: 'white', perfect: 40, good: 100, ...args } });
  assert.equal((await beat({ period: 300 })).error.code, 'bad_args', 'faster than 3 per second');
  assert.equal((await beat({ period: 2001 })).error.code, 'bad_args');
  assert.equal((await beat({ perfect: 0 })).error.code, 'bad_args');
  assert.equal((await beat({ good: 30 })).error.code, 'bad_args', 'good below perfect');
  assert.equal((await beat({ good: 251 })).error.code, 'bad_args', 'good past half the period');
  assert.equal((await beat({ color: 'pink' })).error.code, 'bad_args');
  assert.equal((await beat({ color: undefined })).error.code, 'bad_args', 'color is needed');
  assert.equal((await beat({ keys: ['buzz', 'buzz'] })).error.code, 'bad_args');
  assert.equal((await beat({ keys: [] })).error.code, 'bad_args');
  assert.equal((await beat({ restart: 'yes' })).error.code, 'bad_args');
  assert.equal((await beat({ fill: 'down' })).error.code, 'bad_args');
  assert.equal((await beat({ base: 101 })).error.code, 'bad_args');
  assert.equal((await beat({ base: 12.5 })).error.code, 'bad_args');
  assert.equal((await beat({}, [b])).error.code, 'bad_phase', 'not in direct mode');
  assert.equal((await beat({ player: a })).error.code, 'bad_args', 'the players go in players');
  let e = (await beat({ keys: ['buzz', 'l1'] })).error;
  assert.deepEqual([e.code, e.message], ['unsupported', `player ${a} has no side for direct.set beat`], 'trigger keys need side keys');
  assert.equal((await t.run('direct.set', { players: [a], hold: { key: 'r2', ms: 1000 } })).error.code, 'unsupported');
  await side(t, a);
  assert.deepEqual((await beat({ keys: ['l1'] })).data.players, [a]);
  assert.deepEqual((await t.run('direct.set', { players: [a], hold: { key: 'r2', ms: 1000 } })).data.players, [a]);
  t.bridge.link.hello.caps = ['direct', 'scene'];
  e = (await beat({})).error;
  assert.deepEqual([e.code, e.message], ['unsupported', 'the gateway firmware has no beat and hold in direct mode yet']);
  assert.equal((await t.run('direct.set', { players: [a], hold: { key: 'center', ms: 1000 } })).error.code, 'unsupported');
});

test('direct.set hold: the column fills while the key is held, then flashes white', async () => {
  const { t, a } = await direct();
  await side(t, a);
  await t.run('show', { player: a, pixels: { column: 'blue' } });
  assert.deepEqual((await t.run('direct.set', { players: [a], hold: { key: 'center', ms: 1000 } })).data.players, [a]);
  await t.tick(50);
  assert.equal(lit(lookOf(t, a).leds.column), 21, 'the picture until the key goes down');
  const t0 = t.clock.now();
  t.bridge.sim.key(a, 'enter', 'down');
  await until(t, t0 + 250);
  let col = lookOf(t, a).leds.column;
  assert.deepEqual([lit(col), col[0], col[6]], [5, '#ffffff', '#000000'], 'white by default, dark above');
  await until(t, t0 + 1100);
  assert.ok(lookOf(t, a).leds.column.every((c) => c === '#ffffff'), 'full: white');
  await until(t, t0 + 1310);
  assert.ok(lookOf(t, a).leds.column.every((c) => c === '#0000ff'), 'after 300 ms the picture again');
  t.bridge.sim.key(a, 'enter', 'up');

  await t.run('direct.set', { players: [a], hold: { key: 'l2', ms: 500, color: 'orange' } });
  const t1 = t.clock.now();
  t.bridge.sim.key(a, 'l2', 'down');
  await until(t, t1 + 250);
  col = lookOf(t, a).leds.column;
  assert.deepEqual([lit(col), col[0], col[12]], [11, '#ff4600', '#000000'], 'half held: half the column in orange, the rest dark');
  t.bridge.sim.key(a, 'l2', 'up');
  await t.tick(10);
  assert.ok(lookOf(t, a).leds.column.every((c) => c === '#0000ff'), 'let go early: nothing');
  assert.deepEqual(t.inputs('key').map((r) => [r.key, r.edge]), [['center', 'down'], ['center', 'up'], ['l2', 'down'], ['l2', 'up']]);

  assert.equal((await t.run('direct.set', { players: [a], hold: { key: 'center', ms: 100 } })).error.code, 'bad_args');
  assert.equal((await t.run('direct.set', { players: [a], hold: { key: 'x', ms: 1000 } })).error.code, 'bad_args');
  assert.deepEqual((await t.run('direct.set', { players: [a], hold: null })).data.players, [a]);
  t.bridge.sim.key(a, 'l2', 'down');
  await t.tick(300);
  assert.ok(lookOf(t, a).leds.column.every((c) => c === '#0000ff'), 'ended');
});

test('the hold covers the beat; effect.play flashes players in direct mode', async () => {
  const { t, a } = await direct();
  await t.run('direct.set', { players: [a], beat: { period: 1000, color: 'cyan', perfect: 50, good: 120 } });
  await t.run('direct.set', { players: [a], hold: { key: 'center', ms: 1000, color: 'magenta' } });
  const t0 = t.clock.now();
  t.bridge.sim.key(a, 'enter', 'down');
  await until(t, t0 + 500);
  const col = lookOf(t, a).leds.column;
  assert.deepEqual([col[0], lit(col)], ['#ff00ff', 11]);
  t.bridge.sim.key(a, 'enter', 'up');
  await t.tick(10);
  assert.equal(lookOf(t, a).leds.column[0], '#00ffff', 'the beat again');

  assert.deepEqual((await t.run('show', { target: { players: [a] }, flash: { color: 'red', ms: 300 } })).data, {});
  assert.equal(lookOf(t, a).flash, '#ff0000');
  await t.tick(300);
  assert.equal(lookOf(t, a).flash, undefined);
});

test('a new link hello: the bridge sends the beat and the hold again, the beat without restart', async () => {
  const { t, a } = await direct();
  await t.run('direct.set', { players: [a], beat: { period: 600, color: 'green', perfect: 40, good: 90, restart: true } });
  await t.run('direct.set', { players: [a], hold: { key: 'center', ms: 800 } });
  const sent = [];
  t.bridge.link.on('tx', (o) => (o.cmd === 'beat' || o.cmd === 'hold') && sent.push(o));
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.deepEqual(sent.map((o) => [o.cmd, o.n, o.period ?? o.ms, o.restart]), [
    ['beat', a, 600, undefined],
    ['hold', a, 800, undefined],
  ]);
  await t.run('direct.set', { on: false });
  sent.length = 0;
  t.bridge.link.emit('hello', t.bridge.link.hello);
  await t.tick(600);
  assert.deepEqual(sent, [], 'direct mode ended: nothing to send');
});
