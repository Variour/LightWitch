import { test } from 'node:test';
import assert from 'node:assert/strict';
import { scriptedReady } from './helpers.js';

// The client's settings on the hub's screen (hub.settings): the bridge
// sends only what changed, again after a hello, and reports what the hub
// picked as hub.setting.

const HUB = { spaces: { link: 0, game: 0, hub: 0 }, caps: ['hub', 'settings'] };

// A hub that answers `hub settings` and `hub setting` like the firmware.
function hubAnswer(c) {
  if (c.ns !== 'hub') return undefined;
  const re = (fields) => [{ ns: 'hub', ev: c.cmd, id: c.id, ...fields }];
  if (c.cmd === 'settings') return re({});
  if (c.cmd === 'setting') return re({ key: c.key, value: c.value });
  return undefined;
}

const ITEMS = [
  { key: 'voting', label: 'Themenwahl', type: 'switch', value: true },
  { key: 'perRound', label: 'Fragen je Runde', type: 'number', min: 1, max: 20, value: 4 },
  { key: 'ausgleich', label: 'Ausgleich', type: 'choice', value: 'sanft', options: [{ value: 'aus', label: 'aus' }, { value: 'sanft', label: 'sanft' }, { value: 'stark', label: 'stark' }] },
];
const withValues = (values) => ITEMS.map((it) => (it.key in values ? { ...it, value: values[it.key] } : it));

async function hub(hello = HUB) {
  const t = await scriptedReady({ hello, answer: hubAnswer });
  await t.tick(1500);
  return t;
}

// A gateway line without its id.
const noId = (line) => {
  const c = { ...line };
  delete c.id;
  return c;
};

test('hub.settings: the whole list once, then only the values that changed', async () => {
  const t = await hub();
  const r = await t.run('hub.settings', { title: 'Quiz-Einstellungen', items: ITEMS });
  assert.deepEqual(r.data, { shown: true });
  assert.deepEqual(t.sent('hub').map(noId), [
    { ns: 'hub', cmd: 'settings', title: 'Quiz-Einstellungen' },
    { ns: 'hub', cmd: 'setting', key: 'voting', label: 'Themenwahl', type: 'switch', value: 1 },
    { ns: 'hub', cmd: 'setting', key: 'perRound', label: 'Fragen je Runde', type: 'number', min: 1, max: 20, step: 1, value: 4 },
    { ns: 'hub', cmd: 'setting', key: 'ausgleich', label: 'Ausgleich', type: 'choice', options: ['aus', 'sanft', 'stark'], value: 1 },
  ]);
  const before = t.sent('hub').length;
  await t.run('hub.settings', { title: 'Quiz-Einstellungen', items: ITEMS });
  assert.equal(t.sent('hub').length, before, 'nothing changed, nothing sent');
  await t.run('hub.settings', { title: 'Quiz-Einstellungen', items: withValues({ voting: false, ausgleich: 'stark' }) });
  assert.deepEqual(t.sent('hub').slice(before).map(noId), [
    { ns: 'hub', cmd: 'setting', key: 'voting', value: 0 },
    { ns: 'hub', cmd: 'setting', key: 'ausgleich', value: 2 },
  ]);
});

test('hub.action setting: a value picked at the hub, in the form of the list; its value goes again', async () => {
  const t = await hub();
  await t.run('hub.settings', { title: 'Quiz', items: ITEMS });
  t.push({ ns: 'hub', ev: 'setting', key: 'voting', value: 0 }, { ns: 'hub', ev: 'setting', key: 'ausgleich', value: 0 }, { ns: 'hub', ev: 'setting', key: 'other', value: 1 });
  await t.tick(50);
  assert.deepEqual(t.events('hub.action').filter((a) => a.action === 'setting'), [
    { action: 'setting', done: false, key: 'voting', value: false },
    { action: 'setting', done: false, key: 'ausgleich', value: 'aus' },
  ]);
  // The client did not take the change: the hub gets the client's value back.
  const before = t.sent('hub').length;
  await t.run('hub.settings', { title: 'Quiz', items: ITEMS });
  assert.deepEqual(t.sent('hub').slice(before).map(noId), [
    { ns: 'hub', cmd: 'setting', key: 'voting', value: 1 },
    { ns: 'hub', cmd: 'setting', key: 'ausgleich', value: 1 },
  ]);
});

test('hub.settings: a new hello takes the list again; null takes it off', async () => {
  const t = await hub();
  await t.run('hub.settings', { title: 'Quiz', items: ITEMS });
  const before = t.sent('hub', 'settings').length;
  t.push({ ns: 'link', ev: 'boot' });
  await t.tick(1500);
  assert.equal(t.sent('hub', 'settings').length, before + 1, 'whole list after the hello');
  await t.run('hub.settings', { title: null });
  assert.deepEqual(t.sent('hub', 'settings').at(-1).title, null);
});

test('hub.settings: kept without a hub that shows settings, sent once one does', async () => {
  const t = await hub({ spaces: { link: 0, game: 0, hub: 0 }, caps: ['hub'] });
  const r = await t.run('hub.settings', { title: 'Quiz', items: ITEMS });
  assert.deepEqual(r.data, { shown: false });
  assert.equal(t.sent('hub').length, 0);
  t.g.hello = HUB;
  t.push({ ns: 'link', ev: 'boot' });
  await t.tick(1500);
  assert.equal(t.sent('hub', 'setting').length, ITEMS.length);
});

test('hub.settings: the hub runs its own session: sent once it ended', async () => {
  const t = await hub();
  t.push({ ns: 'game', ev: 'hub', local: true });
  await t.tick(50);
  const r = await t.run('hub.settings', { title: 'Quiz', items: ITEMS });
  assert.deepEqual(r.data, { shown: false });
  assert.equal(t.sent('hub').length, 0);
  t.push({ ns: 'game', ev: 'hub', local: false });
  await t.tick(50);
  assert.equal(t.sent('hub', 'setting').length, ITEMS.length);
});

test('hub.settings: checks every item', async () => {
  const t = await hub();
  const bad = async (items, title = 'Quiz') => (await t.run('hub.settings', { title, items })).error.code;
  assert.equal(await bad(ITEMS, ''), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[0], key: 'a b' }]), 'bad_args');
  assert.equal(await bad([ITEMS[0], ITEMS[0]]), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[0], value: 1 }]), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[1], value: 21 }]), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[1], min: 5, max: 5 }]), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[2], value: 'mittel' }]), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[2], options: [{ value: 1, label: 'eins' }] }]), 'bad_args');
  assert.equal(await bad([{ ...ITEMS[0], label: 'x'.repeat(32) }]), 'bad_args');
  assert.equal(await bad(Array.from({ length: 17 }, (_, i) => ({ ...ITEMS[0], key: `k${i}` }))), 'bad_args');
  assert.equal(t.sent('hub').length, 0);
});

test('hub.settings: help goes with the setting; a new help sends the setting whole', async () => {
  const t = await hub();
  const help = 'Nach jedem Zwischenstand stimmen alle über die Themen ab.';
  const items = [{ ...ITEMS[0], help }];
  await t.run('hub.settings', { title: 'Quiz', items });
  assert.deepEqual(t.sent('hub').map(noId).slice(-1), [
    { ns: 'hub', cmd: 'setting', key: 'voting', label: 'Themenwahl', type: 'switch', help, value: 1 },
  ]);
  const before = t.sent('hub').length;
  await t.run('hub.settings', { title: 'Quiz', items: [{ ...ITEMS[0], help: 'Anders erklärt.' }] });
  assert.deepEqual(t.sent('hub').slice(before).map(noId), [
    { ns: 'hub', cmd: 'setting', key: 'voting', label: 'Themenwahl', type: 'switch', help: 'Anders erklärt.', value: 1 },
  ]);
  const r = await t.run('hub.settings', { title: 'Quiz', items: [{ ...ITEMS[0], help: 'ä'.repeat(96) }] });
  assert.equal(r.error.code, 'bad_args');
});

test('hub.settings: pin goes with the setting only when true', async () => {
  const t = await hub();
  await t.run('hub.settings', { title: 'Quiz', items: [{ ...ITEMS[0], pin: true }, { ...ITEMS[1], pin: false }] });
  const defs = t.sent('hub').filter((c) => c.cmd === 'setting').map(noId);
  assert.equal(defs[0].pin, true);
  assert.equal('pin' in defs[1], false);
  const r = await t.run('hub.settings', { title: 'Quiz', items: [{ ...ITEMS[0], pin: 'ja' }] });
  assert.equal(r.error.code, 'bad_args');
});
