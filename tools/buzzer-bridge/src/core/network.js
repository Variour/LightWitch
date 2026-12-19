// The network key of the buzzers (network.*), as the gateway's `core`
// lines (docs/usb-link.md, docs/protocol.md "Security"). The key itself
// never leaves the gateway: no reply and no event carries it.
import { bad } from './errors.js';
import { needGateway, request } from './fleet.js';

const isInt = (v) => Number.isInteger(v);
const num = (v) => (isInt(v) ? v : null);
const text = (v) => (typeof v === 'string' && v !== '' ? v : null);
const DIRS = ['up', 'right', 'down', 'left'];

async function core(c, command) {
  needGateway(c);
  return request(c, { ns: 'core', ...command });
}

// The gateway's network and the devices near it that have no key yet. The
// gateway sends one `keyless` line per device ahead of its reply.
export async function networkStatus(c) {
  needGateway(c);
  const seen = new Map();
  const off = c.link.on('event', (ev) => {
    if (ev.ns === 'core' && ev.ev === 'keyless' && ev.id === undefined) seen.set(ev.mac, ev);
  });
  let ev;
  try {
    ev = await request(c, { ns: 'core', cmd: 'status' });
  } finally {
    off();
  }
  const s = ev.stats ?? {};
  return {
    keyed: ev.keyed === true,
    network: text(ev.net),
    otherNetwork: ev.otherNet === true,
    offering: ev.offering === true,
    stats: {
      sent: num(s.sent),
      taken: num(s.taken),
      otherNetwork: num(s.otherNet),
      failed: num(s.check),
      repeated: num(s.replay),
      refused: num(s.refused),
    },
    keyless: [...seen.values()].map((k) => ({
      buzzer: text(k.mac),
      name: text(k.name),
      board: text(k.board),
      version: text(k.version),
      rssi: num(k.rssi),
      age: num(k.age),
    })),
  };
}

// For 10 s every device without a key in radio range takes the gateway's
// key; a gateway without one creates it first.
export async function networkOffer(c) {
  const ev = await core(c, { cmd: 'offer' });
  return { created: ev.created === true, network: text(ev.net), seconds: num(ev.s) };
}

// Pairing a later device at the gateway: on starts the search, off ends it.
export async function networkPair(c, { on } = {}) {
  if (typeof on !== 'boolean') throw bad('on must be true or false');
  return networkPairOf(await core(c, { cmd: 'pair', on }));
}

// The gateway's core `pair` line as the reply and the event network.pair.
export function networkPairOf(ev) {
  return {
    phase: text(ev.phase),
    buzzer: text(ev.mac),
    name: text(ev.name),
    directions: Array.isArray(ev.dirs) ? ev.dirs.filter((d) => DIRS.includes(d)) : null,
  };
}
