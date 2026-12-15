import { test } from 'node:test';
import assert from 'node:assert/strict';
import { setup, scriptedReady } from './helpers.js';

async function linked(opts) {
  const t = setup(opts);
  await t.run('hello', { api: 1, client: 'test', role: 'control' });
  await t.tick(50);
  return t;
}

test('device.changed: the fleet status of every buzzer outside a session', async () => {
  const t = await linked({ named: 2, anonymous: 0 });
  assert.equal('features' in t.events('bridge.status').at(-1), false, 'what a device can do stands in its caps');
  const changed = t.events('device.changed');
  assert.equal(new Set(changed.map((c) => c.buzzer)).size, 2);
  const d = t.bridge.sim.devices[0];
  assert.deepEqual(changed.find((c) => c.buzzer === d.mac), {
    buzzer: d.mac, number: null, waiting: null, info: null, mesh: null,
    status: {
      state: 'active', battery: d.bat, voltage: 3500 + d.bat * 7, charging: 'discharging', target: 'store',
      usb: false, wifi: false, firmware: 'b51d0001', update: 'idle', progress: 0, updateError: null, error: 0, rssi: d.rssi, age: 0,
    },
  });
  assert.equal((await t.run('state.get')).data.devices.length, 2);
});

test('device.set for the gateway: number, wifi, name, look, role, side, autoUpdate, target', async () => {
  const t = await linked({ named: 0, anonymous: 0 });
  const config = async () => (await t.run('state.get', { gateway: true })).data.gateway.config;
  assert.equal((await config()).number, null);
  assert.deepEqual((await t.run('device.set', { devices: 'gateway', number: 12 })).data, { number: 12 });
  assert.equal((await config()).number, 12);
  assert.equal((await t.run('device.set', { devices: 'gateway', number: 1000 })).error.code, 'bad_args');
  assert.deepEqual((await t.run('device.set', { devices: 'gateway', number: null })).data, { number: null });
  await t.run('device.set', { devices: 'gateway', number: 7 });

  const secret = 'pa55word-for-the-test';
  const wifi = async (w) => (await t.run('device.set', { devices: 'gateway', wifi: w })).error?.code;
  assert.equal(await wifi({ ssid: '', password: secret }), 'bad_args');
  assert.equal(await wifi({ ssid: 'x'.repeat(33), password: secret }), 'bad_args');
  assert.equal(await wifi({ ssid: 'ä'.repeat(17), password: secret }), 'bad_args', '34 bytes');
  assert.equal(await wifi({ ssid: 'Office', password: 'short' }), 'bad_args');
  assert.equal(await wifi({ ssid: 'Office', password: 'pässwort-mit-umlaut' }), 'bad_args');
  assert.equal(await wifi({ ssid: 'Office' }), 'bad_args');
  assert.deepEqual((await t.run('device.set', { devices: 'gateway', wifi: { ssid: 'Office', password: secret } })).data, { wifi: { count: 1 } });
  assert.deepEqual((await t.run('device.set', { devices: 'gateway', wifi: { ssid: 'Open', password: '' } })).data, { wifi: { count: 1 } });
  assert.ok(!JSON.stringify(t.got).includes(secret), 'the password appears in no event and no reply');

  const all = await t.run('device.set', { devices: 'gateway', name: 'buzzer-12-koi', look: Array(24).fill('#FF0800'), role: 'teacher', side: true, autoUpdate: false, target: 'event' });
  assert.deepEqual(all.data, { name: 'buzzer-12-koi', look: Array(24).fill('#ff0800'), role: 'teacher', side: true, autoUpdate: false, target: 'event' });
  assert.deepEqual(await config(), { number: 7, wifiCount: 1, target: 'event', name: 'buzzer-12-koi', look: true, role: 'teacher', side: true, autoUpdate: false });
  assert.deepEqual((await t.run('device.set', { devices: 'gateway', look: [] })).data, { look: [] });
  for (const args of [{ name: 'Buzzer 12' }, { look: ['#ff0000'] }, { role: 'lead' }, { side: 1 }, { brightness: 8 }, {}]) {
    assert.equal((await t.run('device.set', { devices: 'gateway', ...args })).error.code, 'bad_args', JSON.stringify(args));
  }
});

test('device.do and device.set for buzzers; refusals pass through, brightness also in a session', async () => {
  const t = await linked({ named: 1, anonymous: 0 });
  const mac = t.bridge.sim.devices[0].mac;
  assert.deepEqual((await t.run('device.do', { devices: 'all', action: 'update' })).data, {});
  assert.deepEqual((await t.run('device.do', { devices: 'all', action: 'update', pr: 481 })).data, {});
  assert.equal((await t.run('device.do', { devices: 'all', action: 'update', pr: 0 })).error.code, 'bad_args');
  assert.deepEqual((await t.run('device.set', { devices: 'all', target: 'event' })).data, { target: 'event' });
  assert.equal(t.events('device.changed').at(-1).status.target, 'event');
  assert.equal((await t.run('device.set', { devices: 'all', target: 'full' })).error.code, 'bad_args');
  assert.deepEqual((await t.run('device.do', { devices: 'all', action: 'off' })).data, {});
  assert.deepEqual((await t.run('device.do', { devices: [mac.toUpperCase()], action: 'maintenance' })).data, {});
  assert.equal((await t.run('device.do', { devices: [12], action: 'maintenance' })).error.code, 'bad_args');
  assert.equal((await t.run('device.do', { devices: 'all', action: 'maintenance' })).error.code, 'bad_args', 'maintenance goes to one buzzer');
  assert.equal((await t.run('device.do', { devices: 'gateway', action: 'off' })).error.code, 'bad_args');
  assert.deepEqual((await t.run('device.set', { devices: 'all', brightness: 64 })).data, { brightness: 64 });
  assert.equal((await t.run('device.set', { devices: 'all', brightness: 256 })).error.code, 'bad_args');

  await t.run('session.open');
  const refused = (await t.run('device.do', { devices: 'all', action: 'off' })).error;
  assert.equal(refused.code, 'session_active');
  assert.deepEqual((await t.run('device.set', { devices: 'all', brightness: 8 })).data, { brightness: 8 });
});

test('device ops of the hub menus: the buzzers answer with device.changed info', async () => {
  const t = await linked({ named: 2, anonymous: 0 });
  const [a, b] = t.bridge.sim.devices.map((d) => d.mac);
  const ops = [];
  t.bridge.link.on('tx', (o) => o.ns === 'fleet' && o.cmd === 'op' && ops.push(o));
  const info = (mac) => t.events('device.changed').filter((d) => d.buzzer === mac && d.info).at(-1)?.info;

  assert.deepEqual((await t.run('device.do', { devices: [a], action: 'identify', seconds: 5 })).data, {});
  await t.tick(20);
  assert.deepEqual(ops.at(-1), { ns: 'fleet', cmd: 'op', op: 'identify', arg: 5, targets: [a], id: ops.at(-1).id });
  assert.equal(info(a).board, t.bridge.sim.devices[0].board);
  assert.equal(info(b), undefined, 'only the listed buzzer answers');

  await t.run('device.do', { devices: 'all', action: 'park', on: true });
  await t.run('device.set', { devices: [b], orientation: 'flat', role: 'teacher', autoUpdate: false, side: true, save: 'gentle' });
  await t.tick(20);
  assert.deepEqual(ops.slice(-6).map((o) => [o.op, o.arg, o.value, o.targets]), [
    ['park', 1, undefined, undefined],
    ['role', 1, undefined, [b]],
    ['autoupdate', 0, undefined, [b]],
    ['equip', 1, 1, [b]],
    ['lage', 4, undefined, [b]],
    ['save', 1, undefined, [b]],
  ]);
  assert.deepEqual([info(a).parked, info(b).parked, info(b).teacher, info(b).autoUpdate, info(b).orientation], [true, true, true, false, 'flat']);
  assert.equal((await t.run('state.get')).data.devices.find((d) => d.buzzer === b).info.teacher, true);

  // Anonymous only towards more protection; join and move need a session.
  assert.equal((await t.run('device.set', { devices: [a], anonymous: false })).error.code, 'bad_args');
  assert.deepEqual((await t.run('device.set', { devices: [a], anonymous: true })).data, { anonymous: true });
  assert.equal((await t.run('device.do', { devices: [a], action: 'join' })).error.code, 'no_session');
  assert.equal((await t.run('device.do', { devices: 'all', action: 'forget' })).error.code, 'bad_args', 'forget names its buzzers');
  assert.equal((await t.run('device.set', { devices: 'all', role: 'teacher' })).error.code, 'bad_args', 'a role for one buzzer at a time');
  assert.equal((await t.run('device.do', { devices: [a], action: 'light' })).error.code, 'bad_args');
  assert.equal((await t.run('device.do', { devices: [a], action: 'reboot', seconds: 3 })).error.code, 'bad_args');
  assert.equal((await t.run('device.set', { devices: Array(33).fill(a) })).error.code, 'bad_args');
});

test('device.do join brings a buzzer into the running session', async () => {
  const t = await linked({ named: 2, anonymous: 0 });
  await t.run('session.open', { login: false });
  await t.tick(500);
  const out = t.bridge.sim.devices.find((d) => !d.admitted);
  assert.ok(out, 'a buzzer outside the session');
  const ops = [];
  t.bridge.link.on('tx', (o) => o.ns === 'fleet' && o.cmd === 'op' && ops.push(o));
  assert.deepEqual((await t.run('device.do', { devices: [out.mac], action: 'join' })).data, {});
  await t.tick(1000);
  assert.deepEqual([ops[0].op, ops[0].targets], ['join', [out.mac]]);
  assert.ok(t.players().some((p) => p.mac === out.mac), 'it plays');
});

test('mesh.test: the test on the LEDs, the table as device.changed, the status in state.get', async () => {
  const t = await linked({ named: 2, anonymous: 0 });
  const [a] = t.bridge.sim.devices.map((d) => d.mac);
  assert.deepEqual((await t.run('mesh.test', { mode: 'slow', seconds: 60 })).data, { mode: 'slow', seconds: 60 });
  await t.tick(20);
  const node = t.events('device.changed').filter((d) => d.buzzer === a && d.mesh).at(-1);
  assert.deepEqual([node.mesh.hops, node.mesh.lost, node.mesh.parent], [1, false, '02:5a:00:00:00:00']);
  const g = (await t.run('state.get', { gateway: true })).data.gateway.mesh;
  assert.deepEqual([g.root, g.test, g.testLeft, g.neighbors.length, g.neighbors[0].buzzer], [true, 'slow', 60, 2, a]);
  assert.deepEqual((await t.run('mesh.test', { mode: 'off' })).data, { mode: 'off', seconds: 0 });
  assert.deepEqual((await t.run('mesh.test')).data, { mode: 'tree', seconds: 300 });
  for (const args of [{ mode: 'fast' }, { seconds: 5 }, { seconds: 3601 }]) {
    assert.equal((await t.run('mesh.test', args)).error.code, 'bad_args', JSON.stringify(args));
  }
});

test('unsupported without fleet, config or mesh in the hello', async () => {
  const t = await scriptedReady({ hello: { spaces: { link: 0, game: 0 } } });
  const cases = [
    ['device.do', { devices: 'all', action: 'off' }],
    ['device.set', { devices: 'all', brightness: 8 }],
    ['device.set', { devices: 'gateway', name: 'a' }],
    ['device.set', { devices: 'gateway', wifi: { ssid: 'a', password: '' } }],
    ['mesh.test', {}],
  ];
  for (const [cmd, args] of cases) {
    const r = await t.run(cmd, args);
    assert.equal(r.error?.code, 'unsupported', cmd);
  }
  const s = (await t.run('state.get', { gateway: true })).data;
  assert.deepEqual([s.gateway.config, s.gateway.mesh, s.network], [null, null, null]);
  assert.equal(t.sent('fleet').length + t.sent('config').length + t.sent('mesh').length, 0);
});

test('input key from the keys of the device on the cable; gateway.error for errors that answer no command', async () => {
  const t = await scriptedReady();
  t.push({ ns: 'game', ev: 'remote', key: 'enter' }, { ns: 'game', ev: 'remote', key: 'up' });
  t.push({ ns: 'link', ev: 'error', code: 'bad_json', refNs: '', refCmd: '', msg: 'not JSON' });
  t.push({ ns: 'link', ev: 'error', id: 999, code: 'bad_field', refNs: 'game', refCmd: 'round', field: 'keys', msg: 'late' });
  await t.tick(50);
  assert.deepEqual(t.inputs('key', 'gateway'), [{ key: 'center' }, { key: 'up' }]);
  assert.deepEqual(t.events('gateway.error'), [{ code: 'bad_json', message: 'not JSON', field: null }]);
});

test('state.get with gateway, network.offer and network.pair: the network key of the device on the cable', async () => {
  const t = await linked({ named: 1, anonymous: 0 });
  const s = (await t.run('state.get', { gateway: true })).data.network;
  assert.equal(s.keyed, true);
  assert.equal(s.network, '5a3c');
  assert.deepEqual(s.keyless, []);
  const keyless = Array.from({ length: 12 }, (_, i) => ({
    mac: `aa:bb:cc:dd:ee:${String(i).padStart(2, '0')}`, name: `buzzer-${i}`, board: 'buzzerboard-rev1', version: '1.0.0', rssi: -60, age: i,
  }));
  t.bridge.sim.net.keyless = keyless;
  const k = (await t.run('state.get', { gateway: true })).data.network.keyless;
  assert.equal(k.length, 12);
  assert.deepEqual(k[11], { buzzer: 'aa:bb:cc:dd:ee:11', name: 'buzzer-11', board: 'buzzerboard-rev1', version: '1.0.0', rssi: -60, age: 11 });
  t.bridge.sim.net.keyless = [];
  assert.deepEqual((await t.run('network.offer')).data, { created: false, network: '5a3c', seconds: 10 });
  assert.deepEqual((await t.run('network.pair', { on: true })).data, { phase: 'searching', buzzer: null, name: null, directions: null });
  assert.equal((await t.run('network.pair', {})).error.code, 'bad_args');
  assert.deepEqual((await t.run('network.pair', { on: false })).data.phase, 'off');
  t.bridge.sim.net.keyed = false;
  assert.equal((await t.run('network.pair', { on: true })).error.code, 'no_key');
  assert.deepEqual((await t.run('network.offer')).data, { created: true, network: '5a3c', seconds: 10 });
  assert.ok(!JSON.stringify(t.got).includes('"key"'), 'no reply carries a key');
});
