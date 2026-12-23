import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, setup, scriptedReady } from './helpers.js';

const macs = (t) => t.bridge.sim.devices.map((d) => d.mac);

test('manual admission: buzzers wait, player.admit admits, player.renumber moves', async () => {
  const t = setup({ named: 3, anonymous: 0 });
  await t.tick(50);
  await t.run('hello', { api: 1, client: 'test', role: 'control' });
  const open = await t.run('session.open', { admission: 'manual' });
  assert.equal(open.data.admission, 'manual');
  await t.tick(2000);
  const [a, b, c] = macs(t);
  assert.equal(t.players().length, 0);
  assert.deepEqual(t.events('device.changed').filter((d) => d.waiting).map((w) => w.buzzer).sort(), [a, b, c]);
  const w = t.events('device.changed').filter((d) => d.waiting)[0];
  assert.deepEqual(Object.keys(w.waiting).sort(), ['battery', 'charging', 'firmware', 'lead']);
  assert.equal(w.number, null);
  assert.equal((await t.run('state.get')).data.devices.filter((d) => d.waiting).length, 3);

  assert.deepEqual((await t.run('player.admit', { buzzer: a })).data, { number: 1 });
  const joined = t.events('player.joined').at(-1);
  assert.deepEqual([joined.number, joined.buzzer, joined.online], [1, a, true]);
  assert.equal((await t.run('player.admit', { buzzer: b, number: 1 })).error.code, 'bad_args');
  assert.match((await t.run('player.admit', { buzzer: b, number: 1 })).error.message, /taken/);
  assert.equal((await t.run('player.admit', { buzzer: a })).error.code, 'unknown_player', 'a player waits no more');
  assert.equal((await t.run('player.admit', { buzzer: '02:00:00:00:00:99' })).error.code, 'unknown_player');
  assert.deepEqual((await t.run('player.admit', { buzzer: b, number: 7 })).data, { number: 7 });
  assert.deepEqual((await t.run('state.get')).data.devices.filter((d) => d.waiting).map((x) => x.buzzer), [c]);

  assert.equal((await t.run('player.set', { player: 7, number: 1 })).error.code, 'bad_args');
  assert.equal((await t.run('player.set', { player: 8, number: 9 })).error.code, 'unknown_player');
  const before = t.got.length;
  assert.deepEqual((await t.run('player.set', { player: 7, number: 9 })).data, { player: 9, avatar: null, operator: false, kid: false });
  const moved = t.got.slice(before).filter((m) => m.ev?.startsWith('player.'));
  assert.deepEqual(moved.map((m) => [m.ev, m.data.number]), [['player.left', 7], ['player.joined', 9]]);
  assert.equal(moved[1].data.buzzer, b);
  assert.deepEqual(t.players().map((p) => p.number).sort(), [1, 9]);

  assert.equal((await t.run('session.set', { admission: 'all' })).error.code, 'bad_args');
  const auto = await t.run('session.set', { admission: 'auto' });
  assert.equal(auto.data.admission, 'auto');
  assert.equal(t.events('session.state').at(-1).admission, 'auto');
  await t.tick(100);
  assert.equal(t.events('player.joined').at(-1).buzzer, c, 'auto with login open admits the waiting buzzer');
  assert.deepEqual((await t.run('state.get')).data.devices.filter((d) => d.waiting), []);
});

test('lead device and a restarted buzzer join while login is closed', async () => {
  const t = await ready({ named: 2, anonymous: 0, anonymity: null });
  await t.run('session.set', { login: false });
  const sim = t.bridge.sim;
  sim.add({ count: 1, lead: true });
  sim.add({ count: 1, named: true });
  const [lead, other] = sim.devices.slice(-2);
  sim._join(lead);
  sim._join(other);
  await t.tick(100);
  assert.equal(t.players().length, 3);
  assert.equal(t.events('player.joined').at(-1).lead, true);
  assert.equal(t.events('device.changed').filter((d) => d.waiting).length, 0, 'login closed: nobody waits');
  sim._out({ ns: 'game', ev: 'join', mac: other.mac, n: null, fw: 'b51d0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: false, rejoin: true, named: true, chosen: false });
  await t.tick(100);
  assert.equal(t.players().length, 4);
  assert.equal(t.events('player.joined').at(-1).buzzer, other.mac);
});

test('a released buzzer is ignored for 5 s', async () => {
  const t = await ready({ named: 2, anonymous: 0, anonymity: null });
  const sim = t.bridge.sim;
  const d = sim.devices[0];
  const n = d.n;
  await t.run('player.release', { player: n });
  assert.deepEqual(t.events('player.left').at(-1), { number: n });
  sim._deviceLine(d);
  sim._join(d);
  await t.tick(1000);
  assert.equal(t.players().length, 1, 'its last lines do not bring it back');
  await t.tick(4100);
  sim._join(d);
  await t.tick(100);
  assert.equal(t.players().length, 2, 'login open: it joins again after the grace');
});

test('online: a player not heard from for 40 s goes offline', async () => {
  const t = await ready({ named: 3, anonymous: 0, anonymity: null });
  const sim = t.bridge.sim;
  const gone = sim.devices[0];
  const n = gone.n;
  assert.ok(t.players().every((p) => p.online));
  sim.remove(n);
  const last = t.bridge.core.players.get(n).lastSeen;
  await t.tick(last + 39900 - t.clock.now());
  assert.equal(t.events('player.changed').filter((c) => 'online' in c).length, 0);
  await t.tick(200);
  assert.deepEqual(t.events('player.changed').filter((c) => 'online' in c), [{ number: n, online: false }], 'the others report every 10 s');
  assert.equal((await t.run('state.get')).data.players.find((p) => p.number === n).online, false);
  sim._deviceLine(gone);
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: n, online: true });
});

test('the gateway\'s admitted counts as joined; buzzer.pressed', async () => {
  const session = { ns: 'game', ev: 'session', session: 5, channel: 6, fleet: 0, login: true, active: true, anonymity: 'hidden', ask: false };
  const t = await scriptedReady({ replay: [session] });
  const join = { ns: 'game', ev: 'join', mac: '02:00:00:00:00:11', n: 4, fw: 'f00d0001', proto: 2, fleet: 0, bat: 77, chg: false, rssi: -40, pressed: true, rejoin: false, named: false, chosen: true, lage: 'quer', ver: '1.0.0', board: 'buzzerboard-rev1', hw: 3 };
  t.push(join);
  await t.tick(50);
  assert.deepEqual(t.sent('game', 'admit').map((c) => [c.mac, c.n]), [['02:00:00:00:00:11', 4]], 'its stored number');
  assert.deepEqual(t.events('player.joined'), [
    { number: 4, buzzer: '02:00:00:00:00:11', device: 4, person: 1, people: 1, online: true, named: false, chosen: true, lead: false, battery: 77, charging: false, rssi: -40, orientation: 'sideways', rest: null, mapping: null, meets: null, firmware: 'f00d0001', version: '1.0.0', board: 'buzzerboard-rev1', caps: ['keys', 'buzz'], avatar: null, operator: false, kid: false },
  ]);
  assert.deepEqual(t.inputs('press'), [{ buzzer: '02:00:00:00:00:11', player: null }]);
  t.push({ ns: 'game', ev: 'device', n: 4, mac: '02:00:00:00:00:11', fw: 'f00d0001', proto: 2, bat: 76, chg: false, rssi: -40, round: 0, seq: 1, named: false, chosen: true, lage: 'quer', ver: '1.0.0', board: 'buzzerboard-rev1', hw: 3 });
  t.push(join);
  await t.tick(50);
  assert.equal(t.events('player.joined').length, 1);
  assert.deepEqual(t.events('player.changed'), [{ number: 4, battery: 76 }]);
  assert.deepEqual(t.inputs('press').at(-1), { buzzer: '02:00:00:00:00:11', player: 4 });
});

test('the big button during login: buzzer.pressed with the player, or null while it waits', async () => {
  const t = setup({ named: 2, anonymous: 0 });
  await t.run('hello', { api: 1, client: 'test', role: 'control' });
  await t.tick(50);
  await t.run('session.open');
  await t.tick(2000);
  const [a] = t.bridge.sim.devices;
  t.bridge.sim.press(a.n, 'buzz');
  await t.tick(50);
  assert.deepEqual(t.inputs('press').at(-1), { buzzer: a.mac, player: a.n });
  assert.equal(t.events('player.left').length, 0, 'a player who says "here" stays as it is');

  await t.run('session.set', { admission: 'manual' });
  t.bridge.sim.add({ count: 1, named: true });
  await t.tick(2000);
  const b = t.bridge.sim.devices.at(-1);
  t.bridge.sim.press(b.mac, 'buzz');
  await t.tick(50);
  assert.deepEqual(t.inputs('press').at(-1), { buzzer: b.mac, player: null });
  assert.equal(t.events('device.changed').filter((d) => d.waiting).length, 1, 'waiting is reported once');
});

test('status lines without lage keep the orientation; named and chosen as the line says', async () => {
  const t = await scriptedReady();
  await t.tick(50);
  await t.run('session.open');
  const mac = '02:00:00:00:00:21';
  const id = { ver: '1.0.0', board: 'buzzerboard-rev1', hw: 3 };
  t.push({ ns: 'game', ev: 'join', mac, n: 4, fw: 'aaaa0001', proto: 2, fleet: 0, bat: 80, chg: false, rssi: -50, pressed: true, rejoin: false, named: true, chosen: false, ...id });
  await t.tick(50);
  const joined = t.events('player.joined').at(-1);
  assert.deepEqual([joined.number, joined.named, joined.chosen], [4, true, false], 'plays visibly without a choice');
  t.push({ ns: 'game', ev: 'device', n: 4, mac, fw: 'aaaa0001', proto: 2, bat: 80, chg: false, rssi: -50, round: 0, seq: 1, named: true, chosen: false, lage: 'quer', ...id });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: 4, orientation: 'sideways' });
  t.push({ ns: 'game', ev: 'device', n: 4, mac, fw: 'aaaa0001', proto: 2, bat: 79, chg: false, rssi: -50, round: 0, seq: 2, named: true, chosen: false, ...id });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: 4, battery: 79 }, 'no lage: the orientation stays');
  t.push({ ns: 'game', ev: 'device', n: 4, mac, fw: 'aaaa0001', proto: 2, bat: 79, chg: false, rssi: -50, round: 0, seq: 3, named: false, chosen: true, ...id });
  await t.tick(50);
  assert.deepEqual(t.events('player.changed').at(-1), { number: 4, named: false, chosen: true });
});
