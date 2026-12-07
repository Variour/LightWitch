import { test } from "node:test";
import assert from "node:assert/strict";
import { ready, scriptedReady } from "./helpers.js";

// Turning on request (docs/usb-link.md, caps lage2): hold choose, allow, a
// hold between rounds, and who meets the request.

const code = (r) => r.error?.code;

test("hold and allow: checked by the bridge; choose, allow and a hold with pause need lage2", async () => {
  const t = await scriptedReady();
  await t.run("session.open");
  for (const args of [
    { preset: "choice", allow: ["upright"] },
    { preset: "choice", hold: "free", allow: ["upright"] },
    { preset: "choice", hold: "fixed", allow: ["upright"] },
    { preset: "choice", hold: "sideways", allow: ["upright", "flat"] },
    { preset: "choice", hold: "choose", allow: ["upright", "upright"] },
    { preset: "choice", hold: "choose", allow: [] },
    { preset: "choice", hold: "choose", allow: ["standing"] },
    { preset: "pause", hold: "fixed" },
    { preset: "choice", hold: "turn" },
  ])
    assert.equal(
      code(await t.run("round.start", args)),
      "bad_args",
      JSON.stringify(args),
    );
  for (const args of [
    { preset: "pause", hold: "choose" },
    { preset: "pause", hold: "flat" },
    { preset: "choice", hold: "choose" },
    { preset: "choice", hold: "upright", allow: ["upright", "flat"] },
  ])
    assert.equal(
      code(await t.run("round.start", args)),
      "unsupported",
      JSON.stringify(args),
    );
  // The holds every gateway knows still go out.
  const r = await t.run("round.start", { preset: "choice", hold: "sideways" });
  assert.equal(r.data.hold, "sideways");
  assert.equal(t.sent("game", "round").at(-1).hold, "quer");
});

test("a gateway with lage2 gets hold and allow in its names", async () => {
  const t = await scriptedReady({ hello: { caps: ["lage2"] } });
  await t.run("session.open");
  const pause = await t.run("round.start", {
    preset: "pause",
    hold: "choose",
    allow: ["upright", "sideways-left", "flat"],
  });
  assert.deepEqual(
    [pause.data.hold, pause.data.allow],
    ["choose", ["upright", "sideways-left", "flat"]],
  );
  const cmd = t.sent("game", "round").at(-1);
  assert.deepEqual(
    [cmd.type, cmd.hold, cmd.allow],
    ["idle", "waehlen", ["hochkant", "quer-links", "liegend"]],
  );
  await t.run("round.start", {
    preset: "scale",
    hold: "sideways",
    allow: ["sideways-left"],
  });
  assert.deepEqual(
    [t.sent("game", "round").at(-1).hold, t.sent("game", "round").at(-1).allow],
    ["quer", ["quer-links"]],
  );
});

test("choose: a player meets it once the buzzer took the orientation it stands in", async () => {
  const t = await ready({ named: 3, anonymous: 0 });
  const [a, b, c] = t
    .players()
    .map((p) => p.number)
    .sort((x, y) => x - y);
  assert.deepEqual(
    t.players().map((p) => [p.mapping, p.meets]),
    [
      ["upright", null],
      ["upright", null],
      ["upright", null],
    ],
  );
  await t.run("round.start", {
    preset: "pause",
    hold: "choose",
    allow: ["upright", "sideways"],
  });
  await t.tick(50);
  const of = (n) => t.bridge.core.players.get(n);
  assert.deepEqual(
    [a, b, c].map((n) => of(n).meets),
    [true, true, true],
    "upright and its mapping",
  );
  assert.deepEqual(
    t
      .events("player.changed")
      .filter((e) => "meets" in e)
      .map((e) => e.meets),
    [true, true, true],
  );

  t.bridge.sim.turn(a, "quer");
  await t.tick(50);
  assert.deepEqual(t.events("player.changed").at(-1), {
    number: a,
    orientation: "sideways",
    meets: false,
  });
  t.bridge.sim.press(a, "enter");
  await t.tick(50);
  assert.deepEqual(t.events("player.changed").at(-1), {
    number: a,
    mapping: "sideways",
    meets: true,
  });

  t.bridge.sim.turn(b, "quer-links");
  await t.tick(50);
  assert.equal(of(b).meets, false, "sideways-left is not allowed");
  t.bridge.sim.turn(c, "liegend");
  await t.tick(50);
  assert.deepEqual(
    [of(c).orientation, of(c).mapping, of(c).meets],
    ["flat", "upright", false],
    "flat is not allowed here",
  );

  // The next round asks for nothing: meets goes back to null.
  await t.run("round.start", { preset: "choice" });
  await t.tick(50);
  assert.deepEqual(
    [a, b, c].map((n) => of(n).meets),
    [null, null, null],
  );
});

test("upright, sideways, flat: everybody takes the mapping at once; who stands in it meets it, the others are locked", async () => {
  const t = await ready({ named: 2, anonymous: 0 });
  const [a, b] = t
    .players()
    .map((p) => p.number)
    .sort((x, y) => x - y);
  const of = (n) => t.bridge.core.players.get(n);
  t.bridge.sim.turn(a, "quer-links");
  await t.tick(50);
  const r = await t.run("round.start", { preset: "choice", hold: "sideways" });
  await t.tick(50);
  assert.deepEqual([of(a).mapping, of(a).meets], ["sideways-left", true]);
  assert.deepEqual([of(b).mapping, of(b).meets], ["sideways", false]);
  t.bridge.sim.press(b, "up");
  t.bridge.sim.press(a, "up");
  await t.tick(50);
  assert.deepEqual(
    t.events("input.choice").map((e) => e.player),
    [a],
    "b is locked",
  );
  t.bridge.sim.turn(b, "quer");
  await t.tick(50);
  assert.deepEqual(t.events("player.changed").at(-1), {
    number: b,
    orientation: "sideways",
    meets: true,
  });
  assert.equal(r.data.hold, "sideways");
});

test("sim.turn turns a virtual buzzer", async () => {
  const t = await ready({ named: 1, anonymous: 0 });
  const [p] = t.players();
  await t.run("round.start", { preset: "pause", hold: "auto" });
  assert.equal(
    code(
      await t.run("sim.turn", { player: p.number, orientation: "standing" }),
    ),
    "bad_args",
  );
  assert.equal(
    code(await t.run("sim.turn", { player: 999, orientation: "flat" })),
    "unknown_player",
  );
  assert.deepEqual(
    (await t.run("sim.turn", { player: p.number, orientation: "sideways" }))
      .data,
    {},
  );
  await t.tick(50);
  assert.deepEqual([p.orientation, p.mapping], ["sideways", "sideways"]);
});
