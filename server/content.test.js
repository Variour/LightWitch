import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { startMockServer } from './test-helpers.js';

let mockServer, get, post, connectWs, tick, baseUrl;
before(async () => {
  mockServer = await startMockServer();
  ({ get, post, connectWs, tick, baseUrl } = mockServer);
});
after(() => mockServer.stop());

describe('scenes', () => {
  const list = async () => (await get('/api/scenes')).body.scenes;

  test('creates a scene with one black frame, clamping its size', async () => {
    const { status, body } = await post('/api/scenes/create', { name: 'Test', w: 500, h: 2 });
    assert.equal(status, 200);
    const scene = (await get(`/api/scenes/get?id=${body.id}`)).body;
    assert.equal(scene.name, 'Test');
    assert.equal(scene.w, 200);
    assert.equal(scene.h, 2);
    assert.equal(scene.frames.length, 1);
    assert.equal(scene.frames[0].length, 400);
    assert.ok(scene.frames[0].every(c => c === '000000'));
  });

  test('saves frames and lists the frame count without the frames', async () => {
    const frames = [['ff0000'], ['00ff00'], ['0000ff']];
    assert.equal((await post('/api/scenes/save', { id: 'rgb', name: 'RGB', w: 1, h: 1, frames })).status, 200);
    assert.deepEqual((await list()).find(s => s.id === 'rgb'), { id: 'rgb', name: 'RGB', w: 1, h: 1, fc: 3 });
    assert.deepEqual((await get('/api/scenes/get?id=rgb')).body.frames, frames);
  });

  test('rejects a save without id', async () => {
    assert.equal((await post('/api/scenes/save', { name: 'x' })).status, 400);
  });

  test('deletes a scene', async () => {
    await post('/api/scenes/delete', { id: 'rgb' });
    assert.equal((await get('/api/scenes/get?id=rgb')).status, 404);
    assert.ok(!(await list()).some(s => s.id === 'rgb'));
  });

  test('reports no sync conflicts and accepts a resolution', async () => {
    assert.deepEqual((await get('/api/scenes/sync/conflicts')).body, { conflicts: [], peerScenes: [] });
    assert.equal((await post('/api/scenes/sync/resolve', { id: 'x' })).status, 200);
  });
});

describe('light groups', () => {
  const groups = async () => (await get('/api/config')).body.groups;

  test('creates, updates and deletes a group; its lights fall back to Default', async () => {
    const { body: { id } } = await post('/api/groups/create', { name: 'Garden' });
    assert.equal((await groups()).find(g => g.id === id).name, 'Garden');
    assert.equal((await post('/api/groups/update', { id, brightness: 42 })).status, 200);
    assert.equal((await groups()).find(g => g.id === id).brightness, 42);

    await post('/api/lights/update', { index: 0, groupId: id });
    assert.equal((await post('/api/groups/delete', { id })).status, 200);
    assert.ok(!(await groups()).some(g => g.id === id));
    assert.equal((await get('/api/lights')).body.lights.find(l => l.index === 0).groupId, 0);
  });

  test('protects Default and reports an unknown group', async () => {
    assert.equal((await post('/api/groups/delete', { id: 0 })).status, 400);
    assert.equal((await post('/api/groups/delete', { id: 99 })).status, 404);
    assert.equal((await post('/api/groups/update', { id: 99 })).status, 404);
  });

  test('stops at the group limit', async () => {
    const created = [];
    let res;
    while ((res = await post('/api/groups/create')).status === 200) created.push(res.body.id);
    assert.equal(res.body.error, 'group limit reached');
    assert.equal((await groups()).length, 8);
    for (const id of created) await post('/api/groups/delete', { id });
  });
});

describe('audio groups', () => {
  test('broadcasts creation, a clamped volume and deletion', async () => {
    const { ws, next } = await connectWs();
    await next('audioGroups');
    const { body: { id } } = await post('/api/audiogroups/create', { name: 'Kitchen' });
    assert.equal((await next('audioGroups')).list.find(g => g.id === id).volume, 200);
    await post('/api/audiogroups/update', { id, volume: 10 });
    assert.equal((await next('audioGroups')).list.find(g => g.id === id).volume, 50);
    await post('/api/peers/setaudiogroup', { mac: '11:22:33:44:55:66', audioGroupId: id });
    await post('/api/audiogroups/delete', { id });
    assert.ok(!(await next('audioGroups')).list.some(g => g.id === id));
    assert.equal((await get('/api/sounds')).body.sounds[0].audioGroupId, 0);
    ws.close();
  });

  test('protects Default and reports an unknown group', async () => {
    assert.equal((await post('/api/audiogroups/delete', { id: 0 })).status, 400);
    assert.equal((await post('/api/audiogroups/delete', { id: 7 })).status, 404);
    assert.equal((await post('/api/audiogroups/update', { id: 7 })).status, 404);
  });
});

describe('playlists and playback', () => {
  const find = async id => (await get('/api/playlists')).body.playlists.find(p => p.id === id);

  test('creates, saves and deletes a playlist', async () => {
    const { body: { id } } = await post('/api/playlists/create', { name: 'Evening' });
    assert.deepEqual(await find(id), { id, name: 'Evening', loop: false, files: [] });
    await post('/api/playlists/save', { id, name: 'Evening', loop: true, files: ['doorbell.wav'] });
    assert.deepEqual((await find(id)).files, ['doorbell.wav']);
    assert.equal((await post('/api/playlists/delete', { id })).status, 200);
    assert.equal(await find(id), undefined);
    assert.equal((await post('/api/playlists/delete', { id })).status, 404);
  });

  test('rejects a save without id', async () => {
    assert.equal((await post('/api/playlists/save', { name: 'x' })).status, 400);
  });

  test('play needs a file or playlist and an existing audio group', async () => {
    assert.equal((await post('/api/audio/play/file', { audioGroupId: 0 })).status, 400);
    assert.equal((await post('/api/audio/play/file', { audioGroupId: 7, filename: 'a.wav' })).status, 404);
    assert.equal((await post('/api/audio/play/file', { audioGroupId: 0, filename: 'a.wav' })).status, 200);
    assert.equal((await post('/api/audio/play/playlist', { audioGroupId: 0 })).status, 400);
    assert.equal((await post('/api/audio/play/playlist', { audioGroupId: 7, playlistId: 'mockpl1' })).status, 404);
    assert.equal((await post('/api/audio/play/playlist', { audioGroupId: 0, playlistId: 'mockpl1' })).status, 200);
    assert.equal((await post('/api/audio/stop', { audioGroupId: 0 })).status, 200);
  });
});

describe('automations', () => {
  const all = async () => (await get('/api/automations')).body;

  test('fills up missing rules, updates and deletes', async () => {
    const { body: { index } } = await post('/api/automations/add', { eventType: 'buzz.reset' });
    const { automations, maxRulesPerBinding, maxActionsPerRule } = await all();
    const added = automations.find(a => a.index === index);
    assert.equal(added.rules.length, maxRulesPerBinding);
    assert.ok(added.rules.every(r => !r.exists && r.actions.length === maxActionsPerRule));

    await post('/api/automations/update', { index, eventType: 'buzz.press' });
    assert.equal((await all()).automations.find(a => a.index === index).eventType, 'buzz.press');
    assert.equal((await post('/api/automations/delete', { index })).status, 200);
    assert.ok(!(await all()).automations.some(a => a.index === index));
  });

  test('requires an event type and an existing binding', async () => {
    assert.equal((await post('/api/automations/add', {})).status, 400);
    assert.equal((await post('/api/automations/update', { index: 0, eventType: '' })).status, 400);
    assert.equal((await post('/api/automations/update', { index: 7 })).status, 404);
    assert.equal((await post('/api/automations/delete', { index: 7 })).status, 404);
  });
});

describe('events', () => {
  test('filters by type, honours the limit and clears with a broadcast', async () => {
    assert.equal((await get('/api/events')).body.events.length, 3);
    const press = (await get('/api/events?eventType=buzz.press')).body.events;
    assert.equal(press.length, 2);
    await post('/api/config', { eventLogLimit: 1 });
    assert.deepEqual((await get('/api/events')).body.events.map(e => e.order), [2]);

    const { ws, next } = await connectWs();
    await post('/api/events/clear');
    await next('eventsCleared');
    assert.deepEqual((await get('/api/events')).body.events, []);
    ws.close();
  });
});

describe('wifi', () => {
  const wifi = async () => (await get('/api/wifi')).body;

  test('moves a network and rejects moves past the end', async () => {
    assert.equal((await post('/api/wifi/move', { ssid: 'WorkWifi', direction: 'up' })).status, 200);
    assert.deepEqual((await wifi()).networks.slice(0, 2), ['WorkWifi', 'HomeNetwork']);
    assert.equal((await post('/api/wifi/move', { ssid: 'WorkWifi', direction: 'up' })).status, 400);
    assert.equal((await post('/api/wifi/move', { ssid: 'WorkWifi', direction: 'left' })).status, 400);
    assert.equal((await post('/api/wifi/move', { ssid: 'Nope', direction: 'up' })).status, 400);
    assert.equal((await post('/api/wifi/move', { direction: 'up' })).status, 400);
  });

  test('connects a new network once offline and holds the AP until confirmed', async () => {
    const self = async () => (await get('/api/peers')).body.self;
    await post('/api/wifi/delete', { ssid: 'HomeNetwork' });
    assert.equal((await wifi()).connected, null);
    assert.equal((await self()).wifiConnected, false);

    await post('/api/wifi/add', { ssid: 'Cabin', password: 'x' });
    tick(1500);
    assert.equal((await wifi()).connected, 'Cabin');
    assert.equal((await self()).wifiAwaitingApConfirm, true);
    await post('/api/wifi/confirm-disable-ap');
    assert.equal((await self()).wifiAwaitingApConfirm, false);
  });

  test('stops at five networks and requires an ssid to delete', async () => {
    while ((await wifi()).networks.length < 5) {
      await post('/api/wifi/add', { ssid: `Net${(await wifi()).networks.length}` });
    }
    assert.equal((await post('/api/wifi/add', { ssid: 'OneMore' })).status, 409);
    assert.equal((await post('/api/wifi/delete', {})).status, 400);
  });
});

describe('light test patterns', () => {
  test('the matrix test needs an existing light with more than one row', async () => {
    assert.equal((await post('/api/lights/test', { index: 1 })).status, 200);
    assert.equal((await post('/api/lights/test', { index: 0 })).status, 400);
    assert.equal((await post('/api/lights/test', { index: 9 })).status, 404);
  });

  test('test color and test sound need an existing output', async () => {
    assert.equal((await post('/api/lights/testcolor', { index: 0 })).status, 200);
    assert.equal((await post('/api/lights/testcolor', { index: 9 })).status, 404);
    assert.equal((await post('/api/sounds/test', { index: 0 })).status, 200);
    assert.equal((await post('/api/sounds/test', { index: 9 })).status, 404);
  });
});

describe('lamp', () => {
  const pixel = { ch: [{ k: 'ww', lm: 10, at: [0, 0] }, { k: 'ww', lm: 10, at: [1, 0] }, { k: 'ww', lm: 10, at: [2, 0] }] };
  const lamp = light => ({
    format: 'lightwitch-lamp', version: 1, name: 'Tea light',
    types: { a: { area: 400, pixels: [pixel, pixel] } },
    outputs: [{ id: 'A', light, modules: [{ t: 'a', p: [0, 0, 0], n: [0, 0, 1], u: [0, 1, 0] }] }],
  });

  test('loads a lamp file, sizes its light and deletes it again', async () => {
    assert.equal((await get('/api/lamp/file')).status, 404);
    assert.equal((await post('/api/lamp', lamp(0))).status, 200);
    const { loaded, name, pixels, families } = (await get('/api/lamp')).body;
    assert.equal(loaded, true);
    assert.equal(name, 'Tea light');
    assert.equal(pixels, 2);
    assert.ok(Math.abs(families.white.maxLm - 60) < 1e-6);  // 2 pixels x 3 channels x 10 lm
    assert.equal((await get('/api/lights')).body.lights.find(l => l.index === 0).width, 2);
    assert.deepEqual((await get('/api/lamp/file')).body, lamp(0));

    await post('/api/lamp/delete');
    assert.equal((await get('/api/lamp')).body.stored, false);
  });

  test('rejects a file of another format and an output on a missing light', async () => {
    assert.equal((await post('/api/lamp', { format: 'x' })).status, 400);
    assert.equal((await post('/api/lamp', lamp(3))).body.error, 'light does not exist');
  });

  test('accepts only the modes 0 to 2', async () => {
    assert.equal((await post('/api/lamp/mode', { mode: 2 })).status, 200);
    assert.equal((await get('/api/lamp')).body.mode, 2);
    assert.equal((await post('/api/lamp/mode', { mode: 3 })).status, 400);
  });
});

test('POST /api/mqtt/clear removes the broker configuration', async () => {
  await post('/api/mqtt/clear');
  const { mqttHost, mqttPort, mqttUser } = (await get('/api/config')).body;
  assert.deepEqual({ mqttHost, mqttPort, mqttUser }, { mqttHost: '', mqttPort: 1883, mqttUser: '' });
});

test('POST /api/reset is accepted', async () => {
  assert.equal((await post('/api/reset')).status, 200);
});

test('unknown paths serve the web UI for its own routing', async () => {
  const res = await fetch(`${baseUrl}/settings`);
  assert.equal(res.status, 200);
  assert.match(await res.text(), /<title>/);
});
