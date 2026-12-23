// Names of the public API and their counterparts in the gateway protocol.

// Answers 1-5 sit on the cross: 1 up, 2 right, 3 down, 4 left, 5 center.
export const ANSWER_KEYS = ['up', 'right', 'down', 'left', 'center'];
export const DIRECTIONS = ['up', 'right', 'down', 'left'];
export const KEYS = ['buzz', 'up', 'right', 'down', 'left', 'center'];
// Every key a board may have: KEYS and the trigger keys of boards that have
// them (direct mode, sim.key).
export const ALL_KEYS = [...KEYS, 'l1', 'l2', 'r1', 'r2'];

const KEY_TO_GATEWAY = { buzz: 'buzz', up: 'up', right: 'right', down: 'down', left: 'left', center: 'enter', l1: 'l1', l2: 'l2', r1: 'r1', r2: 'r2' };
const KEY_FROM_GATEWAY = Object.fromEntries(Object.entries(KEY_TO_GATEWAY).map(([a, g]) => [g, a]));

export const keyToGateway = (k) => KEY_TO_GATEWAY[k];
export const keyFromGateway = (k) => KEY_FROM_GATEWAY[k] ?? k;

// How a device is held (gateway: lage), and its key mapping (gateway: belegung).
const ORIENTATION = { hochkant: 'upright', quer: 'sideways', 'quer-links': 'sideways-left', liegend: 'flat' };
const ORIENTATION_TO_GATEWAY = Object.fromEntries(Object.entries(ORIENTATION).map(([g, a]) => [a, g]));
export const ORIENTATIONS = Object.values(ORIENTATION);
export const orientationFromGateway = (l) => (ORIENTATION[l] ?? null);
export const orientationToGateway = (o) => ORIENTATION_TO_GATEWAY[o];

// What a device does while nobody presses a key: its rest state
// (provisional, LightWitch #601).
export const REST_STATES = ['still', 'restless', 'held', 'carried', 'face-down'];
export const restFromGateway = (r) => (REST_STATES.includes(r) ? r : null);

// Round field hold: which orientation the key mapping follows. choose offers
// a new orientation (the center key takes it); upright, sideways and flat set
// it for everyone at once.
const HOLD = { free: 'frei', choose: 'waehlen', auto: 'auto', upright: 'hochkant', sideways: 'quer', flat: 'liegend', fixed: 'fest' };
export const HOLDS = Object.keys(HOLD);
export const holdToGateway = (h) => HOLD[h];
const HOLD_FROM_GATEWAY = Object.fromEntries(Object.entries(HOLD).map(([a, g]) => [g, a]));
export const holdFromGateway = (h) => HOLD_FROM_GATEWAY[h] ?? null;
// The orientations that meet a hold without allow.
export const HOLD_MEETS = { upright: ['upright'], sideways: ['sideways', 'sideways-left'], flat: ['flat'] };

// The colour mark of a player in a move round (gateway field mark): one
// colour, or two that the buzzer's ring shows in opposite quarters.
export const MARK_COLORS = ['red', 'green', 'yellow', 'blue', 'magenta', 'cyan'];
export const markOf = (m) =>
  Array.isArray(m) && (m.length === 1 || (m.length === 2 && m[0] !== m[1])) && m.every((c) => MARK_COLORS.includes(c)) ? [...m] : null;
