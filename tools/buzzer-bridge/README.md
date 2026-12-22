# Buzzer bridge

The buzzer bridge serves the [Buzzer API v1](../../docs/buzzer-api/README.md)
on this computer and talks to the gateway (the hub, or one buzzer on a USB
cable). Build games against the API; the line protocol to the gateway stays
internal.

```
npm install
node bin/buzzer-bridge.js --simulate 12   # virtual gateway and 12 buzzers
node bin/buzzer-bridge.js                 # the gateway on USB
```

Open `http://127.0.0.1:8737/` for the playground. Options:
`node bin/buzzer-bridge.js --help`.

`--diagnose DIR` writes a file per run with what the gateway and the
buzzers did, without names and answers, see
[Diagnostic file](../../docs/buzzer-api/diagnose.md).

| Command | What it does |
|---|---|
| `npm test` | bridge, simulator and server tests |

The website ([`tools/website`](../website/)) publishes the API docs, this
playground and the bridge as a download.

`src/core` and `src/sim` run in Node and in the browser; `src/node` holds the
serial port, the HTTP/WebSocket server and the diagnostic file.

The quiz (rounds, slides, scoring) lives in the BuzzerQuiz repository.
