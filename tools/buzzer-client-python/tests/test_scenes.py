"""Scenes (level 2) and direct mode (level 3).

These need a bridge whose simulator announces the gateway features
``scene`` and ``direct`` (docs/buzzer-api/scenes.md, direct.md).
"""

from __future__ import annotations

from support import TIMEOUT, BridgeTest, Recorder

from lightwitch_buzzer import ApiError

CHOOSE_SCENE = {
    "inputs": {
        "left": {"do": "choose"},
        "right": {"do": "choose"},
        "center": {"do": "release"},
    },
    "show": {
        "open": [{"zone": "keys", "pattern": "fill", "color": "$key"}],
        "chosen": [
            {"zone": "ring", "pattern": "fill", "color": "$choice"},
            {"zone": "column", "pattern": "timer", "color": "white"},
        ],
        "closed": [{"zone": "ring", "pattern": "pulse", "color": "$choice"}],
        "right": [{"zone": "all", "pattern": "blink", "color": "green"}],
        "wrong": [{"zone": "column", "pattern": "fill", "color": "red"}],
    },
}


class SceneTest(BridgeTest):
    def setUp(self) -> None:
        super().setUp()
        self.hub.sim.add(count=2, named=True)
        self.join(2)
        self.events = Recorder(self.hub)

    def test_gateway_features(self) -> None:
        features = self.hub.state["gateway"]["features"]
        self.assertIn("scene", features)
        self.assertIn("direct", features)
        self.assertEqual(features, sorted(features))

    def test_scene_round_with_show(self) -> None:
        rnd = self.hub.start_scene(CHOOSE_SCENE)
        self.assertEqual((rnd.data["preset"], rnd.data["phase"]), ("scene", "open"))
        self.assertEqual(rnd.data["scene"], CHOOSE_SCENE)
        self.assertIsNone(rnd.data["answers"])

        self.hub.sim.press(1, "left")
        self.hub.sim.press(2, "right")
        self.hub.sim.press(2, "center")
        self.hub.wait_for("input.release", lambda d: d["player"] == 2, timeout=TIMEOUT)
        looks = {b["number"]: b for b in self.hub.sim.list()}
        self.assertIn("look", looks[1])
        self.assertIn("orientation", looks[1])

        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            (result["preset"], result["counts"], result["answered"]),
            ("scene", {"4": 1}, 1),
        )
        self.assertEqual(
            [
                (i["ev"], i["player"], i.get("answer"), i.get("key"))
                for i in result["inputs"]
            ],
            [
                ("input.choice", 1, 4, "left"),
                ("input.choice", 2, 2, "right"),
                ("input.release", 2, None, None),
            ],
        )
        self.assertEqual(rnd.reveal("left")["correct"], 4)

    def test_scene_adjust_round(self) -> None:
        scene = {
            "inputs": {
                "up": {"do": "adjust", "by": 1},
                "down": {"do": "adjust", "by": -1},
                "center": {"do": "confirm"},
            },
            "value": {"min": 0, "max": 10},
            "show": {
                "chosen": [
                    {
                        "zone": "column",
                        "pattern": "bar",
                        "color": "cyan",
                        "level": "$value",
                    }
                ]
            },
        }
        rnd = self.hub.start_scene(scene)
        self.hub.sim.press(1, "up")
        self.hub.sim.press(1, "up")
        self.hub.sim.press(1, "center")
        value = self.hub.wait_for(
            "input.value", lambda d: d["player"] == 1, timeout=TIMEOUT
        )
        self.assertTrue(0 <= value["value"] <= 10)
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(result["counts"], {str(value["value"]): 1})

    def test_scene_buzz_round_with_winner(self) -> None:
        rnd = self.hub.start_scene({"inputs": {"buzz": {"do": "buzz"}}})
        self.hub.sim.press(2, "buzz")
        buzz = self.hub.wait_for("input.buzz", timeout=TIMEOUT)
        self.assertEqual((buzz["player"], buzz["rank"]), (2, 1))
        self.assertEqual(rnd.winner(2)["winner"], 2)
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            (result["counts"], [i["ev"] for i in result["inputs"]]),
            (None, ["input.buzz"]),
        )

    def test_scene_action_round(self) -> None:
        rnd = self.hub.start_scene(
            {
                "inputs": {
                    "left": {"do": "action", "name": "back"},
                    "right": {"do": "action", "name": "next"},
                }
            }
        )
        self.hub.sim.press(1, "right")
        action = self.hub.wait_for(
            "input.action", lambda d: d.get("round") == rnd.id, timeout=TIMEOUT
        )
        self.assertEqual(
            (action["player"], action["name"], action["key"]), (1, "next", "right")
        )

    def test_one_kind_of_input_per_scene(self) -> None:
        with self.assertRaises(ApiError) as caught:
            self.hub.start_scene(
                {"inputs": {"up": {"do": "choose"}, "down": {"do": "buzz"}}}
            )
        self.assertEqual(caught.exception.code, "bad_args")

    def test_set_scene_clear_scene_and_flash(self) -> None:
        layers = [{"zone": "column", "pattern": "fill", "color": "blue"}]
        self.hub.set_scene(layers)
        shown = self.events.wait("scene.state", lambda d: d["show"] is not None)
        self.assertEqual(shown["players"], "all")
        self.assertEqual(shown["show"], layers)

        self.hub.set_scene(
            [{"zone": "keys", "pattern": "pulse", "color": "#ff8800"}],
            target={"players": [1]},
        )
        self.events.wait("scene.state", lambda d: d["players"] == [1])
        self.hub.clear_scene()
        self.events.wait("scene.state", lambda d: d["show"] is None)

        self.assertEqual(self.hub.flash(color="red", ms=300), {})
        self.assertEqual(self.hub.flash(target={"players": [2]}), {})
        with self.assertRaises(ApiError) as caught:
            self.hub.set_scene(layers, target={"players": [42]})
        self.assertEqual(caught.exception.code, "unknown_player")

        self.hub.start_choice(4)
        with self.assertRaises(ApiError) as caught:
            self.hub.set_scene(layers)
        self.assertEqual(caught.exception.code, "bad_phase")

    def test_play_sound_and_set_volume(self) -> None:
        self.assertIn("sound", self.hub.state["gateway"]["features"])
        self.assertEqual(self.hub.play_sound("right"), {"players": "all"})
        self.assertEqual(
            self.hub.play_sound(
                notes=[{"hz": 3000, "ms": 80}, {"hz": 0, "ms": 40}],
                target={"players": [1]},
            ),
            {"players": [1]},
        )
        with self.assertRaises(ApiError) as caught:
            self.hub.play_sound("fanfare")
        self.assertEqual(caught.exception.code, "bad_args")
        self.assertEqual(self.hub.set_volume(4), {"level": 4})
        with self.assertRaises(ApiError) as caught:
            self.hub.set_volume(11)
        self.assertEqual(caught.exception.code, "bad_args")


class DirectTest(BridgeTest):
    def setUp(self) -> None:
        super().setUp()
        self.hub.sim.add(count=1, named=True, board="buzzerboard-rev2")
        self.hub.sim.add(count=1, named=False)
        players = self.join(2)
        self.visible = next(p["number"] for p in players if p["named"])
        self.anonymous = next(p["number"] for p in players if not p["named"])
        self.events = Recorder(self.hub)

    def test_direct_mode(self) -> None:
        n = self.visible
        begun = self.hub.begin_direct([n])
        self.assertEqual(begun["players"], [n])
        self.assertEqual(
            begun["layout"],
            {
                "column": 24,
                "ring": 4,
                "dot": 1,
                "keys": ["up", "right", "down", "left", "center"],
            },
        )
        self.events.wait("direct.state", lambda d: d["players"] == [n])
        self.assertEqual(self.hub.state["direct"], [n])

        reply = self.hub.leds(
            n,
            fill="#000000",
            column=["red"] * 24,
            ring="blue",
            dot="#00ff00",
            keys={"center": "white"},
        )
        self.assertEqual(reply, {})

        self.hub.sim.press(n, "up")
        self.events.wait("input.raw", lambda d: d["edge"] == "up")
        self.assertEqual(
            [(d["player"], d["key"], d["edge"]) for d in self.events.of("input.raw")],
            [(n, "up", "down"), (n, "up", "up")],
        )
        self.hub.sim.turn(n, "sideways")
        sensor = self.events.wait("input.sensor")
        self.assertEqual(sensor, {"player": n, "orientation": "sideways"})

        self.hub.end_direct()
        self.events.wait("direct.state", lambda d: d["players"] == [])
        self.assertEqual(self.hub.state["direct"], [])
        with self.assertRaises(ApiError) as caught:
            self.hub.leds(n, fill="red")
        self.assertEqual(caught.exception.code, "bad_phase")

    def test_beat_hold_and_key_edges(self) -> None:
        n = self.visible
        self.assertIn("beat", self.hub.state["gateway"]["features"])
        self.hub.begin_direct([n])
        with self.assertRaises(ApiError) as caught:
            self.hub.beat(n, 100, color="cyan", perfect=50, good=150)
        self.assertEqual(caught.exception.code, "bad_args")
        reply = self.hub.beat(
            n, 600, color="cyan", perfect=50, good=150, keys=["r1"], restart=True
        )
        self.assertEqual(reply, {})
        self.assertEqual(self.hub.hold(n, 1000, key="center"), {})

        self.hub.sim.key(n, "r1", "down")
        self.hub.sim.key(n, "r1", "up")
        beat = self.events.wait("input.beat")
        self.events.wait("input.raw", lambda d: d["edge"] == "up")
        self.assertEqual(
            [(d["key"], d["edge"]) for d in self.events.of("input.raw")],
            [("r1", "down"), ("r1", "up")],
        )
        self.assertEqual((beat["player"], beat["key"], beat["n"]), (n, "r1", 1))
        self.assertEqual(beat["period"], 600)
        self.assertTrue(-600 <= beat["offset"] < 0, beat["offset"])
        self.assertIn(beat["rating"], ("perfect", "good", "miss"))

        self.assertEqual(self.hub.hold(n, None), {})
        self.assertEqual(self.hub.beat(n, None), {})
        self.hub.end_direct()

    def test_tilt(self) -> None:
        n = self.visible
        self.assertIn("tilt", self.hub.state["gateway"]["features"])
        self.hub.begin_direct([n])
        with self.assertRaises(ApiError) as caught:
            self.hub.tilt(n, 50)
        self.assertEqual(caught.exception.code, "bad_args")
        self.hub.sim.tilt(n, 10, 10)
        self.assertEqual(self.hub.tilt(n, 20), {})
        first = self.events.wait("input.tilt")
        self.assertEqual(first, {"player": n, "x": 0, "y": 0})
        self.hub.sim.tilt(n, 40, -20)
        moved = self.events.wait("input.tilt", lambda d: d["x"] != 0)
        self.assertEqual(moved, {"player": n, "x": 30, "y": -30})
        self.assertEqual(self.hub.tilt(n, 20, zero=True), {})
        self.events.wait("input.tilt", lambda d: d["x"] == 0 and d["y"] == 0)
        self.assertEqual(self.hub.tilt(n, None), {})
        self.hub.end_direct()

    def test_anonymous_players_stay_out_of_direct_mode(self) -> None:
        with self.assertRaises(ApiError) as caught:
            self.hub.begin_direct([self.anonymous])
        self.assertEqual(caught.exception.code, "anonymous")

    def test_end_direct_for_some_players(self) -> None:
        self.hub.begin_direct([self.visible])
        self.hub.end_direct([self.visible])
        self.events.wait("direct.state", lambda d: d["players"] == [])
