"""Roles of a player for the session (``player.set`` with operator and kid)."""

from __future__ import annotations

from support import BridgeTest, Recorder

from lightwitch_buzzer import ApiError


class RolesTest(BridgeTest):
    def setUp(self) -> None:
        super().setUp()
        self.hub.sim.add(count=2, named=True)
        self.join(2)
        self.events = Recorder(self.hub)

    def test_set_roles(self) -> None:
        self.assertEqual(
            self.hub.set_player(1, operator=True),
            {"player": 1, "avatar": None, "operator": True, "kid": False},
        )
        self.events.wait("player.changed", lambda d: d.get("operator") is True)
        self.assertEqual(
            self.hub.set_player(2, kid=True),
            {"player": 2, "avatar": None, "operator": False, "kid": True},
        )
        with self.assertRaises(ApiError) as caught:
            self.hub.set_player(2)
        self.assertEqual(caught.exception.code, "bad_args")
