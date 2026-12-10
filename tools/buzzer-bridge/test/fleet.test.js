import { test } from 'node:test';
import assert from 'node:assert/strict';
import { setup, scriptedReady } from './helpers.js';

async function linked(opts) {
  const t = setup(opts);
  await t.run('hello', { api: 1, client: 'test', role: 'control' });
  await t.tick(50);
  return t;
}

test('the simulator names fleet and config; fleet.status of every buzzer outside a session', async () => {
  const t = await linked({ named: 2, anonymous: 0 });
  assert.deepEqual(t.events('bridge.status').at(-1).features, ['avatar', 'beat', 'config', 'core', 'countdown', 'direct', 'fleet', 'lage2', 'latejoin', 'room', 'scene', 'sound', 'tilt', 'verdict']);
  const status = t.events('fleet.status');
  assert.equal(status.length, 2);
  const d = t.bridge.sim.devices[0];
  assert.deepEqual(status[0], {
    buzzer: d.mac, number: null, state: 'active', battery: d.bat, voltage: 3500 + d.bat * 7, charging: 'discharging', target: 'store',
    usb: false, wifi: false, firmware: 'b51d0001', update: 'idle', progress: 0, updateError: null, error: 0, rssi: d.rssi, age: 0,
  });
});

test('gateway.number, gateway.wifi and gateway.config: the device on the cable', async () => {
  const t = await linked({ named: 0, anonymous: 0 });
  assert.deepEqual((await t.run('gateway.number')).data, { number: null });
  assert.deepEqual((await t.run('gateway.number', { number: 12 })).data, { number: 12 });
  assert.deepEqual((await t.run('gateway.number')).data, { number: 12 });
  assert.equal((await t.run('gateway.number', { number: 1000 })).error.code, 'bad_args');
  assert.deepEqual((await t.run('gateway.number', { number: null })).data, { number: null });
  await t.run('gateway.number', { number: 7 });

  const secret = 'pa55word-for-the-test';
  assert.equal((await t.run('gateway.wifi', { ssid: '', password: secret })).error.code, 'bad_args');
  assert.equal((await t.run('gateway.wifi', { ssid: 'x'.repeat(33), password: secret })).error.code, 'bad_args');
  assert.equal((await t.run('gateway.wifi', { ssid: 'ä'.repeat(17), password: secret })).error.code, 'bad_args', '34 bytes');
  assert.equal((await t.run('gateway.wifi', { ssid: 'Office', password: 'short' })).error.code, 'bad_args');
  assert.equal((await t.run('gateway.wifi', { ssid: 'Office', password: 'pässwort-mit-umlaut' })).error.code, 'bad_args');
  assert.equal((await t.run('gateway.wifi', { ssid: 'Office' })).error.code, 'bad_args');
  assert.deepEqual((await t.run('gateway.wifi', { ssid: 'Office', password: secret })).data, { count: 1 });
  assert.deepEqual((await t.run('gateway.wifi', { ssid: 'Open', password: '' })).data, { count: 1 });
  assert.ok(!JSON.stringify(t.got).includes(secret), 'the password appears in no event and no reply');

  assert.deepEqual((await t.run('gateway.config')).data, { firmware: 'b51d0001', number: 7, wifiCount: 1, target: 'store', name: 'buzzer-sim', role: 'player' });
});

test('fleet commands; refusals pass through, brightness also in a session', async () => {
  const t = await linked({ named: 1, anonymous: 0 });
  const mac = t.bridge.sim.devices[0].mac;
  assert.deepEqual((await t.run('fleet.update')).data, {});
  assert.deepEqual((await t.run('fleet.update', { pr: 481 })).data, {});
  assert.equal((await t.run('fleet.update', { pr: 0 })).error.code, 'bad_args');
  assert.deepEqual((await t.run('fleet.charge', { target: 'event' })).data, {});
  assert.equal(t.events('fleet.status').at(-1).target, 'event');
  assert.equal((await t.run('fleet.charge', { target: 'full' })).error.code, 'bad_args');
  assert.deepEqual((await t.run('fleet.off')).data, {});
  assert.deepEqual((await t.run('fleet.maintenance', { buzzer: mac.toUpperCase() })).data, {});
  assert.equal((await t.run('fleet.maintenance', { buzzer: 12 })).error.code, 'bad_args');
  assert.deepEqual((await t.run('fleet.brightness', { level: 64 })).data, { level: 64 });
  assert.equal((await t.run('fleet.brightness', { level: 256 })).error.code, 'bad_args');

  await t.run('session.open');
  const refused = (await t.run('fleet.off')).error;
  assert.equal(refused.code, 'session_active');
  assert.deepEqual((await t.run('fleet.brightness', { level: 8 })).data, { level: 8 });
});

test('unsupported without fleet or config in the hello', async () => {
  const t = await scriptedReady({ hello: { spaces: { link: 0, game: 0 } } });
  for (const [cmd, args] of [['fleet.off', {}], ['fleet.brightness', { level: 8 }], ['gateway.config', {}], ['gateway.wifi', { ssid: 'a', password: '' }]]) {
    const r = await t.run(cmd, args);
    assert.equal(r.error?.code, 'unsupported', cmd);
  }
  assert.equal(t.sent('fleet').length + t.sent('config').length, 0);
});

test('gateway.key from the keys of the device on the cable; gateway.error for errors that answer no command', async () => {
  const t = await scriptedReady();
  t.push({ ns: 'game', ev: 'remote', key: 'enter' }, { ns: 'game', ev: 'remote', key: 'up' });
  t.push({ ns: 'link', ev: 'error', code: 'bad_json', refNs: '', refCmd: '', msg: 'not JSON' });
  t.push({ ns: 'link', ev: 'error', id: 999, code: 'bad_field', refNs: 'game', refCmd: 'round', field: 'keys', msg: 'late' });
  await t.tick(50);
  assert.deepEqual(t.events('gateway.key'), [{ key: 'center' }, { key: 'up' }]);
  assert.deepEqual(t.events('gateway.error'), [{ code: 'bad_json', message: 'not JSON', field: null }]);
});

test('network.status, network.offer and network.pair: the network key of the device on the cable', async () => {
  const t = await linked({ named: 1, anonymous: 0 });
  const s = (await t.run('network.status')).data;
  assert.equal(s.keyed, true);
  assert.equal(s.network, '5a3c');
  assert.deepEqual(s.keyless, []);
  const keyless = Array.from({ length: 12 }, (_, i) => ({
    mac: `aa:bb:cc:dd:ee:${String(i).padStart(2, '0')}`, name: `buzzer-${i}`, board: 'buzzerboard-rev1', version: '1.0.0', rssi: -60, age: i,
  }));
  t.bridge.sim.net.keyless = keyless;
  const k = (await t.run('network.status')).data.keyless;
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
