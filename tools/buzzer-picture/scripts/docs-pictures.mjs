// SPDX-License-Identifier: GPL-3.0-or-later
//
// Draws the pictures in docs/pictures/ from buzzer-picture.js. Run it after
// changing the drawing: node scripts/docs-pictures.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { buzzerSvg, crossSvg } from '../buzzer-picture.js';

const OUT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../../docs/pictures');
const all = { up: 'on', right: 'on', down: 'on', left: 'on', enter: 'on', buzz: 'on' };
const parts = ['ring', 'column', 'buzz', 'up', 'right', 'down', 'left', 'enter'];
const note = (s) => s.replace(/^(<svg[^>]*>)/, '$1<!-- Drawn by tools/buzzer-picture (docs/glossary.md, "Pictures"). Edit the drawing there, then run scripts/docs-pictures.mjs. -->');

const pictures = {
  'buzzer.svg': buzzerSvg({ keys: all }),
  'buzzer-quer.svg': buzzerSvg({ pose: 'quer', keys: all }),
  'buzzer-parts.svg': buzzerSvg({ keys: all, paper: true, labels: parts.map((part) => ({ part })) }),
  'buzzer-quer-parts.svg': buzzerSvg({ pose: 'quer', keys: all, paper: true, labels: ['column', 'ring', 'buzz', 'up', 'enter'].map((part) => ({ part })) }),
  'buzzer-side-keys.svg': buzzerSvg({
    keys: { ...all, r1: 'on', r2: 'on' },
    paper: true,
    labels: [{ part: 'r2', name: 'Helligkeit' }, { part: 'r1' }],
  }, { sideKeys: ['r1', 'r2'] }),
  'cross.svg': crossSvg(),
};
for (const [file, svg] of Object.entries(pictures)) fs.writeFileSync(path.join(OUT, file), `${note(svg)}\n`);
console.log(`docs/pictures: ${Object.keys(pictures).join(', ')}`);
