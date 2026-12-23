// SOURCE: tools/buzzer-picture/buzzer-picture.js, copied by `npm run picture`; edit it there.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one picture of the buzzer for every screen, manual, slide and game
// (docs/glossary.md, "Pictures"). A state and a look go in, SVG text comes
// out. One file without dependencies: it runs unchanged in browsers, in Node
// and in Bun, and applications keep a copy of it through a sync script.
//
// Lengths are millimetres of the Rev 1 board, USB-C at the top. One drawing
// serves Rev 1 and Rev 2: the look's `form` switches the big button and the
// ring. Keys are square caps in their colour with an equilateral triangle
// at the outer edge, the Mitte an X without its middle (owner, 2026-12-15).

export const GEOMETRY = Object.freeze({
  width: 65.2,
  height: 118.2,
  radius: 7.7,
  usb: [28.1, 9],
  buzz: [39.36, 28.35],
  button: 11.6, // radius of the big button (Rev 2)
  ring: 15.2, // radius of the ring of 8 places (Rev 2)
  keys: { up: [39.36, 68.05], left: [22.86, 84.55], enter: [39.36, 84.55], right: [55.86, 84.55], down: [39.36, 101.05] },
  key: 13.2,
  column: [3.95, 10.8, 107.3], // x, top, bottom
  // x, y, width, height as placed on Rev 2: L1 and L2 on the left edge, the
  // Hilfe-Taste (r1) on the bottom edge, R2 on the right edge.
  side: { l1: [-2.4, 14, 2.4, 12], l2: [-2.4, 92, 2.4, 12], r1: [43.2, 118.2, 8.4, 2.4], r2: [65.2, 92.3, 2.4, 8] },
  dot: [58.6, 7.4],
});

// The key colours on screens. On a dark ground they are the hub's screen
// tones (src/game/RoomColor.h screenRgb: green, blue, red, yellow, magenta);
// on a light ground the darker tones that read on white. The LEDs on the
// device show the same five colours. A design brings its own in the look
// (`keys`), as the hub's card does for the LEDs (docs/hub.md, "tasten").
export const KEY_COLORS = Object.freeze({
  dark: Object.freeze({ up: '#35d07f', right: '#4aa8ff', down: '#ff5a52', left: '#ffb000', enter: '#ff5fd2' }),
  light: Object.freeze({ up: '#17914b', right: '#1f6fd1', down: '#d8362e', left: '#d18e00', enter: '#c8399f' }),
});

// The look of the device. A design overrides any of these.
export const LOOK = Object.freeze({
  form: 'rev2', // 'rev1': square big button, ring as 4 corners
  body: '#2b2c36',
  edge: '#45465a',
  button: '#e8edf8',
  caps: '#4a4b57', // keys that do nothing in the moment
  ledOff: '#3d3e4c',
  ink: '#2b2c36', // labels on a light ground
  paper: '#ffffff', // ground when the state names none
  sideKeys: Object.freeze([]), // 'l1', 'l2', 'r1', 'r2' where fitted
  font: "'Barlow Condensed', 'Arial Narrow', sans-serif", // key names
  textFont: 'Barlow, Arial, sans-serif', // the line under a name
  charWidth: 0.5, // average glyph width in em, for placing labels
});

// Names from the Buzzer table of the glossary.
export const NAMES = Object.freeze({
  up: 'Hoch', right: 'Rechts', down: 'Runter', left: 'Links', enter: 'Mitte',
  buzz: 'Großer Knopf', ring: 'Ring', column: 'Säule', dot: 'Punkt',
  cross: 'Kreuz', l1: 'L1', l2: 'L2', r1: 'Hilfe-Taste', r2: 'R2',
});

export const RING_PLACES = 8;
export const COLUMN_PLACES = 21;

const DIRS = ['up', 'right', 'down', 'left'];
const CROSS = [...DIRS, 'enter'];
// Held quer (big button right), each physical key points one step further clockwise.
const CLOCKWISE = { up: 'right', right: 'down', down: 'left', left: 'up', enter: 'enter' };
const IDENTITY = { up: 'up', right: 'right', down: 'down', left: 'left', enter: 'enter' };
const MARK_DARK = '#1d1e26';
const MARK_OFF = '#7c7e8c';
const WHITE = '#ffffff';
// The Hilfe-Taste, red in a yellow ring on every device.
const HELP = '#e2362c';
const HELP_RING = '#ffcf1a';

const n2 = (n) => +n.toFixed(2);
const given = (v) => v !== undefined && v !== null;
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);
const HEX = /^#[0-9a-f]{6}$/i;
const color = (c, fallback) => (typeof c === 'string' && HEX.test(c) ? c : fallback);

/**
 * Relative luminance 0..1 of #rrggbb.
 * @param {string} hex
 * @returns {number}
 */
export function luminance(hex) {
  const n = parseInt(hex.slice(1), 16);
  return (0.299 * (n >> 16) + 0.587 * ((n >> 8) & 255) + 0.114 * (n & 255)) / 255;
}
const isDark = (hex) => luminance(hex) < 0.5;
const palette = (ground, look) => look.keys[isDark(ground) ? 'dark' : 'light'];

function lookOf(look) {
  const l = { ...LOOK, ...(look || {}) };
  for (const k of ['body', 'edge', 'button', 'caps', 'ledOff', 'ink', 'paper']) l[k] = color(l[k], LOOK[k]);
  l.form = l.form === 'rev1' ? 'rev1' : 'rev2';
  l.sideKeys = (Array.isArray(l.sideKeys) ? l.sideKeys : []).filter((k) => k in GEOMETRY.side);
  const own = look && look.keys && typeof look.keys === 'object' ? look.keys : {};
  l.keys = Object.fromEntries(['dark', 'light'].map((g) => [g, Object.fromEntries(CROSS.map((p) => [p, color(own[g] && own[g][p], KEY_COLORS[g][p])]))]));
  return l;
}

/**
 * The colour of a key on a ground: keyColor('up', '#0f2557') -> '#35d07f'.
 * @param {string} part
 * @param {string} [ground]
 * @param {Record<string, any>} [look] its `keys` replace KEY_COLORS
 * @returns {string | null}
 */
export function keyColor(part, ground = LOOK.paper, look = {}) {
  return palette(color(ground, LOOK.paper), lookOf(look))[part] || null;
}

// Equilateral triangle around cx/cy with side s, pointing to dir.
function triangle(cx, cy, dir, s) {
  const h = s * 0.866;
  const p = [[0, (-h * 2) / 3], [s / 2, h / 3], [-s / 2, h / 3]];
  const turn = { up: ([x, y]) => [x, y], right: ([x, y]) => [-y, x], down: ([x, y]) => [-x, -y], left: ([x, y]) => [y, -x] }[dir];
  return p.map(turn).map(([x, y]) => `${n2(cx + x)},${n2(cy + y)}`).join(' ');
}

// The X of the Mitte: four strokes, no middle, ending inside the rounded corners.
function xMark(cx, cy, s, c, w) {
  return [[-1, -1], [1, -1], [1, 1], [-1, 1]]
    .map(([a, b]) => `<path d="M${n2(cx + a * s * 0.17)} ${n2(cy + b * s * 0.17)}L${n2(cx + a * s * 0.39)} ${n2(cy + b * s * 0.39)}" stroke="${c}" stroke-width="${w}" stroke-linecap="round"/>`)
    .join('');
}

const attr = (ids, prefix, part) => (ids ? ` id="${prefix}${part}"` : '') + ` data-part="${part}"`;
// 'off', 'on', 'chosen' or a colour #rrggbb: the key lit as a game sets it.
const stateOf = (keys, part) => {
  const v = keys && keys[part];
  return v === 'on' || v === 'chosen' || (typeof v === 'string' && HEX.test(v)) ? v : 'off';
};

// One key cap at x/y (centre) with side k: coloured as the direction part
// it stands for, its triangle at the outer edge dir of the drawing.
function cap(x, y, k, part, st, caps, colors, dir = part) {
  const c = colors[part];
  const lit = HEX.test(st);
  const fill = st === 'chosen' ? WHITE : st === 'on' ? c : lit ? st : caps;
  const mark = st === 'chosen' ? c : st === 'on' ? MARK_DARK : lit ? (isDark(st) ? WHITE : MARK_DARK) : MARK_OFF;
  const stroke = st === 'chosen' ? ` stroke="${c}" stroke-width="${n2(k * 0.09)}"` : '';
  let s = `<rect x="${n2(x - k / 2)}" y="${n2(y - k / 2)}" width="${k}" height="${k}" rx="${n2(k * 0.2)}" fill="${fill}"${stroke}/>`;
  if (dir === 'enter') s += xMark(x, y, k, mark, n2(k * 0.1));
  else {
    const o = { up: [0, -1], right: [1, 0], down: [0, 1], left: [-1, 0] }[dir];
    s += `<polygon points="${triangle(x + o[0] * (k / 2 - k * 0.26), y + o[1] * (k / 2 - k * 0.26), dir, k * 0.35)}" fill="${mark}"/>`;
  }
  return s;
}

// The mark in front of a label, centred on 0/0: the key's shape in its colour.
function mark(part, colors, look, ink) {
  if (DIRS.includes(part)) return `<polygon points="${triangle(0, 0, part, 4.4)}" fill="${colors[part]}"/>`;
  if (part === 'enter') return `<rect x="-2.3" y="-2.3" width="4.6" height="4.6" rx="0.9" fill="${colors.enter}"/>${xMark(0, 0, 4.6, look.body, 0.6)}`;
  if (part === 'buzz') return look.form === 'rev1'
    ? `<rect x="-2.2" y="-2.2" width="4.4" height="4.4" rx="0.8" fill="${look.button}" stroke="${ink}" stroke-width="0.5"/>`
    : `<circle r="2.3" fill="${look.button}" stroke="${ink}" stroke-width="0.5"/>`;
  if (part === 'ring') return `<circle r="2.1" fill="none" stroke="${ink}" stroke-width="0.9"/>`;
  if (part === 'dot') return `<circle r="1.3" fill="${ink}"/>`;
  if (part === 'column') return `<rect x="-1" y="-2.6" width="2" height="5.2" rx="0.5" fill="${ink}"/>`;
  if (part === 'r1') return `<circle r="1.9" fill="${HELP}" stroke="${HELP_RING}" stroke-width="1"/>`;
  if (part === 'cross') return `<path d="M-0.8 -2.4h1.6v1.6h1.6v1.6h-1.6v1.6h-1.6v-1.6h-1.6v-1.6h1.6z" fill="${ink}"/>`;
  return `<rect x="-0.8" y="-2.4" width="1.6" height="4.8" rx="0.5" fill="${ink}"/>`;
}

/**
 * The whole buzzer from above.
 *
 * state:
 *   pose     'hochkant' (default) or 'quer' (big button right, column on top)
 *   ground   colour of what the picture sits on; picks the key tones of the labels
 *   paper    true: fill the picture with the ground colour
 *   keys     { up, right, down, left, enter, buzz, l1, l2, r1, r2: 'off' | 'on' | 'chosen' }
 *            by the direction the player sees; missing keys are off; a colour
 *            #rrggbb shows the key lit as a game sets its LED
 *   map      physical key -> direction it stands for, when it differs from the pose
 *   ring     8 colours from the top clockwise, null for off
 *   column   21 colours from the bottom, null for off
 *   dot      colour of the status dot
 *   labels   [{ part, name, note, side }]: a line from the part to its name
 *            (default from NAMES), note a line or a list of lines under it;
 *            part 'cross' points at the Kreuz as a whole; side 'left' or 'right'
 *   labelSize height of the names in mm (default 5.2); notes are 3/4 of it
 *   height   height in pixels (default 4 px per mm)
 *   ids      false: no id attributes, for several pictures in one page
 *   idPrefix prefix for the id attributes
 *   title    accessible name
 * look: LOOK, partly or whole.
 * @param {Record<string, any>} [state]
 * @param {Record<string, any>} [look]
 * @returns {string}
 */
export function buzzerSvg(state = {}, look = {}) {
  const L = lookOf(look);
  const G = GEOMETRY;
  const quer = state.pose === 'quer';
  const ground = color(state.ground, L.paper);
  const onGround = palette(ground, L); // labels, lines, marks
  const onBody = palette(L.body, L); // key caps
  const ink = isDark(ground) ? '#e8edf8' : L.ink;
  const keys = state.keys || {};
  const ids = state.ids !== false;
  const pre = state.idPrefix ? String(state.idPrefix).replace(/[^\w-]/g, '') : '';
  const map = { ...(quer ? CLOCKWISE : IDENTITY), ...(state.map || {}) };
  const toView = quer ? ([x, y]) => [G.height - y, x] : (p) => p;
  const W = quer ? G.height : G.width;
  const H = quer ? G.width : G.height;
  const s = [];

  s.push(quer ? `<g transform="translate(${G.height} 0) rotate(90)">` : '<g>');
  for (const k of L.sideKeys) {
    const [x, y, w, h] = G.side[k];
    const st = stateOf(keys, k);
    const lit = st === 'on' || st === 'chosen';
    s.push(`<rect${attr(ids, pre, k)} x="${x}" y="${y}" width="${w}" height="${h}" rx="1" fill="${HEX.test(st) ? st : !lit ? L.edge : k === 'r1' ? HELP_RING : L.button}"/>`);
    if (k === 'r1' && lit) s.push(`<rect x="${n2(x + w / 4)}" y="${y}" width="${n2(w / 2)}" height="${n2(h + 0.8)}" rx="1" fill="${HELP}"/>`);
  }
  s.push(`<rect x="${G.usb[0]}" y="-1.6" width="${G.usb[1]}" height="3" rx="1.2" fill="${L.edge}"/>`);
  s.push(`<rect${attr(ids, pre, 'body')} x="0" y="0" width="${G.width}" height="${G.height}" rx="${G.radius}" fill="${L.body}" stroke="${L.edge}" stroke-width="0.8"/>`);

  // Column: 21 places, place 0 at the bottom.
  const col = Array.isArray(state.column) ? state.column : [];
  const [cx0, ctop, cbot] = G.column;
  const step = (cbot - ctop) / COLUMN_PLACES;
  s.push(`<g${attr(ids, pre, 'column')}>`);
  for (let i = 0; i < COLUMN_PLACES; i++) {
    s.push(`<rect x="${n2(cx0 - 1.5)}" y="${n2(cbot - (i + 1) * step + 0.5)}" width="3" height="${n2(step - 1)}" rx="0.6" fill="${color(col[i], L.ledOff)}"/>`);
  }
  s.push('</g>');

  // Ring and big button.
  const [bx, by] = G.buzz;
  const ring = Array.isArray(state.ring) ? state.ring : [];
  s.push(`<g${attr(ids, pre, 'ring')}>`);
  if (L.form === 'rev1') {
    // Four corner lights; a corner shows two places, from the top right on.
    [[1, -1], [1, 1], [-1, 1], [-1, -1]].forEach(([a, b], i) => {
      const c = color(ring[i * 2], null) || color(ring[i * 2 + 1], L.ledOff);
      s.push(`<path d="M${n2(bx + a * 9.5)} ${n2(by + b * 9.5)}L${n2(bx + a * 13.8)} ${n2(by + b * 13.8)}" stroke="${c}" stroke-width="2.2" stroke-linecap="round"/>`);
    });
  } else {
    const r = G.ring;
    for (let i = 0; i < RING_PLACES; i++) {
      const a0 = ((i * 45 - 90 - 22.5 + 3) * Math.PI) / 180;
      const a1 = ((i * 45 - 90 + 22.5 - 3) * Math.PI) / 180;
      s.push(`<path d="M${n2(bx + r * Math.cos(a0))} ${n2(by + r * Math.sin(a0))}A${r} ${r} 0 0 1 ${n2(bx + r * Math.cos(a1))} ${n2(by + r * Math.sin(a1))}" fill="none" stroke="${color(ring[i], L.ledOff)}" stroke-width="2.4" stroke-linecap="round"/>`);
    }
  }
  s.push('</g>');
  const bs = stateOf(keys, 'buzz');
  const bfill = bs === 'off' ? L.caps : bs === 'chosen' ? WHITE : HEX.test(bs) ? bs : L.button;
  s.push(L.form === 'rev1'
    ? `<rect${attr(ids, pre, 'buzz')} x="${n2(bx - 10)}" y="${n2(by - 10)}" width="20" height="20" rx="3" fill="${bfill}"/>`
    : `<circle${attr(ids, pre, 'buzz')} cx="${bx}" cy="${by}" r="${G.button}" fill="${bfill}"/>`);
  if (bs === 'chosen') {
    s.push(L.form === 'rev1'
      ? `<rect x="${n2(bx - 11)}" y="${n2(by - 11)}" width="22" height="22" rx="3.6" fill="none" stroke="${L.button}" stroke-width="0.6"/>`
      : `<circle cx="${bx}" cy="${by}" r="${n2(G.button + 0.9)}" fill="none" stroke="${L.button}" stroke-width="0.6"/>`);
  }
  s.push(`<circle${attr(ids, pre, 'dot')} cx="${G.dot[0]}" cy="${G.dot[1]}" r="1.3" fill="${color(state.dot, L.ledOff)}"/>`);

  // Cross: each physical key drawn as the direction it stands for.
  s.push(`<g${attr(ids, pre, 'cross')}>`);
  for (const [phys, [x, y]] of Object.entries(G.keys)) {
    const part = map[phys] || phys;
    s.push(`<g${attr(ids, pre, part)}>${cap(x, y, G.key, part, stateOf(keys, part), L.caps, onBody, phys)}</g>`);
  }
  s.push('</g></g>');

  // Labels: a thin line from the part to the side, the name with its mark.
  const physOf = (part) => Object.keys(map).find((p) => map[p] === part) || part;
  const anchor = (part) => {
    if (part === 'buzz') return toView(G.buzz);
    if (part === 'dot') return toView(G.dot);
    if (part === 'ring') {
      const d = G.ring * 0.71;
      return toView(quer ? [bx + d, by - d] : [bx - d, by - d]);
    }
    // Column: hochkant beside its middle, quer at its end next to the big button.
    if (part === 'column') return toView([G.column[0], quer ? 14 : 40]);
    if (part === 'cross') return anchor('left');
    if (G.side[part]) {
      const [x, y, w, h] = G.side[part];
      return toView([x + w / 2, y + h / 2]);
    }
    const p = G.keys[physOf(part)];
    if (!p) return null;
    const [x, y] = toView(p);
    // Left and right: take the line below the triangle.
    return [x, y + (part === 'left' || part === 'right' ? G.key * 0.26 : 0)];
  };
  const fs = Number(state.labelSize) > 0 ? Number(state.labelSize) : 5.2;
  const fs2 = fs * 0.75;
  const lead = fs2 * 1.35;
  const m = fs / 5.2; // marks grow with the names
  const gap = 2.2 * m;
  const pad = 9;
  const cw = Number(L.charWidth) > 0 ? Number(L.charWidth) : LOOK.charWidth;
  const items = [];
  for (const l of Array.isArray(state.labels) ? state.labels : []) {
    const at = l && anchor(l.part);
    if (!at) continue;
    const [ax, ay] = at;
    const name = given(l.name) ? String(l.name) : NAMES[l.part] || String(l.part);
    const note = (Array.isArray(l.note) ? l.note : given(l.note) ? [l.note] : []).map(String).filter((t) => t !== '');
    const side = l.side === 'left' || l.side === 'right' ? l.side
      : l.part === 'enter' ? (quer ? 'left' : 'right')
        : ax < W / 2 - (quer ? 0 : 4) ? 'left' : 'right';
    const k = G.key * 0.78;
    const via = l.part === 'enter' ? [ax + (side === 'left' ? -k : k), ay + k] : null;
    items.push({
      part: l.part, name, note, side, ax, ay, via,
      sy: via ? via[1] : ay,
      wide: Math.max(name.length * fs * cw, ...note.map((t) => t.length * fs2 * (cw + 0.06))) + 6 * m,
      tall: fs * 0.9 + note.length * lead + (note.length ? 0.6 : 0),
    });
  }
  let wl = 0;
  let wr = 0;
  for (const side of ['left', 'right']) {
    const its = items.filter((i) => i.side === side).sort((a, b) => a.sy - b.sy);
    let y = -Infinity;
    for (const i of its) {
      i.ly = Math.max(i.sy, y + gap);
      y = i.ly + i.tall;
    }
    const over = y - (H + 2);
    if (over > 0) for (const i of its) i.ly -= over;
    // Keep the first name below the top edge of the picture.
    const under = its.length ? -2 - (its[0].ly - fs * 0.75) : 0;
    if (under > 0) for (const i of its) i.ly += under;
    const w = Math.max(0, ...its.map((i) => i.wide));
    if (side === 'left') wl = w;
    else wr = w;
  }
  const lx = -(pad + 3);
  const rx = W + pad + 3;
  const out = [];
  for (const i of items) {
    const left = i.side === 'left';
    const lineColor = onGround[i.part] || ink;
    const bend = left ? -pad + 2 : W + pad - 2;
    const via = i.via ? `${n2(i.via[0])},${n2(i.via[1])} ` : '';
    out.push(`<polyline points="${n2(i.ax)},${n2(i.ay)} ${via}${n2(bend)},${n2(i.ly)} ${n2(left ? lx + 1 : rx - 1)},${n2(i.ly)}" fill="none" stroke="${lineColor}" stroke-width="0.7" stroke-linejoin="round"/>`);
    out.push(`<circle cx="${n2(i.ax)}" cy="${n2(i.ay)}" r="1.1" fill="${ground}" stroke="${lineColor}" stroke-width="0.6"/>`);
    // [name][mark]-- line --[mark][name]: the mark sits at the end of the line.
    const mx = left ? lx - 2.3 * m : rx + 2.3 * m;
    const nx = left ? lx - 6 * m : rx + 6 * m;
    const anchorText = left ? 'end' : 'start';
    out.push(`<g transform="translate(${n2(mx)} ${n2(i.ly)})${m === 1 ? '' : ` scale(${n2(m)})`}">${mark(i.part, onGround, L, ink)}</g>`);
    out.push(`<text x="${n2(nx)}" y="${n2(i.ly + fs * 0.36)}" text-anchor="${anchorText}" font-family="${esc(L.font)}" font-weight="600" font-size="${n2(fs)}" fill="${ink}">${esc(i.name)}</text>`);
    i.note.forEach((t, j) => {
      out.push(`<text x="${n2(nx)}" y="${n2(i.ly + fs * 0.36 + (j + 1) * lead + 0.6)}" text-anchor="${anchorText}" font-family="${esc(L.textFont)}" font-size="${n2(fs2)}" fill="${ink}" opacity="0.8">${esc(t)}</text>`);
    });
  }

  const x0 = wl ? -(pad + 3 + wl + 2) : -4;
  const x1 = wr ? W + pad + 3 + wr + 2 : W + 4;
  const y0 = -4;
  const y1 = Math.max(H + 4, ...items.map((i) => i.ly + i.tall + 2));
  const scale = Number(state.height) > 0 ? Number(state.height) / (y1 - y0) : 4;
  const title = given(state.title) ? String(state.title) : `Buzzer ${quer ? 'quer' : 'hochkant'}`;
  const paper = state.paper ? `<rect x="${n2(x0)}" y="${n2(y0)}" width="${n2(x1 - x0)}" height="${n2(y1 - y0)}" fill="${ground}"/>` : '';
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="${n2(x0)} ${n2(y0)} ${n2(x1 - x0)} ${n2(y1 - y0)}" width="${n2((x1 - x0) * scale)}" height="${n2((y1 - y0) * scale)}" role="img" aria-label="${esc(title)}">${paper}${s.join('')}${out.join('')}</svg>`;
}

/**
 * The Kreuz alone, for key mappings next to a screen or a slide.
 * state: { keys, ground, size (px, default 240), ids, idPrefix, title }; keys
 * missing from state.keys are on, so the plain cross shows all five colours.
 * @param {Record<string, any>} [state]
 * @param {Record<string, any>} [look]
 * @returns {string}
 */
export function crossSvg(state = {}, look = {}) {
  const L = lookOf(look);
  const G = GEOMETRY;
  const colors = palette(color(state.ground, L.paper), L);
  const keys = state.keys || Object.fromEntries(CROSS.map((k) => [k, 'on']));
  const ids = state.ids !== false;
  const pre = state.idPrefix ? String(state.idPrefix).replace(/[^\w-]/g, '') : '';
  const [cx, cy] = G.keys.enter;
  const half = G.key * 1.25 + G.key / 2 + 1;
  const size = Number(state.size) > 0 ? Number(state.size) : 240;
  const parts = CROSS.map((p) => {
    const [x, y] = G.keys[p];
    return `<g${attr(ids, pre, p)}>${cap(x, y, G.key, p, stateOf(keys, p), L.caps, colors)}</g>`;
  }).join('');
  const title = given(state.title) ? String(state.title) : 'Kreuz: Hoch, Rechts, Runter, Links, Mitte';
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="${n2(cx - half)} ${n2(cy - half)} ${n2(half * 2)} ${n2(half * 2)}" width="${size}" height="${size}" role="img" aria-label="${esc(title)}"><g${attr(ids, pre, 'cross')}>${parts}</g></svg>`;
}

/**
 * The mark of a label alone, for running text next to a picture:
 * markSvg('cross'), markSvg('column', { size: 28 }).
 * options: { ground, size (CSS length or pixels, default 1em), title }.
 * @param {string} part
 * @param {Record<string, any>} [options]
 * @param {Record<string, any>} [look]
 * @returns {string}
 */
export function markSvg(part, options = {}, look = {}) {
  const L = lookOf(look);
  const ground = color(options.ground, L.paper);
  const ink = isDark(ground) ? '#e8edf8' : L.ink;
  const size = typeof options.size === 'string' && /^[\d.]+(em|px|rem|%)$/.test(options.size) ? options.size
    : Number(options.size) > 0 ? `${Number(options.size)}px` : '1em';
  const title = given(options.title) ? String(options.title) : NAMES[part] || String(part);
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="-3 -3 6 6" width="${size}" height="${size}" role="img" aria-label="${esc(title)}">${mark(part, palette(ground, L), L, ink)}</svg>`;
}

/**
 * One key as a small sign for running text, 1em high by default:
 * keySvg('up'), keySvg('enter', { state: 'off' }), keySvg('buzz').
 * options: { state 'on' | 'off' | 'chosen', ground, size (CSS length), title }.
 * Direction keys and the Mitte show their cap, buzz the big button with its
 * ring, r1 the Hilfe-Taste, the other side keys a key at the edge of the body.
 * @param {string} part
 * @param {Record<string, any>} [options]
 * @param {Record<string, any>} [look]
 * @returns {string}
 */
export function keySvg(part, options = {}, look = {}) {
  const L = lookOf(look);
  const colors = palette(color(options.ground, L.paper), L);
  const st = ['on', 'off', 'chosen'].includes(options.state) ? options.state : 'on';
  const size = typeof options.size === 'string' && /^[\d.]+(em|px|rem|%)$/.test(options.size) ? options.size
    : Number(options.size) > 0 ? `${Number(options.size)}px` : '1em';
  const title = given(options.title) ? String(options.title) : NAMES[part] || String(part);
  const head = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20" width="${size}" height="${size}" role="img" aria-label="${esc(title)}">`;
  if (part === 'buzz') {
    const fill = st === 'off' ? L.caps : st === 'chosen' ? WHITE : L.button;
    const ringColor = isDark(color(options.ground, L.paper)) ? '#e8edf8' : L.ink;
    return L.form === 'rev1'
      ? `${head}<rect x="2" y="2" width="16" height="16" rx="3" fill="none" stroke="${ringColor}" stroke-width="1.4"/><rect x="5" y="5" width="10" height="10" rx="2" fill="${fill}" stroke="${L.body}" stroke-width="0.6"/></svg>`
      : `${head}<circle cx="10" cy="10" r="8.6" fill="none" stroke="${ringColor}" stroke-width="1.4"/><circle cx="10" cy="10" r="5.6" fill="${fill}" stroke="${L.body}" stroke-width="0.6"/></svg>`;
  }
  if (part === 'r1') return `${head}<circle cx="10" cy="10" r="7.6" fill="${HELP}" stroke="${HELP_RING}" stroke-width="3.6"/></svg>`;
  if (part in GEOMETRY.side) {
    const left = part[0] === 'l';
    return `${head}<rect x="${left ? 6 : 1}" y="1" width="13" height="18" rx="3.4" fill="${L.body}" stroke="${L.edge}" stroke-width="1"/><rect x="${left ? 1.6 : 14}" y="5.4" width="4.4" height="9.2" rx="1.6" fill="${st === 'off' ? L.edge : st === 'chosen' ? WHITE : L.button}" stroke="${L.body}" stroke-width="0.6"/></svg>`;
  }
  if (!CROSS.includes(part)) return '';
  return `${head}${cap(10, 10, 18, part, st, L.caps, colors)}</svg>`;
}
