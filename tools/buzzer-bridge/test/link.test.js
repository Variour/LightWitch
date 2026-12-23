import { test } from "node:test";
import assert from "node:assert/strict";
import { GatewayLink } from "../src/core/gateway-link.js";
import { ManualClock } from "../src/core/clock.js";
import { Emitter } from "../src/core/emitter.js";
import { BASELINE_CAPS } from "../src/core/gateway-info.js";

// The fields of a 1.0 gateway's hello: its version and every baseline word.
const V1 = `"ver":"1.0.0","caps":${JSON.stringify(BASELINE_CAPS)}`;

// A transport that keeps every line the link writes and lets a test feed the
// gateway's lines.
function memLink() {
  const clock = new ManualClock();
  const t = new Emitter();
  t.lines = [];
  t.writes = [];
  t.start = () => {};
  t.stop = async () => {};
  t.write = (text) => {
    t.writes.push(text);
    for (const l of text.split("\n").filter(Boolean))
      t.lines.push(JSON.parse(l));
  };
  t.feed = (text) => t.emit("data", text);
  const link = new GatewayLink(t, { clock });
  link.start();
  t.emit("open", { path: "/dev/ttyACM0" });
  const hello = () =>
    t.feed(
      `{"ns":"link","ev":"hello","id":${t.lines[0].id},"link":0,"spaces":{"link":0,"game":0},${V1}}\n`,
    );
  // A connected link says bye and waits for the reply; step past its timeout.
  const stop = async () => {
    const done = link.stop();
    clock.advance(600);
    await done;
  };
  return { clock, t, link, hello, stop };
}

const settle = () => new Promise((resolve) => setImmediate(resolve));

test("says hello on open, ignores boot noise and connects on the reply", async () => {
  const { t, link, stop } = memLink();
  const { time, caps, ...hello } = t.lines[0];
  assert.deepEqual(
    { ...hello, id: 0 },
    { ns: "link", cmd: "hello", link: 0, id: 0 },
  );
  // the laptop's time, for the clock of a hub without WiFi
  assert.ok(Number.isInteger(time) && Math.abs(time - Date.now() / 1000) < 5);
  // the words the bridge knows, for a hub that says which part is older
  assert.ok(BASELINE_CAPS.concat("pause", "share").every((c) => caps.includes(c)));
  t.feed("ESP-ROM:esp32c5\r\nrst:0x1 (POWERON)\r\n[ 123][I] boot\r\n");
  assert.equal(link.state, "handshake");
  const events = [];
  link.on("event", (e) => events.push(e));
  t.feed(
    `{"ns":"link","ev":"hello","id":${t.lines[0].id},"link":0,"spaces":{"link":0,"game":0},"fw":"1a2b3c4d","mac":"02:00:00:00:00:01","proto":2,${V1},"uptimeMs":5230}\n`,
  );
  t.feed(
    '{"ns":"game","ev":"session","session":0,"channel":0,"fleet":0,"login":false,"active":false}\n',
  );
  assert.equal(link.state, "connected");
  assert.equal(link.hello.fw, "1a2b3c4d");
  assert.deepEqual(
    events.map((e) => e.ev),
    ["session"],
  );
  await stop();
});

test("hello names the program, its mode and what it needs when given", async () => {
  const clock = new ManualClock();
  const t = new Emitter();
  t.lines = [];
  t.start = () => {};
  t.stop = async () => {};
  t.write = (text) => {
    for (const l of text.split("\n").filter(Boolean))
      t.lines.push(JSON.parse(l));
  };
  const link = new GatewayLink(t, {
    clock,
    client: "game-console",
    mode: "presentation",
    needs: ["settings"],
  });
  link.start();
  t.emit("open", { path: "/dev/ttyACM0" });
  assert.equal(t.lines[0].client, "game-console");
  assert.equal(t.lines[0].mode, "presentation");
  assert.deepEqual(t.lines[0].needs, ["settings"]);
  await link.stop();
});

test("hello is repeated until the gateway answers", async () => {
  const { clock, t, stop } = memLink();
  clock.advance(2100);
  assert.equal(t.lines.length, 2);
  assert.ok(t.lines.every((l) => l.cmd === "hello"));
  assert.notEqual(t.lines[0].id, t.lines[1].id);
  await stop();
});

test("replies resolve by id, error replies reject with the code", async () => {
  const { t, link, hello, stop } = memLink();
  hello();
  const p1 = link.request({ ns: "game", cmd: "round", round: 1, type: "idle" });
  const p2 = link.request({
    ns: "game",
    cmd: "admit",
    mac: "02:00:00:00:00:11",
    n: 17,
  });
  const [r1, r2] = t.lines.slice(1);
  t.feed(
    `{"ns":"link","ev":"error","id":${r2.id},"code":"admit_timeout","refNs":"game","refCmd":"admit"}\n{"ns":"game","ev":"state","id":${r1.id},"round":1,"seq":1,"type":"idle","phase":null,"changed":true}\n`,
  );
  assert.equal((await p1).ev, "state");
  await assert.rejects(p2, (e) => e.code === "admit_timeout");
  await stop();
});

test("a command without reply is sent again, then fails with timeout", async () => {
  const { clock, t, link, hello, stop } = memLink();
  hello();
  const p = link.request(
    {
      ns: "game",
      cmd: "session",
      session: 1,
      channel: 6,
      fleet: 0,
      login: true,
    },
    { timeoutMs: 50, retries: 1 },
  );
  clock.advance(120);
  await assert.rejects(p, (e) => e.code === "timeout");
  assert.equal(t.lines.filter((l) => l.cmd === "session").length, 2);
  await stop();
});

test("ping after 2 s without other lines; the pong goes on as an event", async () => {
  const { clock, t, link, hello, stop } = memLink();
  hello();
  const events = [];
  link.on("event", (e) => events.push(e));
  clock.advance(1900);
  assert.equal(
    t.lines.some((l) => l.cmd === "ping"),
    false,
  );
  clock.advance(400);
  const ping = t.lines.find((l) => l.cmd === "ping");
  assert.ok(ping);
  t.feed(
    `{"ns":"link","ev":"pong","id":${ping.id},"uptimeMs":65230,"rxFrames":1840,"txFrames":402,"rxOverflow":1,"dropped":2}\n`,
  );
  assert.deepEqual(
    events.map((e) => [e.ns, e.ev, e.rxFrames]),
    [["link", "pong", 1840]],
  );
  await stop();
});

test("a gateway before release 1.0 gets bye, its lines go nowhere, its next boot gets hello", async () => {
  const { clock, t, link, stop } = memLink();
  const events = [];
  link.on("event", (e) => events.push(e));
  t.feed(
    `{"ns":"link","ev":"hello","id":${t.lines[0].id},"link":0,"spaces":{"link":0,"game":0},"fw":"0e9d8c7b","proto":2}\n{"ns":"game","ev":"session","session":0,"channel":0,"fleet":0,"login":false,"active":false}\n`,
  );
  assert.equal(link.state, "refused");
  assert.equal(link.connected, false);
  assert.match(link.refusal, /older than release 1\.0/);
  assert.deepEqual(
    t.lines.slice(1).map((l) => [l.ns, l.cmd]),
    [["link", "bye"]],
  );
  assert.deepEqual(events, []);
  // No hello while it waits.
  clock.advance(5000);
  assert.equal(t.lines.length, 2);
  // An update restarts it: hello again; it now names a 1.0 version but not
  // every word of 1.0.
  t.feed('{"ns":"link","ev":"boot"}\n');
  assert.equal(t.lines.at(-1).cmd, "hello");
  t.feed(
    `{"ns":"link","ev":"hello","id":${t.lines.at(-1).id},"link":0,"spaces":{"link":0,"game":0},"ver":"1.0.0","caps":["lage2","avatar"]}\n`,
  );
  assert.equal(link.state, "refused");
  assert.match(link.refusal, /lacks beat, count, direct, latejoin, multi, raise, role, room, scene, sound, tilt/);
  t.feed('{"ns":"link","ev":"boot"}\n');
  t.feed(
    `{"ns":"link","ev":"hello","id":${t.lines.at(-1).id},"link":0,"spaces":{"link":0,"game":0},${V1}}\n`,
  );
  assert.equal(link.state, "connected");
  assert.equal(link.refusal, null);
  await stop();
});

test("a gateway that restarts with the port open gets hello at once", async () => {
  const { t, link, hello, stop } = memLink();
  hello();
  assert.equal(link.state, "connected");
  const sent = t.lines.length;
  t.feed('ESP-ROM:esp32c5\r\n[I] boot\r\n\n{"ns":"link","ev":"boot"}\n');
  assert.equal(link.state, "handshake");
  assert.deepEqual(
    t.lines.slice(sent).map((l) => [l.ns, l.cmd]),
    [["link", "hello"]],
  );
  t.feed(
    `{"ns":"link","ev":"hello","id":${t.lines.at(-1).id},"link":0,"spaces":{"link":0,"game":0},${V1}}\n`,
  );
  assert.equal(link.state, "connected");
  await stop();
});

test("closing the port fails open requests and the next open says hello again", async () => {
  const { t, link, hello, stop } = memLink();
  hello();
  const p = link.request({ ns: "game", cmd: "end" });
  t.emit("close");
  await assert.rejects(p, (e) => e.code === "offline");
  assert.equal(link.state, "closed");
  await assert.rejects(
    link.request({ ns: "game", cmd: "end" }),
    (e) => e.code === "offline",
  );
  t.emit("open", { path: "x" });
  await settle();
  assert.equal(t.lines.at(-1).cmd, "hello");
  await stop();
});

test("several commands go out in one write, each reply resolves its own promise", async () => {
  const { t, link, hello, stop } = memLink();
  hello();
  const before = t.writes.length;
  const [ps, pr] = link.requestAll([
    {
      ns: "game",
      cmd: "session",
      session: 4711,
      channel: 6,
      fleet: 0,
      login: false,
    },
    { ns: "game", cmd: "round", round: 23417, type: "idle" },
  ]);
  assert.equal(t.writes.length, before + 1);
  assert.equal(t.writes.at(-1).split("\n").filter(Boolean).length, 2);
  const [s, r] = t.lines.slice(-2);
  assert.deepEqual([s.cmd, r.cmd], ["session", "round"]);
  t.feed(
    `{"ns":"game","ev":"state","id":${r.id},"round":23417,"seq":1,"type":"idle","phase":null,"changed":true}\n{"ns":"game","ev":"session","id":${s.id},"session":4711,"channel":6,"fleet":0,"login":false,"active":true}\n`,
  );
  assert.equal((await ps).ev, "session");
  assert.equal((await pr).ev, "state");
  await stop();
});
