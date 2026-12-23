---
title: Transport
description: Addresses, WebSocket and HTTP, message envelopes, roles and access.
audience: developer
nav_order: 3
---

# Transport

## Addresses

| What | Where |
|---|---|
| WebSocket for commands and events | `ws://127.0.0.1:8737/v1` |
| One command over HTTP | `POST http://127.0.0.1:8737/v1/cmd/<name>`, body: the command's `args` as JSON (may be empty) |
| Current state over HTTP | `GET http://127.0.0.1:8737/v1/state` |
| Playground page | `http://127.0.0.1:8737/` |

Start the bridge with `--listen HOST:PORT` for another address.

## Messages

JSON in UTF-8, one message per WebSocket frame, at most 64 KB. Three kinds:

| Kind | Direction | Form |
|---|---|---|
| Command | client to bridge | `{"id": 7, "cmd": "round.start", "args": {"preset": "choice"}}` |
| Reply | bridge to that client | `{"re": 7, "ok": true, "data": {…}}` or `{"re": 7, "ok": false, "error": {"code": "bad_args", "message": "…"}}` |
| Event | bridge to every client | `{"ev": "input", "t": 51230, "data": {"type": "choice", …}}` |

- `id` is a number or a string of your choice; the reply carries it as `re`.
  Replies to one client come in the order of its commands.
- An error caused by a refusal of the gateway carries `field` when the
  gateway named the field it refused:
  `{"code": "bad_field", "message": "…", "field": "keys"}`. See
  [Commands](commands.md#errors) for the codes.
- `t` is the bridge's clock in ms since it started.
- A client ignores fields it does not know. From release 1.0 on, version 1
  grows only by new fields, events and commands.

## Hello and roles

The first command on a WebSocket is `hello`:

```json
{"id": 1, "cmd": "hello", "args": {"api": 1, "client": "my-quiz", "role": "control"}}
```

Its reply holds the whole current state (as `state.get`), so a client that
connects late starts from the same picture as everybody else.

| Role | May |
|---|---|
| `view` (default) | read the state, get every event and set a marker ([`marker.set`](commands.md#markerset)): screens, monitors, logs |
| `control` | run the game: sessions, rounds, the simulator |

One client controls the bridge at a time. A `hello` with role `control`
gets `control_taken` while another client controls; with `"force": true`
it takes over, and every client gets a
[`bridge.status`](events.md#bridgestatus) with the new `control`. A
client sends `hello` again to change its role. Control frees up when its client disconnects; buzzers in
direct mode then leave it (see [direct mode](direct.md)).

During a breakout, a client with `room` in `hello` controls (role
`control`) or sees (role `view`) one room: its players, their inputs and the
commands for them, see [Breakouts](breakouts.md#the-client-of-a-room).

## HTTP

Every command except `hello` also works as a single HTTP
request. HTTP commands act with the role `control` and get `control_taken`
(409) while a WebSocket client controls the bridge.

| Status | When |
|---|---|
| 200 | `{"ok": true, "data": …}` |
| 400 | `bad_json`, `bad_request`, `bad_args` |
| 401 | `unauthorized`: token missing or wrong |
| 403 | `not_allowed`: origin not allowed, or the command needs the WebSocket |
| 404 | `unknown_cmd` |
| 409 | `control_taken` |
| 422 | any other error code (see [Commands](commands.md#errors)) |

## Who may connect

- By default the bridge listens on 127.0.0.1 only.
- A web page may use the API only from the bridge's own origin. Allow other
  pages with `--allow-origin https://example.org` (repeatable; `*` allows
  every page). Programs that send no `Origin` header, such as curl, scripts
  and native apps, are always allowed.
- `--token SECRET` requires the token: `Authorization: Bearer SECRET` on
  HTTP, `?token=SECRET` on the WebSocket URL. Listening beyond this
  computer (`--listen 0.0.0.0:8737`) needs a token.

## Versions

The path carries the major version (`/v1`). `hello` with `"api": 1` checks
it; another number gets `version`. A future v2 would run beside v1 for a
while under `/v2`.
