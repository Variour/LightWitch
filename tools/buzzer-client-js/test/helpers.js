// Runs the real bridge (tools/buzzer-bridge) with the simulator as a child
// process. Run `npm ci` in tools/buzzer-bridge once: the bridge needs ws.
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { connect } from '../src/index.js';

const BRIDGE = fileURLToPath(new URL('../../buzzer-bridge/bin/buzzer-bridge.js', import.meta.url));
const requireFromBridge = createRequire(new URL('../../buzzer-bridge/package.json', import.meta.url));

const children = new Set();
process.on('exit', () => {
  for (const child of children) child.kill('SIGKILL');
});

/** The WebSocket class of the ws package (what Node 20 needs). */
export const WsWebSocket = requireFromBridge('ws').WebSocket;

/**
 * Starts the bridge on a free port with the given extra flags and waits until
 * it serves the API and is linked to the simulated gateway.
 * @returns {Promise<{url: string, stop: () => Promise<void>}>}
 */
export function startBridge(...flags) {
  const child = spawn(process.execPath, [BRIDGE, '--listen', '127.0.0.1:0', ...flags], { stdio: ['ignore', 'pipe', 'pipe'] });
  let output = '';
  children.add(child);
  child.on('exit', () => children.delete(child));
  const stop = async () => {
    if (child.exitCode !== null || child.signalCode !== null) return;
    child.kill('SIGKILL');
    await once(child, 'exit');
  };
  return new Promise((resolve, reject) => {
    const fail = (why) => {
      clearTimeout(timer);
      child.kill('SIGKILL');
      reject(new Error(`${why}:\n${output}`));
    };
    const onExit = (code) => fail(`the bridge exited with ${code}`);
    const timer = setTimeout(() => fail('the bridge did not start within 10 s'), 10000);
    child.on('exit', onExit);
    child.stderr.setEncoding('utf8');
    child.stderr.on('data', (text) => (output += text));
    child.stdout.setEncoding('utf8');
    child.stdout.on('data', (text) => {
      output += text;
      const m = /Buzzer API v1 on (ws:\/\/\S+\/v1) /.exec(output);
      if (!m || !output.includes('gateway: linked')) return;
      clearTimeout(timer);
      child.off('exit', onExit);
      resolve({ url: m[1], stop });
    });
  });
}

/** connect() with the WebSocket of this Node (ws on Node 20). */
export function open(url, options = {}) {
  return connect(url, { client: 'test', ...(globalThis.WebSocket ? {} : { WebSocket: WsWebSocket }), ...options });
}

/** Waits until at least count players are in hub.state. */
export async function joined(hub, count) {
  if (hub.state.players.length < count) await hub.waitFor('player.joined', () => hub.state.players.length >= count, 5000);
  return hub.state.players;
}

/**
 * A bridge with the simulator and an open session: named players play
 * visibly, anonymous ones chose anonymous; board: the named players' board.
 * @returns {Promise<{bridge, hub, named: number[], anonymous: number[]}>}
 */
export async function session(t, { named = 3, anonymous = 0, anonymity, board } = {}) {
  const bridge = await startBridge('--simulate', '0');
  t.after(() => bridge.stop());
  const hub = await open(bridge.url);
  t.after(() => hub.close());
  if (named) await hub.sim.add({ count: named, named: true, board });
  if (anonymous) await hub.sim.add({ count: anonymous, named: false });
  await hub.openSession({ anonymity });
  const players = await joined(hub, named + anonymous);
  return {
    bridge,
    hub,
    named: players.filter((p) => p.named).map((p) => p.number),
    anonymous: players.filter((p) => !p.named).map((p) => p.number),
  };
}

/** Waits until check() holds, checked now and after every event. */
export function until(hub, check, timeoutMs = 3000) {
  if (check()) return Promise.resolve();
  return hub.waitFor('*', () => check(), timeoutMs);
}

/** Collects the events of a hub or round with this name. */
export function collect(source, event) {
  const got = [];
  source.on(event, (data) => got.push(data));
  return got;
}

/** Collects the data of the `input` events of one type of a hub or round. */
export function inputs(source, type) {
  const got = [];
  source.on('input', (data) => data.type === type && got.push(data));
  return got;
}
