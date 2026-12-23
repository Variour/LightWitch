import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { startMockServer } from './test-helpers.js';

let mockServer, get, post, connectWs, tick;
before(async () => {
  mockServer = await startMockServer();
  ({ get, post, connectWs, tick } = mockServer);
});
after(() => mockServer.stop());

const status = async () => (await get('/api/update/status')).body;
const self = async () => (await get('/api/peers')).body.self;

// The tests below run in order and share one device: boot, check, WiFi loss,
// install, reboot.
describe('/api/update', () => {
  test('starts with the check at boot and finds an update', async () => {
    assert.equal((await status()).state, 'checking');
    assert.equal((await post('/api/update/apply')).status, 400);
    tick(3000);
    const s = await status();
    assert.equal(s.state, 'idle');
    assert.equal(s.hasUpdate, true);
    assert.equal(s.latestVersion, '9999.99.99.0');
  });

  test('check reports checking, then the result', async () => {
    await post('/api/update/check');
    assert.equal((await status()).state, 'checking');
    assert.equal((await self()).fwState, 'checking');
    tick(2000);
    assert.equal((await status()).state, 'idle');
    assert.equal((await self()).fwState, 'idle');
  });

  test('check and trigger end in the error state without WiFi', async () => {
    const { connected } = (await get('/api/wifi')).body;
    await post('/api/wifi/delete', { ssid: connected });

    assert.equal((await post('/api/update/trigger')).status, 200);
    let s = await status();
    assert.equal(s.state, 'error');
    assert.equal(s.error, 'not connected to WiFi');
    assert.equal(s.hasUpdate, true);
    assert.equal((await self()).fwState, 'error');

    assert.equal((await post('/api/update/check')).status, 200);
    s = await status();
    assert.equal(s.state, 'error');
    assert.equal(s.hasUpdate, false);
  });

  test('check connects on demand in single-client mode', async () => {
    await post('/api/mesh/wifipolicy', { enabled: true });
    await post('/api/update/check');
    const s = await status();
    assert.equal(s.state, 'checking');
    assert.equal(s.error, undefined);
    tick(2000);
    assert.equal((await status()).hasUpdate, true);
    await post('/api/mesh/wifipolicy', { enabled: false });
  });

  test('trigger installs a known update: progress, reboot, new version', async () => {
    await post('/api/wifi/add', { ssid: 'HomeNetwork', password: 'x' });
    tick(1500);
    const { latestVersion } = await status();
    const { ws, next, closed } = await connectWs();
    await next('peers');

    await post('/api/update/trigger');
    assert.equal((await next('peers')).self.fwState, 'downloading');
    tick(2500);
    assert.equal((await status()).progress, 50);
    tick(2500);
    assert.equal((await status()).state, 'done');
    assert.equal((await next('peers')).self.fwState, 'done');

    tick(1500);
    await closed;  // the device drops its connections and stops answering
    assert.equal(ws.readyState, ws.CLOSED);
    assert.equal((await get('/api/config')).status, 503);
    const rejected = await connectWs();
    await rejected.closed;

    tick(4000);
    const s = await status();
    assert.equal(s.state, 'idle');
    assert.equal(s.hasUpdate, false);
    assert.equal(s.currentVersion, latestVersion);
    assert.equal((await self()).version, latestVersion);
    assert.equal((await get('/api/config')).body.version, latestVersion);
  });

  test('trigger checks first when no update is known', async () => {
    await post('/api/update/trigger');
    assert.equal((await status()).state, 'checking');
    tick(2000);
    assert.equal((await status()).hasUpdate, true);
  });

  test('apply installs the update found by the last check', async () => {
    assert.equal((await post('/api/update/apply')).status, 200);
    assert.equal((await status()).state, 'downloading');
    tick(5000);
    tick(1500);
    tick(4000);
    assert.equal((await status()).currentVersion, '9999.99.99.0');
  });
});

describe('/api/update/prs', () => {
  test('lists open PR builds after a refresh', async () => {
    assert.deepEqual((await get('/api/update/prs')).body, { state: 'idle', prs: [] });
    await post('/api/update/prs/refresh');
    assert.equal((await get('/api/update/prs')).body.state, 'loading');
    tick(800);
    const { state, prs } = (await get('/api/update/prs')).body;
    assert.equal(state, 'done');
    assert.ok(prs.some(p => p.tag === 'pr-391'));
  });

  test('installing a PR build tracks it, an empty tag returns to stable', async () => {
    const install = async tag => {
      assert.equal((await post('/api/update/apply-pr', { tag })).status, 200);
      tick(5000);
      tick(1500);
      tick(4000);
    };
    await install('pr-391');
    assert.equal((await status()).currentVersion, 'pr-391-dev');
    assert.equal((await get('/api/config')).body.prTrack, 'pr-391');
    await install('');
    assert.equal((await get('/api/config')).body.prTrack, '');
  });

  test('refresh and install are refused while PR installs are disabled', async () => {
    await post('/api/config', { prOtaEnabled: false });
    assert.equal((await post('/api/update/prs/refresh')).status, 403);
    assert.equal((await post('/api/update/apply-pr', { tag: 'pr-391' })).status, 403);
  });
});
