// The devices themselves (device.set, device.do) and the mesh test
// (mesh.test), as the gateway's `game number`, `config`, `fleet` and `mesh`
// lines (docs/usb-link.md). `devices` names the device on the cable
// ("gateway"), every buzzer ("all") or listed buzzers (their MACs). WiFi
// passwords go to the gateway and nowhere else: never into an event, a reply
// or a log. The network key stays at the cable (network.*).
import { ApiError, bad, gatewayError } from './errors.js';
import { ORIENTATIONS } from './names.js';

const isInt = (v) => Number.isInteger(v);
const MAC_RE = /^[0-9a-f]{2}(:[0-9a-f]{2}){5}$/;
const TARGETS = ['store', 'event'];
const ROLES = ['player', 'teacher'];
const SAVES = ['off', 'gentle', 'strong'];
const NAME_RE = /^[a-z0-9]([a-z0-9-]{0,29}[a-z0-9])?$/;
const HEX = /^#[0-9a-fA-F]{6}$/;
const MAX_TARGETS = 32;
const MESH_MODES = ['tree', 'slow', 'off'];
const utf8Length = (s) => new TextEncoder().encode(s).length;
// The fleet op `lage`: the orientation a buzzer counts as standing in, 0 = the rounds decide.
const LAGE_ARG = { upright: 1, sideways: 2, 'sideways-left': 3, flat: 4 };

// What device.set takes for each kind of `devices`, in the order it applies them.
const SET_FIELDS = {
  gateway: ['number', 'wifi', 'name', 'look', 'role', 'side', 'autoUpdate', 'target'],
  all: ['target', 'brightness', 'volume', 'autoUpdate', 'side', 'orientation', 'save', 'anonymous'],
  listed: ['role', 'autoUpdate', 'side', 'orientation', 'save', 'anonymous'],
};
// What device.do takes for each kind of `devices`.
const DO_ACTIONS = {
  gateway: [],
  all: ['update', 'off', 'identify', 'light', 'park', 'reboot', 'info'],
  listed: ['maintenance', 'identify', 'light', 'park', 'reboot', 'info', 'join', 'move', 'forget'],
};

export function request(core, command) {
  return core.link.request(command).catch((err) => {
    throw gatewayError(err);
  });
}

// The gateway must be connected.
export function needGateway(core) {
  if (!core.status().connected) throw new ApiError('gateway', 'the gateway is not connected');
}

// The gateway must name the feature in its hello: the hub's (hub, settings,
// poll, mark).
export function need(core, feature) {
  needGateway(core);
  if (!core.features().includes(feature)) throw new ApiError('unsupported', `the gateway does not support ${feature} (firmware ${core.status().firmware})`);
}

// `devices`: "gateway", "all" or a list of 1-32 MACs. Returns { kind, macs }.
function devicesOf(devices) {
  if (devices === 'gateway' || devices === 'all') return { kind: devices, macs: [] };
  if (!Array.isArray(devices) || devices.length < 1 || devices.length > MAX_TARGETS)
    throw bad(`devices must be "gateway", "all" or a list of 1-${MAX_TARGETS} buzzer addresses`);
  const macs = devices.map((m) => (typeof m === 'string' ? m.toLowerCase() : ''));
  if (!macs.every((m) => MAC_RE.test(m))) throw bad('devices must list addresses like 02:00:00:00:00:11');
  return { kind: 'listed', macs: [...new Set(macs)] };
}

const boolField = (args, k) => {
  if (typeof args[k] !== 'boolean') throw bad(`${k} must be a boolean`);
  return args[k];
};

async function fleet(core, command) {
  needGateway(core);
  await request(core, { ns: 'fleet', ...command });
}

// A device op of the hub's menus (docs/usb-link.md, fleet `op`).
function op(core, macs, name, arg = 0, value = 0) {
  return fleet(core, { cmd: 'op', op: name, arg, ...(value ? { value } : {}), ...(macs.length ? { targets: macs } : {}) });
}

async function config(core, command) {
  needGateway(core);
  return request(core, { ns: 'config', ...command });
}

// device.set: settings of the device on the cable or of buzzers. Answers
// with the fields it applied.
export async function deviceSet(core, args = {}) {
  const { kind, macs } = devicesOf(args.devices);
  const fields = Object.keys(args).filter((k) => k !== 'devices' && args[k] !== undefined);
  const allowed = SET_FIELDS[kind];
  for (const k of fields) if (!allowed.includes(k)) throw bad(`${k} does not go with devices ${kind === 'listed' ? 'as a list' : `"${kind}"`}; it takes ${allowed.join(', ')}`);
  if (!fields.length) throw bad(`device.set needs one of ${allowed.join(', ')}`);
  const out = {};
  for (const k of allowed) {
    if (args[k] === undefined) continue;
    out[k] = await (kind === 'gateway' ? setGateway(core, k, args[k]) : setBuzzers(core, macs, k, args[k], args));
  }
  return out;
}

async function setGateway(core, k, v) {
  switch (k) {
    case 'number': {
      if (v !== null && (!isInt(v) || v < 1 || v > 999)) throw bad('number must be 1-999, or null to clear it');
      const ev = await request(core, { ns: 'game', cmd: 'number', n: v });
      return isInt(ev.n) && ev.n > 0 ? ev.n : null;
    }
    case 'wifi': {
      const { ssid, password } = v ?? {};
      if (typeof ssid !== 'string' || ssid.length === 0 || utf8Length(ssid) > 32) throw bad('wifi.ssid must be 1-32 bytes');
      if (typeof password !== 'string' || (password !== '' && !/^[\x20-\x7e]{8,63}$/.test(password)))
        throw bad('wifi.password must be empty (open network) or 8-63 printable ASCII characters');
      const ev = await config(core, { cmd: 'wifi', networks: [{ ssid, pass: password }] });
      return { count: isInt(ev.count) ? ev.count : null };
    }
    case 'name': {
      if (typeof v !== 'string' || !NAME_RE.test(v)) throw bad('name must be 1-31 of a-z, 0-9 and -, not starting or ending with -');
      const ev = await config(core, { cmd: 'name', name: v });
      return typeof ev.name === 'string' ? ev.name : v;
    }
    case 'look': {
      if (!Array.isArray(v) || (v.length !== 0 && v.length !== 24) || !v.every((c) => HEX.test(c))) throw bad('look must list 24 colours #rrggbb from LED1 on, or none');
      await config(core, { cmd: 'look', leds: v.map((c) => c.toLowerCase()) });
      return v.length ? v.map((c) => c.toLowerCase()) : [];
    }
    case 'role': {
      if (!ROLES.includes(v)) throw bad('role must be player or teacher');
      const ev = await config(core, { cmd: 'role', role: v });
      return typeof ev.role === 'string' ? ev.role : v;
    }
    case 'side':
      if (typeof v !== 'boolean') throw bad('side must be a boolean');
      await config(core, { cmd: 'equip', side: v });
      return v;
    case 'autoUpdate':
      if (typeof v !== 'boolean') throw bad('autoUpdate must be a boolean');
      await config(core, { cmd: 'autoupdate', on: v });
      return v;
    case 'target':
      if (!TARGETS.includes(v)) throw bad('target must be store (80 %) or event (100 %)');
      await config(core, { cmd: 'charge', target: v });
      return v;
    default:
      throw bad(`unknown field ${k}`);
  }
}

// For every buzzer (macs empty) or the listed ones.
async function setBuzzers(core, macs, k, v, args) {
  switch (k) {
    case 'target':
      if (!TARGETS.includes(v)) throw bad('target must be store (80 %) or event (100 %)');
      await fleet(core, { cmd: 'charge', target: v });
      return v;
    case 'brightness':
      if (!isInt(v) || v < 0 || v > 255) throw bad('brightness must be 0-255');
      await fleet(core, { cmd: 'brightness', level: v });
      return v;
    case 'volume':
      if (!isInt(v) || v < 0 || v > 10) throw bad('volume must be 0-10');
      await fleet(core, { cmd: 'volume', level: v });
      return v;
    case 'role':
      if (!ROLES.includes(v)) throw bad('role must be player or teacher');
      await op(core, macs, 'role', v === 'teacher' ? 1 : 0);
      return v;
    case 'autoUpdate':
      await op(core, macs, 'autoupdate', boolField(args, k) ? 1 : 0);
      return v;
    case 'side':
      // Equipment entry 1: side keys fitted (1) or not (0).
      await op(core, macs, 'equip', 1, boolField(args, k) ? 1 : 0);
      return v;
    case 'orientation':
      if (v !== null && !ORIENTATIONS.includes(v)) throw bad(`orientation must be one of ${ORIENTATIONS.join(', ')}, or null for what the rounds ask`);
      await op(core, macs, 'lage', v === null ? 0 : LAGE_ARG[v]);
      return v;
    case 'save':
      if (!SAVES.includes(v)) throw bad(`save must be one of ${SAVES.join(', ')}`);
      await op(core, macs, 'save', SAVES.indexOf(v));
      return v;
    case 'anonymous':
      // Only towards more protection: a buzzer that plays anonymously stays so.
      if (v !== true) throw bad('anonymous can only be true');
      await op(core, macs, 'anonymous');
      return true;
    default:
      throw bad(`unknown field ${k}`);
  }
}

// device.do: something buzzers do once. Answers once the gateway has the
// command; the buzzers' answers come as device.changed.
export async function deviceDo(core, args = {}) {
  const { kind, macs } = devicesOf(args.devices);
  const { action } = args;
  const actions = DO_ACTIONS[kind];
  if (!actions.includes(action)) throw bad(kind === 'gateway' ? 'device.do takes buzzers: "all" or a list' : `action must be one of ${actions.join(', ')} for devices ${kind === 'listed' ? 'as a list' : '"all"'}`);
  const extra = Object.keys(args).filter((k) => k !== 'devices' && k !== 'action');
  const takes = { update: ['pr'], identify: ['seconds'], light: ['on'], park: ['on'] }[action] ?? [];
  for (const k of extra) if (!takes.includes(k)) throw bad(`${k} does not go with ${action}`);
  switch (action) {
    case 'update': {
      const { pr } = args;
      if (pr !== undefined && (!isInt(pr) || pr < 1 || pr > 65535)) throw bad('pr must be 1-65535');
      await fleet(core, pr === undefined ? { cmd: 'update', source: 'release' } : { cmd: 'update', source: 'pr', pr });
      break;
    }
    case 'off':
      await fleet(core, { cmd: 'off' });
      break;
    case 'maintenance':
      if (macs.length !== 1) throw bad('maintenance goes to one buzzer');
      await fleet(core, { cmd: 'ap', mac: macs[0] });
      break;
    case 'identify': {
      const seconds = args.seconds ?? 10;
      if (!isInt(seconds) || seconds < 0 || seconds > 255) throw bad('seconds must be 0-255 (0 stops)');
      await op(core, macs, 'identify', seconds);
      break;
    }
    case 'light':
      await op(core, macs, 'light', boolField(args, 'on') ? 1 : 0);
      break;
    case 'park':
      await op(core, macs, 'park', boolField(args, 'on') ? 1 : 0);
      break;
    case 'join':
    case 'move':
      core._needSession();
      await op(core, macs, action);
      break;
    default:
      await op(core, macs, action);
  }
  return {};
}

// The stored settings of the device on the cable (state.get with gateway).
export async function gatewayConfig(core) {
  const ev = await config(core, { cmd: 'get' });
  const text = (v) => (typeof v === 'string' && v !== '' ? v : null);
  return {
    number: isInt(ev.number) && ev.number > 0 ? ev.number : null,
    wifiCount: isInt(ev.wifiCount) ? ev.wifiCount : null,
    target: text(ev.target),
    name: text(ev.name),
    look: typeof ev.look === 'boolean' ? ev.look : null,
    role: text(ev.role),
    side: typeof ev.side === 'boolean' ? ev.side : null,
    autoUpdate: typeof ev.autoUpdate === 'boolean' ? ev.autoUpdate : null,
  };
}

// mesh.test: every device in reach shows its place in the mesh on its LEDs
// for `seconds`; the gateway's table of the devices comes as device.changed.
export async function meshTest(core, { mode = 'tree', seconds = 300 } = {}) {
  if (!MESH_MODES.includes(mode)) throw bad(`mode must be one of ${MESH_MODES.join(', ')}`);
  if (mode !== 'off' && (!isInt(seconds) || seconds < 10 || seconds > 3600)) throw bad('seconds must be 10-3600');
  needGateway(core);
  const ev = await request(core, { ns: 'mesh', cmd: 'test', mode, ...(mode !== 'off' ? { s: seconds } : {}) });
  return { mode: ev.mode ?? mode, seconds: isInt(ev.s) ? ev.s : 0 };
}

// The gateway's mesh status (state.get with gateway).
export async function meshStatus(core) {
  needGateway(core);
  const ev = await request(core, { ns: 'mesh', cmd: 'status' });
  const rest = { ...ev };
  for (const k of ['ns', 'ev', 'id', 'neighbors']) delete rest[k];
  const near = Array.isArray(ev.neighbors) ? ev.neighbors.map(({ mac, n, ...x }) => ({ buzzer: mac, number: isInt(n) ? n : null, ...x })) : [];
  return { ...rest, neighbors: near };
}
