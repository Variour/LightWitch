import { test } from 'node:test';
import assert from 'node:assert/strict';
import WebSocket from 'ws';
import { createBridge } from '../src/core/index.js';
import { createServer } from '../src/node/server.js';

async function start(opts = {}) {
  const bridge = createBridge({ simulate: 4, named: 1 });
  const srv = createServer(bridge, { port: 0, ...opts });
  const { port } = await srv.listen();
  bridge.start();
  await new Promise((r) => setTimeout(r, 100));
  return { bridge, srv, base: `127.0.0.1:${port}` };
}

const post = (base, cmd, args, headers = {}) =>
  fetch(`http://${base}/v1/cmd/${cmd}`, { method: 'POST', headers, body: args ? JSON.stringify(args) : undefined }).then(async (r) => ({ status: r.status, body: await r.json() }));

test('HTTP commands, state, the playground and the origin check', async () => {
  const { bridge, srv, base } = await start();
  try {
    const open = await post(base, 'session.open', { channel: 3 });
    assert.equal(open.status, 200);
    assert.deepEqual(open.body.data, { active: true, id: open.body.data.id, login: true, channel: 3, anonymity: 'hidden', ask: false, admission: 'auto', review: false, paused: false, pausedBy: null, shared: 'off', fleet: 0, color: 'green' });
    await new Promise((r) => setTimeout(r, 1600));
    const state = await fetch(`http://${base}/v1/state`).then((r) => r.json());
    assert.equal(state.data.players.length, 4);
    assert.equal((await post(base, 'round.start', { preset: 'nope' })).status, 400);
    assert.equal((await post(base, 'hello', {})).status, 403);
    assert.equal((await post(base, 'round.start', { preset: 'choice' }, { origin: 'https://example.com' })).status, 403);
    assert.equal((await post(base, 'round.start', { preset: 'choice' }, { origin: `http://${base}` })).status, 200);
    const page = await fetch(`http://${base}/web/`);
    assert.equal(page.status, 200);
    assert.match(await page.text(), /Buzzer API playground/);
    // Everything the page imports is served.
    for (const file of ['web/playground.js', 'web/look.js', 'web/buzzer-picture.js', 'src/core/index.js', 'src/sim/sim-scenes.js']) {
      assert.equal((await fetch(`http://${base}/${file}`)).status, 200, file);
    }
    assert.equal((await fetch(`http://${base}/src/node/server.js`)).status, 404);
  } finally {
    await bridge.stop();
    await srv.close();
  }
});

test('WebSocket: replies by id, events to every client, HTTP refused while a client controls', async () => {
  const { bridge, srv, base } = await start();
  const ws = new WebSocket(`ws://${base}/v1`);
  const got = [];
  ws.on('message', (d) => got.push(JSON.parse(d.toString())));
  await new Promise((r) => ws.on('open', r));
  const reply = async (id) => {
    for (let i = 0; i < 100; i++) {
      const m = got.find((x) => x.re === id);
      if (m) return m;
      await new Promise((r) => setTimeout(r, 20));
    }
    throw new Error(`no reply ${id}`);
  };
  try {
    ws.send(JSON.stringify({ id: 1, cmd: 'hello', args: { api: 1, client: 'ws-test', role: 'control' } }));
    assert.equal((await reply(1)).data.gateway.control, 'ws-test');
    ws.send(JSON.stringify({ id: 2, cmd: 'session.open' }));
    assert.equal((await reply(2)).ok, true);
    await new Promise((r) => setTimeout(r, 1600));
    assert.equal(got.filter((m) => m.ev === 'player.joined').length, 4);
    assert.equal((await post(base, 'round.start', { preset: 'choice' })).status, 409);
    ws.send('not json');
    await new Promise((r) => setTimeout(r, 50));
    assert.equal(got.find((m) => m.re === null).error.code, 'bad_json');
  } finally {
    ws.close();
    await bridge.stop();
    await srv.close();
  }
});

test('a token guards the API', async () => {
  const { bridge, srv, base } = await start({ token: 'abc' });
  try {
    assert.equal((await post(base, 'session.open')).status, 401);
    assert.equal((await post(base, 'session.open', {}, { authorization: 'Bearer abc' })).status, 200);
    assert.throws(() => createServer(bridge, { host: '0.0.0.0' }), /token/);
  } finally {
    await bridge.stop();
    await srv.close();
  }
});
