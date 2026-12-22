"""One round of a game: its commands, its events and its result."""

from __future__ import annotations

import copy
from collections.abc import Callable, Mapping
from typing import TYPE_CHECKING, Any

from .errors import ApiError

if TYPE_CHECKING:
    from .hub import Hub

# Phases after which a round takes no more input.
_DONE = ("closed", "ended")


def gets_tally(args: Mapping[str, Any]) -> bool:
    """Whether the bridge sends ``round.tally`` for a round started with ``args``.

    That is the case for the presets ``choice`` and ``scale``, a ``custom``
    round of type ``choice`` or ``scale``, and a ``scene`` round that binds
    ``choose`` or ``adjust``.
    """
    preset = args.get("preset")
    if preset in ("choice", "votes", "scale"):
        return True
    if preset == "custom":
        return args.get("type") in ("choice", "scale")
    if preset == "scene":
        scene = args.get("scene")
        inputs = scene.get("inputs") if isinstance(scene, Mapping) else None
        if isinstance(inputs, Mapping):
            return any(
                isinstance(b, Mapping) and b.get("do") in ("choose", "adjust")
                for b in inputs.values()
            )
    return False


class Round:
    """A round started with :meth:`Hub.start_round` or one of its shortcuts.

    The commands act on the bridge's running round, which is this one until
    it ends. Events reach the round from the moment the bridge confirmed its
    start, so :meth:`result` holds every input of the round.
    """

    def __init__(self, hub: Hub, data: Mapping[str, Any], tallied: bool) -> None:
        """Use :meth:`Hub.start_round`; it creates the round."""
        self._hub = hub
        self.id: int = data["round"]
        self._data: dict[str, Any] = copy.deepcopy(dict(data))
        self._tallied = tallied
        self._tally: dict[str, Any] | None = None
        self._inputs: list[dict[str, Any]] = []
        self._unsubscribe: list[Callable[[], None]] = []

    # ── State, kept current by the hub's reader thread ───────────────────────
    @property
    def data(self) -> dict[str, Any]:
        """The latest round data (``round.state``), as a copy."""
        with self._hub._lock:
            return copy.deepcopy(self._data)

    def _apply(self, ev: str, data: Mapping[str, Any], *, replay: bool = False) -> None:
        if ev == "round.state":
            if not replay:
                self._data = copy.deepcopy(dict(data))
        elif ev == "round.tally":
            self._tally = copy.deepcopy(dict(data))
        elif ev == "input":
            self._inputs.append(copy.deepcopy(dict(data)))

    def _detach(self) -> None:
        for off in self._unsubscribe:
            off()
        self._unsubscribe = []

    # ── Commands ─────────────────────────────────────────────────────────────
    def _cmd(self, name: str, args: dict[str, Any] | None = None) -> Any:
        with self._hub._lock:
            if self._data.get("phase") == "ended":
                raise ApiError("no_round", f"round {self.id} has ended")
        return self._hub.cmd(name, args)

    def set(self, **fields: Any) -> dict[str, Any]:
        """Change the round (``round.set``), e.g. ``set(open=False, reveal="up")``.

        Fields: ``open``, ``startInMs``, ``reveal``, ``winner``, ``verdict``,
        ``answering``, ``seconds``, ``countdown``. The methods below are
        shortcuts for one field each. Returns the round data.
        """
        return self._cmd("round.set", fields)

    def open(self, start_in_ms: int | None = None) -> dict[str, Any]:
        """Open the announced round; ``start_in_ms`` delays the shared start.

        Returns the round data.
        """
        args: dict[str, Any] = {"open": True}
        if start_in_ms is not None:
            args["startInMs"] = start_in_ms
        return self.set(**args)

    def close(self) -> dict[str, Any]:
        """Close the round: the buzzers take no more input.

        Returns the round data.
        """
        return self.set(open=False)

    def reveal(self, correct: int | str | list[int | str] | None) -> dict[str, Any]:
        """Reveal the right answer: 1-5 or its key name.

        A list (``[1, "down"]``) reveals several right answers of a choice,
        None takes the answer back (the round stays closed).

        Closes the round if it is open. Returns the round data.
        """
        return self.set(reveal=correct)

    def winner(self, player: int | None, verdict: str | None = None) -> dict[str, Any]:
        """Rate the winner of a buzz round.

        ``player`` is a number or pseudonym, None for none; ``verdict`` is
        ``right`` (the bridge's default) or ``wrong``. Returns the round data.
        """
        args: dict[str, Any] = {"winner": player}
        if verdict is not None:
            args["verdict"] = verdict
        return self.set(**args)

    def answering(
        self, player: int | None, seconds: int | None = None
    ) -> dict[str, Any]:
        """Name the player who answers now; in a ``raise`` round the player
        called on, whose hand goes down.

        ``seconds``: 1-60, or 0 for no limit (the bridge's default); None as
        ``player`` ends the answering. Returns the round data.
        """
        args: dict[str, Any] = {"answering": player}
        if seconds is not None:
            args["seconds"] = seconds
        return self.set(**args)

    def countdown(self, seconds: int) -> dict[str, Any]:
        """Show a countdown of 1-60 s on the buzzers, 0 ends it.

        Close the round yourself when it runs out. Returns the round data.
        """
        return self.set(countdown=seconds)

    def end(self, ended: bool | None = None) -> dict[str, Any]:
        """End the round without a new one (``round.start`` with preset ``pause``).

        ``ended`` True: a block of the game ended; the buzzers show it.
        Returns the data of the pause that follows.
        """
        args: dict[str, Any] = {"preset": "pause"}
        if ended is not None:
            args["ended"] = ended
        return self._cmd("round.start", args)

    # ── Events ───────────────────────────────────────────────────────────────
    def on(
        self, event: str, fn: Callable[[Any, dict[str, Any]], Any]
    ) -> Callable[[], None]:
        """Call ``fn(data, message)`` for every ``event`` of this round.

        ``"*"`` takes every event of the round. Returns a function that
        unsubscribes. Callbacks run on the hub's event thread, see
        :meth:`Hub.on`.
        """
        round_id = self.id

        def own(data: Any, message: dict[str, Any]) -> None:
            if isinstance(data, Mapping) and data.get("round") == round_id:
                fn(data, message)

        off = self._hub.on(event, own)
        with self._hub._lock:
            self._unsubscribe.append(off)
        return off

    def wait_closed(self, timeout: float | None = None) -> dict[str, Any]:
        """Wait until the round is closed or ended; return its round data.

        ``timeout`` in seconds, None waits without limit.
        """

        def check() -> dict[str, Any] | None:
            if self._data.get("phase") in _DONE:
                return copy.deepcopy(self._data)
            return None

        return self._hub._wait_until(check, timeout, f"round {self.id} did not close")

    def result(self, timeout: float | None = None) -> dict[str, Any]:
        """Wait for the round's result and return it.

        Waits until the round is closed or ended and, for a round with
        ``round.tally`` events, until the tally is complete (or the round
        ended). Returns ``{round, preset, counts, answered, players,
        anonymous, inputs}``: ``counts``, ``answered``, ``players`` and
        ``anonymous`` as in the last ``round.tally`` (None for a round
        without tally), ``inputs`` the data of the round's ``input`` events
        in order, each with its ``type`` and ``source``. ``timeout`` in
        seconds, None waits without limit.
        """

        def check() -> dict[str, Any] | None:
            phase = self._data.get("phase")
            if phase not in _DONE:
                return None
            if (
                self._tallied
                and phase != "ended"
                and not (self._tally and self._tally.get("complete"))
            ):
                return None
            return self._result()

        return self._hub._wait_until(check, timeout, f"round {self.id} has no result")

    def _result(self) -> dict[str, Any]:
        tally = self._tally
        if self._tallied:
            counts: Any = dict(tally.get("counts") or {}) if tally else {}
            answered: Any = tally.get("answered") if tally else 0
            anonymous: Any = copy.deepcopy(tally.get("anonymous")) if tally else None
            players = tally.get("players") if tally else self._data.get("players")
        else:
            counts = answered = anonymous = None
            players = self._data.get("players")
        return {
            "round": self.id,
            "preset": self._data.get("preset"),
            "counts": counts,
            "answered": answered,
            "players": players,
            "anonymous": anonymous,
            "inputs": copy.deepcopy(self._inputs),
        }
