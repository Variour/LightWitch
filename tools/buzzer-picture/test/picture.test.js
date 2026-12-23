// SPDX-License-Identifier: GPL-3.0-or-later
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { buzzerSvg, crossSvg, markSvg, keySvg, keyColor, GEOMETRY, KEY_COLORS, NAMES } from '../buzzer-picture.js';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '../../..');
const ALL = { up: 'on', right: 'on', down: 'on', left: 'on', enter: 'on', buzz: 'on' };

// The <g data-part="x"> group of a part.
const group = (svg, part) => (new RegExp(`<g[^>]*data-part="${part}"[^>]*>(.*?)</g>`).exec(svg) || [])[1] || '';
const firstRect = (s) => /<rect x="([\d.-]+)" y="([\d.-]+)"[^>]*fill="(#[0-9a-f]{6})"/.exec(s);

test('every part named in the glossary carries its id', () => {
  const svg = buzzerSvg({ keys: ALL }, { sideKeys: ['l1', 'r2'] });
  for (const id of ['body', 'column', 'ring', 'buzz', 'cross', 'up', 'right', 'down', 'left', 'enter', 'dot', 'l1', 'r2']) {
    assert.match(svg, new RegExp(` id="${id}"`), id);
  }
  assert.doesNotMatch(svg, / id="l2"/);
});

test('side keys sit where Rev 2 has them, the Hilfe-Taste red in a yellow ring', () => {
  const look = { sideKeys: ['l1', 'l2', 'r1', 'r2'] };
  const at = (svg, id) => /x="([\d.-]+)" y="([\d.-]+)"/.exec(new RegExp(`<rect id="${id}"[^>]*>`).exec(svg)[0]).slice(1).map(Number);
  const svg = buzzerSvg({ keys: { r1: 'on', r2: 'on' }, labels: [{ part: 'r1' }, { part: 'r2', name: 'Helligkeit' }] }, look);
  assert.equal(at(svg, 'r1')[1], GEOMETRY.height); // bottom edge, right of the middle
  assert.ok(at(svg, 'r1')[0] > GEOMETRY.width / 2);
  assert.equal(at(svg, 'r2')[0], GEOMETRY.width); // right edge, near the bottom
  assert.ok(at(svg, 'r2')[1] > GEOMETRY.height * 0.7);
  assert.match(svg, /id="r1"[^>]*fill="#ffcf1a"\/><rect [^>]*fill="#e2362c"/);
  assert.match(svg, />Hilfe-Taste<\/text>/);
  assert.doesNotMatch(buzzerSvg({}, look), /#e2362c/); // off: grey like the other keys
  assert.match(keySvg('r1'), /<circle [^>]*fill="#e2362c" stroke="#ffcf1a"/);
  assert.match(keySvg('r2'), /aria-label="R2"/);
});

test('ids: false leaves only data-part, idPrefix keeps ids apart', () => {
  assert.doesNotMatch(buzzerSvg({ keys: ALL, ids: false }), / id="/);
  assert.match(buzzerSvg({ keys: ALL, idPrefix: 'a-' }), / id="a-up"/);
});

test('the dark key colours are the hub screen tones of RoomColor.h', () => {
  const src = fs.readFileSync(path.join(ROOT, 'src/game/RoomColor.h'), 'utf8');
  const body = /constexpr uint32_t screenRgb[\s\S]*?\n}/.exec(src)[0];
  const tone = (name) => `#${new RegExp(`Color::${name}:\\s*return 0x([0-9A-F]{6})`).exec(body)[1].toLowerCase()}`;
  assert.deepEqual({ ...KEY_COLORS.dark }, {
    up: tone('Green'), right: tone('Blue'), down: tone('Red'), left: tone('Yellow'), enter: tone('Magenta'),
  });
});

test('the ground picks the tones of lines and marks', () => {
  assert.equal(keyColor('up', '#0f2557'), KEY_COLORS.dark.up);
  assert.equal(keyColor('up', '#ffffff'), KEY_COLORS.light.up);
  const svg = buzzerSvg({ ground: '#ffffff', keys: ALL, labels: [{ part: 'down' }] });
  assert.match(svg, new RegExp(`<polyline[^>]*stroke="${KEY_COLORS.light.down}"`));
});

test('key caps take the tones that read on the body', () => {
  const dark = firstRect(group(buzzerSvg({ ground: '#ffffff', keys: ALL }), 'up'));
  assert.equal(dark[3], KEY_COLORS.dark.up);
  const light = firstRect(group(buzzerSvg({ keys: ALL }, { body: '#eef0f3' }), 'up'));
  assert.equal(light[3], KEY_COLORS.light.up);
});

test('keys that do nothing stay in place in the colour of the caps', () => {
  const svg = buzzerSvg({ keys: { up: 'on' } }, { caps: '#123456' });
  assert.equal(firstRect(group(svg, 'down'))[3], '#123456');
  assert.equal(firstRect(group(svg, 'up'))[3], KEY_COLORS.dark.up);
});

test('a chosen key is white with a border in its colour', () => {
  const g = group(buzzerSvg({ keys: { right: 'chosen' } }), 'right');
  assert.match(g, new RegExp(`fill="#ffffff" stroke="${KEY_COLORS.dark.right}"`));
});

test('a key lit by a game shows that colour, its triangle reads on it', () => {
  const svg = buzzerSvg({ keys: { up: '#123456', enter: '#ffee00', buzz: '#00ff00', l1: '#ff0000' } }, { sideKeys: ['l1'] });
  assert.match(svg, /data-part="up"><rect [^>]*fill="#123456"\/><polygon [^>]*fill="#ffffff"/);
  assert.match(svg, /data-part="enter"><rect [^>]*fill="#ffee00"\/><path [^>]*stroke="#1d1e26"/);
  assert.match(svg, /data-part="buzz" [^>]*fill="#00ff00"/);
  assert.match(svg, /data-part="l1" [^>]*fill="#ff0000"/);
  assert.match(buzzerSvg({ keys: { up: 'red' } }), /data-part="up"><rect [^>]*fill="#4a4b57"/);
});

test('quer: wider than high, colours by the direction the player sees', () => {
  const svg = buzzerSvg({ pose: 'quer', keys: ALL });
  const [, , , w, h] = /viewBox="([\d.-]+) ([\d.-]+) ([\d.]+) ([\d.]+)"/.exec(svg);
  assert.ok(Number(w) > Number(h));
  // The physical left key points up when held quer: it is drawn as up.
  const up = firstRect(group(svg, 'up'));
  assert.equal(Number(up[1]), 16.26); // left key: x 22.86 - 6.6
  assert.equal(up[3], KEY_COLORS.dark.up);
});

test('map overrides the pose for a buzzer turned against its key mapping', () => {
  const svg = buzzerSvg({ keys: ALL, map: { left: 'up', up: 'right', right: 'down', down: 'left' } });
  assert.equal(Number(firstRect(group(svg, 'up'))[1]), 16.26);
});

test('labels: default names, notes escaped, no overlap on one side', () => {
  const labels = ['up', 'right', 'down', 'left', 'enter', 'buzz', 'ring', 'column'].map((part) => ({ part, note: 'a <b> & "c"' }));
  const svg = buzzerSvg({ keys: ALL, labels });
  for (const part of ['up', 'right', 'down', 'left', 'enter']) assert.match(svg, new RegExp(`>${NAMES[part]}</text>`));
  assert.match(svg, /a &lt;b&gt; &amp; &quot;c&quot;/);
  assert.doesNotMatch(svg, /<b>/);
  for (const anchor of ['start', 'end']) {
    const ys = [...svg.matchAll(new RegExp(`<text x="[\\d.-]+" y="([\\d.-]+)" text-anchor="${anchor}"[^>]*font-weight="600"`, 'g'))]
      .map((m) => Number(m[1])).sort((a, b) => a - b);
    for (let i = 1; i < ys.length; i++) assert.ok(ys[i] - ys[i - 1] >= 5.2, `${anchor}: ${ys.join(', ')}`);
  }
});

test('labels: notes of several lines, the Kreuz as a whole, a size for print', () => {
  const svg = buzzerSvg({
    pose: 'quer',
    labelSize: 7,
    labels: [{ part: 'column', note: 'a' }, { part: 'buzz', note: ['b', 'c'] }, { part: 'cross', note: 'd' }, { part: 'enter', note: 'e' }],
  });
  assert.match(svg, />Kreuz<\/text>/);
  for (const t of ['a', 'b', 'c', 'd', 'e']) assert.match(svg, new RegExp(`font-size="5.25"[^>]*>${t}</text>`));
  assert.equal([...svg.matchAll(/font-size="7"/g)].length, 4);
  for (const anchor of ['start', 'end']) {
    const ys = [...svg.matchAll(new RegExp(`<text x="[\\d.-]+" y="([\\d.-]+)" text-anchor="${anchor}"`, 'g'))].map((m) => Number(m[1]));
    for (let i = 1; i < ys.length; i++) assert.ok(ys[i] - ys[i - 1] >= 5.25, `${anchor}: ${ys.join(', ')}`);
  }
  const top = Number(svg.match(/viewBox="[\d.-]+ ([\d.-]+)/)[1]);
  const first = Math.min(...[...svg.matchAll(/<text x="[\d.-]+" y="([\d.-]+)"[^>]*font-size="7"/g)].map((m) => Number(m[1])));
  assert.ok(top <= first - 7, `top ${top}, first name ${first}`);
});

test('a label names what a key does in the moment', () => {
  assert.match(buzzerSvg({ keys: { up: 'on' }, labels: [{ part: 'up', name: 'richtig' }] }), />richtig<\/text>/);
});

test('rev1: square big button and four corner lights', () => {
  const svg = buzzerSvg({ ring: ['#ff0000', null, null, null, null, null, null, null] }, { form: 'rev1' });
  assert.match(svg, /<rect id="buzz"/);
  const ring = group(svg, 'ring');
  assert.equal((ring.match(/<path /g) || []).length, 4);
  assert.match(ring, /stroke="#ff0000"/);
  assert.equal((group(buzzerSvg({}), 'ring').match(/<path /g) || []).length, 8);
});

test('column: 21 places, place 0 at the bottom', () => {
  const col = Array(21).fill(null);
  col[0] = '#00ff00';
  const rects = [...group(buzzerSvg({ column: col }), 'column').matchAll(/y="([\d.]+)"[^>]*fill="(#[0-9a-f]{6})"/g)];
  assert.equal(rects.length, 21);
  const lowest = rects.reduce((a, b) => (Number(b[1]) > Number(a[1]) ? b : a));
  assert.equal(lowest[2], '#00ff00');
});

test('height scales the picture', () => {
  assert.match(buzzerSvg({ height: 64 }), / height="64"/);
});

test('the cross alone and single keys for running text', () => {
  const cross = crossSvg();
  for (const id of ['cross', 'up', 'right', 'down', 'left', 'enter']) assert.match(cross, new RegExp(` id="${id}"`));
  assert.match(keySvg('up'), /width="1em" height="1em"/);
  assert.match(keySvg('enter', { size: 24 }), /width="24px"/);
  assert.match(keySvg('buzz'), /<circle/);
  assert.equal(keySvg('nothing'), '');
});

test('the mark of a label alone, in the tones of its ground', () => {
  assert.match(markSvg('up'), /width="1em"[^>]*aria-label="Hoch"><polygon [^>]*fill="#17914b"/);
  assert.match(markSvg('up', { ground: '#0f2557', size: 28 }), /width="28px"[^>]*><polygon [^>]*fill="#35d07f"/);
  assert.match(markSvg('cross'), /aria-label="Kreuz"><path [^>]*fill="#2b2c36"/);
  assert.match(markSvg('column', { ground: '#000000' }), /fill="#e8edf8"/);
});

test('the same state draws the same picture', () => {
  const s = { pose: 'quer', keys: ALL, ring: ['#ffffff'], labels: [{ part: 'buzz', note: 'x' }] };
  assert.equal(buzzerSvg(s), buzzerSvg(s));
});

test('the command line draws a request and a list of requests', () => {
  const bin = path.join(HERE, '../bin/buzzer-picture.mjs');
  const one = execFileSync(process.execPath, [bin], { input: JSON.stringify({ kind: 'key', part: 'up' }) }).toString();
  assert.match(one, /^<svg /);
  const list = JSON.parse(execFileSync(process.execPath, [bin], { input: JSON.stringify([{ state: { keys: ALL } }, { kind: 'cross' }]) }).toString());
  assert.equal(list.length, 2);
});

test('the pictures in docs/pictures are drawn by this file', async () => {
  const before = Object.fromEntries(['buzzer.svg', 'cross.svg'].map((f) => [f, fs.readFileSync(path.join(ROOT, 'docs/pictures', f), 'utf8')]));
  const { buzzerSvg: b, crossSvg: c } = await import('../buzzer-picture.js');
  assert.ok(before['buzzer.svg'].includes(b({ keys: ALL }).slice(200, 600)));
  assert.ok(before['cross.svg'].includes(c().slice(200, 600)));
});

test('a design brings its own key colours in the look, the rest stays', () => {
  const look = { keys: { dark: { up: '#8040ff' }, light: { up: '#5020a0', enter: 'pink' } } };
  assert.equal(keyColor('up', '#0f2557', look), '#8040ff');
  assert.equal(keyColor('right', '#0f2557', look), KEY_COLORS.dark.right);
  assert.equal(keyColor('up', '#ffffff', look), '#5020a0');
  assert.equal(keyColor('enter', '#ffffff', look), KEY_COLORS.light.enter);
  assert.equal(firstRect(group(crossSvg({ keys: { up: 'on' } }, look), 'up'))[3], '#5020a0');
  assert.match(group(buzzerSvg({ keys: { up: 'on' }, ground: '#0f2557' }, look), 'up'), /#8040ff/);
});
