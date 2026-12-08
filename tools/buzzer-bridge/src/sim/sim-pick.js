// Pick rounds and avatars of the simulated gateway (docs/usb-link.md, "Pick
// rounds and avatars"): `game round` type pick with count and cols, the
// lines `game avatar` and `game looks`, `pick` events, and the avatar in
// `device` lines. Like the firmware (Bridge::_placeFrame, _pickKey): each
// device has a frame on the grid, the directions move it and stop at the
// edges, Enter takes the avatar under it unless another device has it.
// Avatars belong to numbers, move with a renumbering and end with the
// release or the session; looks stay until the simulator restarts.

export const PICK_CAPS = ['avatar'];
export const MAX_AVATAR = 250;
const MAX_COUNT = 100;
const MAX_COLS = 20;
const LOOKS_PER_LINE = 6;
export const LOOK_PATTERNS = ['none', 'breathe', 'wave', 'sparkle', 'flicker', 'hop', 'beat', 'shimmer', 'dash'];
export const LOOK_TEMPOS = ['slow', 'medium', 'fast'];
const HEX = /^#[0-9a-fA-F]{6}$/;

const isInt = (v) => Number.isInteger(v);

// The pick fields of a `game round`: [field, message] or null; sets
// c.pick = { count, cols } for type pick.
export function pickError(c) {
  if (c.type !== 'pick') {
    for (const f of ['count', 'cols']) if (c[f] !== undefined) return [f, 'only for pick'];
    return null;
  }
  if (c.keys !== undefined) return ['keys', 'omit keys for pick'];
  if (c.input !== undefined) return ['input', 'omit input for pick'];
  if (c.anonymous !== undefined) return ['anonymous', 'only for scale, choice and move'];
  if (!isInt(c.count) || c.count < 1 || c.count > MAX_COUNT) return ['count', 'count must be 1-100'];
  if (!isInt(c.cols) || c.cols < 1 || c.cols > MAX_COLS) return ['cols', 'cols must be 1-20'];
  return null;
}

// The keys a pick round lights: the four directions and Enter.
export const PICK_KEYS = { up: 'white', right: 'white', down: 'white', left: 'white', enter: 'white' };

const holder = (gw, a) => {
  for (const [n, v] of gw.avatars) if (v === a) return n;
  return 0;
};

// A new pick round, or a device that joins one: its frame starts on its own
// avatar, else on the first one that no device has and no other frame
// stands on, else on the first one nobody has.
export function placeFrame(gw, d) {
  const r = gw.round;
  const own = gw.avatars.get(d.n) ?? 0;
  let at = own >= 1 && own <= r.pick.count ? own : 0;
  const frames = new Set(gw.devices.filter((x) => x !== d && x.admitted && x.at).map((x) => x.at));
  for (let a = 1; a <= r.pick.count && !at; a++) if (!holder(gw, a) && !frames.has(a)) at = a;
  for (let a = 1; a <= r.pick.count && !at; a++) if (!holder(gw, a)) at = a;
  d.at = at || 1;
  pickLine(gw, d);
}

export function startPick(gw) {
  for (const d of gw.devices) d.at = 0;
  for (const d of gw.devices) if (d.admitted) placeFrame(gw, d);
}

// A press in an open pick round.
export function pickKey(gw, d, r, key) {
  if (!d.at) placeFrame(gw, d);
  const { count, cols } = r.pick;
  let i = d.at - 1;
  if (key === 'enter') {
    if (holder(gw, d.at)) return;
    gw.avatars.set(d.n, d.at);
    pickLine(gw, d);
    gw._deviceLine(d);
    return;
  }
  if (key === 'up' && i >= cols) i -= cols;
  else if (key === 'down' && i + cols < count) i += cols;
  else if (key === 'left' && i % cols) i--;
  else if (key === 'right' && i % cols < cols - 1 && i + 1 < count) i++;
  if (i + 1 === d.at) return;
  d.at = i + 1;
  pickLine(gw, d);
}

export function pickLine(gw, d) {
  const mark = gw._markOf(d);
  gw._out({ ns: 'game', ev: 'pick', n: d.n, round: gw.round.id, at: d.at, avatar: gw.avatars.get(d.n) ?? 0, ...(mark ? { mark } : {}) });
}

// `game avatar`: the avatar of number n, 0 takes it away.
export function cmdAvatar(gw, c) {
  if (!gw.session || gw.session.ending) return gw._error(c, 'no_session', 'no active session');
  if (!isInt(c.n) || c.n < 1 || c.n > 999) return gw._error(c, 'bad_field', 'n must be 1-999', 'n');
  if (!isInt(c.avatar) || c.avatar < 0 || c.avatar > MAX_AVATAR) return gw._error(c, 'bad_field', 'avatar must be 0-250', 'avatar');
  const h = c.avatar ? holder(gw, c.avatar) : 0;
  if (h && h !== c.n) return gw._error(c, 'bad_field', 'another device has this avatar', 'avatar');
  const was = gw.avatars.get(c.n) ?? 0;
  if (c.avatar) gw.avatars.set(c.n, c.avatar);
  else gw.avatars.delete(c.n);
  gw._reply(c, 'avatar', { n: c.n, avatar: c.avatar });
  const d = gw._dev(c.n);
  if (d && was !== c.avatar) {
    gw._deviceLine(d);
    if (gw.round?.type === 'pick' && d.at) pickLine(gw, d);
  }
}

// `game looks`: the looks of the avatars first, first + 1, …; null drops one.
export function cmdLooks(gw, c) {
  if (!isInt(c.first) || c.first < 1 || c.first > MAX_AVATAR) return gw._error(c, 'bad_field', 'first must be 1-250', 'first');
  if (!Array.isArray(c.looks) || c.looks.length < 1 || c.looks.length > LOOKS_PER_LINE) return gw._error(c, 'bad_field', 'at most 6 looks per line', 'looks');
  if (c.first + c.looks.length - 1 > MAX_AVATAR) return gw._error(c, 'bad_field', 'looks end at avatar 250', 'looks');
  for (const l of c.looks) {
    if (l === null) continue;
    if (typeof l !== 'object' || !HEX.test(l.a) || !HEX.test(l.b)) return gw._error(c, 'bad_field', 'a look has colours a and b as #rrggbb', 'looks');
    if (!LOOK_PATTERNS.includes(l.pattern)) return gw._error(c, 'bad_field', `pattern must be one of ${LOOK_PATTERNS.join(', ')}`, 'looks');
    if (l.tempo !== undefined && !LOOK_TEMPOS.includes(l.tempo)) return gw._error(c, 'bad_field', 'tempo must be slow, medium or fast', 'looks');
  }
  c.looks.forEach((l, i) => {
    if (l === null) gw.looks.delete(c.first + i);
    else gw.looks.set(c.first + i, { a: l.a.toLowerCase(), b: l.b.toLowerCase(), pattern: l.pattern, tempo: l.tempo ?? 'medium' });
  });
  gw._reply(c, 'looks', { first: c.first, count: c.looks.length });
}

// A device took number to from number from (admit of a known device).
export function moveAvatar(gw, from, to) {
  if (!from || from === to || !gw.avatars.has(from)) return;
  gw.avatars.set(to, gw.avatars.get(from));
  gw.avatars.delete(from);
}

// What a virtual buzzer shows of its avatar: in a pick round the avatar
// under its frame, else its own; with that avatar's look.
export function avatarView(gw, d) {
  const own = d.admitted ? gw.avatars.get(d.n) ?? null : null;
  const at = gw.round?.type === 'pick' && d.admitted && d.at ? d.at : null;
  const shown = at ?? own;
  return { avatar: own, at, avatarLook: shown ? gw.looks.get(shown) ?? null : null };
}
