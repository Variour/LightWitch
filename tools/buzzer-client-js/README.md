# Buzzer API client for JavaScript

A small client for the [Buzzer API v1](../../docs/buzzer-api/README.md):
commands with replies, events, the state kept current, rounds with their
results, light and sound, direct mode, the devices and the simulator. It has no dependencies and
runs unchanged in browsers and in Node 22 or later (Node 20 with the `ws`
package).

## Install

```
npm install path/to/LightWitch/tools/buzzer-client-js
```

In a browser page, serve `src/` with the page and import `src/index.js`.

## Example

```js
import { connect } from 'lightwitch-buzzer-client';

const hub = await connect('ws://127.0.0.1:8737/v1', { client: 'my-quiz' });
await hub.openSession();
const round = await hub.startChoice(4);
round.on('input', (d) => d.type === 'choice' && console.log(`player ${d.player}: answer ${d.answer}`));
await new Promise((resolve) => setTimeout(resolve, 10000));
await round.close();
const { counts, answered } = await round.result();
console.log(`${answered} answers`, counts);
await hub.close();
```

The page [JavaScript client](../../docs/buzzer-api/javascript.md) has a full
quiz and the reference.

## Tests

The tests start the real bridge with its simulator:

```
(cd ../buzzer-bridge && npm ci)
npm test
```
