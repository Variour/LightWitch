"""Roles of a player for the session (``player.role``)."""

from __future__ import annotations

from support import BridgeTest, Recorder

from lightwitch_buzzer import ApiError


class RolesTest(BridgeTest):
    def setUp(self) -> None:
        super().setUp()
        self.hub.sim.add(count=2, named=True)
        self.join(2)
        self.events = Recorder(self.hub)

    def test_set_role(self) -> None:
        self.assertEqual(
            self.hub.set_role(1, operator=True),
            {"player": 1, "operator": True, "kid": False},
        )
        self.events.wait("player.changed", lambda d: d.get("operator") is True)
        self.assertEqual(
            self.hub.set_role(2, kid=True), {"player": 2, "operator": False, "kid": True}
        )
        with self.assertRaises(ApiError) as caught:
            self.hub.set_role(2)
        self.assertEqual(caught.exception.code, "bad_args")
