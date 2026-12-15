// Boards and capability words of the buzzer family (LightWitch
// docs/compatibility.md, "Boards" and "Capability words"). The gateway
// reports capabilities as the bit mask `hw`; the API gives them as words.
import { ApiError } from './errors.js';

export const CAP_WORDS = [
  'keys', 'buzz', 'side', 'hall', 'tilt', 'ring', 'column', 'dot',
  'display', 'touch', 'sound', 'battery', 'vibration', 'motor', 'help',
];

export const BOARDS = ['buzzerboard-rev1', 'buzzerboard-rev2', 'hub-c5-lcd35', 'hub-s3-lcd35', 'sim'];

// What a board has without extra equipment (rev 1: side keys only when fitted).
export const BOARD_CAPS = {
  'buzzerboard-rev1': ['keys', 'buzz', 'tilt', 'ring', 'column', 'dot', 'battery', 'help'],
  'buzzerboard-rev2': ['keys', 'buzz', 'side', 'hall', 'tilt', 'ring', 'column', 'dot', 'sound', 'battery', 'help'],
  'hub-c5-lcd35': ['display', 'touch'],
  'hub-s3-lcd35': ['display', 'touch', 'battery'],
  sim: ['keys', 'buzz', 'tilt', 'ring', 'column', 'dot', 'battery', 'help'],
};

// A player without reported capabilities runs firmware before 1.0: it counts
// as a rev 1 buzzer without side keys and without the help key.
export const LEGACY_CAPS = BOARD_CAPS['buzzerboard-rev1'].filter((w) => w !== 'help');

export const capsFromMask = (mask) => CAP_WORDS.filter((_, bit) => (mask >>> bit) & 1);

export const maskFromCaps = (words) => words.reduce((m, w) => {
  const bit = CAP_WORDS.indexOf(w);
  return bit < 0 ? m : (m | (1 << bit)) >>> 0;
}, 0);

// The capabilities a player has, also for a player without them.
export const playerCaps = (p) => p?.caps ?? LEGACY_CAPS;

// Throws `unsupported` when player p lacks one of the words.
export function requireCaps(p, words, what) {
  const have = playerCaps(p);
  const missing = words.filter((w) => !have.includes(w));
  if (missing.length) {
    throw new ApiError('unsupported', `player ${p.number} has no ${missing.join(', ')}${what ? ` for ${what}` : ''}`);
  }
}
