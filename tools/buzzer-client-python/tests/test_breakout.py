"""Breakouts: the room plan, a client bound to a room, its results."""

from __future__ import annotations

from support import BridgeTest, Recorder, typed

from lightwitch_buzzer import ApiError


class BreakoutTest(BridgeTest):
    def test_room_client_report_and_end(self) -> None:
        self.hub.sim.add(count=3, named=True)
        a, b, c = (p["number"] for p in self.join(3))
        self.assertEqual(self.hub.state["breakout"], {"active": False, "rooms": []})

        plan = self.hub.set_breakout(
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
        own = Recorder(red, "input")
        changes = Recorder(red, "breakout.changed")
        self.assertEqual(red.set_direct(players=[a, b], on=True)["players"], [a, b])
        with self.assertRaises(ApiError) as err:
            red.set_direct(players=[c], on=True)
        self.assertEqual(err.exception.code, "not_in_room")
        self.hub.set_direct(players=[c], on=True)
        self.hub.sim.press(c, "down")
        self.hub.sim.press(a, "up")
        first = own.wait("input", typed("key", lambda d: d["edge"] == "down"))
        self.assertEqual((first["player"], first["room"]), (a, "red"))
        self.assertTrue(all(d["player"] != c for d in own.inputs("key")))

        reports = Recorder(self.hub, "breakout.changed")
        self.assertEqual(red.report_room({"points": 7}), {"room": "red"})
        reports.wait(
            "breakout.changed", lambda d: d["rooms"][0].get("report") == {"points": 7}
        )
        self.assertEqual(
            self.hub.state["breakout"]["rooms"][0]["report"], {"points": 7}
        )
        end = self.hub.end_breakout()
        self.assertEqual(
            next(r for r in end["ended"] if r["id"] == "red")["report"],
            {"points": 7},
        )
        changes.wait("breakout.changed", lambda d: not d["active"])
        self.assertEqual(red.state["breakout"], {"active": False, "rooms": []})
