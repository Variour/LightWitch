// Buzzer teilen in the simulator (docs/shared-buzzers.md, src/game/Share.h):
// `game share`, the number of people set at the buzzer, and the turns of a
// choice, votes or scale round at a shared buzzer.
//
// A buzzer's people are its seats: seat 0 is the buzzer itself, each other
// one an object with an answer of its own that takes everything else from
// the buzzer.
import { canShare, MAX_PEOPLE, perPerson, personNumber, SHARED } from '../core/share.js';

const PASS_MS = 1200; // an answer shows this long, then the next person is on (kSharePassMs)
const SCALE_MS = 5000; // a scale without a confirm key rests this long (kShareScaleMs)
const FORGET_MS = 10000; // a buzzer forgets its people this long after the option went off

export function cmdShare(sim, c) {
  if (!SHARED.includes(c.mode)) return sim._error(c, 'bad_field', 'mode must be off, on or ask', 'mode');
  if (!sim.session || sim.session.ending) return sim._error(c, 'no_session', 'no active session');
  if (c.mode !== 'off' && sim.devices.some((d) => d.admitted && d.n > 500)) return sim._error(c, 'bad_field', "a buzzer has a number above 500, those are the persons'", 'mode');
  setShare(sim, c.mode, c);
}

// The option goes to mode: by a command, at the hub (cmd null), or by the
// first round after asking.
export function setShare(sim, mode, cmd = null) {
  const changed = mode !== sim.share;
  if (changed) {
    const now = sim._now();
    if (mode === 'off') sim.shareOffAt = now;
    else if (sim.share === 'off' && sim.shareOffAt !== null && now - sim.shareOffAt >= FORGET_MS) for (const d of sim.devices) setPeople(sim, d, 1);
    sim.share = mode;
  }
  if (changed || cmd) shareLine(sim, cmd ?? { ns: 'game' });
  if (changed) for (const d of sim.devices) if (d.admitted) sim._deviceLine(d);
}

export function shareLine(sim, cmd) {
  sim._reply(cmd, 'share', { mode: sim.share });
}

export const peopleOf = (sim, d) => (sim.share !== 'off' && !d.lead && canShare(d.n) ? d.people : 1);

// The people who answer round r at buzzer d, one after the other.
export function seatsOf(sim, d, r = sim.round) {
  return r && perPerson(r.type, r.tilt) ? d.seats.slice(0, peopleOf(sim, d)) : [d];
}

// Whose turn it is at buzzer d.
export const front = (sim, d) => seatsOf(sim, d)[d.seat] ?? d;

// Up and Down between rounds, while the option asks.
export function peopleKey(sim, d, key) {
  if (sim.share !== 'ask' || !canShare(d.n) || (key !== 'up' && key !== 'down')) return false;
  setPeople(sim, d, Math.min(MAX_PEOPLE, Math.max(1, d.people + (key === 'up' ? 1 : -1))));
  sim._deviceLine(d);
  return true;
}

function setPeople(sim, d, people) {
  d.people = people;
  for (let k = d.seats.length + 1; k <= people; k++) {
    const p = Object.create(d, { n: { get: () => (d.n ? personNumber(d.n, k) : 0) } });
    sim._clearValue(p);
    d.seats.push(p);
  }
  resetSeats(sim, d);
}

// A new round, or another number of people: person 1 begins.
export function resetSeats(sim, d) {
  d.seats.forEach((p) => p !== d && sim._clearValue(p));
  d.seat = 0;
  d.lastSeat = null;
  d.passing = null;
}

const given = (p) => p.hasValue && p.value !== null;
const confirms = (r) => (r.input ? !!r.input.confirm : r.confirm);
const steps = (r) => r.type === 'scale' && (!r.input || r.input.mode === 'counter');

// A key at a shared buzzer in an open round.
export function shareKey(sim, d, r, key) {
  const seats = seatsOf(sim, d, r);
  if (key === 'buzz' && !('buzz' in r.keys)) return passKey(sim, d, r, seats);
  const p = seats[d.seat];
  if (key === 'enter' && takeBack(sim, d, r, seats)) return;
  // The answer in front is complete; a second press counts for nobody.
  if (d.passing || (given(p) && d.lastSeat === d.seat)) return;
  sim._answer(p, r, key);
  answered(sim, d, r, d.seat);
}

// After a key of the person at seat i: with the answer complete the next one
// is on. A scale without a confirm key counts as set once it rests.
export function answered(sim, d, r, i) {
  const p = d.seats[i];
  if (!given(p)) return;
  if (steps(r) && !confirms(r)) {
    const { vseq } = p;
    sim._later(() => sim.round === r && p.vseq === vseq && d.seat === i && d.lastSeat !== i && done(sim, d, r, i), SCALE_MS);
    return;
  }
  if (r.type === 'votes' && p.value.reduce((a, b) => a + b, 0) < r.votes) return;
  done(sim, d, r, i);
}

function done(sim, d, r, i) {
  d.seat = i;
  d.lastSeat = i;
  const turn = (d.passing = {});
  sim._later(() => {
    if (d.passing !== turn) return;
    d.passing = null;
    d.seat = nextSeat(sim, d, r) ?? d.seat;
  }, PASS_MS);
}

// The next person without an answer, null: nobody.
function nextSeat(sim, d, r) {
  const seats = seatsOf(sim, d, r);
  for (let k = 1; k < seats.length; k++) {
    const i = (d.seat + k) % seats.length;
    if (!given(seats[i])) return i;
  }
  return null;
}

// The big button: done, or not here, the next person. With every answer in it
// goes round the persons of a visible round.
function passKey(sim, d, r, seats) {
  const p = seats[d.seat];
  if (confirms(r) && p.pending !== null) sim._report(p, r, p.pending);
  if (given(p)) d.lastSeat = d.seat;
  d.passing = null;
  const next = nextSeat(sim, d, r);
  if (next !== null) d.seat = next;
  else if (given(p) && !r.anonymous) d.seat = (d.seat + 1) % seats.length;
}

// The centre key takes the last answer back: of the person in front, else of
// the one before. False when the key confirms a value or none is given.
function takeBack(sim, d, r, seats) {
  if (r.firstOnly || (r.input && !r.input.release && r.input.mode !== 'counter')) return false;
  if (r.type === 'choice' && !r.input && 'enter' in r.keys) return false;
  if (seats[d.seat].pending !== null) return false;
  const i = given(seats[d.seat]) ? d.seat : d.lastSeat;
  if (i === null || !seats[i] || !given(seats[i])) return false;
  d.passing = null;
  d.lastSeat = null;
  d.seat = i;
  sim._report(seats[i], r, null);
  return true;
}
