// The playground's virtual buzzers: the picture of the buzzer with the LEDs
// the simulator reports, and the copy of the picture in web/.
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { lookPixels } from '../src/sim/sim-scenes.js';
import { copyOf } from '../scripts/sync-picture.mjs';
import { KEY_COLORS } from '../web/buzzer-picture.js';
import { keyOfPart, lookSvg } from '../web/look.js';
import { ready } from './helpers.js';

const read = (file) => fs.readFileSync(new URL(file, import.meta.url), 'utf8');
const part = (svg, name) => svg.slice(svg.indexOf(`data-part="${name}"`)).split('data-part=')[1];
const group = (svg, name) => part(svg, name).split('</g>')[0];

test('web/buzzer-picture.js is the picture of tools/buzzer-picture (npm run picture)', () => {
  assert.equal(read('../web/buzzer-picture.js'), copyOf(read('../../buzzer-picture/buzzer-picture.js')));
});

test('the LEDs of a look are on the picture', () => {
  const column = Array(21).fill(null).map((_, i) => (i < 5 ? '#112233' : null));
  const ring = ['#aa0000', null, null, null, '#00aa00', null, null, null];
  const svg = lookSvg({ leds: { column, ring, dot: '#0000aa', keys: { up: '#35d07f', center: '#ff5fd2' } } });
  assert.equal(group(svg, 'column').split('#112233').length - 1, 5);
  assert.match(group(svg, 'ring'), /stroke="#aa0000"/);
  assert.match(group(svg, 'ring'), /stroke="#00aa00"/);
  assert.match(part(svg, 'dot'), /fill="#0000aa"/);
  assert.match(group(svg, 'up'), /fill="#35d07f"/);
  assert.match(group(svg, 'enter'), /fill="#ff5fd2"/);
  assert.doesNotMatch(group(svg, 'left'), /#35d07f|#ff5fd2/);
  assert.doesNotMatch(svg, / id="/); // several pictures in one page
  assert.match(lookSvg(null), /^<svg/);
});

test('every key of the picture is a key of the API, no other part is', () => {
  const svg = lookSvg(null);
  const parts = [...svg.matchAll(/data-part="(\w+)"/g)].map((m) => m[1]);
  assert.deepEqual(parts.map(keyOfPart).filter(Boolean).sort(), ['buzz', 'center', 'down', 'l1', 'l2', 'left', 'r1', 'r2', 'right', 'up']);
  for (const p of ['body', 'column', 'ring', 'dot', 'cross', undefined, 'constructor']) assert.equal(keyOfPart(p), null);
});

test('what the simulator lists is drawn: the keys that count', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const svgs = (answers) => t.bridge.sim.list().map((b) => lookSvg(b.look, answers));
  const { answers } = (await t.run('round.start', { preset: 'choice', answers: 3 })).data;
  await t.tick(500);
  for (const svg of svgs(answers)) {
    for (const key of answers) assert.match(group(svg, key), new RegExp(`fill="${KEY_COLORS.dark[key]}"`));
    const off = ['up', 'right', 'down', 'left'].filter((k) => !answers.includes(k));
    for (const key of off) assert.doesNotMatch(group(svg, key), new RegExp(KEY_COLORS.dark[key]));
  }
});

test('a scene of the simulator is drawn on the ring', async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const n = t.players()[0].number;
  await t.run('show', { target: { players: [n] }, layers: [{ zone: 'ring', pattern: 'fill', color: '#123456' }] });
  await t.tick(200);
  const look = t.bridge.sim.list().find((b) => b.number === n).look;
  assert.equal(group(lookSvg(look), 'ring').split(lookPixels(look).ring[0]).length - 1, 8);
});
