import { test } from 'node:test';
import assert from 'node:assert/strict';
import { scriptedReady } from './helpers.js';

// The client's Ablauf on the hub's screen (hub.flow, hub.flowText): the
// bridge sends only what changed, again after a hello, and reports what was
// tapped there as hub.action with action flow. Invented cards.

const HUB = { spaces: { link: 0, game: 0, hub: 0 }, caps: ['hub', 'settings', 'flow'] };
const FLOW = ['flow', 'choices', 'card', 'text'];

// A hub that answers these lines like the firmware.
function hubAnswer(c) {
  if (c.ns !== 'hub' || !FLOW.includes(c.cmd)) return undefined;
  return [{ ns: 'hub', ev: c.cmd, id: c.id, ...(c.key === undefined ? {} : { key: c.key }) }];
}

const CHOICES = {
  category: [{ value: 'geo', label: 'Erdkunde' }, { value: 'mus', label: 'Musik' }],
  style: [{ value: 'quiz', label: 'Quizfrage' }, { value: 'tf', label: 'Wahr oder falsch' }],
  break: [{ value: 5, label: '5 Minuten' }],
};
const CARDS = [
  { key: 1, kind: 'step', title: 'Anmeldung', now: true, locked: true },
  { key: 2, kind: 'question', title: 'Erdkunde: Flüsse', line: 'Quizfrage, 30 s', can: ['skip', 'down', 'category'], after: true, category: 'geo', style: 'quiz', styles: ['quiz', 'tf'] },
  { key: 3, kind: 'break', title: 'Pause', can: ['up', 'remove'], after: true },
];
const LIST = { title: 'Quiz', cards: CARDS, choices: CHOICES, more: 4, add: true };

async function hub(hello = HUB) {
  const t = await scriptedReady({ hello, answer: hubAnswer });
  await t.tick(1500);
  return t;
}
const noId = (line) => {
  const c = { ...line };
  delete c.id;
  return c;
};
const flowLines = (t) => t.sent('hub').filter((c) => FLOW.includes(c.cmd)).map(noId);
const flows = (t) => t.events('hub.action').filter((a) => a.action === 'flow');

test('hub.flow: the whole list once, then only what changed', async () => {
  const t = await hub();
  assert.deepEqual((await t.run('hub.flow', LIST)).data, { shown: true });
  assert.deepEqual(flowLines(t), [
    { ns: 'hub', cmd: 'flow', title: 'Quiz', keys: [1, 2, 3], more: 4, add: true },
    { ns: 'hub', cmd: 'choices', of: 'category', from: 0, n: 2, labels: ['Erdkunde', 'Musik'] },
    { ns: 'hub', cmd: 'choices', of: 'style', from: 0, n: 2, labels: ['Quizfrage', 'Wahr oder falsch'] },
    { ns: 'hub', cmd: 'choices', of: 'break', from: 0, n: 1, labels: ['5 Minuten'] },
    { ns: 'hub', cmd: 'card', key: 1, kind: 'step', title: 'Anmeldung', now: true, locked: true },
    { ns: 'hub', cmd: 'card', key: 2, kind: 'question', title: 'Erdkunde: Flüsse', line: 'Quizfrage, 30 s', can: ['skip', 'down', 'category'], after: true, category: 0, style: 0, styles: [0, 1] },
    { ns: 'hub', cmd: 'card', key: 3, kind: 'break', title: 'Pause', can: ['up', 'remove'], after: true },
  ]);
  let before = flowLines(t).length;
  await t.run('hub.flow', LIST);
  assert.equal(flowLines(t).length, before, 'nothing changed, nothing sent');
  await t.run('hub.flow', { ...LIST, cards: [CARDS[0], CARDS[2], { ...CARDS[1], title: 'Erdkunde: Inseln' }] });
  assert.deepEqual(flowLines(t).slice(before).map((c) => [c.cmd, c.keys ?? c.title]), [['flow', [1, 3, 2]], ['card', 'Erdkunde: Inseln']]);
  before = flowLines(t).length;
  await t.run('hub.flow', { title: null });
  await t.run('hub.flow', { title: null });
  assert.deepEqual(flowLines(t).slice(before), [{ ns: 'hub', cmd: 'flow', title: null }]);
});

test('hub.action flow: a tap in the values of the list; its number goes back with the list', async () => {
  const t = await hub();
  await t.run('hub.flow', LIST);
  t.push(
    { ns: 'hub', ev: 'flow', seq: 7, do: 'category', key: 2, value: 1, src: 'hub', name: 'Hub 1' },
    { ns: 'hub', ev: 'flow', seq: 8, do: 'add', what: 'break', value: 0, after: 2, src: 'tutor', name: 'Hub 2' },
    { ns: 'hub', ev: 'flow', seq: 9, do: 'undo', src: 'hub', name: 'Hub 1' },
  );
  await t.tick(50);
  assert.deepEqual(flows(t), [
    { action: 'flow', done: false, do: 'category', seq: 7, source: 'hub', hub: 'Hub 1', key: 2, value: 'mus' },
    { action: 'flow', done: false, do: 'add', seq: 8, source: 'tutor', hub: 'Hub 2', after: 2, what: 'break', value: 5 },
    { action: 'flow', done: false, do: 'undo', seq: 9, source: 'hub', hub: 'Hub 1' },
  ]);
  // Nothing changed: the answer goes out all the same.
  const before = flowLines(t).length;
  await t.run('hub.flow', { ...LIST, seq: 7, note: 'Musik ist leer.' });
  assert.deepEqual(flowLines(t).slice(before), [{ ns: 'hub', cmd: 'flow', title: 'Quiz', keys: [1, 2, 3], more: 4, add: true, seq: 7, note: 'Musik ist leer.' }]);
});

test('hub.action flow: a choice from a list that is gone is answered by the bridge', async () => {
  const t = await hub();
  await t.run('hub.flow', LIST);
  const before = flowLines(t).length;
  t.push({ ns: 'hub', ev: 'flow', seq: 3, do: 'category', key: 2, value: 9, src: 'hub', name: 'Hub 1' });
  await t.tick(50);
  assert.deepEqual(flows(t), []);
  assert.deepEqual(flowLines(t).slice(before).map((c) => c.seq), [3]);
});

test('hub.flow: after a hello the whole list again; a hub without it gets nothing', async () => {
  const t = await hub({ ...HUB, caps: ['hub', 'settings'] });
  assert.deepEqual((await t.run('hub.flow', LIST)).data, { shown: false });
  assert.deepEqual((await t.run('hub.flowText', { key: 2, question: 'Wo?', answers: [] })).data, { shown: false });
  assert.equal(flowLines(t).length, 0);
  t.g.hello = HUB;
  t.push({ ns: 'link', ev: 'boot' });
  await t.tick(1500);
  const whole = flowLines(t);
  assert.equal(whole.length, 7);
  t.push({ ns: 'link', ev: 'boot' });
  await t.tick(1500);
  assert.deepEqual(flowLines(t).slice(7), whole);
});

test('hub.flow: the hub runs its own session: sent once it ended', async () => {
  const t = await hub();
  t.push({ ns: 'game', ev: 'hub', local: true });
  await t.tick(50);
  assert.deepEqual((await t.run('hub.flow', LIST)).data, { shown: false });
  t.push({ ns: 'game', ev: 'hub', local: false });
  await t.tick(50);
  assert.equal(flowLines(t).length, 7);
});

test('hub.flowText: question and answers cut to the line; no field for a solution', async () => {
  const t = await hub();
  await t.run('hub.flow', LIST);
  const r = await t.run('hub.flowText', { key: 2, question: 'ä'.repeat(300), answers: ['Rot', 'b'.repeat(200), 'c'.repeat(200), 'd'.repeat(200), 'e'.repeat(200)], solution: 1 });
  assert.deepEqual(r.data, { shown: true });
  const line = flowLines(t).at(-1);
  assert.deepEqual(Object.keys(line), ['ns', 'cmd', 'key', 'question', 'answers']);
  assert.ok(Buffer.byteLength(JSON.stringify(line)) <= 512 - 16);
  assert.ok(line.question.endsWith('…') && Buffer.byteLength(line.question) <= 203);
  assert.equal(line.answers[0], 'Rot');
  assert.ok(line.answers.every((a) => Buffer.byteLength(a) <= 83));
});

test('hub.flow: many choices go in several lines', async () => {
  const t = await hub();
  const category = Array.from({ length: 32 }, (_, i) => ({ value: i, label: `Eine Kategorie, lang ${i}` }));
  await t.run('hub.flow', { title: 'Quiz', cards: [], choices: { category } });
  const pages = flowLines(t).filter((c) => c.cmd === 'choices');
  assert.ok(pages.length > 1);
  assert.deepEqual(pages.flatMap((p) => p.labels), category.map((c) => c.label));
  let from = 0;
  for (const p of pages) {
    assert.deepEqual([p.from, p.n], [from, 32]);
    assert.ok(Buffer.byteLength(JSON.stringify(p)) <= 512 - 16);
    from += p.labels.length;
  }
});

test('hub.flow and hub.flowText check what they get', async () => {
  const t = await hub();
  const bad = async (args) => (await t.run('hub.flow', { ...LIST, ...args })).error?.code;
  assert.equal(await bad({ title: '' }), 'bad_args');
  assert.equal(await bad({ title: null }), 'bad_args');
  assert.equal(await bad({ cards: [CARDS[1], CARDS[1]] }), 'bad_args');
  assert.equal(await bad({ cards: Array.from({ length: 13 }, (_, i) => ({ key: i + 1, kind: 'step', title: 'x' })) }), 'bad_args');
  assert.equal(await bad({ cards: [{ ...CARDS[1], key: 0 }] }), 'bad_args');
  assert.equal(await bad({ cards: [{ ...CARDS[1], kind: 'frage' }] }), 'bad_args');
  assert.equal(await bad({ cards: [{ ...CARDS[1], title: 'x'.repeat(48) }] }), 'bad_args');
  assert.equal(await bad({ cards: [{ ...CARDS[1], can: ['open'] }] }), 'bad_args');
  assert.equal(await bad({ choices: { category: Array.from({ length: 33 }, (_, i) => ({ value: i, label: 'x' })) } }), 'bad_args');
  assert.equal(await bad({ choices: { category: [{ value: 1, label: 'x'.repeat(32) }] } }), 'bad_args');
  assert.equal(await bad({ seq: 0 }), 'bad_args');
  assert.equal(await bad({ note: 'x'.repeat(96) }), 'bad_args');
  assert.equal(await bad({ why: '' }), 'bad_args');
  assert.equal((await t.run('hub.flowText', { key: 0 })).error.code, 'bad_args');
  assert.equal((await t.run('hub.flowText', { key: 1, answers: ['a', 'b', 'c', 'd', 'e', 'f'] })).error.code, 'bad_args');
  assert.equal(flowLines(t).length, 0);
});
