import { mock } from 'node:test';
import WebSocket from 'ws';

// Starts the mock server on a free port with its timers under test control, so
// the simulated checks, installs and reboots run on tick() instead of taking
// seconds. A timer started inside another timer's callback needs a tick() of
// its own. Every *.test.js file runs in its own process and gets fresh state.
export async function startMockServer() {
  process.env.DEV_NO_AUTH = 'true';
  process.env.PORT = '0';
  mock.timers.enable({ apis: ['setTimeout', 'setInterval'] });
  const { server } = await import('./index.js');
  if (!server.listening) await new Promise(resolve => server.once('listening', resolve));
  const { port } = server.address();
  const baseUrl = `http://localhost:${port}`;

  const get = async path => {
    const res = await fetch(baseUrl + path);
    return { status: res.status, body: await res.json() };
  };
  const post = async (path, body = {}) => {
    const res = await fetch(baseUrl + path, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(body),
    });
    return { status: res.status, body: await res.json() };
  };

  const clients = [];

  // Connects to /ws and collects every message. next(type) resolves with the
  // next message of that type that has not been handed out yet.
  const connectWs = async () => {
    const ws = new WebSocket(`ws://localhost:${port}/ws`);
    clients.push(ws);
    const messages = [];
    const waiters = [];
    const closed = new Promise(resolve => ws.once('close', resolve));
    ws.on('message', data => {
      const msg = JSON.parse(data);
      const i = waiters.findIndex(w => w.type === msg.t);
      if (i === -1) messages.push(msg);
      else waiters.splice(i, 1)[0].resolve(msg);
    });
    ws.on('error', () => {});
    await new Promise(resolve => { ws.once('open', resolve); ws.once('close', resolve); });
    const next = type => {
      const i = messages.findIndex(m => m.t === type);
      if (i !== -1) return Promise.resolve(messages.splice(i, 1)[0]);
      return new Promise(resolve => waiters.push({ type, resolve }));
    };
    return { ws, next, closed };
  };

  const stop = () => new Promise(resolve => {
    mock.timers.reset();
    clients.forEach(ws => ws.terminate());
    server.close(resolve);
    server.closeAllConnections();
  });

  return { baseUrl, get, post, connectWs, tick: ms => mock.timers.tick(ms), stop };
}
