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

// How a device is held (gateway: lage).
const ORIENTATION = { hochkant: 'upright', quer: 'sideways', 'quer-links': 'sideways-left', liegend: 'flat' };
export const orientationFromGateway = (l) => (ORIENTATION[l] ?? null);

// Round field hold: which orientation the key mapping follows.
const HOLD = { free: 'frei', auto: 'auto', upright: 'hochkant', sideways: 'quer', flat: 'liegend', fixed: 'fest' };
export const HOLDS = Object.keys(HOLD);
export const holdToGateway = (h) => HOLD[h];
