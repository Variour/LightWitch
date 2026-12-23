import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { startMockServer } from './test-helpers.js';

const SELF = '11:22:33:44:55:66';
const ONLINE_PEER = '22:33:44:55:66:77';   // wifiConnected, outdated firmware
const NO_WIFI_PEER = '33:44:55:66:77:88';  // hasWifiNetworks, not connected
const NEW_DEVICE = '66:77:88:99:aa:bb';    // discovered, no WiFi networks yet

let mockServer, get, post, connectWs, tick;
before(async () => {
  mockServer = await startMockServer();
  ({ get, post, connectWs, tick } = mockServer);
});
after(() => mockServer.stop());

const peers = async () => (await get('/api/peers')).body;
const peer = async mac => (await peers()).peers.find(p => p.mac === mac);

describe('WebSocket /ws', () => {
  test('sends the current state to a new client', async () => {
    const { ws, next } = await connectWs();
    const [state, groups, audioGroups, event] = await Promise.all(
      ['peers', 'groups', 'audioGroups', 'event'].map(next));
    assert.equal(state.self.mac, SELF);
    assert.ok(state.peers.some(p => p.mac === ONLINE_PEER));
    assert.ok(state.discoveredPeers.some(p => p.mac === NEW_DEVICE));
    assert.equal(state.wifiSingleClientMode, false);
    assert.ok(groups.list.some(g => g.id === 0));
    assert.ok(audioGroups.list.some(g => g.id === 0));
    assert.equal(event.eventType, 'buzz.press');
    ws.close();
  });
});

describe('POST /api/peers/setgroup', () => {
  test('reassigns a light of this device and broadcasts it', async () => {
    const { ws, next } = await connectWs();
    await next('peers');
    assert.equal((await post('/api/peers/setgroup', { mac: SELF, lightIndex: 0, groupId: 2 })).status, 200);
    const { self } = await next('peers');
    assert.equal(self.lights.find(l => l.index === 0).groupId, 2);
    ws.close();
  });

  test('accepts a remote device without changing its state here', async () => {
    const before = await peer(ONLINE_PEER);
    assert.equal((await post('/api/peers/setgroup', { mac: ONLINE_PEER, lightIndex: 0, groupId: 2 })).status, 200);
    assert.deepEqual(await peer(ONLINE_PEER), before);
  });
});

describe('POST /api/peers/setaudiogroup', () => {
  test('moves the own speaker to a group and takes over its volume', async () => {
    assert.equal((await post('/api/peers/setaudiogroup', { mac: SELF, audioGroupId: 1 })).status, 200);
    const { sound } = (await peers()).self;
    assert.equal(sound.audioGroupId, 1);
    assert.equal(sound.volume, 150);  // volume of the audio group "Living Room Speakers"
  });

  test('ignores an unknown audio group', async () => {
    assert.equal((await post('/api/peers/setaudiogroup', { mac: SELF, audioGroupId: 7 })).status, 200);
    assert.equal((await peers()).self.sound.audioGroupId, 1);
  });
});

describe('POST /api/peers/setvolume', () => {
  test('overrides the group volume, clamped to the allowed range', async () => {
    await post('/api/peers/setvolume', { mac: SELF, volume: 999, overrideEnabled: true });
    let { sound } = (await peers()).self;
    assert.equal(sound.volumeOverrideEnabled, true);
    assert.equal(sound.volume, 200);
    await post('/api/peers/setvolume', { mac: SELF, volume: 1, overrideEnabled: true });
    ({ sound } = (await peers()).self);
    assert.equal(sound.volume, 50);
  });

  test('follows the group again once the override is off', async () => {
    await post('/api/peers/setvolume', { mac: SELF, overrideEnabled: false });
    const { sound } = (await peers()).self;
    assert.equal(sound.volumeOverrideEnabled, false);
    assert.equal(sound.volume, 150);
  });
});

test('POST /api/peers/setscenesync is accepted', async () => {
  assert.deepEqual(await post('/api/peers/setscenesync', { mac: SELF, enabled: false }), { status: 200, body: { ok: true } });
});

describe('POST /api/peers/checkupdate', () => {
  test('runs a peer through checking and back to idle', async () => {
    assert.equal((await post('/api/peers/checkupdate', { mac: ONLINE_PEER })).status, 200);
    assert.equal((await peer(ONLINE_PEER)).fwState, 'checking');
    tick(2000);
    assert.equal((await peer(ONLINE_PEER)).fwState, 'idle');
  });

  test('rejects a peer without WiFi', async () => {
    const { status, body } = await post('/api/peers/checkupdate', { mac: NO_WIFI_PEER });
    assert.equal(status, 409);
    assert.equal(body.error, 'peer not connected to WiFi');
  });
});

describe('POST /api/peers/triggerupdate', () => {
  test('rejects a peer without WiFi, accepts it on standby in single-client mode', async () => {
    assert.equal((await post('/api/peers/triggerupdate', { mac: NO_WIFI_PEER })).status, 409);
    await post('/api/mesh/wifipolicy', { enabled: true });
    assert.equal((await post('/api/peers/triggerupdate', { mac: NO_WIFI_PEER })).status, 200);
    await post('/api/mesh/wifipolicy', { enabled: false });
  });

  test('runs a peer through a full install and broadcasts every step', async () => {
    for (const ms of [2000, 5000, 3000]) tick(ms);  // let the install started above finish
    const { ws, next } = await connectWs();
    await next('peers');
    const fwState = async () => (await next('peers')).peers.find(p => p.mac === ONLINE_PEER).fwState;
    const oldVersion = (await peer(ONLINE_PEER)).version;
    const { latestVersion } = (await get('/api/update/status')).body;

    await post('/api/peers/triggerupdate', { mac: ONLINE_PEER });
    assert.equal(await fwState(), 'checking');
    tick(2000);
    assert.equal(await fwState(), 'downloading');
    assert.equal((await peer(ONLINE_PEER)).version, oldVersion);
    tick(5000);
    assert.equal(await fwState(), 'done');
    tick(3000);
    assert.equal(await fwState(), 'idle');
    assert.equal((await peer(ONLINE_PEER)).version, latestVersion);
    ws.close();
  });
});

describe('setting up a discovered device', () => {
  test('a config push brings it onto WiFi, an update makes it a full peer', async () => {
    const discovered = async () => (await peers()).discoveredPeers.find(p => p.mac === NEW_DEVICE);
    assert.equal((await discovered()).wifiConnected, false);

    await post('/api/peers/pushconfig', { mac: NEW_DEVICE });
    tick(2000);
    assert.equal((await discovered()).wifiConnected, true);

    await post('/api/peers/triggerupdate', { mac: NEW_DEVICE });
    assert.equal(await peer(NEW_DEVICE), undefined);
    tick(3000);
    assert.equal(await discovered(), undefined);
    const graduated = await peer(NEW_DEVICE);
    assert.equal(graduated.name, 'New Device');
    assert.equal(graduated.version, (await peers()).self.version);
  });
});

describe('POST /api/mesh/*', () => {
  test('wifipolicy switches single-client mode and broadcasts it', async () => {
    const { ws, next } = await connectWs();
    await next('peers');
    await post('/api/mesh/wifipolicy', { enabled: true });
    assert.equal((await next('peers')).wifiSingleClientMode, true);
    await post('/api/mesh/wifipolicy', {});
    assert.equal((await next('peers')).wifiSingleClientMode, false);
    ws.close();
  });

  test('search and wifiretry are accepted', async () => {
    assert.equal((await post('/api/mesh/search')).status, 200);
    assert.equal((await post('/api/mesh/wifiretry')).status, 200);
  });
});
