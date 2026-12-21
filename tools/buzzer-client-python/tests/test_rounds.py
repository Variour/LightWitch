"""Rounds on the simulator: choice, anonymity, buzz, scale and events per round."""

from __future__ import annotations

import threading

from support import TIMEOUT, BridgeTest, Recorder, typed

from lightwitch_buzzer import ApiError


class ChoiceTest(BridgeTest):
    bridge_args = ("--simulate", "3", "--named", "1")

    def test_choice_round_end_to_end(self) -> None:
        self.join(3)
        rnd = self.hub.start_choice(4)
        self.assertEqual(rnd.data["round"], rnd.id)
        self.assertEqual((rnd.data["preset"], rnd.data["phase"]), ("choice", "open"))
        self.assertEqual(rnd.data["answers"], ["up", "right", "down", "left"])
        self.assertEqual(self.hub.state["round"]["round"], rnd.id)
        self.assertEqual(rnd.countdown(20)["round"], rnd.id)

        for player, key in ((1, "up"), (2, "right"), (3, "up")):
            self.hub.sim.press(player, key)
        tally = self.hub.wait_for(
            "round.tally", lambda d: d["answered"] == 3, timeout=TIMEOUT
        )
        self.assertEqual(
            (tally["counts"], tally["complete"]), ({"1": 2, "2": 1}, False)
        )
        self.assertEqual(self.hub.state["tally"]["answered"], 3)

        self.assertEqual(rnd.close()["phase"], "closed")
        self.assertEqual(rnd.wait_closed(timeout=TIMEOUT)["phase"], "closed")
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            {k: v for k, v in result.items() if k != "inputs"},
            {
                "round": rnd.id,
                "preset": "choice",
                "counts": {"1": 2, "2": 1},
                "answered": 3,
                "players": 3,
                "anonymous": None,
            },
        )
        self.assertEqual(
            [
                (i["type"], i["source"], i["round"], i["player"], i["answer"], i["key"])
                for i in result["inputs"]
            ],
            [
                ("choice", "buzzer", rnd.id, 1, 1, "up"),
                ("choice", "buzzer", rnd.id, 2, 2, "right"),
                ("choice", "buzzer", rnd.id, 3, 1, "up"),
            ],
        )
        self.assertIs(self.hub.state["tally"]["complete"], True)

        self.assertEqual(rnd.reveal("up")["correct"], 1)
        self.assertEqual(rnd.data["correct"], 1)

    def test_correct_and_strike_an_earlier_round(self) -> None:
        self.join(2)
        rnd = self.hub.start_choice(4)
        rnd.reveal("up")
        self.assertNotIn("correct", rnd.reveal(None))
        rnd.end()
        corrected = Recorder(self.hub, "round.corrected")
        self.assertEqual(
            self.hub.correct_round(rnd.id, ["down", "up"]),
            {"round": rnd.id, "correct": [1, 3], "struck": False},
        )
        self.assertIs(self.hub.strike_round(rnd.id)["struck"], True)
        self.assertIs(self.hub.strike_round(rnd.id, on=False)["struck"], False)
        self.assertEqual(
            corrected.wait("round.corrected", lambda d: d["struck"])["source"], "api"
        )

        buzz = self.hub.start_buzz()
        self.hub.sim.press(1, "buzz")
        self.hub.wait_for("input", lambda d: d["type"] == "buzz", timeout=TIMEOUT)
        buzz.end()
        self.assertEqual(
            self.hub.correct_verdict(buzz.id, 1, "wrong")["verdicts"],
            [{"player": 1, "verdict": "wrong"}],
        )

    def test_announce_open_and_end(self) -> None:
        self.join(3)
        rnd = self.hub.start_choice(2, announce=True)
        self.assertEqual(
            (rnd.data["phase"], rnd.data["answers"]), ("announced", ["up", "down"])
        )
        self.assertEqual(rnd.open()["phase"], "open")
        pause = rnd.end()
        self.assertEqual(pause["preset"], "pause")
        self.assertEqual(rnd.data["phase"], "ended")
        self.assertEqual(self.hub.state["round"]["preset"], "pause")
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            (result["counts"], result["answered"], result["inputs"]), ({}, 0, [])
        )
        with self.assertRaises(ApiError) as caught:
            rnd.close()
        self.assertEqual(caught.exception.code, "no_round")

    def test_crowd_answers_every_round(self) -> None:
        self.join(3)
        self.assertEqual(
            self.hub.sim.crowd(min_ms=50, max_ms=300),
            {"on": True, "minMs": 50, "maxMs": 300},
        )
        rnd = self.hub.start_choice(4)
        self.hub.wait_for(
            "round.tally",
            lambda d: d["round"] == rnd.id and d["answered"] == 3,
            timeout=TIMEOUT,
        )
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(sum(result["counts"].values()), 3)
        self.assertEqual(sorted(i["player"] for i in result["inputs"]), [1, 2, 3])

    def test_votes_round(self) -> None:
        self.join(3)
        rnd = self.hub.start_votes(3, 4)
        self.assertEqual((rnd.data["preset"], rnd.data["votes"]), ("votes", 3))
        for key in ("up", "up", "left"):
            self.hub.sim.press(1, key)
        self.hub.wait_for(
            "round.tally", lambda d: d.get("cast") == 3, timeout=TIMEOUT
        )
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            (result["counts"], result["answered"]), ({"1": 2, "4": 1}, 1)
        )
        self.assertEqual(
            [i["votes"] for i in result["inputs"] if i["player"] == 1],
            [[1, 0, 0, 0], [2, 0, 0, 0], [2, 0, 0, 1]],
        )

    def test_scale_round(self) -> None:
        self.join(3)
        rnd = self.hub.start_scale(min=1, max=5)
        self.assertEqual(rnd.data["scale"]["max"], 5)
        self.hub.sim.press(1, "up")
        value = self.hub.wait_for("input", typed("value"), timeout=TIMEOUT)
        self.assertEqual((value["player"], value["value"]), (1, 3))
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            (result["preset"], result["counts"], result["answered"]),
            ("scale", {"3": 1}, 1),
        )


class AnonymityTest(BridgeTest):
    def setUp(self) -> None:
        super().setUp()
        self.hub.sim.add(count=2, named=True)
        self.hub.sim.add(count=3, named=False)
        players = self.join(5, anonymity="secret")
        self.named = [p["number"] for p in players if p["named"]]
        self.anonymous = [p["number"] for p in players if not p["named"]]
        self.assertEqual((len(self.named), len(self.anonymous)), (2, 3))
        self.inputs = Recorder(self.hub)

    def numbers_in_inputs(self) -> set:
        return {d.get("player") for d in self.inputs.of("input")}

    def test_players_who_play_anonymously_give_no_number(self) -> None:
        rnd = self.hub.start_choice(4)
        for n in self.named + self.anonymous:
            self.hub.sim.press(n, "down")
        self.hub.wait_for("round.tally", lambda d: d["answered"] == 5, timeout=TIMEOUT)
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(result["counts"], {"3": 5})
        self.assertEqual(
            result["anonymous"], {"scope": "players", "answered": 3, "counts": {"3": 3}}
        )
        self.assertEqual(
            sorted(i["player"] for i in result["inputs"]), sorted(self.named)
        )
        self.assertFalse(self.numbers_in_inputs() & set(self.anonymous))

    def test_anonymous_round_gives_only_sums(self) -> None:
        rnd = self.hub.start_choice(4, anonymous=True)
        self.assertIs(rnd.data["anonymous"], True)
        for n in self.named + self.anonymous:
            self.hub.sim.press(n, "left")
        tally = self.hub.wait_for(
            "round.tally", lambda d: d["answered"] == 5, timeout=TIMEOUT
        )
        self.assertEqual(tally["counts"], {})
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(result["counts"], {"4": 5})
        self.assertEqual(
            result["anonymous"], {"scope": "round", "answered": 5, "counts": {"4": 5}}
        )
        self.assertEqual(result["inputs"], [])
        self.assertEqual(self.numbers_in_inputs(), set())


class BuzzTest(BridgeTest):
    bridge_args = ("--simulate", "2", "--named", "1")

    def test_raise_round_calls_on(self) -> None:
        self.join(2)
        rnd = self.hub.start_raise()
        self.assertEqual(rnd.data["preset"], "raise")
        # Recorded from before the presses: an input can arrive before the
        # reply to the next press, where wait_for no longer looks.
        hands = Recorder(self.hub, "input")
        self.hub.sim.press(2, "buzz")
        self.hub.sim.press(1, "buzz")
        hands.wait("input", typed("raise", lambda d: d["player"] == 1))
        raised = [(d["player"], d["rank"]) for d in hands.inputs("raise")]
        self.assertEqual(raised, [(2, 1), (1, 2)])
        hands.off()
        self.assertEqual(rnd.answering(2)["answering"], 2)
        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            [(x["type"], x["player"]) for x in result["inputs"]],
            [("raise", 2), ("raise", 1), ("release", 2)],
        )

    def test_buzz_round_with_winner(self) -> None:
        self.join(2)
        rnd = self.hub.start_buzz(answers=4)
        self.assertEqual(rnd.data["preset"], "buzz")
        self.hub.sim.press(2, "buzz")
        self.hub.sim.press(1, "buzz")
        self.hub.wait_for(
            "input", typed("buzz", lambda d: d["player"] == 1), timeout=TIMEOUT
        )

        self.assertEqual(rnd.answering(2, 10)["answering"], 2)
        self.hub.sim.press(2, "left")
        answer = self.hub.wait_for("input", typed("answer"), timeout=TIMEOUT)
        self.assertEqual(
            (answer["player"], answer["answer"], answer["key"]), (2, 4, "left")
        )
        won = rnd.winner(2, "wrong")
        self.assertEqual((won["winner"], won["verdict"]), (2, "wrong"))
        self.assertEqual(rnd.winner(1)["verdict"], "right")
        self.assertIsNone(rnd.answering(None)["answering"])

        rnd.close()
        result = rnd.result(timeout=TIMEOUT)
        self.assertEqual(
            (
                result["preset"],
                result["counts"],
                result["answered"],
                result["anonymous"],
                result["players"],
            ),
            ("buzz", None, None, None, 2),
        )
        self.assertEqual(
            [(i["type"], i["player"], i.get("rank")) for i in result["inputs"]],
            [("buzz", 2, 1), ("buzz", 1, 2), ("answer", 2, None)],
        )


class RoundEventTest(BridgeTest):
    bridge_args = ("--simulate", "2", "--named", "1")

    def test_events_per_round(self) -> None:
        self.join(2)
        first = self.hub.start_choice(4)
        of_first = []
        first.on("*", lambda data, message: of_first.append(message))
        choices_first = []
        first.on(
            "input",
            lambda data, message: (
                data["type"] == "choice" and choices_first.append(data["player"])
            ),
        )

        self.hub.sim.press(1, "up")
        self.hub.wait_for(
            "round.tally",
            lambda d: d["round"] == first.id and d["answered"] == 1,
            timeout=TIMEOUT,
        )

        second = self.hub.start_choice(4)
        self.assertNotEqual(second.id, first.id)
        self.assertEqual(first.data["phase"], "ended")
        self.assertEqual(self.hub.state["round"]["round"], second.id)
        seen_second = threading.Event()
        choices_second = []

        def on_second(data, message):
            if data["type"] == "choice":
                choices_second.append(data["player"])
                seen_second.set()

        second.on("input", on_second)
        self.hub.sim.press(2, "right")
        self.assertTrue(seen_second.wait(TIMEOUT))

        self.assertEqual(choices_first, [1])
        self.assertEqual(choices_second, [2])
        self.assertTrue(of_first)
        self.assertTrue(all(m["data"]["round"] == first.id for m in of_first))
        self.assertIn(
            ("round.state", "ended"),
            [(m["ev"], m["data"].get("phase")) for m in of_first],
        )

        self.assertEqual(first.wait_closed(timeout=TIMEOUT)["phase"], "ended")
        result = first.result(timeout=TIMEOUT)
        self.assertEqual(
            (result["counts"], [i["player"] for i in result["inputs"]]), ({"1": 1}, [1])
        )
        with self.assertRaises(ApiError) as caught:
            first.close()
        self.assertEqual(caught.exception.code, "no_round")
        self.assertEqual(second.close()["round"], second.id)
