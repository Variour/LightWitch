"""The connection to the bridge: connect(), Hub and the simulator commands."""

from __future__ import annotations

import builtins
import contextlib
import copy
import inspect
import itertools
import json
import logging
import queue
import threading
import time
from collections import OrderedDict, deque
from collections.abc import Callable, Mapping, Sequence
from typing import Any
from urllib.parse import parse_qsl, urlencode, urlsplit, urlunsplit

from websockets.exceptions import ConnectionClosed
from websockets.sync.client import connect as _ws_connect

from .errors import ApiError
from .round import Round, gets_tally

DEFAULT_URL = "ws://127.0.0.1:8737/v1"

# Events kept for wait_for, newest last.
_HISTORY = 4096
# Rounds that still get events: the running one and the one before it.
_ROUNDS_KEPT = 2

_log = logging.getLogger("lightwitch_buzzer")

Handler = Callable[[Any, dict[str, Any]], Any]


def _matches(name: str, ev: Any) -> bool:
    return name == "*" or name == ev


def _with_token(url: str, token: str) -> str:
    parts = urlsplit(url)
    query = parse_qsl(parts.query, keep_blank_values=True) + [("token", token)]
    return urlunsplit(parts._replace(query=urlencode(query)))


def _given(**args: Any) -> dict[str, Any]:
    return {k: v for k, v in args.items() if v is not None}


def connect(
    url: str = DEFAULT_URL,
    *,
    client: str | None = None,
    role: str = "control",
    force: bool = False,
    room: str | None = None,
    token: str | None = None,
) -> Hub:
    """Connect to the bridge, say ``hello`` and return the :class:`Hub`.

    ``client`` is the name other clients see (up to 64 characters),
    ``role`` ``control`` or ``view``, ``force`` takes control from another
    client, ``room`` binds the client to a breakout room (with ``control``
    it controls that room), ``token`` goes to the URL as ``?token=``.
    Raises :class:`ApiError` when the bridge refuses the hello.
    """
    if token is not None:
        url = _with_token(url, token)
    # The bridge runs on this computer or in the local network: connect
    # directly (websockets 15 and later would use a system proxy). The hub
    # keeps the connection open itself (websockets 17.1 and later ask for
    # legacy=True for that).
    options: dict[str, Any] = {}
    parameters = inspect.signature(_ws_connect).parameters
    if "proxy" in parameters:
        options["proxy"] = None
    if "legacy" in parameters:
        options["legacy"] = True
    ws = _ws_connect(url, **options)
    hub = Hub(ws)
    args: dict[str, Any] = {"api": 1, "role": role}
    if client is not None:
        args["client"] = client
    if force:
        args["force"] = True
    if room is not None:
        args["room"] = room
    try:
        hub._request("hello", args, on_reply=hub._set_state)
    except BaseException:
        hub.close()
        raise
    return hub


class _Pending:
    __slots__ = ("data", "done", "error", "on_reply", "seq")

    def __init__(self, on_reply: Callable[[Any], None] | None) -> None:
        self.done = False
        self.data: Any = None
        self.error: BaseException | None = None
        self.seq = 0
        self.on_reply = on_reply


class Hub:
    """A connection to the buzzer bridge after ``hello``; :func:`connect` creates it.

    A reader thread receives replies and events; a second thread runs the
    event callbacks, so a callback may send commands and wait.
    """

    def __init__(self, ws: Any) -> None:
        """Use :func:`connect`; it creates the hub and says hello."""
        self._ws = ws
        self._lock = threading.RLock()
        self._cond = threading.Condition(self._lock)
        self._send_lock = threading.Lock()
        self._ids = itertools.count(1)
        self._pending: dict[int, _Pending] = {}
        self._state: dict[str, Any] = {}
        self._handlers: list[tuple[str, Handler]] = []
        self._history: deque[tuple[int, dict[str, Any]]] = deque(maxlen=_HISTORY)
        self._seq = 0
        self._rounds: OrderedDict[int, Round] = OrderedDict()
        self._closed = False
        self._local = threading.local()
        self._queue: queue.Queue[tuple[int, dict[str, Any]] | None] = queue.Queue()
        self.sim = Simulator(self)
        self._reader = threading.Thread(
            target=self._read, name="buzzer-hub-reader", daemon=True
        )
        self._dispatcher = threading.Thread(
            target=self._dispatch, name="buzzer-hub-events", daemon=True
        )
        self._reader.start()
        self._dispatcher.start()

    # ── Connection ───────────────────────────────────────────────────────────
    def close(self) -> None:
        """Close the connection.

        Waits until the callbacks of events received so far have run (unless
        called from a callback). Commands and waits still pending raise
        :class:`ConnectionError`.
        """
        with contextlib.suppress(Exception):
            self._ws.close()
        current = threading.current_thread()
        if current is not self._reader:
            self._reader.join()
        if current is not self._dispatcher:
            self._dispatcher.join()

    def __enter__(self) -> Hub:  # noqa: PYI034 - typing.Self needs Python 3.11
        """Use the hub in a ``with`` block; it closes at the end."""
        return self

    def __exit__(self, *exc: object) -> None:
        """Close the hub."""
        self.close()

    @property
    def state(self) -> dict[str, Any]:
        """The bridge's state, as a copy.

        The ``hello`` reply (as ``state.get``, plus ``role``), kept current
        from the events ``session.state``, ``player.joined``,
        ``player.changed``, ``player.left``, ``round.state``,
        ``round.tally``, ``control.changed``, ``bridge.status`` and
        ``direct.state``.
        """
        with self._lock:
            return copy.deepcopy(self._state)

    # ── Commands ─────────────────────────────────────────────────────────────
    def cmd(self, name: str, args: Mapping[str, Any] | None = None) -> Any:
        """Send the command ``name`` with ``args`` and return the reply's data.

        Raises :class:`ApiError` with ``code`` and ``message`` for an error
        reply.
        """
        return self._request(name, args)

    def _request(
        self,
        name: str,
        args: Mapping[str, Any] | None,
        on_reply: Callable[[Any], None] | None = None,
    ) -> Any:
        pending = _Pending(on_reply)
        with self._lock:
            if self._closed:
                raise ConnectionError("the connection to the bridge is closed")
            cmd_id = next(self._ids)
            self._pending[cmd_id] = pending
        text = json.dumps({"id": cmd_id, "cmd": name, "args": dict(args or {})})
        try:
            with self._send_lock:
                self._ws.send(text)
        except ConnectionClosed as err:
            with self._lock:
                self._pending.pop(cmd_id, None)
            raise ConnectionError("the connection to the bridge is closed") from err
        with self._cond:
            while not pending.done:
                self._cond.wait()
        if pending.seq:
            self._local.cursor = pending.seq
        if pending.error is not None:
            raise pending.error
        return pending.data

    # ── Events ───────────────────────────────────────────────────────────────
    def on(self, event: str, fn: Handler) -> Callable[[], None]:
        """Call ``fn(data, message)`` for every ``event``; ``"*"`` for every event.

        ``message`` is the whole event ``{ev, t, data}``. Returns a function
        that unsubscribes. Callbacks run one after another on the hub's event
        thread, in the order of the events, and may call every method of the
        hub.
        """
        entry = (event, fn)
        with self._lock:
            self._handlers = self._handlers + [entry]

        def off() -> None:
            with self._lock:
                self._handlers = [e for e in self._handlers if e is not entry]

        return off

    def wait_for(
        self,
        event: str,
        predicate: Callable[[Any], bool] | None = None,
        timeout: float | None = None,
    ) -> Any:
        """Wait for an ``event`` whose data passes ``predicate``; return its data.

        Takes the first such event that arrived after this thread's last
        command reply or ``wait_for`` result (in a callback: after the event
        being handled), so a wait right after a command sees every event
        after its reply. ``timeout`` in seconds, None waits without limit;
        raises :class:`TimeoutError` when it runs out.
        """
        deadline = None if timeout is None else time.monotonic() + timeout
        with self._lock:
            cursor = getattr(self._local, "cursor", None)
            if cursor is None:
                cursor = self._seq
        while True:
            with self._cond:
                fresh = self._events_after(cursor)
                while not fresh:
                    if self._closed:
                        raise ConnectionError("the connection to the bridge closed")
                    remaining = (
                        None if deadline is None else deadline - time.monotonic()
                    )
                    if remaining is not None and remaining <= 0:
                        raise TimeoutError(f"no {event} event within {timeout} s")
                    self._cond.wait(remaining)
                    fresh = self._events_after(cursor)
            for seq, msg in fresh:
                cursor = seq
                data = msg.get("data")
                if _matches(event, msg.get("ev")) and (
                    predicate is None or predicate(data)
                ):
                    self._local.cursor = seq
                    return data

    def _events_after(self, cursor: int) -> list[tuple[int, dict[str, Any]]]:
        out = []
        for item in reversed(self._history):
            if item[0] <= cursor:
                break
            out.append(item)
        out.reverse()
        return out

    def _wait_until(
        self, check: Callable[[], Any], timeout: float | None, what: str
    ) -> Any:
        deadline = None if timeout is None else time.monotonic() + timeout
        with self._cond:
            while True:
                value = check()
                if value is not None:
                    return value
                if self._closed:
                    raise ConnectionError("the connection to the bridge closed")
                remaining = None if deadline is None else deadline - time.monotonic()
                if remaining is not None and remaining <= 0:
                    raise TimeoutError(f"{what} within {timeout} s")
                self._cond.wait(remaining)

    # ── Session ──────────────────────────────────────────────────────────────
    def open_session(
        self,
        channel: int | None = None,
        anonymity: str | None = None,
        ask: bool | None = None,
        admission: str | None = None,
    ) -> dict[str, Any]:
        """Start a session if none runs and open login (``session.open``).

        ``channel`` 1-13, ``anonymity`` ``hidden`` or ``secret``, ``ask``
        asks the players to choose name or anonymous, ``admission``
        ``manual`` lets buzzers wait for ``player.admit``. Returns the
        session as in ``session.state``.
        """
        return self.cmd(
            "session.open",
            _given(channel=channel, anonymity=anonymity, ask=ask, admission=admission),
        )

    def set_session(self, **fields: Any) -> dict[str, Any]:
        """Change the running session (``session.set``).

        ``login=False`` closes login, ``ask=True`` asks every player to
        choose name (Up) or anonymous (Down), ``anonymity`` applies from the
        next round on; also ``admission`` and ``review``. ``paused=True``
        pauses the session (gateway feature ``pause``) until
        ``paused=False``, a new round, or an end at the hub or the lead
        device; ``hold`` with it names how the application's game is held.
        ``shared="ask"`` lets the people at a buzzer set how many share it
        (gateway feature ``share``), ``"on"`` keeps the numbers, ``"off"``
        ends it. Returns the session as in ``session.state``.
        """
        return self.cmd("session.set", fields)

    def end_session(self) -> dict[str, Any]:
        """Release every buzzer (``session.end``).

        The session is over once ``session.state`` says ``active: false``.
        """
        return self.cmd("session.end")

    def set_player(
        self,
        player: int,
        *,
        number: int | None = None,
        avatar: Any = ...,
        operator: bool | None = None,
        kid: bool | None = None,
    ) -> dict[str, Any]:
        """Give ``player`` another ``number``, an ``avatar`` or roles (``player.set``).

        ``avatar`` 1-250, ``None`` takes it away; the number need not have
        joined yet, so an application can restore the avatars of a session.
        ``operator`` (operates the application between rounds) and ``kid``
        (a child plays) hold for the session; ``None`` keeps a role.
        Raises :class:`ApiError` with code ``taken`` if another player has
        the number or the avatar, ``anonymous`` for an operator who plays
        anonymously. Returns ``{player, avatar, operator, kid}``.
        """
        args: dict[str, Any] = {"player": player}
        if number is not None:
            args["number"] = number
        if avatar is not ...:
            args["avatar"] = avatar
        if operator is not None:
            args["operator"] = operator
        if kid is not None:
            args["kid"] = kid
        return self.cmd("player.set", args)

    def release_player(self, player: int) -> dict[str, Any]:
        """Let one buzzer leave the session (``player.release``)."""
        return self.cmd("player.release", {"player": player})

    # ── Breakouts ────────────────────────────────────────────────────────────
    def set_breakout(self, **plan: Any) -> dict[str, Any]:
        """Split the players into rooms, or move one player (``breakout.set``).

        ``rooms``: 1-8 rooms ``{id, name?, players?}``; ``split``: ``{count,
        players?}``, the players (default every player but the lead device)
        dealt at random into rooms ``"1"`` … ``"count"``; or ``player`` and
        ``room`` (``None``: the plenum). A new plan replaces the one before.
        Returns ``{active, rooms}``.
        """
        return self.cmd("breakout.set", plan)

    def end_breakout(self) -> dict[str, Any]:
        """Bring everybody back into the plenum (``breakout.end``).

        Returns ``{active, rooms, ended}``; ``ended`` lists the rooms as
        they ended, with their reports.
        """
        return self.cmd("breakout.end")

    def report_room(self, data: Any, room: str | None = None) -> dict[str, Any]:
        """Hand in the result of a room, any JSON up to 16 KB (``breakout.report``).

        The client of a room leaves ``room`` out. Returns ``{room}``.
        """
        return self.cmd("breakout.report", _given(room=room, data=data))

    # ── Rounds ───────────────────────────────────────────────────────────────
    def start_round(self, preset: str, **args: Any) -> Round:
        """Start a round (``round.start``) and return it as a :class:`Round`.

        ``args`` are the arguments of ``round.start`` with their API names,
        such as ``answers=4``, ``anonymous=True``, ``firstOnly=True`` or
        ``startInMs=500``. The round before it ends.
        """
        payload = {"preset": preset, **args}
        tallied = gets_tally(payload)
        started: dict[str, Round] = {}

        def on_reply(data: Any) -> None:
            started["round"] = self._add_round(Round(self, data, tallied))

        self._request("round.start", payload, on_reply=on_reply)
        return started["round"]

    def start_choice(self, answers: int | Sequence[str] = 4, **opts: Any) -> Round:
        """Start a ``choice`` round with ``answers`` (2-5, or a list of keys).

        ``opts`` as for :meth:`start_round`.
        """
        return self.start_round("choice", answers=answers, **opts)

    def start_votes(
        self, votes: int = 3, answers: int | Sequence[str] = 4, **opts: Any
    ) -> Round:
        """Start a ``votes`` round (Stimmen verteilen): every player spreads
        ``votes`` (2-6) votes over ``answers`` (2-4, or a list of
        directions), several on one answer too. ``opts`` as for
        :meth:`start_round`."""
        return self.start_round("votes", votes=votes, answers=answers, **opts)

    def start_buzz(self, **opts: Any) -> Round:
        """Start a ``buzz`` round. ``opts`` as for :meth:`start_round`."""
        return self.start_round("buzz", **opts)

    def start_raise(self, **opts: Any) -> Round:
        """Start a ``raise`` round (Melden): the big button raises the hand,
        the center key held puts it down; :meth:`Round.answering` calls a
        player on. ``opts`` as for :meth:`start_round`."""
        return self.start_round("raise", **opts)

    def start_scale(self, **opts: Any) -> Round:
        """Start a ``scale`` round, e.g. ``start_scale(min=1, max=10)``.

        ``opts`` as for :meth:`start_round`.
        """
        return self.start_round("scale", **opts)

    def start_scene(self, scene: Mapping[str, Any], **opts: Any) -> Round:
        """Start a ``scene`` round with ``scene`` (``inputs`` and ``show``).

        ``opts`` as for :meth:`start_round`.
        """
        return self.start_round("scene", scene=scene, **opts)

    def start_pick(self, count: int, cols: int, **opts: Any) -> Round:
        """Start a ``pick`` round over the avatars 1-``count`` in ``cols`` columns.

        Every player moves a frame with the directions and takes the avatar
        under it with the centre key; the round's inputs have the type
        ``pick``.
        ``opts`` as for :meth:`start_round`.
        """
        return self.start_round("pick", count=count, cols=cols, **opts)

    def correct_round(
        self, round: int, correct: int | str | list[int | str] | None
    ) -> dict[str, Any]:
        """Correct the right answers of an earlier round (``round.correct``).

        ``round`` is its id, ``correct`` as for :meth:`Round.reveal`, None
        for no right answer. :meth:`Round.reveal` does it for the running
        round. Returns how the round stands: ``round``, ``correct``,
        ``struck``.
        """
        return self.cmd("round.correct", {"round": round, "correct": correct})

    def correct_verdict(
        self, round: int, player: int, verdict: str | None
    ) -> dict[str, Any]:
        """Correct the verdict on one player of an earlier buzz round.

        ``verdict`` is ``right``, ``wrong`` or None to take it back. One
        player wins a round: a new ``right`` leaves the winner before without
        a verdict. Returns how the round stands: ``round``, ``verdicts``,
        ``struck``.
        """
        return self.cmd(
            "round.correct", {"round": round, "player": player, "verdict": verdict}
        )

    def strike_round(self, round: int, on: bool = True) -> dict[str, Any]:
        """Strike an earlier round, so it counts nowhere (``round.strike``).

        ``on=False`` lets it count again. Returns how the round stands.
        """
        return self.cmd("round.strike", {"round": round, "on": on})

    # ── Light and sound ──────────────────────────────────────────────────────
    def show(self, **args: Any) -> Any:
        """Show something on the buzzers' LEDs (``show``), one form at a time.

        ``layers`` (a list, ``None`` takes them away) with ``target`` while
        no round runs; ``flash`` ``{color?, ms?}`` with ``target``; ``pixels``
        with ``player`` for a player in direct mode; or ``looks`` for how
        avatars look. ``target``: ``"all"`` (the default) or ``{"players":
        [n, …]}``.
        """
        if isinstance(args.get("looks"), Mapping):
            args["looks"] = {str(k): v for k, v in args["looks"].items()}
        return self.cmd("show", args)

    def play_sound(
        self,
        sound: str | None = None,
        notes: Sequence[dict[str, Any]] | None = None,
        target: Any = None,
    ) -> Any:
        """Play a sound on the devices with a piezo (``sound.play``).

        Either ``sound``, a built-in sound (lock, unlock, right, wrong, winner,
        buzz, join, leave, start, end, tick, hold, done, locate, beat, perfect,
        good, miss, hit, boom, charge, fail, alarm, pop), or ``notes``, 1-16
        notes ``{hz, ms, to?, level?, toLevel?, noise?}`` (hz 0 is a rest).
        ``target`` as for :meth:`show`. Devices without a piezo (Buzzerboard
        rev 1) stay silent.
        """
        return self.cmd(
            "sound.play",
            _given(
                target=target,
                sound=sound,
                notes=list(notes) if notes is not None else None,
            ),
        )

    # ── Direct ───────────────────────────────────────────────────────────────
    def set_direct(self, **args: Any) -> dict[str, Any]:
        """Direct mode (``direct.set``).

        ``players`` with ``on=True`` takes them into it (up to 60 at once, in
        one gateway line), ``on=False`` ends it for ``players`` or everyone;
        ``beat``, ``hold``, ``tilt`` and ``count`` set what the buzzers of the
        players do themselves (``None`` ends beat, hold and tilt, ``False``
        counting). Returns ``{players, layout}`` and
        ``failed`` for players the gateway refused.
        """
        if "players" in args and args["players"] is not None:
            args["players"] = list(args["players"])
        return self.cmd("direct.set", args)

    # ── Devices ──────────────────────────────────────────────────────────────
    def set_devices(self, devices: Any, **fields: Any) -> dict[str, Any]:
        """Settings of devices (``device.set``).

        ``devices``: ``"gateway"`` (the device on the cable), ``"all"`` or a
        list of buzzer addresses; ``fields`` e.g. ``brightness=64`` or
        ``orientation="flat"``. Returns the fields applied.
        """
        return self.cmd("device.set", {**fields, "devices": devices})

    def do_devices(self, devices: Any, action: str, **options: Any) -> dict[str, Any]:
        """Something buzzers do once (``device.do``), e.g. ``identify``.

        ``devices``: ``"all"`` or a list of buzzer addresses; ``options``
        e.g. ``seconds=10`` for identify, ``on=True`` for park. Their answers
        come as ``device.changed``.
        """
        return self.cmd("device.do", {**options, "devices": devices, "action": action})

    def mesh_test(
        self, mode: str | None = None, seconds: int | None = None
    ) -> dict[str, Any]:
        """Run the mesh test (``mesh.test``): ``mode`` tree, slow or off.

        Every device shows its place in the mesh on its LEDs for ``seconds``
        (10-3600); the table comes as ``device.changed`` with ``mesh``.
        """
        return self.cmd("mesh.test", _given(mode=mode, seconds=seconds))

    def set_marker(self, label: str | None = None) -> dict[str, Any]:
        """Note this moment (``marker.set``) in the diagnostic file and the hub's log.

        ``label``: 1-23 letters, digits, ``.``, ``_`` or ``-``, no names of
        people. Returns ``seq`` and whether the ``file`` and the ``hub`` took it.
        """
        return self.cmd("marker.set", _given(label=label))

    # ── Reader and event threads ─────────────────────────────────────────────
    def _read(self) -> None:
        try:
            for text in self._ws:
                self._on_message(text)
        except ConnectionClosed:
            pass
        except Exception:  # noqa: BLE001 - the connection ends either way
            _log.exception("reading from the bridge failed")
        finally:
            with self._cond:
                self._closed = True
                for pending in self._pending.values():
                    pending.error = ConnectionError(
                        "the connection to the bridge closed"
                    )
                    pending.done = True
                self._pending.clear()
                self._cond.notify_all()
            self._queue.put(None)

    def _on_message(self, text: str | bytes) -> None:
        try:
            msg = json.loads(text)
        except ValueError:
            _log.warning("not JSON from the bridge: %r", text[:200])
            return
        if not isinstance(msg, dict):
            return
        event = None
        with self._cond:
            self._seq += 1
            seq = self._seq
            if "ev" in msg:
                event = (seq, msg)
                self._history.append(event)
                self._apply(msg)
            elif "re" in msg:
                self._reply(seq, msg)
            self._cond.notify_all()
        if event is not None:
            self._queue.put(event)

    def _reply(self, seq: int, msg: dict[str, Any]) -> None:
        re = msg.get("re")
        pending = self._pending.pop(re, None) if isinstance(re, int) else None
        if pending is None:
            return
        pending.seq = seq
        if msg.get("ok"):
            pending.data = msg.get("data")
            if pending.on_reply is not None:
                try:
                    pending.on_reply(pending.data)
                except Exception as err:  # noqa: BLE001 - goes to the caller
                    pending.error = err
        else:
            error = msg.get("error") or {}
            pending.error = ApiError(
                str(error.get("code", "internal")), str(error.get("message", ""))
            )
        pending.done = True

    def _dispatch(self) -> None:
        while True:
            item = self._queue.get()
            if item is None:
                return
            seq, msg = item
            ev = msg.get("ev")
            self._local.cursor = seq
            for name, fn in self._handlers:
                if not _matches(name, ev):
                    continue
                try:
                    fn(msg.get("data"), msg)
                except Exception:  # noqa: BLE001 - run the other callbacks
                    _log.exception("callback for %s failed", ev)

    # ── State ────────────────────────────────────────────────────────────────
    def _set_state(self, data: Any) -> None:
        self._state = copy.deepcopy(data) if isinstance(data, dict) else {}

    def _add_round(self, rnd: Round) -> Round:
        for _, msg in self._history:
            data = msg.get("data")
            if isinstance(data, dict) and data.get("round") == rnd.id:
                rnd._apply(msg.get("ev", ""), data, replay=True)
        self._rounds.pop(rnd.id, None)
        self._rounds[rnd.id] = rnd
        while len(self._rounds) > _ROUNDS_KEPT:
            _, old = self._rounds.popitem(last=False)
            old._detach()
        return rnd

    def _apply(self, msg: dict[str, Any]) -> None:
        ev = msg.get("ev")
        data = msg.get("data")
        if not isinstance(ev, str) or not isinstance(data, dict):
            return
        self._apply_state(ev, data)
        rnd = self._rounds.get(data.get("round"))  # type: ignore[arg-type]
        if rnd is not None:
            rnd._apply(ev, data)

    def _apply_state(self, ev: str, data: dict[str, Any]) -> None:
        st = self._state
        if ev == "session.state":
            st["session"] = copy.deepcopy(data)
        elif ev == "player.joined":
            players = [
                p
                for p in st.get("players", [])
                if p.get("number") != data.get("number")
            ]
            players.append(copy.deepcopy(data))
            st["players"] = sorted(players, key=lambda p: p.get("number", 0))
        elif ev == "player.changed":
            fields = {k: v for k, v in data.items() if k not in ("direct", "live")}
            for p in st.get("players", []):
                if p.get("number") == data.get("number"):
                    p.update(copy.deepcopy(fields))
            direct = data.get("direct")
            if isinstance(direct, bool) and isinstance(st.get("direct"), list):
                rest = [n for n in st["direct"] if n != data.get("number")]
                st["direct"] = sorted(rest + [data["number"]]) if direct else rest
        elif ev == "player.left":
            st["players"] = [
                p
                for p in st.get("players", [])
                if p.get("number") != data.get("number")
            ]
        elif ev == "round.state":
            current = st.get("round")
            same = isinstance(current, dict) and current.get("round") == data.get(
                "round"
            )
            if data.get("phase") == "ended":
                if same:
                    st["round"] = None
                    st["tally"] = None
            else:
                if not same:
                    st["tally"] = None
                st["round"] = copy.deepcopy(data)
        elif ev == "round.tally":
            current = st.get("round")
            if isinstance(current, dict) and current.get("round") == data.get("round"):
                st["tally"] = copy.deepcopy(data)
        elif ev == "bridge.status":
            gateway = st.get("gateway")
            fields = {k: v for k, v in data.items() if k != "restarted"}
            st["gateway"] = {
                **(gateway if isinstance(gateway, dict) else {}),
                **copy.deepcopy(fields),
            }
        elif ev == "device.changed":
            if isinstance(st.get("devices"), list):
                devices = [
                    d for d in st["devices"] if d.get("buzzer") != data.get("buzzer")
                ]
                devices.append(copy.deepcopy(data))
                st["devices"] = sorted(devices, key=lambda d: d.get("buzzer", ""))
        elif ev == "breakout.changed":
            st["breakout"] = {
                "active": data.get("active"),
                "rooms": copy.deepcopy(data.get("rooms")),
            }


class Simulator:
    """The simulator commands (``sim.*``), as ``hub.sim``.

    They work when the bridge runs with ``--simulate``.
    """

    def __init__(self, hub: Hub) -> None:
        """Use ``hub.sim``."""
        self._hub = hub

    def add(
        self,
        count: int | None = None,
        named: bool | float | None = None,
        lead: bool | None = None,
        board: str | None = None,
        caps: list[str] | None = None,
    ) -> dict[str, Any]:
        """Add virtual buzzers (``sim.add``). Returns ``{added}``.

        ``count`` 1-200; ``named`` True (plays visibly), False (chose
        anonymous) or the share 0-1 of visible players; ``lead`` adds lead
        devices; ``board`` the board they report (default ``sim``, e.g.
        ``buzzerboard-rev2``); ``caps`` the capability words they report
        (default the board's).
        """
        return self._hub.cmd(
            "sim.add",
            _given(count=count, named=named, lead=lead, board=board, caps=caps),
        )

    def press(
        self, player: int | str, key: str, *, hold: bool | None = None
    ) -> dict[str, Any]:
        """Press ``key`` on a virtual buzzer (``sim.key`` without an edge).

        ``player`` is the player's number or the buzzer's mac, ``key`` one
        of ``buzz``, ``up``, ``right``, ``down``, ``left``, ``center``,
        ``l1``, ``l2``, ``r1``, ``r2``; ``hold`` True holds it long (a held
        key of the lead device).
        """
        return self._hub.cmd("sim.key", _given(player=player, key=key, hold=hold))

    def key(self, player: int | str, key: str, edge: str) -> dict[str, Any]:
        """One key edge of a virtual buzzer (``sim.key``).

        ``edge`` ``down`` holds the key, ``up`` lets it go; ``player`` and
        ``key`` as for :meth:`press`.
        """
        return self._hub.cmd("sim.key", {"player": player, "key": key, "edge": edge})

    def pose(
        self,
        player: int | str,
        orientation: str | None = None,
        x: int | None = None,
        y: int | None = None,
    ) -> dict[str, Any]:
        """How a virtual buzzer is held (``sim.pose``).

        ``orientation``: ``upright``, ``sideways``, ``sideways-left`` or
        ``flat``; ``x`` to the right and ``y`` forward, -100 to 100: with
        tilt on the buzzer reports this against its posture at zeroing.
        """
        return self._hub.cmd(
            "sim.pose", _given(player=player, orientation=orientation, x=x, y=y)
        )

    def crowd(
        self,
        on: bool | None = None,
        min_ms: int | None = None,
        max_ms: int | None = None,
    ) -> dict[str, Any]:
        """Let every player act once per round (``sim.crowd``).

        Each acts at a random moment between ``min_ms`` and ``max_ms`` after
        the round opens. Returns ``{on, minMs, maxMs}``.
        """
        return self._hub.cmd("sim.crowd", _given(on=on, minMs=min_ms, maxMs=max_ms))

    def list(self) -> builtins.list[dict[str, Any]]:
        """Return the virtual buzzers (the ``buzzers`` of ``sim.list``)."""
        return self._hub.cmd("sim.list")["buzzers"]

    def power(self, player: int | str, on: bool) -> dict[str, Any]:
        """Switch a virtual buzzer off or on with its power key (``sim.power``).

        Off, a player is offline at once and keeps its number; on, it comes
        back into the session.
        """
        return self._hub.cmd("sim.power", {"player": player, "on": on})
