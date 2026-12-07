import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ready, scriptedReady } from './helpers.js';

test('a gateway refusal carries the field it named', async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  await t.run('round.start', { preset: 'buzz' });
  t.bridge.host.handle(t.client, { id: 'w', cmd: 'round.winner', args: { player: 4242 } });
  await t.tick(100);
  assert.deepEqual(t.got.find((m) => m.re === 'w').error, { code: 'bad_field', message: 'winner must be 0-999 or a pseudonym of this round', field: 'winner' });
  const missing = await scriptedReady({ answer: (c) => (c.cmd === 'session' ? [{ ns: 'link', ev: 'error', id: c.id, code: 'no_session', refNs: 'game', refCmd: 'session', msg: 'busy' }] : undefined) });
  const err = (await missing.run('session.open')).error;
  assert.equal(err.code, 'no_session');
  assert.equal(err.field, undefined);
});
