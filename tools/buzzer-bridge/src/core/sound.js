// Sounds on the buzzers with a piezo (docs/buzzer-api/sound.md): a built-in
// sound by name, or up to 16 notes of the game's own. Needs the gateway
// feature "sound"; buzzers without a piezo (every Buzzerboard rev 1) stay
// silent, so a game works the same without sound.
import { ApiError, bad } from './errors.js';
import { checkLine, needFeature, targets } from './scene.js';

// The built-in sounds, in the order of their numbers 1-24 on the radio
// (src/sound/Cues.h). Never reorder, only add at the end.
export const SOUNDS = [
  'lock', 'unlock', 'right', 'wrong', 'winner', 'buzz', 'join', 'leave',
  'start', 'end', 'tick', 'hold', 'done', 'locate', 'beat', 'perfect',
  'good', 'miss', 'hit', 'boom', 'charge', 'fail', 'alarm', 'pop',
];
export const MAX_NOTES = 16;
export const HZ_MIN = 200;
export const HZ_MAX = 12000;
export const NOTE_MS_MAX = 5000;
export const VOLUME_MAX = 10;
const NOTE_FIELDS = ['hz', 'to', 'ms', 'level', 'toLevel', 'noise'];

const isInt = (v) => Number.isInteger(v);
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

// One note of the API in the gateway form (the same fields).
function note(n, i) {
  const where = `notes[${i}]`;
  if (!isObj(n)) throw bad(`${where} must be a note {hz, ms, …}`);
  for (const k of Object.keys(n)) if (!NOTE_FIELDS.includes(k)) throw bad(`${where}: unknown field ${k}`);
  if (!isInt(n.hz) || (n.hz !== 0 && (n.hz < HZ_MIN || n.hz > HZ_MAX))) throw bad(`${where}.hz must be 0 (a rest) or ${HZ_MIN}-${HZ_MAX}`);
  if (!isInt(n.ms) || n.ms < 1 || n.ms > NOTE_MS_MAX) throw bad(`${where}.ms must be 1-${NOTE_MS_MAX}`);
  const out = { hz: n.hz, ms: n.ms };
  if (n.to !== undefined) {
    if (n.hz === 0 || !isInt(n.to) || n.to < HZ_MIN || n.to > HZ_MAX) throw bad(`${where}.to must be ${HZ_MIN}-${HZ_MAX}, and not on a rest`);
    out.to = n.to;
  }
  for (const k of ['level', 'toLevel']) {
    if (n[k] === undefined) continue;
    if (!isInt(n[k]) || n[k] < 0 || n[k] > 100) throw bad(`${where}.${k} must be 0-100`);
    out[k] = n[k];
  }
  if (n.noise !== undefined) {
    if (typeof n.noise !== 'boolean') throw bad(`${where}.noise must be a boolean`);
    if (n.noise) out.noise = true;
  }
  return out;
}

// sound.play: target "all" (every player but the lead device) or
// {players: [n, …]}, and either sound (a name of SOUNDS) or notes.
export async function soundPlay(core, { target, sound, notes } = {}) {
  core._needSession();
  const t = targets(core, target);
  if ((sound === undefined) === (notes === undefined)) throw bad('give either sound or notes');
  const cmd = { ns: 'game', cmd: 'sound', targets: t };
  if (sound !== undefined) {
    if (!SOUNDS.includes(sound)) throw bad(`sound must be one of ${SOUNDS.join(', ')}`);
    cmd.sound = sound;
  } else {
    if (!Array.isArray(notes) || notes.length < 1 || notes.length > MAX_NOTES) throw bad(`notes must list 1-${MAX_NOTES} notes`);
    cmd.notes = notes.map(note);
  }
  needFeature(core, 'sound');
  checkLine(cmd, 'this sound');
  try {
    await core._gw(cmd);
  } catch (e) {
    if (e instanceof ApiError && e.code === 'too_long') throw bad('the targets and notes do not fit one radio frame: fewer notes, or players with lower numbers');
    throw e;
  }
  return { players: t ?? 'all' };
}
