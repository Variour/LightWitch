#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Writes one buzzer picture as SVG to stdout, for tools in other languages.
// The request is JSON on stdin or in the file named as the only argument:
//
//   { "kind": "buzzer", "state": { ... }, "look": { ... } }
//   { "kind": "cross", "state": { ... }, "look": { ... } }
//   { "kind": "key", "part": "up", "options": { ... }, "look": { ... } }
//   { "kind": "mark", "part": "cross", "options": { ... }, "look": { ... } }
//
// A JSON array of requests gives a JSON array of SVG strings.
import fs from 'node:fs';
import { buzzerSvg, crossSvg, keySvg, markSvg } from '../buzzer-picture.js';

const text = process.argv[2] ? fs.readFileSync(process.argv[2], 'utf8') : fs.readFileSync(0, 'utf8');
const input = JSON.parse(text);

function one(r) {
  const req = r || {};
  if (req.kind === 'cross') return crossSvg(req.state, req.look);
  if (req.kind === 'key') return keySvg(req.part, req.options, req.look);
  if (req.kind === 'mark') return markSvg(req.part, req.options, req.look);
  if (req.kind === undefined || req.kind === 'buzzer') return buzzerSvg(req.state, req.look);
  throw new Error(`unknown kind ${JSON.stringify(req.kind)}: use buzzer, cross, key or mark`);
}

process.stdout.write(Array.isArray(input) ? JSON.stringify(input.map(one)) : one(input));
