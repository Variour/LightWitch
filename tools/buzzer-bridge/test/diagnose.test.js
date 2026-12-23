import { test } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { scriptedReady } from './helpers.js';
import { DiagnoseFile } from '../src/node/diagnose-file.js';

// The diagnostic log (LightWitch #604): what goes in, what stays out in
// secret rounds, the markers it shares with a hub, and its files.

const MAC = (i) => `02:00:00:00:00:${i.toString(16).padStart(2, '0')}`;
const join = (i) => ({ ns: 'game', ev: 'join', mac: MAC(i), n: i, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: false, rejoin: false, lage: 'hochkant' });
const device = (i, extra = {}) => ({ ns: 'game', ev: 'device', n: i, mac: MAC(i), fw: 'aaaa0001', proto: 2, bat: 80, chg: false, rssi: -50, round: 0, seq: 1, named: true, chosen: false, lage: 'hochkant', ...extra });
const status = (i, extra = {}) => ({ ns: 'fleet', ev: 'status', mac: MAC(i), n: i, state: 'active', bat: 70, vbat: 3900, chg: 'discharging', target: 'store', usb: false, wifi: false, fw: 'aaaa0001', upd: 'idle', pct: 0, updErr: '', err: 0, help: 0, rssi: -61, age: 1, ...extra });
const HUB = { spaces: { link: 0, game: 0, fleet: 0, hub: 0 }, caps: ['hub', 'mark'] };

// A bridge on a scripted gateway with the log in memory.
async function logged(opts = {}) {
  const log = [];
  const sink = { write: (e) => log.push(JSON.parse(JSON.stringify(e))), close: () => log.push('closed') };
  const t = await scriptedReady({ ...opts, diagnose: sink });
  const lines = (ev) => log.filter((e) => e.ev === ev).map((e) => e.data);
  return { ...t, log, sink, lines };
}

test('the run and its gateway: port, connected, lost, back after a restart', async () => {
  const t = await logged();
  assert.deepEqual(t.log[0].ev, 'bridge.started');
  assert.deepEqual(t.lines('gateway.port'), [{ port: 'scripted' }]);
  await t.tick(600);
  assert.deepEqual(t.lines('gateway.connected'), [{ port: 'scripted', firmware: 'aaaa0001', version: '1.0.0', board: null, uptimeMs: 1000, restarted: false }]);
  await t.tick(2500); // a ping: the bridge knows the gateway's uptime (5000)
  t.g.hello = { uptimeMs: 700 };
  t.transport.emit('close');
  await t.tick(20);
  t.transport.emit('open', { path: 'other' });
  await t.tick(700);
  assert.deepEqual(t.lines('gateway.lost'), [{ port: 'scripted', reason: 'port' }]);
  assert.deepEqual(t.lines('gateway.port'), [{ port: 'scripted' }, { port: null }, { port: 'other' }]);
  const back = t.lines('gateway.connected').at(-1);
  assert.deepEqual([back.port, back.uptimeMs, back.restarted], ['other', 700, true]);
  const stopped = t.bridge.stop();
  await t.tick(600);
  await stopped;
  assert.deepEqual(t.log.slice(-3).map((e) => e.ev ?? e), ['gateway.connected', 'bridge.stopped', 'closed']);
});

test('a gateway that goes silent, one that says boot, and each text of the port once', async () => {
  let mute = false;
  const t = await logged({ answer: () => (mute ? null : undefined) });
  await t.tick(600);
  mute = true;
  await t.tick(9000);
  assert.deepEqual(t.lines('gateway.lost'), [{ port: 'scripted', reason: 'silence' }]);
  mute = false;
  await t.tick(3000);
  assert.equal(t.lines('gateway.connected').length, 2);
  t.push({ ns: 'link', ev: 'boot' });
  await t.tick(100);
  assert.equal(t.lines('gateway.lost').at(-1).reason, 'restart');
  assert.equal(t.lines('gateway.connected').at(-1).restarted, true);
  for (let i = 0; i < 5; i++) t.transport.emit('status', 'opening x');
  assert.deepEqual(t.lines('gateway.port').filter((d) => d.detail), [{ port: 'scripted', detail: 'opening x' }]);
  t.push({ ns: 'link', ev: 'error', code: 'line_too_long', msg: 'a line over 512 bytes' });
  await t.tick(50);
  assert.deepEqual(t.lines('gateway.error'), [{ code: 'line_too_long', message: 'a line over 512 bytes', field: null }]);
});

test('players: joined, held differently, offline and back, left; battery once a minute', async () => {
  const t = await logged();
  await t.run('session.open');
  t.push(join(3));
  await t.tick(100);
  assert.deepEqual(t.lines('session.state').at(-1).anonymity, 'hidden');
  assert.deepEqual(t.lines('player.joined'), [{ number: 3, lead: false, firmware: 'aaaa0001', orientation: 'upright' }]);
  t.push(device(3, { lage: 'liegend', rest: 'still', rssi: -55 }));
  await t.tick(50);
  t.push(device(3, { lage: 'liegend', rest: 'carried', rssi: -70, bat: 79 }));
  await t.tick(50);
  assert.deepEqual(t.lines('player.changed'), [
    { number: 3, battery: 80, charging: false, rssi: -50 },
    { number: 3, orientation: 'flat', rest: 'still' },
    { number: 3, rest: 'carried' },
  ]);
  await t.tick(45000);
  assert.deepEqual(t.lines('player.changed').at(-1), { number: 3, online: false });
  await t.tick(15000);
  t.push(device(3, { lage: 'liegend', rest: 'carried', rssi: -66, bat: 78 }));
  await t.tick(50);
  assert.deepEqual(t.lines('player.changed').slice(-2), [{ number: 3, battery: 78, charging: false, rssi: -66 }, { number: 3, online: true }]);
  await t.run('player.release', { player: 3 });
  assert.deepEqual(t.lines('player.left'), [{ number: 3 }]);
});

test('outside a session: the rest state and once a minute battery, reception and radio counters', async () => {
  const t = await logged();
  t.push(status(5, { rest: 'still', failed: 4, switches: 1 }), status(5, { rest: 'still', failed: 9, switches: 1 }), status(6));
  await t.tick(50);
  assert.deepEqual(t.lines('device.changed'), [
    { number: 5, rest: 'still' },
    { number: 5, battery: 70, charging: 'discharging', rssi: -61, failed: 4, switches: 1 },
    { number: 6, battery: 70, charging: 'discharging', rssi: -61 },
  ]);
  const s = (await t.run('state.get')).data.devices[0].status;
  assert.deepEqual([s.rest, s.failed, s.switches], ['still', 9, 1]);
  await t.tick(60000);
  t.push(status(5, { rest: 'still', failed: 12, switches: 2, age: 90 }));
  await t.tick(50);
  assert.equal(t.lines('device.changed').length, 3, 'not heard for 90 s: nothing to say');
});

test('a secret session: only online and offline, until its last round ends', async () => {
  const t = await logged();
  await t.run('session.open', { anonymity: 'secret' });
  t.push(join(3), join(4));
  await t.tick(100);
  const from = t.log.findIndex((e) => e.ev === 'session.state');
  await t.run('round.start', { preset: 'choice', answers: 4 });
  const loud = () => t.push(device(3, { lage: 'quer', rest: 'held', bat: 60 }), status(9, { rest: 'held' }), { ns: 'game', ev: 'help', n: 3, mac: MAC(3), seq: 7 }, { ns: 'fleet', ev: 'trace', mac: MAC(3), n: 3, id: 1, mark: 7, part: 1, parts: 1, now: 600, from: 0, e: [[500, 1, 1]] });
  loud();
  await t.tick(100);
  // The change applies from the next round on: the running one stays secret.
  await t.run('session.set', { anonymity: 'hidden' });
  t.push(device(3, { lage: 'liegend', rest: 'still', bat: 59 }));
  await t.tick(100);
  t.push({ ns: 'game', ev: 'bye', n: 4, mac: MAC(4), off: true });
  await t.tick(100);
  assert.deepEqual(
    t.log.slice(from).filter((e) => !/^(session|gateway)/.test(e.ev)).map((e) => [e.ev, e.data]),
    [
      ['player.changed', { number: 3, online: true }],
      ['player.changed', { number: 4, online: true }],
      ['marker', { seq: 7, source: 'buzzer' }],
      ['player.changed', { number: 4, online: false }],
    ],
  );
  await t.run('round.start', { preset: 'choice', answers: 4 });
  t.push(device(3, { lage: 'quer', rest: 'held', bat: 58 }));
  await t.tick(100);
  assert.deepEqual(t.lines('player.changed').slice(-2), [{ number: 3, orientation: 'sideways', rest: 'held' }, { number: 3, battery: 58, charging: false, rssi: -50 }]);
});

test('no answers, addresses or names in the log', async () => {
  const t = await logged();
  await t.run('session.open');
  t.push(join(3));
  await t.tick(100);
  const { round } = (await t.run('round.start', { preset: 'choice', answers: 4 })).data;
  t.push({ ns: 'game', ev: 'value', round, n: 3, v: 2, vseq: 1, t: 900, late: false }, { ns: 'fleet', ev: 'info', mac: MAC(3), n: 3, name: 'a-name' });
  await t.tick(100);
  assert.ok(t.inputs('choice').length, 'the client got the answer');
  const all = JSON.stringify(t.log);
  for (const no of ['input', '"right"', 'choice', '02:', 'a-name']) assert.ok(!all.includes(no), no);
});

test("a buzzer's event memory: each part once, with the time before it was sent", async () => {
  const t = await logged();
  const head = { ns: 'fleet', ev: 'trace', mac: MAC(8), n: 8, id: 5, mark: 2, parts: 2, now: 1000 };
  const crash = { ...head, part: 1, crash: { at: 400, pc: 0x42001234, reason: 'Load access fault', bt: [0x4080ff00, 0x42005678] } };
  const events = { ...head, part: 2, from: 0, e: [[400, 1, 4], [940, 7, 2]] };
  t.push(crash, events, crash, events);
  await t.tick(50);
  assert.deepEqual(t.lines('device.crash'), [{ number: 8, seq: 2, agoS: 60, reason: 'Load access fault', pc: '0x42001234', backtrace: ['0x4080ff00', '0x42005678'] }]);
  assert.deepEqual(t.lines('device.events'), [{ number: 8, seq: 2, events: [{ agoS: 60, kind: 'start', value: 4 }, { agoS: 6, kind: 'orientation', value: 2 }] }]);
});

test('marker.set: the same number in the file and in the technical log of a hub', async () => {
  const answer = (c) => (c.ns === 'hub' && c.cmd === 'mark' ? [{ ns: 'hub', ev: 'mark', id: c.id, seq: c.seq }] : undefined);
  const t = await logged({ hello: HUB, answer });
  await t.tick(600);
  assert.deepEqual((await t.run('marker.set', { label: 'test-3' })).data, { seq: 1, file: true, hub: true });
  assert.deepEqual((await t.run('marker.set')).data, { seq: 2, file: true, hub: true });
  assert.deepEqual(t.sent('hub', 'mark').map(({ seq, label }) => [seq, label]), [[1, 'test-3'], [2, undefined]]);
  assert.deepEqual(t.lines('marker'), [{ seq: 1, source: 'program', label: 'test-3' }, { seq: 2, source: 'program' }]);
  for (const args of [{ label: 'two words' }, { label: '' }, { label: 'x'.repeat(24) }, { text: 'x' }]) assert.equal((await t.run('marker.set', args)).error.code, 'bad_args');
  // A test tool beside the console, over HTTP.
  assert.equal((await t.run('marker.set', {}, { http: true, send() {} })).data.seq, 3);
  t.bridge.core.diagnose.seq = 255;
  assert.equal((await t.run('marker.set')).data.seq, 1);
});

test('marker.set without a hub, and without a file', async () => {
  const t = await logged();
  await t.tick(600);
  assert.deepEqual((await t.run('marker.set')).data, { seq: 1, file: true, hub: false });
  const off = await scriptedReady();
  await off.tick(600);
  assert.equal((await off.run('marker.set')).error.code, 'unsupported');
});

const folder = () => fs.mkdtempSync(path.join(os.tmpdir(), 'diagnose-'));

test('the file: one per run, a new part at its limit, the oldest go at the limit of the folder', () => {
  const dir = folder();
  const other = path.join(dir, 'notes.jsonl');
  fs.writeFileSync(other, 'x'.repeat(5000));
  const old = path.join(dir, 'buzzer-2020-01-01-000000.jsonl');
  fs.writeFileSync(old, 'x'.repeat(100));
  const now = () => new Date(2026, 0, 2, 3, 4, 5, 6);
  const f = new DiagnoseFile(path.join(dir), { fileBytes: 1000, folderBytes: 3000, now });
  assert.equal(path.basename(f.path), 'buzzer-2026-01-02-030405.jsonl');
  const twin = new DiagnoseFile(dir, { now });
  assert.equal(path.basename(twin.path), 'buzzer-2026-01-02-030405-2.jsonl');
  twin.close();
  for (let i = 0; i < 100; i++) f.write({ t: i, ev: 'marker', data: { seq: i } });
  f.close();
  f.write({ t: 0, ev: 'late', data: {} });
  const mine = fs.readdirSync(dir).filter((n) => n.startsWith('buzzer-'));
  const sizes = mine.map((n) => fs.statSync(path.join(dir, n)).size);
  assert.ok(sizes.every((s) => s <= 1000), `${sizes}`);
  assert.ok(sizes.reduce((a, b) => a + b) <= 3000, `${sizes}`);
  assert.ok(!fs.existsSync(old));
  assert.equal(fs.statSync(other).size, 5000, 'other files stay');
  const last = fs.readFileSync(f.path, 'utf8').trim().split('\n').map((l) => JSON.parse(l)).at(-1);
  assert.deepEqual([last.t, last.ev, last.data], [99, 'marker', { seq: 99 }]);
  assert.match(last.at, /^2026-01-02T03:04:05\.006[+-]\d\d:\d\d$/);
  assert.equal(Date.parse(last.at), now().getTime());
  fs.rmSync(dir, { recursive: true });
});

test('the file: a disk that fails ends the log, the bridge gets the error once', () => {
  const dir = folder();
  const errors = [];
  const f = new DiagnoseFile(dir, { onError: (e) => errors.push(e) });
  fs.closeSync(f.fd);
  f.write({ t: 0, ev: 'marker', data: {} });
  f.write({ t: 0, ev: 'marker', data: {} });
  assert.equal(errors.length, 1);
  assert.equal(f.failed, true);
  fs.writeFileSync(path.join(dir, 'taken'), '');
  assert.throws(() => new DiagnoseFile(path.join(dir, 'taken')));
  fs.rmSync(dir, { recursive: true });
});
