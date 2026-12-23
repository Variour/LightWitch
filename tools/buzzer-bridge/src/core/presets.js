// Round presets of the public API, turned into the fields of the gateway's
// `game round` (docs/usb-link.md).
import { ANSWER_KEYS, DIRECTIONS, KEYS, HOLDS, HOLD_MEETS, ORIENTATIONS, keyToGateway, holdToGateway, orientationToGateway } from './names.js';
import { bad } from './errors.js';
import { colorHex, PALETTE, sceneFields } from './scene.js';

export const PRESETS = ['choice', 'votes', 'scale', 'buzz', 'raise', 'letgo', 'move', 'pause', 'custom', 'scene', 'pick'];
const GATEWAY_TYPES = { choice: 'choice', votes: 'votes', scale: 'scale', buzz: 'race', raise: 'race', letgo: 'letgo', move: 'move', pause: 'idle', pick: 'pick' };
const CUSTOM_TYPES = { buzz: 'race', choice: 'choice', scale: 'scale', move: 'move', letgo: 'letgo' };

const isInt = (v) => Number.isInteger(v);
const isBool = (v) => typeof v === 'boolean';

// answers: a count (2-5) or a list of answer keys. A count picks the keys
// in answer order, two answers are up and down (yes / no).
export function answerKeys(answers, { min = 2 } = {}) {
  if (isInt(answers)) {
    if (answers < min || answers > 5) throw bad(`answers must be ${min}-5`);
    if (answers === 2) return ['up', 'down'];
    return ANSWER_KEYS.slice(0, answers);
  }
  if (Array.isArray(answers)) {
    const keys = [...new Set(answers)];
    if (keys.length !== answers.length || keys.length < min || keys.length > 5 || !keys.every((k) => ANSWER_KEYS.includes(k)))
      throw bad(`answers must list ${min}-5 different keys of ${ANSWER_KEYS.join(', ')}`);
    return ANSWER_KEYS.filter((k) => keys.includes(k));
  }
  throw bad('answers must be a number or a list of keys');
}

// Stimmen verteilen (owner, 2026-12-19): every player has 2-6 votes, 3
// without a number.
export const VOTES_MIN = 2;
export const VOTES_MAX = 6;
export const VOTES_STANDARD = 3;

// The answers of a votes round: a count (2-4) or a list of 2-4 directions;
// the center key is no answer there.
export function voteKeys(answers) {
  if (isInt(answers) && (answers < 2 || answers > 4)) throw bad('answers must be 2-4');
  if (Array.isArray(answers) && answers.includes('center')) throw bad('answers of a votes round are directions');
  return answerKeys(answers);
}

const allowed = {
  choice: ['answers', 'anonymous', 'firstOnly'],
  votes: ['answers', 'votes', 'anonymous'],
  scale: ['min', 'max', 'colors', 'show', 'gaps', 'display', 'via', 'start', 'confirm', 'anonymous', 'firstOnly'],
  buzz: ['answers', 'firstOnly'],
  raise: [],
  letgo: [],
  move: ['anonymous'],
  pause: ['ended'],
  custom: ['type', 'keys', 'input', 'anonymous', 'firstOnly', 'min', 'max', 'colors', 'show', 'gaps'],
  scene: ['scene', 'anonymous', 'firstOnly'],
  pick: ['count', 'cols'],
};
const COMMON = ['preset', 'hold', 'allow', 'announce', 'startInMs', 'meta'];

// The gateway fields of a new round (without round and phase), plus what the
// bridge keeps about it: { fields, info }.
export function buildRound(args) {
  if (!args || typeof args !== 'object') throw bad('args must be an object');
  const preset = args.preset;
  if (!PRESETS.includes(preset)) throw bad(`preset must be one of ${PRESETS.join(', ')}`);
  for (const k of Object.keys(args))
    if (!COMMON.includes(k) && !allowed[preset].includes(k)) throw bad(`${k} does not go with preset ${preset}`);

  const fields = { type: preset === 'custom' ? null : GATEWAY_TYPES[preset] };
  const info = { preset, answers: null, scale: null, hold: null, allow: null };

  if (preset === 'choice') {
    info.answers = answerKeys(args.answers ?? 4);
    fields.keys = Object.fromEntries(info.answers.map((k) => [keyToGateway(k), 'white']));
  } else if (preset === 'votes') {
    info.answers = voteKeys(args.answers ?? 4);
    fields.keys = Object.fromEntries(info.answers.map((k) => [keyToGateway(k), 'white']));
    const votes = args.votes ?? VOTES_STANDARD;
    if (!isInt(votes) || votes < VOTES_MIN || votes > VOTES_MAX) throw bad(`votes must be ${VOTES_MIN}-${VOTES_MAX}`);
    fields.votes = votes;
    info.votes = votes;
  } else if (preset === 'scale') {
    Object.assign(fields, scaleFields(args, info));
    if (args.via !== undefined && args.via !== 'keys' && args.via !== 'tilt') throw bad('via must be keys or tilt');
    const tilt = args.via === 'tilt';
    fields.keys = tilt ? {} : { up: 'white', down: 'white' };
    if (tilt) {
      fields.via = 'tilt';
      info.scale.via = 'tilt';
      for (const k of ['confirm', 'start', 'firstOnly']) if (args[k] !== undefined) throw bad(`${k} does not go with via tilt`);
    }
    if (args.start !== undefined) {
      if (info.scale.rainbow) throw bad('start does not go with display rainbow');
      if (!isInt(args.start) || args.start < info.scale.min || args.start > info.scale.max) throw bad('start must be min-max');
      fields.start = args.start;
      info.scale.start = args.start;
    }
    if (args.confirm !== undefined) {
      if (!isBool(args.confirm)) throw bad('confirm must be a boolean');
      if (args.confirm) fields.confirm = 'enter';
    }
  } else if (preset === 'buzz') {
    fields.keys = { buzz: 'white' };
    if (args.answers !== undefined) {
      info.answers = answerKeys(args.answers);
      for (const k of info.answers) fields.keys[keyToGateway(k)] = 'white';
    }
  } else if (preset === 'raise') {
    // Melden: the big button raises the hand, the center key held puts it
    // down; round.set answering calls a player on.
    fields.keys = { buzz: 'white' };
    fields.raise = true;
  } else if (preset === 'letgo') {
    fields.keys = { buzz: 'white' };
  } else if (preset === 'move') {
    fields.keys = Object.fromEntries(DIRECTIONS.map((k) => [k, 'white']));
  } else if (preset === 'pause') {
    // ended: a block of the game ended; the buzzers show it.
    if (args.ended !== undefined && !isBool(args.ended)) throw bad('ended must be a boolean');
    if (args.ended) fields.ended = true;
  } else if (preset === 'custom') {
    fields.type = CUSTOM_TYPES[args.type];
    if (!fields.type) throw bad(`type must be one of ${Object.keys(CUSTOM_TYPES).join(', ')}`);
    const keys = Array.isArray(args.keys) ? args.keys : null;
    if (!keys || keys.length === 0 || !keys.every((k) => KEYS.includes(k)))
      throw bad(`keys must list keys of ${KEYS.join(', ')}`);
    fields.keys = Object.fromEntries(keys.map((k) => [keyToGateway(k), 'white']));
    if (fields.type === 'scale') Object.assign(fields, scaleFields(args, info));
    if (args.input !== undefined) fields.input = inputRule(args.input);
    info.input = args.input ?? null;
  } else if (preset === 'scene') {
    Object.assign(fields, sceneFields(args, info));
  } else if (preset === 'pick') {
    // Every player picks an avatar 1-count on a grid of cols columns; the
    // gateway moves the frames and lights the keys itself.
    if (!isInt(args.count) || args.count < 1 || args.count > 100) throw bad('count must be 1-100');
    if (!isInt(args.cols) || args.cols < 1 || args.cols > 20) throw bad('cols must be 1-20');
    fields.count = args.count;
    fields.cols = args.cols;
    info.pick = { count: args.count, cols: args.cols };
  }

  for (const flag of ['anonymous', 'firstOnly']) {
    if (args[flag] === undefined) continue;
    if (!isBool(args[flag])) throw bad(`${flag} must be a boolean`);
    if (args[flag]) fields[flag] = true;
  }
  if (fields.anonymous && !['choice', 'votes', 'scale', 'move'].includes(fields.type))
    throw bad('anonymous only for choice, votes, scale and move rounds');
  if (args.hold !== undefined) {
    if (!HOLDS.includes(args.hold)) throw bad(`hold must be one of ${HOLDS.join(', ')}`);
    if (fields.type === 'idle' && args.hold === 'fixed') throw bad('hold fixed does not go with preset pause');
    fields.hold = holdToGateway(args.hold);
    info.hold = args.hold;
  }
  if (args.allow !== undefined) {
    const allow = args.allow;
    if (!Array.isArray(allow) || allow.length === 0 || new Set(allow).size !== allow.length || !allow.every((o) => ORIENTATIONS.includes(o)))
      throw bad(`allow must list different orientations of ${ORIENTATIONS.join(', ')}`);
    if (!['choose', 'auto', 'upright', 'sideways', 'flat'].includes(info.hold)) throw bad('allow needs hold choose, auto, upright, sideways or flat');
    if (HOLD_MEETS[info.hold] && !allow.some((o) => HOLD_MEETS[info.hold].includes(o)))
      throw bad(`allow must hold the orientation of hold ${info.hold}`);
    fields.allow = allow.map(orientationToGateway);
    info.allow = [...allow];
  }
  if (args.startInMs !== undefined) {
    if (!isInt(args.startInMs) || args.startInMs < 0 || args.startInMs > 5000) throw bad('startInMs must be 0-5000');
    if (args.announce) throw bad('startInMs does not go with announce');
    if (fields.type === 'idle') throw bad('startInMs does not go with preset pause');
  }
  if (args.announce !== undefined && !isBool(args.announce)) throw bad('announce must be a boolean');
  return { fields, info };
}

export const SCALE_MAX_STEPS = 41;

// Scale fields: min-max with at most 41 values (0-99), or the rainbow of 21
// steps; the column's look (owner, 2026-11-14): colors, show and gaps.
function scaleFields(args, info) {
  if (args.display !== undefined && args.display !== 'zones' && args.display !== 'rainbow')
    throw bad('display must be zones or rainbow');
  const look = scaleLook(args);
  if (args.display === 'rainbow') {
    for (const k of ['min', 'max', 'colors']) if (args[k] !== undefined) throw bad(`${k} does not go with display rainbow`);
    info.scale = { min: 1, max: 21, colors: null, show: look.show ?? 'mark', gaps: look.gaps, rainbow: true, start: null };
    return { display: 'rainbow', min: 1, max: 21, ...lookFields(look) };
  }
  const min = args.min ?? 1;
  const max = args.max ?? 10;
  if (!isInt(min) || min < 0 || min > 98) throw bad('min must be 0-98');
  if (!isInt(max) || max <= min || max > 99) throw bad('max must be above min and at most 99');
  if (max - min + 1 > SCALE_MAX_STEPS) throw bad(`a scale has at most ${SCALE_MAX_STEPS} values`);
  const colors = args.colors === undefined ? null : scaleColors(args.colors, min, max);
  const show = look.show ?? (min === 0 ? 'fill' : 'mark');
  info.scale = { min, max, colors, show, gaps: look.gaps, rainbow: false, start: null };
  const fields = { min, max, ...lookFields(look) };
  if (colors) fields.colors = colors;
  return fields;
}

// show ("fill": every value up to the own one lights, "mark": only the own
// one; default fill for a scale from 0, else mark) and gaps (the first LED
// of each group stays dark).
function scaleLook(args) {
  if (args.show !== undefined && args.show !== 'fill' && args.show !== 'mark') throw bad('show must be fill or mark');
  if (args.gaps !== undefined && !isBool(args.gaps)) throw bad('gaps must be a boolean');
  return { show: args.show, gaps: !!args.gaps };
}

function lookFields(look) {
  const out = {};
  if (look.show !== undefined) out.mark = look.show === 'mark';
  if (look.gaps) out.gaps = true;
  return out;
}

// colors: zones {from, to, color} within min-max that do not overlap; color
// one colour or a list of colours from `from` to `to` (a gradient). A colour
// is a palette name, answer.<key> or #rrggbb; the gateway gets #rrggbb.
export function scaleColors(colors, min, max) {
  const steps = max - min + 1;
  if (!Array.isArray(colors) || colors.length < 1 || colors.length > steps)
    throw bad(`colors must list 1-${steps} zones {from, to, color}`);
  const taken = new Set();
  return colors.map((z, i) => {
    const at = `colors[${i}]`;
    if (!z || typeof z !== 'object' || Array.isArray(z)) throw bad(`${at} must be a zone {from, to, color}`);
    for (const k of Object.keys(z)) if (!['from', 'to', 'color'].includes(k)) throw bad(`${at}: unknown field ${k}`);
    if (!isInt(z.from) || z.from < min || z.from > max) throw bad(`${at}.from must be ${min}-${max}`);
    if (!isInt(z.to) || z.to < z.from || z.to > max) throw bad(`${at}.to must be ${z.from}-${max}`);
    for (let v = z.from; v <= z.to; v++) {
      if (taken.has(v)) throw bad(`${at} overlaps another zone at ${v}`);
      taken.add(v);
    }
    const list = Array.isArray(z.color) ? z.color : [z.color];
    if (list.length < 1 || list.length > SCALE_MAX_STEPS) throw bad(`${at}.color must be a colour or a list of 1-${SCALE_MAX_STEPS} colours`);
    const hex = list.map((c) => colorHex(c));
    if (hex.some((c) => !c))
      throw bad(`${at}.color must be a palette name (${Object.keys(PALETTE).join(', ')}), answer.<key> or #rrggbb, or a list of them`);
    return { from: z.from, to: z.to, color: Array.isArray(z.color) ? hex : hex[0] };
  });
}

// input rule (docs/game-building-blocks.md) with API key names.
function inputRule(input) {
  if (!input || typeof input !== 'object') throw bad('input must be an object');
  const out = { ...input };
  if (input.values !== undefined) {
    if (!input.values || typeof input.values !== 'object') throw bad('input.values must be an object');
    out.values = {};
    for (const [k, v] of Object.entries(input.values)) {
      if (!KEYS.includes(k)) throw bad(`input.values: unknown key ${k}`);
      out.values[keyToGateway(k)] = v;
    }
  }
  for (const f of ['up', 'down', 'confirm']) {
    if (input[f] === undefined) continue;
    if (!KEYS.includes(input[f])) throw bad(`input.${f} must be a key`);
    out[f] = keyToGateway(input[f]);
  }
  return out;
}
