// Level 2 of the Buzzer API (docs/buzzer-api/scenes.md): scene rounds
// (round.start with preset scene), the look of buzzers at rest (show with
// layers) and short flashes (show with flash). Checks the public form and
// compiles it onto the gateway's lines (docs/usb-link.md, "Scenes and direct
// mode"). Scene inputs map onto the existing `game round` fields; `show`,
// `game scene` and `game effect` need the gateway feature "scene".
import { ApiError, bad } from './errors.js';
import { ANSWER_KEYS, KEYS, keyToGateway } from './names.js';
import { LINE_MAX } from './lines.js';

// Firmware palette (src/game/GameTypes.h colorRgb) and direction colours
// (src/game/GameRender.h directionRgb).
export const PALETTE = {
  white: '#ffffff',
  red: '#ff0000',
  green: '#00ff00',
  yellow: '#ffaa00',
  blue: '#0000ff',
  magenta: '#ff00ff',
  cyan: '#00ffff',
  orange: '#ff4600',
};
export const DIRECTION = { up: '#00ff00', right: '#0028ff', down: '#ff0000', left: '#ffaa00', center: '#ff2896' };
export const HEX = /^#[0-9a-fA-F]{6}$/;
export const STATES = ['announced', 'open', 'chosen', 'closed', 'right', 'wrong', 'turn'];
export const ZONES = ['all', 'column', 'ring', 'dot', 'keys'];
export const PATTERNS = ['off', 'fill', 'pulse', 'blink', 'bar', 'run', 'timer'];
export const MAX_LAYERS = 4;
// Numbers in one target list: the gateway's reply echoes them in one line.
export const MAX_TARGETS = 60;
const CHOICE_STATES = ['chosen', 'closed', 'right', 'wrong'];
const DOS = { choose: [], release: [], buzz: [], adjust: ['by'], confirm: [], action: ['name'], none: [] };
const KINDS = { choose: ['choose', 'release'], buzz: ['buzz'], adjust: ['adjust', 'confirm'], action: ['action'] };
// The preset each kind of scene round works like (round.set winner, reveal, …).
const WORKS_LIKE = { choose: 'choice', buzz: 'buzz', adjust: 'scale', action: 'move' };
// Values of the log rule of an action round (as the move preset's).
const LOG_VALUES = { up: 1, right: 2, down: 3, left: 4, center: 5, buzz: 6 };
const ACTION_NAME = /^[a-z0-9_-]{1,24}$/;
// Room for `,"id":…` that the link adds to every command.
const ID_ROOM = ',"id":4294967295'.length;

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const isInt = (v) => Number.isInteger(v);
const copy = (v) => JSON.parse(JSON.stringify(v));

// A colour of the API as #rrggbb: a palette name, a direction colour
// (answer.up …) or #rrggbb itself; null for anything else.
export function colorHex(c) {
  if (typeof c !== 'string') return null;
  if (HEX.test(c)) return c.toLowerCase();
  if (PALETTE[c]) return PALETTE[c];
  if (c.startsWith('answer.')) return DIRECTION[c.slice(7)] ?? null;
  return null;
}

// What a command needs from the gateway (its features).
export function needFeature(core, name) {
  if (core.features().includes(name)) return;
  const what = { scene: 'cannot draw scenes yet', direct: 'has no direct mode yet', beat: 'has no beat and hold in direct mode yet', tilt: 'has no tilt in direct mode yet', sound: 'cannot play sounds yet' }[name];
  throw new ApiError('unsupported', `the gateway firmware ${what}`);
}

// Every gateway line fits the link (LINE_MAX bytes to a gateway with the
// feature "scene"; lines without show, scene or effect stay far below 512).
export function checkLine(cmd, what) {
  const bytes = new TextEncoder().encode(JSON.stringify(cmd)).length + ID_ROOM;
  if (bytes > LINE_MAX) throw bad(`${what} needs ${bytes} bytes on the gateway line, which takes ${LINE_MAX}`);
}

// Layers of the API turned into the gateway form: colours as #rrggbb, the
// tokens kept. ctx: { where, tokens: { choice, key, value } } says which
// tokens the place allows.
export function gatewayLayers(list, where, tokens = {}) {
  if (!Array.isArray(list) || list.length > MAX_LAYERS) throw bad(`${where} must list 0-${MAX_LAYERS} layers ([] keeps the buzzer dark)`);
  return list.map((l, i) => gatewayLayer(l, `${where}[${i}]`, tokens));
}

function gatewayLayer(l, where, tokens) {
  if (!isObj(l)) throw bad(`${where} must be a layer {zone, pattern, color, level}`);
  for (const k of Object.keys(l)) if (!['zone', 'pattern', 'color', 'level'].includes(k)) throw bad(`${where}: unknown field ${k}`);
  if (!ZONES.includes(l.zone)) throw bad(`${where}: zone must be one of ${ZONES.join(', ')}`);
  if (!PATTERNS.includes(l.pattern)) throw bad(`${where}: pattern must be one of ${PATTERNS.join(', ')}`);
  if ((l.pattern === 'bar' || l.pattern === 'run') && l.zone !== 'column') throw bad(`${where}: ${l.pattern} goes with zone column`);
  if (l.pattern === 'timer' && l.zone !== 'column' && l.zone !== 'ring') throw bad(`${where}: timer goes with zone column or ring`);
  const out = { zone: l.zone, pattern: l.pattern };
  if (l.pattern === 'off') {
    if (l.color !== undefined) throw bad(`${where}: pattern off takes no color`);
  } else if (l.color === '$choice') {
    if (!tokens.choice) throw bad(`${where}: $choice goes with choose scenes in the states ${CHOICE_STATES.join(', ')}`);
    out.color = '$choice';
  } else if (l.color === '$key') {
    if (!tokens.key || l.zone !== 'keys') throw bad(`${where}: $key goes with zone keys in a scene round`);
    out.color = '$key';
  } else {
    out.color = colorHex(l.color);
    if (!out.color) throw bad(`${where}: color must be a palette name (${Object.keys(PALETTE).join(', ')}), answer.<key> or #rrggbb`);
  }
  if (l.pattern === 'bar') {
    if (l.level === '$value') {
      if (!tokens.value) throw bad(`${where}: level $value goes with adjust scenes`);
    } else if (typeof l.level !== 'number' || !(l.level >= 0 && l.level <= 1)) {
      throw bad(`${where}: bar needs level 0-1${tokens.value ? ' or $value' : ''}`);
    }
    out.level = l.level;
  } else if (l.level !== undefined) {
    throw bad(`${where}: level goes with pattern bar`);
  }
  return out;
}

// ── Scene rounds ───────────────────────────────────────────────────────────
// The gateway fields of round.start with preset scene; fills info.scene and
// info.input (the choose values for the key of input choice).
export function sceneFields(args, info) {
  const scene = args.scene;
  if (!isObj(scene)) throw bad('scene must be an object {inputs, show, value}');
  for (const k of Object.keys(scene)) if (!['inputs', 'show', 'value'].includes(k)) throw bad(`scene: unknown field ${k}`);
  if (!isObj(scene.inputs)) throw bad('scene.inputs must be an object of key to {do, …}');

  const bound = {};
  for (const [key, b] of Object.entries(scene.inputs)) {
    const where = `scene.inputs.${key}`;
    if (!KEYS.includes(key)) throw bad(`scene.inputs: unknown key ${key}; keys are ${KEYS.join(', ')}`);
    if (!isObj(b) || !(b.do in DOS)) throw bad(`${where}: do must be one of ${Object.keys(DOS).join(', ')}`);
    for (const f of Object.keys(b)) if (f !== 'do' && !DOS[b.do].includes(f)) throw bad(`${where}: ${f} does not go with do ${b.do}`);
    if (b.do !== 'none') bound[key] = b;
  }
  const dos = [...new Set(Object.values(bound).map((b) => b.do))];
  if (!dos.length) throw bad('scene.inputs needs at least one key with an input');
  const kind = Object.keys(KINDS).find((k) => KINDS[k].includes(dos[0]));
  if (dos.some((d) => !KINDS[kind].includes(d)))
    throw bad(`scene.inputs mixes ${dos.join(' and ')}; a scene round takes one kind of input: choose (with release), buzz, adjust (with confirm) or action`);
  if (args.firstOnly && kind === 'action') throw bad('firstOnly does not go with action');
  if (args.anonymous && kind !== 'choose' && kind !== 'adjust') throw bad('anonymous only for choose and adjust scenes');
  if (scene.value !== undefined && kind !== 'adjust') throw bad('scene.value goes with adjust');

  const keysOf = (dO) => Object.keys(bound).filter((k) => bound[k].do === dO);
  const white = (keys) => Object.fromEntries(keys.map((k) => [keyToGateway(k), 'white']));
  const fields = {};
  const sceneInfo = { given: copy(scene), kind, values: null, actions: null, bound: Object.keys(bound) };

  if (kind === 'choose') {
    const chooseKeys = keysOf('choose');
    const releaseKeys = keysOf('release');
    if (!chooseKeys.length) throw bad('release goes with choose');
    if (releaseKeys.some((k) => k !== 'center')) throw bad('release goes on the center key');
    if (releaseKeys.length && args.firstOnly) throw bad('release does not go with firstOnly');
    // The answer of a key is its slot (up 1, right 2, down 3, left 4,
    // center 5), as in every choice round: the gateway sums answers 1-5 and
    // the buzzers rate them against `correct` by that slot.
    if (chooseKeys.includes('buzz')) throw bad('choose goes on up, right, down, left or center');
    const values = Object.fromEntries(chooseKeys.map((k) => [k, ANSWER_KEYS.indexOf(k) + 1]));
    fields.type = 'choice';
    fields.keys = white([...chooseKeys, ...releaseKeys]);
    fields.input = { mode: 'pick', values: Object.fromEntries(Object.entries(values).map(([k, v]) => [keyToGateway(k), v])) };
    if (releaseKeys.length) fields.input.release = true;
    sceneInfo.values = values;
    info.input = { values };
  } else if (kind === 'buzz') {
    if (Object.keys(bound).some((k) => k !== 'buzz')) throw bad('buzz goes on the buzz key, alone');
    fields.type = 'race';
    fields.keys = { buzz: 'white' };
  } else if (kind === 'adjust') {
    const adjust = keysOf('adjust');
    const confirm = keysOf('confirm');
    for (const k of adjust) if (bound[k].by !== 1 && bound[k].by !== -1) throw bad(`scene.inputs.${k}: by must be 1 or -1`);
    const up = adjust.filter((k) => bound[k].by === 1);
    const down = adjust.filter((k) => bound[k].by === -1);
    if (adjust.length !== 2 || up.length !== 1 || down.length !== 1) throw bad('adjust takes exactly two keys, one with by 1 and one with by -1');
    if (confirm.length > 1) throw bad('confirm takes one key');
    const { min, max, start } = valueRange(scene.value);
    const steps = max - min + 1;
    const third = Math.floor(steps / 3);
    const redMax = min + Math.max(0, third - 1);
    const input = {
      mode: 'counter',
      up: keyToGateway(up[0]),
      down: keyToGateway(down[0]),
      min,
      max,
      firstUp: start === undefined ? min + Math.floor(steps / 2) : Math.min(max, start + 1),
      firstDown: start === undefined ? min + Math.floor((steps - 1) / 2) : Math.max(min, start - 1),
      repeat: true,
      sendDelayMs: args.firstOnly ? 1000 : 150,
    };
    if (confirm.length) {
      input.confirm = keyToGateway(confirm[0]);
      if (confirm[0] === 'center' && !args.firstOnly) input.release = true;
    }
    Object.assign(fields, { type: 'scale', keys: white([up[0], down[0], ...confirm]), min, max, redMax, greenMin: Math.max(redMax + 1, max - Math.max(0, third - 1)) });
    if (start !== undefined) fields.start = start;
    fields.input = input;
  } else {
    const actions = {};
    for (const k of keysOf('action')) {
      if (typeof bound[k].name !== 'string' || !ACTION_NAME.test(bound[k].name)) throw bad(`scene.inputs.${k}: name must be 1-24 characters of a-z, 0-9, _ and -`);
      actions[k] = bound[k].name;
    }
    fields.type = 'move';
    fields.keys = white(Object.keys(actions));
    fields.input = { mode: 'log', values: Object.fromEntries(Object.keys(actions).map((k) => [keyToGateway(k), LOG_VALUES[k]])) };
    sceneInfo.actions = actions;
  }

  if (scene.show !== undefined) {
    if (!isObj(scene.show) || !Object.keys(scene.show).length) throw bad(`scene.show must be an object of state (${STATES.join(', ')}) to layers`);
    fields.show = {};
    for (const [state, layers] of Object.entries(scene.show)) {
      if (!STATES.includes(state)) throw bad(`scene.show: unknown state ${state}; states are ${STATES.join(', ')}`);
      const tokens = { choice: kind === 'choose' && CHOICE_STATES.includes(state), key: true, value: kind === 'adjust' };
      fields.show[state] = gatewayLayers(layers, `scene.show.${state}`, tokens);
    }
  }
  info.answers = null;
  info.scene = sceneInfo;
  return fields;
}

// scene.value of an adjust scene: the gateway's scale range (0-99, at most
// 24 steps), as in the scale preset.
function valueRange(value) {
  if (!isObj(value)) throw bad('adjust needs scene.value {min, max, start}');
  for (const k of Object.keys(value)) if (!['min', 'max', 'start'].includes(k)) throw bad(`scene.value: unknown field ${k}`);
  const { min, max, start } = value;
  if (!isInt(min) || min < 0 || min > 98) throw bad('scene.value.min must be 0-98');
  if (!isInt(max) || max <= min || max > 99) throw bad('scene.value.max must be above min and at most 99');
  if (max - min + 1 > 24) throw bad('scene.value has at most 24 steps');
  if (start !== undefined && (!isInt(start) || start < min || start > max)) throw bad('scene.value.start must be min-max');
  return { min, max, start };
}

// The preset a scene round works like: choice, buzz, scale or move.
export const sceneWorksLike = (scene) => WORKS_LIKE[scene.kind];

// round.start of a scene: the feature for show, and the line's size with
// the fields it may take later (phase, correct, winner).
export function checkSceneRound(core, cmd, scene) {
  if (cmd.show) needFeature(core, 'scene');
  const later = { phase: 'announced', ...(scene.kind === 'choose' ? { correct: 254 } : {}), ...(scene.kind === 'buzz' ? { winner: 9999, verdict: 'wrong' } : {}) };
  checkLine({ ...cmd, ...later }, 'this scene');
}

// round.set reveal of a scene: a choose value or its key.
export function sceneCorrect(scene, correct) {
  if (scene.kind !== 'choose') throw new ApiError('bad_round', `not for a scene with ${scene.kind}`);
  const values = scene.values;
  if (typeof correct === 'string' && correct in values) return values[correct];
  if (isInt(correct) && Object.values(values).includes(correct)) return correct;
  throw bad(`correct must be a choose value of the scene (${Object.values(values).join(', ')}) or its key (${Object.keys(values).join(', ')})`);
}

// A key line of a scene action round as input action.
export function actionEvent(r, ev, key) {
  return {
    round: r.id,
    player: ev.n,
    ...(ev.anon === true ? { anonymous: true } : {}),
    ...(ev.hidden === true ? { hidden: true } : {}),
    name: r.scene.actions[key] ?? null,
    key,
  };
}

// ── The look at rest and effects ───────────────────────────────────────────
// target: "all" (every player but the lead device), or {players: [n, …]}.
// The gateway form: null, or the list.
export function targets(core, target) {
  if (target === undefined || target === 'all') return null;
  if (!isObj(target) || !Array.isArray(target.players) || !target.players.length || Object.keys(target).length !== 1)
    throw bad('target must be "all" or {"players": [numbers]}');
  const list = target.players;
  if (list.length > MAX_TARGETS) throw bad(`target.players lists at most ${MAX_TARGETS} players; use "all" or several commands`);
  if (new Set(list).size !== list.length) throw bad('target.players lists a player twice');
  for (const n of list) {
    if (!isInt(n)) throw bad('target.players must be numbers');
    if (!core.players.has(n)) throw new ApiError('unknown_player', `no player ${n}`);
  }
  return [...list];
}

export class Scenes {
  constructor(core) {
    this.core = core;
    this.standing = false; // a look was set since the last clear of all
    this.sent = []; // scene lines since the last one for everybody, to send again
  }

  // Keeps the scene lines that make up the looks now: a line for everybody
  // replaces all before it.
  _keep(cmd) {
    if (cmd.targets === null) this.sent = [];
    if (cmd.targets !== null || cmd.show !== null) this.sent.push(cmd);
  }

  // The gateway linked again (a new link hello): a gateway that restarted
  // has forgotten every look, so the bridge sends them again in order.
  async relink() {
    const core = this.core;
    if (!this.sent.length || !core.session || (core.round && core.round.type !== 'idle') || !core.features().includes('scene')) return;
    for (const cmd of this.sent) await core._gw({ ...cmd }).catch(() => {});
  }

  async set({ target, show } = {}) {
    const core = this.core;
    core._needSession();
    const t = targets(core, target);
    const layers = gatewayLayers(show, 'show');
    needFeature(core, 'scene');
    if (core.round && core.round.type !== 'idle') throw new ApiError('bad_phase', 'end the round first (round.start with preset pause)');
    const cmd = { ns: 'game', cmd: 'scene', targets: t, show: layers };
    checkLine(cmd, 'this look');
    await core._gw(cmd);
    this._keep(cmd);
    this.standing = true;
    return this._state(t, copy(show));
  }

  async clear({ target } = {}) {
    const core = this.core;
    core._needSession();
    const t = targets(core, target);
    needFeature(core, 'scene');
    const cmd = { ns: 'game', cmd: 'scene', targets: t, show: null };
    checkLine(cmd, 'this target');
    await core._gw(cmd);
    this._keep(cmd);
    if (t === null) this.standing = false;
    return this._state(t, null);
  }

  async flash({ target, effect, color = 'white', ms = 300 } = {}) {
    const core = this.core;
    core._needSession();
    const t = targets(core, target);
    if (effect !== 'flash') throw bad('effect must be flash');
    const hex = colorHex(color);
    if (!hex) throw bad(`color must be a palette name (${Object.keys(PALETTE).join(', ')}), answer.<key> or #rrggbb`);
    if (!isInt(ms) || ms < 100 || ms > 2000) throw bad('ms must be 100-2000');
    needFeature(core, 'scene');
    const cmd = { ns: 'game', cmd: 'effect', targets: t, effect, color: hex, ms };
    checkLine(cmd, 'this target');
    await core._gw(cmd);
    return {};
  }

  _state(t, show) {
    const data = { players: t ?? 'all', layers: show };
    this.core._event('show.state', data);
    return data;
  }

  // A round other than pause, or the end of the session, ends every look.
  ended() {
    this.sent = [];
    if (!this.standing) return;
    this.standing = false;
    this._state(null, null);
  }
}
