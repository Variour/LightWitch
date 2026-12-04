// HTTP and WebSocket front of the bridge (docs/buzzer-api/transport.md):
// ws://<host>:<port>/v1 for commands and events, POST /v1/cmd/<name> and
// GET /v1/state for single calls, and the playground page at /.
import http from 'node:http';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { WebSocketServer } from 'ws';
import { errorData } from '../core/api.js';
import { ApiError } from '../core/errors.js';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const STATIC = [
  ['/web/', path.join(ROOT, 'web')],
  ['/src/core/', path.join(ROOT, 'src/core')],
  ['/src/sim/', path.join(ROOT, 'src/sim')],
];
const TYPES = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.json': 'application/json', '.svg': 'image/svg+xml' };
const STATUS = { bad_json: 400, bad_request: 400, bad_args: 400, unknown_cmd: 404, not_allowed: 403, control_taken: 409, unauthorized: 401 };
const BODY_MAX = 64 * 1024;

export const isLoopback = (host) => host === '127.0.0.1' || host === '::1' || host === 'localhost';

export function createServer(bridge, { host = '127.0.0.1', port = 8737, token = null, allowOrigins = [] } = {}) {
  if (!isLoopback(host) && !token) throw new Error('a token is needed when the bridge listens beyond this computer');
  const api = bridge.host;
  const server = http.createServer((req, res) => handleHttp(req, res).catch((err) => send(res, 500, { ok: false, error: errorData(err) })));
  const wss = new WebSocketServer({ noServer: true, maxPayload: BODY_MAX });

  // A page may call the bridge only from its own origin or a listed one; a
  // program without an Origin header may always.
  function originOk(req) {
    const origin = req.headers.origin;
    if (!origin) return true;
    if (allowOrigins.includes('*') || allowOrigins.includes(origin)) return true;
    try {
      return new URL(origin).host === req.headers.host;
    } catch {
      return false;
    }
  }

  function tokenOk(req, url) {
    if (!token) return true;
    const auth = req.headers.authorization ?? '';
    return auth === `Bearer ${token}` || url.searchParams.get('token') === token;
  }

  async function handleHttp(req, res) {
    const url = new URL(req.url, 'http://bridge');
    if (!originOk(req)) return send(res, 403, { ok: false, error: { code: 'not_allowed', message: 'origin not allowed' } });
    if (url.pathname.startsWith('/v1/')) {
      if (!tokenOk(req, url)) return send(res, 401, { ok: false, error: { code: 'unauthorized', message: 'token missing or wrong' } });
      if (req.method === 'GET' && url.pathname === '/v1/state') {
        return send(res, 200, { ok: true, data: await api.run({ http: true, name: 'http' }, 'state.get') });
      }
      const m = /^\/v1\/cmd\/([a-z.]+)$/.exec(url.pathname);
      if (req.method === 'POST' && m) {
        let args = {};
        try {
          const body = await readBody(req);
          if (body.trim()) args = JSON.parse(body);
        } catch (err) {
          return send(res, 400, { ok: false, error: { code: 'bad_json', message: err.message } });
        }
        try {
          if (m[1] === 'hello') throw new ApiError('not_allowed', 'hello goes over the WebSocket');
          const data = await api.run({ http: true, name: 'http' }, m[1], args);
          return send(res, 200, { ok: true, data });
        } catch (err) {
          const error = errorData(err);
          return send(res, STATUS[error.code] ?? 422, { ok: false, error });
        }
      }
      return send(res, 404, { ok: false, error: { code: 'unknown_cmd', message: 'POST /v1/cmd/<name> or GET /v1/state' } });
    }
    if (req.method !== 'GET') return send(res, 405, { ok: false });
    if (url.pathname === '/') {
      res.writeHead(302, { location: '/web/' });
      res.end();
      return;
    }
    let file = null;
    for (const [prefix, dir] of STATIC) {
      if (!url.pathname.startsWith(prefix)) continue;
      const rest = url.pathname.slice(prefix.length) || 'index.html';
      const p = path.normalize(path.join(dir, rest));
      if (p.startsWith(dir + path.sep)) file = p;
    }
    if (!file) return send(res, 404, { ok: false });
    try {
      const body = await fs.readFile(file);
      res.writeHead(200, { 'content-type': TYPES[path.extname(file)] ?? 'application/octet-stream', 'cache-control': 'no-cache' });
      res.end(body);
    } catch {
      send(res, 404, { ok: false });
    }
  }

  server.on('upgrade', (req, socket, head) => {
    const url = new URL(req.url, 'http://bridge');
    if (url.pathname !== '/v1' || !originOk(req) || !tokenOk(req, url)) {
      socket.write('HTTP/1.1 403 Forbidden\r\n\r\n');
      socket.destroy();
      return;
    }
    wss.handleUpgrade(req, socket, head, (ws) => {
      const client = { name: 'client', send: (obj) => ws.readyState === ws.OPEN && ws.send(JSON.stringify(obj)) };
      api.attach(client);
      ws.on('message', (data) => api.handle(client, data.toString()));
      ws.on('close', () => api.detach(client));
    });
  });

  return {
    server,
    listen: () => new Promise((resolve) => server.listen(port, host, () => resolve(server.address()))),
    close: () =>
      new Promise((resolve) => {
        for (const ws of wss.clients) ws.terminate();
        server.close(() => resolve());
      }),
  };
}

function send(res, status, obj) {
  res.writeHead(status, { 'content-type': 'application/json' });
  res.end(JSON.stringify(obj));
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let body = '';
    req.setEncoding('utf8');
    req.on('data', (chunk) => {
      body += chunk;
      if (body.length > BODY_MAX) {
        reject(new Error('body too large'));
        req.destroy();
      }
    });
    req.on('end', () => resolve(body));
    req.on('error', reject);
  });
}
