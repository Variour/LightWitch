"""connect, hello and state, the session, commands, errors, events and closing."""

from __future__ import annotations

import queue
import tempfile
import threading
import time

from support import TIMEOUT, Bridge, BridgeTest, Recorder, typed
from websockets.exceptions import InvalidHandshake

from lightwitch_buzzer import ApiError, connect


class HelloTest(BridgeTest):
    bridge_args = ("--simulate", "3", "--named", "1")

    def test_hello_gives_the_state(self) -> None:
        state = self.hub.state
        self.assertEqual(state["api"], 1)
        self.assertEqual(state["role"], "control")
        self.assertEqual(state["gateway"]["control"], "test")
        self.assertIs(state["simulator"], True)
        self.assertIs(state["gateway"]["simulated"], True)
        self.assertEqual(state["session"]["active"], False)
        self.assertEqual(state["players"], [])
        self.assertIsNone(state["round"])

    def test_state_is_a_copy(self) -> None:
        self.hub.state["players"].append({"number": 99})
        self.assertEqual(self.hub.state["players"], [])

    def test_one_controlling_client(self) -> None:
        with self.assertRaises(ApiError) as caught:
            connect(self.bridge.url, client="second")
        self.assertEqual(caught.exception.code, "control_taken")

        seen = Recorder(self.hub, "bridge.status")
        other = self.connect(client="second", force=True)
        self.assertEqual(other.state["gateway"]["control"], "second")
        seen.wait("bridge.status", lambda d: d["control"] == "second")
        self.assertEqual(self.hub.state["gateway"]["control"], "second")
        with self.assertRaises(ApiError) as caught:
            self.hub.open_session()
        self.assertEqual(caught.exception.code, "control_taken")

        other.close()
        seen.wait("bridge.status", lambda d: d["control"] is None)
        self.assertIsNone(self.hub.state["gateway"]["control"])

    def test_view_role(self) -> None:
        screen = self.connect(client="screen", role="view")
        self.assertEqual(screen.state["role"], "view")
        self.assertEqual(screen.state["gateway"]["control"], "test")
        with self.assertRaises(ApiError) as caught:
            screen.open_session()
        self.assertEqual(caught.exception.code, "not_allowed")


class TokenTest(BridgeTest):
    bridge_args = ("--simulate", "0", "--token", "s3cret")

    def setUp(self) -> None:
        self.bridge = Bridge(*self.bridge_args)
        self.addCleanup(self.bridge.stop)

    def test_token_goes_to_the_url(self) -> None:
        hub = self.connect(client="test", token="s3cret")
        self.assertEqual(hub.state["api"], 1)
        with self.assertRaises((InvalidHandshake, OSError)):
            connect(self.bridge.url, client="test")


class SessionTest(BridgeTest):
    bridge_args = ("--simulate", "4", "--named", "1")

    def test_session_from_open_to_end(self) -> None:
        opened = self.hub.open_session(channel=3)
        self.assertIsInstance(opened["id"], int)
        self.assertEqual(
            opened,
            {
                "active": True,
                "id": opened["id"],
                "login": True,
                "channel": 3,
                "anonymity": "hidden",
                "ask": False,
                "admission": "auto",
                "review": False,
                "paused": False,
                "pausedBy": None,
                "shared": "off",
                "fleet": 0,
                "color": "green",
            },
        )
        joined = self.hub.wait_for("player.joined", timeout=TIMEOUT)
        self.assertIn(joined["number"], (1, 2, 3, 4))
        self.hub.wait_for(
            "player.joined",
            lambda d: len(self.hub.state["players"]) == 4,
            timeout=TIMEOUT,
        )
        players = self.hub.state["players"]
        self.assertEqual([p["number"] for p in players], [1, 2, 3, 4])
        self.assertTrue(all(p["named"] and not p["lead"] for p in players))
        self.assertEqual(self.hub.state["session"]["login"], True)

        self.assertEqual(self.hub.set_session(login=False)["login"], False)
        self.assertEqual(self.hub.state["session"]["login"], False)
        self.assertEqual(
            self.hub.set_session(anonymity="secret")["anonymity"], "secret"
        )
        asked = self.hub.set_session(ask=True)
        self.assertEqual((asked["ask"], asked["login"]), (True, True))
        self.assertEqual(self.hub.set_session(ask=False)["ask"], False)
        self.assertEqual(self.hub.state["session"]["anonymity"], "secret")

        self.hub.release_player(4)
        self.assertEqual([p["number"] for p in self.hub.state["players"]], [1, 2, 3])

        self.assertEqual(self.hub.end_session()["active"], False)
        self.assertEqual(self.hub.state["session"]["active"], False)
        self.assertEqual(self.hub.state["players"], [])

    def test_player_changed_updates_the_state(self) -> None:
        self.join(4)
        self.hub.set_session(ask=True)
        self.hub.sim.press(2, "down")
        changed = self.hub.wait_for(
            "player.changed", lambda d: d["number"] == 2, timeout=TIMEOUT
        )
        self.assertEqual(changed, {"number": 2, "named": False, "chosen": True})
        player = next(p for p in self.hub.state["players"] if p["number"] == 2)
        self.assertEqual((player["named"], player["chosen"]), (False, True))


class ErrorTest(BridgeTest):
    def test_error_replies_raise_api_error(self) -> None:
        with self.assertRaises(ApiError) as caught:
            self.hub.cmd("nope")
        self.assertEqual(caught.exception.code, "unknown_cmd")
        self.assertEqual(caught.exception.message, "unknown command nope")
        self.assertEqual(str(caught.exception), "unknown_cmd: unknown command nope")

        with self.assertRaises(ApiError) as caught:
            self.hub.start_choice()
        self.assertEqual(caught.exception.code, "no_session")

        self.hub.open_session()
        with self.assertRaises(ApiError) as caught:
            self.hub.start_round("quiz")
        self.assertEqual(caught.exception.code, "bad_args")
        with self.assertRaises(ApiError) as caught:
            self.hub.sim.press(7, "buzz")
        self.assertEqual(caught.exception.code, "unknown_player")
        self.assertEqual(self.hub.cmd("state.get")["session"]["active"], True)


class EventTest(BridgeTest):
    def test_on_every_event_and_unsubscribe(self) -> None:
        every = Recorder(self.hub)
        joined = Recorder(self.hub, "player.joined")
        self.hub.sim.add(count=2, named=True)
        self.join(2)
        joined.wait("player.joined", lambda d: len(joined.of("player.joined")) == 2)
        self.assertEqual(
            sorted(d["number"] for d in joined.of("player.joined")), [1, 2]
        )
        self.assertLessEqual(
            {"session.state", "player.joined"}, {m["ev"] for m in every.messages}
        )
        self.assertTrue(all(set(m) == {"ev", "t", "data"} for m in every.messages))

        joined.off()
        self.hub.sim.add(count=1, named=True)
        every.wait("player.joined", lambda d: d["number"] == 3)
        self.assertEqual(len(joined.of("player.joined")), 2)

    def test_callbacks_may_send_commands_and_wait(self) -> None:
        got: queue.Queue = queue.Queue()

        def on_join(data, message):
            buzzers = self.hub.sim.list()
            mine = next(b for b in buzzers if b["number"] == data["number"])
            got.put(("listed", mine["admitted"]))
            if data["number"] == 1:
                self.hub.sim.press(1, "up")
                got.put(
                    (
                        "changed",
                        self.hub.wait_for(
                            "player.changed",
                            lambda d: d["number"] == 1,
                            timeout=TIMEOUT,
                        ),
                    )
                )

        self.hub.on("player.joined", on_join)
        self.hub.sim.add(count=1, named=True)
        self.hub.open_session(ask=True)
        self.assertEqual(got.get(timeout=TIMEOUT), ("listed", True))
        self.assertEqual(
            got.get(timeout=TIMEOUT), ("changed", {"number": 1, "chosen": True})
        )

    def test_a_failing_callback_leaves_the_others(self) -> None:
        def broken(data, message):
            raise RuntimeError("broken callback")

        self.hub.on("session.state", broken)
        after = Recorder(self.hub, "session.state")
        with self.assertLogs("lightwitch_buzzer", "ERROR"):
            self.hub.open_session()
            after.wait("session.state")

    def test_wait_for_takes_events_after_the_last_reply(self) -> None:
        self.hub.sim.add(count=1, named=True)
        self.join(1)
        self.hub.start_choice(4)
        self.hub.sim.press(1, "left")
        time.sleep(0.3)  # the event arrives before the wait starts
        choice = self.hub.wait_for("input", typed("choice"), timeout=TIMEOUT)
        self.assertEqual(
            (choice["player"], choice["answer"], choice["key"]), (1, 4, "left")
        )
        with self.assertRaises(TimeoutError):
            self.hub.wait_for("input", typed("choice"), timeout=0.2)

    def test_wait_for_with_star(self) -> None:
        self.hub.sim.add(count=1, named=True)
        self.hub.open_session()
        data = self.hub.wait_for("*", lambda d: "number" in d, timeout=TIMEOUT)
        self.assertEqual(data["number"], 1)


class MarkerTest(BridgeTest):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.bridge_args = ("--simulate", "0", "--diagnose", folder.name)
        super().setUp()

    def test_goes_into_the_diagnostic_file(self) -> None:
        self.assertEqual(
            self.hub.set_marker("test-1"), {"seq": 1, "file": True, "hub": False}
        )
        self.assertEqual(self.hub.set_marker()["seq"], 2)
        with self.assertRaises(ApiError) as caught:
            self.hub.set_marker("no spaces")
        self.assertEqual(caught.exception.code, "bad_args")


class CloseTest(BridgeTest):
    def test_close_fails_pending_commands(self) -> None:
        self.hub.open_session()
        failed: queue.Queue = queue.Queue()

        def end():
            try:
                self.hub.end_session()  # the simulator answers after 5 s
            except BaseException as err:  # noqa: BLE001 - the test looks at it
                failed.put(err)

        worker = threading.Thread(target=end)
        worker.start()
        while not self.hub._pending:
            time.sleep(0.01)
        self.hub.close()
        self.assertIsInstance(failed.get(timeout=TIMEOUT), ConnectionError)
        worker.join()
        with self.assertRaises(ConnectionError):
            self.hub.cmd("state.get")

    def test_bridge_going_away_ends_waits(self) -> None:
        self.bridge.stop()
        with self.assertRaises(ConnectionError):
            self.hub.wait_for("player.joined", timeout=TIMEOUT)
        with self.assertRaises(ConnectionError):
            self.hub.cmd("state.get")

    def test_context_manager_closes(self) -> None:
        self.hub.close()
        with connect(self.bridge.url, client="with") as hub:
            self.assertEqual(hub.state["gateway"]["control"], "with")
        with self.assertRaises(ConnectionError):
            hub.cmd("state.get")
