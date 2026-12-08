// Round presets of the public API, turned into the fields of the gateway's
// `game round` (docs/usb-link.md).
import { ANSWER_KEYS, DIRECTIONS, KEYS, HOLDS, HOLD_MEETS, ORIENTATIONS, keyToGateway, holdToGateway, orientationToGateway } from './names.js';
import { bad } from './errors.js';
import { sceneFields } from './scene.js';

export const PRESETS = ['choice', 'scale', 'buzz', 'letgo', 'move', 'pause', 'custom', 'scene', 'pick'];
const GATEWAY_TYPES = { choice: 'choice', scale: 'scale', buzz: 'race', letgo: 'letgo', move: 'move', pause: 'idle', pick: 'pick' };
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

const allowed = {
  choice: ['answers', 'anonymous', 'firstOnly'],
  scale: ['min', 'max', 'red', 'green', 'display', 'via', 'start', 'confirm', 'anonymous', 'firstOnly'],
  buzz: ['answers', 'firstOnly'],
  letgo: [],
  move: ['anonymous'],
  pause: ['ended'],
  custom: ['type', 'keys', 'input', 'anonymous', 'firstOnly', 'min', 'max', 'red', 'green'],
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
  if (fields.anonymous && fields.type !== 'choice' && fields.type !== 'scale' && fields.type !== 'move')
    throw bad('anonymous only for choice, scale and move rounds');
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

// Scale fields: min-max at most 24 steps (0-99), red and green zones; or the
// rainbow of 24 steps.
function scaleFields(args, info) {
  if (args.display !== undefined && args.display !== 'zones' && args.display !== 'rainbow')
    throw bad('display must be zones or rainbow');
  if (args.display === 'rainbow') {
    for (const k of ['min', 'max', 'red', 'green']) if (args[k] !== undefined) throw bad(`${k} does not go with display rainbow`);
    info.scale = { min: 1, max: 24, rainbow: true, start: null };
    return { display: 'rainbow', min: 1, max: 24 };
  }
  const min = args.min ?? 1;
  const max = args.max ?? 10;
  if (!isInt(min) || min < 0 || min > 98) throw bad('min must be 0-98');
  if (!isInt(max) || max <= min || max > 99) throw bad('max must be above min and at most 99');
  if (max - min + 1 > 24) throw bad('a scale has at most 24 steps');
  const third = Math.floor((max - min + 1) / 3);
  const red = args.red ?? min + Math.max(0, third - 1);
  const green = args.green ?? max - Math.max(0, third - 1);
  if (!isInt(red) || red < min || red >= max) throw bad('red must be min or more and below max');
  if (!isInt(green) || green <= red || green > max) throw bad('green must be above red and at most max');
  info.scale = { min, max, red, green, rainbow: false, start: null };
  return { min, max, redMax: red, greenMin: green };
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
