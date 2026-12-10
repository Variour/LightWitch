"""Breakouts: the room plan, a client bound to a room, its results."""

from __future__ import annotations

from support import BridgeTest, Recorder

from lightwitch_buzzer import ApiError


class BreakoutTest(BridgeTest):
    def test_room_client_report_and_end(self) -> None:
        self.hub.sim.add(count=3, named=True)
        a, b, c = (p["number"] for p in self.join(3))
        self.assertEqual(self.hub.state["breakout"], {"active": False, "rooms": []})

        plan = self.hub.start_breakout(
            rooms=[
                {"id": "red", "name": "Rot", "players": [a, b]},
                {"id": "blue", "players": [c]},
            ]
        )
        self.assertEqual(
            [(r["id"], r["players"]) for r in plan["rooms"]],
            [("red", [a, b]), ("blue", [c])],
        )
        # The event comes before the reply.
        self.assertEqual(self.hub.state["breakout"], plan)

        red = self.connect(client="red game", room="red")
        self.assertEqual(red.state["room"], "red")
        own = Recorder(red, "input.raw")
        changes = Recorder(red, "breakout.changed")
        self.assertEqual(red.begin_direct([a, b])["players"], [a, b])
        with self.assertRaises(ApiError) as err:
            red.begin_direct([c])
        self.assertEqual(err.exception.code, "not_in_room")
        self.hub.begin_direct([c])
        self.hub.sim.press(c, "down")
        self.hub.sim.press(a, "up")
        first = own.wait("input.raw", lambda d: d["edge"] == "down")
        self.assertEqual((first["player"], first["room"]), (a, "red"))
        self.assertTrue(all(d["player"] != c for d in own.of("input.raw")))

        reports = Recorder(self.hub, "breakout.report")
        self.assertEqual(red.report_room({"points": 7}), {"room": "red"})
        reports.wait("breakout.report", lambda d: d["room"] == "red")
        self.assertEqual(self.hub.state["breakout"]["rooms"][0]["report"], {"points": 7})
        end = self.hub.end_breakout()
        self.assertEqual(
            next(r for r in end["ended"] if r["id"] == "red")["report"],
            {"points": 7},
        )
        changes.wait("breakout.changed", lambda d: not d["active"])
        self.assertEqual(red.state["breakout"], {"active": False, "rooms": []})
