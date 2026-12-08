"""Pick rounds and avatars.

These need a bridge whose simulator announces the gateway feature
``avatar`` (docs/buzzer-api/rounds.md, "pick").
"""

from __future__ import annotations

from support import BridgeTest, Recorder

from lightwitch_buzzer import ApiError


class PickTest(BridgeTest):
    def setUp(self) -> None:
        super().setUp()
        self.hub.sim.add(count=2, named=True)
        self.join(2)
        self.events = Recorder(self.hub)

    def avatar_of(self, n: int) -> object:
        return next(p for p in self.hub.state["players"] if p["number"] == n)["avatar"]

    def test_pick_round(self) -> None:
        self.assertIn("avatar", self.hub.state["gateway"]["features"])
        looks = {1: {"a": "#ff7000", "b": "#ffd000", "pattern": "breathe"}}
        self.assertEqual(self.hub.set_looks(looks), {"looks": 1})
        rnd = self.hub.start_pick(4, 2)
        self.assertEqual(rnd.data["pick"], {"count": 4, "cols": 2})
        first = self.events.wait("input.pick", lambda d: d["player"] == 1)
        below = first["at"] + 2
        self.hub.sim.press(1, "down")
        self.hub.sim.press(1, "center")
        taken = self.events.wait(
            "input.pick", lambda d: d["player"] == 1 and d["avatar"] is not None
        )
        self.assertEqual((taken["at"], taken["avatar"]), (below, below))
        self.events.wait("player.changed", lambda d: d.get("avatar") == below)
        self.assertEqual(self.avatar_of(1), below)

        with self.assertRaises(ApiError) as caught:
            self.hub.set_avatar(2, below)
        self.assertEqual(caught.exception.code, "taken")
        self.assertEqual(self.hub.set_avatar(2, 9), {"player": 2, "avatar": 9})
        self.assertEqual(self.hub.set_avatar(2, None), {"player": 2, "avatar": None})
