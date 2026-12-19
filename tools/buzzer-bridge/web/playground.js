// Playground for the Buzzer API v1. Talks to a bridge over WebSocket, or runs
// the bridge and its simulator inside this page (no hardware, no install).
import { createBridge } from '../src/core/index.js';
import { lookPixels } from '../src/sim/sim-scenes.js';

const $ = (id) => document.getElementById(id);
const state = { snapshot: null, tally: null, simulator: false, nextId: 1, pending: new Map(), conn: null };

// ── Connections ──────────────────────────────────────────────────────────
// Both kinds offer send(message) and deliver replies and events to onMessage.
function connectLocal() {
  close();
  const bridge = createBridge({ simulate: 0 });
  const client = { name: 'playground', send: (m) => onMessage(m) };
  bridge.host.attach(client);
  bridge.sim.add({ count: 6, named: true });
  bridge.sim.add({ count: 4, named: false });
  bridge.start();
  state.conn = { send: (m) => bridge.host.handle(client, m), close: () => bridge.stop(), label: 'simulator in this page' };
  hello();
}

function connectWs(url) {
  close();
  const ws = new WebSocket(url);
  state.conn = { send: (m) => ws.send(JSON.stringify(m)), close: () => ws.close(), label: url };
  ws.onopen = () => hello();
  ws.onmessage = (e) => onMessage(JSON.parse(e.data));
  ws.onclose = () => setStatus(`not connected to ${url}`, false);
}

function close() {
  state.conn?.close();
  state.conn = null;
}

function request(cmd, args = {}, { quiet = false } = {}) {
  const id = state.nextId++;
  // A WiFi password stays out of the log.
  if (!quiet) log({ cmd, args: typeof args?.password === 'string' ? { ...args, password: '***' } : args }, 'tx');
  return new Promise((resolve, reject) => {
    state.pending.set(id, { resolve, reject, quiet });
    state.conn?.send({ id, cmd, args });
  });
}

async function hello() {
  try {
    const data = await request('hello', { api: 1, client: 'playground', role: 'control', force: true });
    state.snapshot = data;
    state.simulator = data.simulator;
    state.tally = data.tally;
    state.buzzersDirty = true;
    render();
  } catch {
    // shown in the log
  }
}

function onMessage(m) {
  if ('re' in m) {
    const p = state.pending.get(m.re);
    state.pending.delete(m.re);
    if (!p?.quiet || !m.ok) log(m, m.ok ? 'reply' : 'err');
    if (p) (m.ok ? p.resolve(m.data) : p.reject(m.error));
    if (p && !p.quiet) {
      state.buzzersDirty = true;
      renderBuzzers();
    }
    return;
  }
  if (!($('quiet').checked && m.ev === 'player.changed')) log(m, 'event');
  apply(m);
}

// ── State from events ────────────────────────────────────────────────────
function apply({ ev, data }) {
  const s = state.snapshot;
  if (!s) return;
  if (ev === 'bridge.status') s.gateway = data;
  if (ev === 'session.state') {
    s.session = data;
    if (data.active) {
      $('anonymity').value = data.anonymity;
      $('ask').checked = data.ask;
    }
  }
  if (ev === 'player.joined') s.players = [...s.players.filter((p) => p.number !== data.number), data].sort((a, b) => a.number - b.number);
  if (ev === 'player.changed') s.players = s.players.map((p) => (p.number === data.number ? { ...p, ...data } : p));
  if (ev === 'player.left') s.players = s.players.filter((p) => p.number !== data.number);
  if (ev === 'round.state') {
    if (data.phase === 'ended') {
      if (s.round?.round === data.round) s.round = null;
    } else {
      if (s.round?.round !== data.round) state.tally = null;
      s.round = data;
    }
  }
  if (ev === 'round.tally' && data.round === s.round?.round) state.tally = data;
  state.buzzersDirty = true; // what the buzzers show follows every event
  render();
}

// ── View ─────────────────────────────────────────────────────────────────
function setStatus(text, ok) {
  $('status').textContent = text;
  $('status').className = `status${ok ? ' ok' : ''}`;
}

function render() {
  const s = state.snapshot;
  if (!s) return;
  const g = s.gateway;
  setStatus(`${state.conn?.label}: gateway ${g.connected ? 'linked' : 'not linked'}${g.simulated ? ' (simulated)' : ''}, session ${s.session.active ? `${s.session.login ? 'open for login' : 'running'}, anonymity ${s.session.anonymity}${s.session.ask ? ', asking for the choice' : ''}` : 'none'}, ${s.players.length} players`, g.connected);
  const r = s.round;
  $('round').textContent = r ? `${r.preset} ${r.round}: ${r.phase}${r.anonymous ? ', anonymous' : ''}${r.correct ? `, correct ${r.correct}` : ''}${r.winner ? `, winner ${r.winner} (${r.verdict})` : ''}` : 'no round';
  renderTally();
  for (const el of document.querySelectorAll('.sim-only')) el.hidden = !state.simulator;
  document.querySelector('.no-sim').hidden = state.simulator;
  renderBuzzers();
}

function renderTally() {
  const t = state.tally;
  const box = $('tally');
  box.replaceChildren();
  if (!t) return;
  const max = Math.max(1, ...Object.values(t.counts));
  for (const [v, c] of Object.entries(t.counts)) {
    const row = document.createElement('div');
    row.className = 'bar';
    const bar = document.createElement('i');
    bar.style.width = `${(100 * c) / max}%`;
    const wrap = document.createElement('span');
    wrap.append(bar);
    row.append(Object.assign(document.createElement('span'), { textContent: `answer ${v}` }), wrap, Object.assign(document.createElement('span'), { textContent: c }));
    box.append(row);
  }
  const anon = t.anonymous ? `, ${t.anonymous.answered} of them anonymous${t.complete ? '' : ' (counted after closing)'}` : '';
  box.append(Object.assign(document.createElement('p'), { className: 'hint', textContent: `${t.answered} of ${t.players} answered${anon}` }));
}

async function renderBuzzers() {
  const box = $('buzzers');
  if (!state.simulator) {
    box.replaceChildren();
    return;
  }
  if (!state.buzzersDirty || state.listing) return;
  state.buzzersDirty = false;
  state.listing = true;
  let list;
  try {
    ({ buzzers: list } = await request('sim.list', {}, { quiet: true }));
  } catch {
    return;
  } finally {
    state.listing = false;
  }
  // A flash ends by itself: look again once it is over. A beat or a hold
  // moves by itself: look again soon.
  if (list.some((b) => b.look?.moving)) setTimeout(() => ((state.buzzersDirty = true), renderBuzzers()), 50);
  else if (list.some((b) => b.look?.flash)) setTimeout(() => ((state.buzzersDirty = true), renderBuzzers()), 300);
  box.replaceChildren(
    ...list.map((b) => {
      const card = document.createElement('div');
      card.className = `buzzer${b.admitted ? '' : ' out'}`;
      const who = b.number ? `<b>${b.number}</b>` : '<b>–</b>';
      const tag = b.lead ? 'lead' : !b.named ? 'anonymous' : b.chosen ? 'named' : 'visible';
      card.innerHTML = `${who} <span class="tag">${tag}</span>${lookHtml(b)}<div class="pad">${['up', 'left', 'center', 'right', 'down']
        .map((k) => `<button class="${k}" data-key="${k}" title="${k}">${{ up: '▲', left: '◀', center: '●', right: '▶', down: '▼' }[k]}</button>`)
        .join('')}</div><button class="buzz" data-key="buzz">buzz</button><div class="triggers">${['l1', 'l2', 'r1', 'r2']
        .map((k) => `<button data-key="${k}" title="trigger key ${k} (direct mode)">${k.toUpperCase()}</button>`)
        .join('')}</div>`;
      card.dataset.mac = b.mac;
      return card;
    }),
  );
  if (state.buzzersDirty) renderBuzzers();
}

// What a virtual buzzer shows, small: the column (bottom up), the ring's 8
// places around the buzz key, the status dot and the five key LEDs.
// Patterns show as their colour; their names are in the tooltip.
function lookHtml(b) {
  const look = b.look;
  if (!look) return '';
  const px = lookPixels(look);
  const led = (c, cls = '') => `<i class="${cls}"${c ? ` style="background:${c}"` : ''}></i>`;
  const patterns = (look.layers ?? []).map((l) => `${l.zone} ${l.pattern}`).join(', ');
  const caption = [look.source, look.state, b.orientation].filter(Boolean).join(' · ');
  return `<div class="look${look.flash ? ' flash' : ''}"${look.flash ? ` style="outline-color:${look.flash}"` : ''} title="${patterns}">
    <div class="col">${[...px.column].reverse().map((c) => led(c)).join('')}</div>
    <div class="face">
      <div class="ring">${[7, 0, 1, 6].map((k) => led(px.ring[k])).join('')}<b></b>${[2, 5, 4, 3].map((k) => led(px.ring[k])).join('')}</div>
      ${led(px.dot, 'dot')}
      <div class="keys">${['up', 'left', 'center', 'right', 'down'].map((k) => led(px.keys[k], k)).join('')}</div>
    </div>
  </div><p class="caption">${caption}</p>`;
}

// ── Log ──────────────────────────────────────────────────────────────────
function log(obj, kind) {
  const li = document.createElement('li');
  li.className = kind;
  li.textContent = `${kind === 'tx' ? '→ ' : kind === 'event' ? '' : '← '}${JSON.stringify(obj)}`;
  const ol = $('log');
  ol.prepend(li);
  while (ol.children.length > 300) ol.lastChild.remove();
}

// ── Controls ─────────────────────────────────────────────────────────────
const run = (cmd, args) => request(cmd, args).catch(() => {});

// A key of a virtual buzzer goes down with the pointer and up when it lets
// go anywhere, so holding works (sim.key). The cards are drawn anew while
// a key is held, so the up does not wait for the button.
$('buzzers').addEventListener('pointerdown', (e) => {
  const key = e.target.dataset?.key;
  const mac = e.target.closest('.buzzer')?.dataset.mac;
  if (!key || !mac || state.held) return;
  e.preventDefault();
  state.held = { mac, key };
  request('sim.key', { mac, key, edge: 'down' }).catch(() => {});
});
const keyUp = () => {
  const h = state.held;
  if (!h) return;
  state.held = null;
  request('sim.key', { ...h, edge: 'up' }).catch(() => {});
};
window.addEventListener('pointerup', keyUp);
window.addEventListener('pointercancel', keyUp);

document.addEventListener('click', (e) => {
  const t = e.target;
  if (t.dataset?.cmd === 'session.open') run('session.open', { anonymity: $('anonymity').value, ask: $('ask').checked });
  else if (t.dataset?.cmd) run(t.dataset.cmd);
  if (t.dataset?.start) {
    const anonymous = $('anonymous').checked;
    const answers = Number($('answers').value);
    const args = {
      choice: { preset: 'choice', answers, anonymous },
      votes: { preset: 'votes', answers: Math.min(answers, 4), votes: 3, anonymous },
      scale: { preset: 'scale', min: 1, max: 10, anonymous },
      rainbow: { preset: 'scale', display: 'rainbow', anonymous },
      buzz: { preset: 'buzz' },
      move: { preset: 'move' },
      pause: { preset: 'pause' },
    }[t.dataset.start];
    run('round.start', args);
  }
});
$('closeLogin').onclick = () => run('session.set', { login: false });
$('close').onclick = () => run('round.set', { open: false });
$('reveal').onclick = () => run('round.set', { reveal: $('correct').value });
$('winner').onclick = () => run('round.set', { winner: Number($('player').value) });
$('answering').onclick = () => run('round.set', { answering: Number($('player').value), seconds: 10 });
$('add').onclick = () =>
  run('sim.add', { count: 4, named: $('addNamed').checked }).then(() => {
    state.buzzersDirty = true;
    render();
  });
$('anonymity').onchange = (e) => {
  if (state.snapshot?.session.active) run('session.set', { anonymity: e.target.value });
};
$('ask').onchange = (e) => {
  if (state.snapshot?.session.active) run('session.set', { ask: e.target.checked });
};
$('crowd').onchange = (e) => run('sim.crowd', { on: e.target.checked, minMs: 500, maxMs: 4000 });
$('send').onclick = () => {
  try {
    const m = JSON.parse($('raw').value);
    run(m.cmd, m.args ?? {});
  } catch (err) {
    log({ error: err.message }, 'err');
  }
};
$('connect').onsubmit = (e) => {
  e.preventDefault();
  connectWs($('url').value);
};
$('local').onclick = () => connectLocal();

// Served by a bridge (at /web/): use it. Anywhere else, such as the
// website: the simulator in this page. ?bridge=ws://… picks a bridge.
const params = new URLSearchParams(location.search);
if (params.get('bridge')) connectWs(params.get('bridge'));
else if (location.protocol.startsWith('http') && location.pathname === '/web/')
  connectWs(`${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/v1`);
else connectLocal();
