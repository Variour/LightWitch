"""The real buzzer bridge with its simulator, started for each test."""

from __future__ import annotations

import queue
import re
import subprocess
import threading
import time
import unittest
from collections.abc import Callable
from pathlib import Path
from typing import Any

from lightwitch_buzzer import Hub, connect

BRIDGE = (
    Path(__file__).resolve().parents[2] / "buzzer-bridge" / "bin" / "buzzer-bridge.js"
)
TIMEOUT = 10.0


class Bridge:
    """``node buzzer-bridge.js --listen 127.0.0.1:0 …`` as a child process."""

    def __init__(self, *args: str) -> None:
        self.proc = subprocess.Popen(
            ["node", str(BRIDGE), "--listen", "127.0.0.1:0", *args],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        self.output: list[str] = []
        lines: queue.Queue[str] = queue.Queue()
        threading.Thread(target=self._drain, args=(lines,), daemon=True).start()
        deadline = time.monotonic() + TIMEOUT
        while True:
            try:
                line = lines.get(timeout=max(0.0, deadline - time.monotonic()))
            except queue.Empty:
                line = ""
            match = re.search(r"Buzzer API v1 on (ws://\S+/v1)", line)
            if match:
                self.url = match.group(1)
                return
            if not line:
                self.stop()
                raise RuntimeError(
                    "the bridge did not start (run npm ci in tools/buzzer-bridge):\n"
                    + "".join(self.output)
                )

    def _drain(self, lines: queue.Queue[str]) -> None:
        assert self.proc.stdout is not None
        for line in self.proc.stdout:
            self.output.append(line)
            lines.put(line)
        lines.put("")

    def stop(self) -> None:
        """Terminate the bridge and wait for it."""
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=TIMEOUT)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        if self.proc.stdout is not None:
            self.proc.stdout.close()


class Recorder:
    """Records events of a hub from now on, to wait for them in any order."""

    def __init__(self, hub: Hub, event: str = "*") -> None:
        self.messages: list[dict[str, Any]] = []
        self.cond = threading.Condition()
        self.off = hub.on(event, self._add)

    def _add(self, data: Any, message: dict[str, Any]) -> None:
        with self.cond:
            self.messages.append(message)
            self.cond.notify_all()

    def of(self, ev: str) -> list[Any]:
        """The data of every recorded ``ev`` so far."""
        with self.cond:
            return [m["data"] for m in self.messages if m["ev"] == ev]

    def inputs(self, kind: str) -> list[Any]:
        """The data of every recorded ``input`` of type ``kind`` so far."""
        return [d for d in self.of("input") if d.get("type") == kind]

    def wait(
        self,
        ev: str,
        predicate: Callable[[Any], bool] = lambda d: True,
        timeout: float = TIMEOUT,
    ) -> Any:
        """The data of the first recorded ``ev`` that passes ``predicate``."""
        deadline = time.monotonic() + timeout
        with self.cond:
            while True:
                for m in self.messages:
                    if m["ev"] == ev and predicate(m["data"]):
                        return m["data"]
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise AssertionError(f"no {ev} event within {timeout} s")
                self.cond.wait(remaining)


def typed(
    kind: str, predicate: Callable[[Any], bool] = lambda d: True
) -> Callable[[Any], bool]:
    """A predicate for the ``input`` events of one ``type``."""
    return lambda d: d.get("type") == kind and predicate(d)


class BridgeTest(unittest.TestCase):
    """A fresh bridge and a controlling hub for every test."""

    bridge_args: tuple = ("--simulate", "0")

    def setUp(self) -> None:
        self.bridge = Bridge(*self.bridge_args)
        self.addCleanup(self.bridge.stop)
        self.hub = self.connect(client="test")
        if not self.hub.state["gateway"]["connected"]:
            self.hub.wait_for(
                "bridge.status", lambda d: d["connected"], timeout=TIMEOUT
            )

    def connect(self, **options: Any) -> Hub:
        """A hub on this test's bridge, closed after the test."""
        hub = connect(self.bridge.url, **options)
        self.addCleanup(hub.close)
        return hub

    def join(self, count: int, **session: Any) -> list[dict[str, Any]]:
        """Open the session and wait until ``count`` players joined; return them."""
        self.hub.open_session(**session)
        self.hub.wait_for(
            "player.joined",
            lambda d: len(self.hub.state["players"]) >= count,
            timeout=TIMEOUT,
        )
        players = self.hub.state["players"]
        self.assertEqual(len(players), count)
        return players
