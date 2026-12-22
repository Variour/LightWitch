// The virtual buzzer as the one picture of the buzzer (docs/glossary.md,
// Pictures), its LEDs in the colours the simulator reports.
import { buzzerSvg } from './buzzer-picture.js';
import { lookPixels } from '../src/sim/sim-scenes.js';

// Parts of the picture that are keys, by their name in the API.
const KEYS = { up: 'up', right: 'right', down: 'down', left: 'left', enter: 'center', buzz: 'buzz', l1: 'l1', l2: 'l2', r1: 'r1', r2: 'r2' };

/** The API's key name for a part of the picture, null for a part that is no key. */
export const keyOfPart = (part) => (part && Object.hasOwn(KEYS, part) ? KEYS[part] : null);

/**
 * SVG of a buzzer that shows `look` (sim.list); without one every LED is
 * dark. The firmware's own display of an open round reports no LEDs: there
 * the keys of `answers` (round.state) are the ones that count.
 */
export function lookSvg(look, answers = null, height = 170) {
  const px = lookPixels(look ?? {});
  const keys = { buzz: 'on' }; // the big button has no LED
  if (look?.source === 'house' && answers) {
    keys.buzz = 'off';
    if (look.state === 'open') for (const part of Object.keys(KEYS)) if (answers.includes(KEYS[part])) keys[part] = 'on';
  }
  for (const part of ['up', 'right', 'down', 'left', 'enter']) {
    const c = px.keys[KEYS[part]] ?? px.keys[part];
    if (c) keys[part] = c;
  }
  return buzzerSvg({ keys, ring: px.ring, column: px.column, dot: px.dot, height, ids: false }, { sideKeys: ['l1', 'l2', 'r1', 'r2'] });
}
