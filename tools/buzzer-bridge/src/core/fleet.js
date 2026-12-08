// The device on the USB cable (gateway.*) and the fleet commands to every
// buzzer outside a game session (fleet.*), as the gateway's `game number`,
// `config` and `fleet` lines (docs/usb-link.md). WiFi passwords go to the
// gateway and nowhere else: never into an event, a reply or a log.
import { ApiError, bad, gatewayError } from './errors.js';

const isInt = (v) => Number.isInteger(v);
const MAC_RE = /^[0-9a-f]{2}(:[0-9a-f]{2}){5}$/;
const TARGETS = ['store', 'event'];
const utf8Length = (s) => new TextEncoder().encode(s).length;

export function request(core, command) {
  return core.link.request(command).catch((err) => {
    throw gatewayError(err);
  });
}

// The gateway must name the feature in its hello.
export function need(core, feature) {
  const g = core.status();
  if (!g.connected) throw new ApiError('gateway', 'the gateway is not connected');
  if (!g.features.includes(feature)) throw new ApiError('unsupported', `the gateway does not support ${feature} (firmware ${g.firmware})`);
}

// Without `number` reads the stored number of the device on the cable,
// null clears it, 1-999 sets it.
export async function gatewayNumber(core, { number } = {}) {
  const command = { ns: 'game', cmd: 'number' };
  if (number !== undefined) {
    if (number !== null && (!isInt(number) || number < 1 || number > 999)) throw bad('number must be 1-999, or null to clear it');
    command.n = number;
  }
  const ev = await request(core, command);
  return { number: isInt(ev.n) && ev.n > 0 ? ev.n : null };
}

// Stores one WiFi network on the device on the cable.
export async function gatewayWifi(core, { ssid, password } = {}) {
  if (typeof ssid !== 'string' || ssid.length === 0 || utf8Length(ssid) > 32) throw bad('ssid must be 1-32 bytes');
  if (typeof password !== 'string' || (password !== '' && !/^[\x20-\x7e]{8,63}$/.test(password)))
    throw bad('password must be empty (open network) or 8-63 printable ASCII characters');
  need(core, 'config');
  const ev = await request(core, { ns: 'config', cmd: 'wifi', networks: [{ ssid, pass: password }] });
  return { count: isInt(ev.count) ? ev.count : null };
}

export async function gatewayConfig(core) {
  need(core, 'config');
  const ev = await request(core, { ns: 'config', cmd: 'get' });
  const text = (v) => (typeof v === 'string' && v !== '' ? v : null);
  return {
    firmware: text(ev.fw),
    number: isInt(ev.number) && ev.number > 0 ? ev.number : null,
    wifiCount: isInt(ev.wifiCount) ? ev.wifiCount : null,
    target: text(ev.target),
    name: text(ev.name),
    role: text(ev.role),
  };
}

async function fleet(core, command) {
  need(core, 'fleet');
  await request(core, { ns: 'fleet', ...command });
  return {};
}

// Every buzzer installs the newest release, or the build of PR `pr`.
export function fleetUpdate(core, { pr } = {}) {
  if (pr !== undefined && (!isInt(pr) || pr < 1 || pr > 65535)) throw bad('pr must be 1-65535');
  return fleet(core, pr === undefined ? { cmd: 'update', source: 'release' } : { cmd: 'update', source: 'pr', pr });
}

export function fleetCharge(core, { target } = {}) {
  if (!TARGETS.includes(target)) throw bad('target must be store (80 %) or event (100 %)');
  return fleet(core, { cmd: 'charge', target });
}

export function fleetOff(core) {
  return fleet(core, { cmd: 'off' });
}

// That buzzer opens its maintenance WiFi for 10 minutes.
export function fleetMaintenance(core, { buzzer } = {}) {
  const mac = typeof buzzer === 'string' ? buzzer.toLowerCase() : '';
  if (!MAC_RE.test(mac)) throw bad('buzzer must be an address like 02:00:00:00:00:11');
  return fleet(core, { cmd: 'ap', mac });
}

// Brightness 0-255 of every buzzer, also during a session.
export async function fleetBrightness(core, { level } = {}) {
  if (!isInt(level) || level < 0 || level > 255) throw bad('level must be 0-255');
  await fleet(core, { cmd: 'brightness', level });
  return { level };
}

// Volume 0-10 of every buzzer with a piezo (0 = silent), also during a
// session; buzzers without one ignore it. Needs the gateway feature "sound".
export async function fleetVolume(core, { level } = {}) {
  if (!isInt(level) || level < 0 || level > 10) throw bad('level must be 0-10');
  need(core, 'sound');
  await fleet(core, { cmd: 'volume', level });
  return { level };
}

// The gateway's fleet `status` line as the event fleet.status.
export function fleetStatus(ev) {
  const num = (v) => (isInt(v) ? v : null);
  const text = (v) => (typeof v === 'string' && v !== '' ? v : null);
  const flag = (v) => (typeof v === 'boolean' ? v : null);
  return {
    buzzer: ev.mac,
    number: num(ev.n),
    state: text(ev.state),
    battery: num(ev.bat),
    voltage: num(ev.vbat),
    charging: text(ev.chg),
    target: text(ev.target),
    usb: flag(ev.usb),
    wifi: flag(ev.wifi),
    firmware: text(ev.fw),
    update: text(ev.upd),
    progress: num(ev.pct),
    updateError: text(ev.updErr),
    error: num(ev.err),
    rssi: num(ev.rssi),
    age: num(ev.age),
  };
}
