// Buzzer teilen (docs/shared-buzzers.md, src/game/Share.h): several people
// take turns at one buzzer. Each of them is a player: person 1 has the
// buzzer's number, persons 2-4 have the numbers from 501 on.
export const SHARED = ['off', 'ask', 'on'];
export const MAX_PEOPLE = 4;
const PERSON_BASE = 500;
const MAX_DEVICE = Math.floor((999 - PERSON_BASE) / (MAX_PEOPLE - 1));

export const canShare = (n) => n >= 1 && n <= MAX_DEVICE;
export const personNumber = (n, person) => (person <= 1 ? n : PERSON_BASE + (n - 1) * (MAX_PEOPLE - 1) + (person - 1));
// Whether number n belongs to a person 2-4 while buzzers are shared.
export const isPersonNumber = (n) => n > PERSON_BASE;

// The rounds in which every person answers in turn; every other round takes
// the buzzer as one player.
export const perPerson = (type, tilt) => type === 'choice' || type === 'votes' || (type === 'scale' && !tilt);
