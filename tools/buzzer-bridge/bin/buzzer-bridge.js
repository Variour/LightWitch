#!/usr/bin/env node
// Buzzer bridge: the Buzzer API v1 on this computer, in front of a gateway on
// USB or the simulator. docs/buzzer-api/ describes the API.
import { parseArgs } from 'node:util';
import { readFileSync } from 'node:fs';
import { createBridge } from '../src/core/index.js';
import { DiagnoseFile } from '../src/node/diagnose-file.js';
import { createServer } from '../src/node/server.js';

const pkg = JSON.parse(readFileSync(new URL('../package.json', import.meta.url), 'utf8'));
const { values: opt } = parseArgs({
  options: {
    simulate: { type: 'string' },
    named: { type: 'string', default: '0.5' },
    port: { type: 'string' },
    listen: { type: 'string', default: '127.0.0.1:8737' },
    token: { type: 'string' },
    'allow-origin': { type: 'string', multiple: true, default: [] },
    channel: { type: 'string' },
    diagnose: { type: 'string' },
    help: { type: 'boolean', short: 'h' },
  },
});

if (opt.help) {
  console.log(`buzzer-bridge ${pkg.version}

  --simulate N        no hardware: a simulated gateway with N buzzers
  --named SHARE       share of simulated players who play visibly; the others chose anonymous (0-1, default 0.5)
  --port PATH         serial port of the gateway (default: the only Espressif port)
  --listen HOST:PORT  where the API listens (default 127.0.0.1:8737)
  --token TOKEN       require this token (needed for a HOST other than 127.0.0.1)
  --allow-origin URL  a web page origin that may use the API (repeatable, * for any)
  --channel N         radio channel for new sessions (1-13, default 6)
  --diagnose DIR      write a diagnostic file of this run into DIR (devices by number, no names, no answers)`);
  process.exit(0);
}

const [host, portText] = opt.listen.includes(':') ? opt.listen.split(/:(?=\d+$)/) : ['127.0.0.1', opt.listen];
let transport = null;
if (opt.simulate === undefined) {
  const { SerialTransport } = await import('../src/node/serial.js');
  transport = new SerialTransport({ path: opt.port ?? null });
}
let diagnose = null;
if (opt.diagnose !== undefined) {
  try {
    diagnose = new DiagnoseFile(opt.diagnose, { onError: (err) => console.error(`diagnostic file: stopped writing, ${err.message}`) });
  } catch (err) {
    console.error(`diagnostic file: ${err.message}`);
    process.exit(1);
  }
  console.log(`diagnostic file: ${diagnose.path}`);
}
const bridge = createBridge({
  transport,
  simulate: opt.simulate === undefined ? 0 : Number(opt.simulate),
  named: Number(opt.named),
  version: pkg.version,
  diagnose,
});
if (opt.channel) bridge.core.defaultChannel = Number(opt.channel);
bridge.link.on('status', (text) => console.log(`gateway: ${text}`));
bridge.link.on('hello', (h) => console.log(`gateway: linked, firmware ${h.fw}`));

const srv = createServer(bridge, { host, port: Number(portText), token: opt.token ?? null, allowOrigins: opt['allow-origin'] });
const addr = await srv.listen();
bridge.start();
const base = `${host.includes(':') ? `[${host}]` : host}:${addr.port}`;
console.log(`Buzzer API v1 on ws://${base}/v1 and http://${base}/v1/cmd/<name>`);
console.log(`Playground: http://${base}/`);

let stopping = false;
const shutdown = async () => {
  if (stopping) return;
  stopping = true;
  await bridge.stop();
  await srv.close();
  process.exit(0);
};
process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
// Closing the terminal window: end the link with `link bye` as well, so the
// hub shows at once that the laptop left.
process.on('SIGHUP', shutdown);
