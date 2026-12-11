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
    ) -> dict[str, Any]:
        """Start a session if none runs and open login (``session.open``).

        ``channel`` 1-13, ``anonymity`` ``hidden`` or ``secret``, ``ask``
        asks the players to choose name or anonymous. Returns
        ``{active, login, channel, anonymity, ask}``.
        """
        return self.cmd(
            "session.open", _given(channel=channel, anonymity=anonymity, ask=ask)
        )

    def close_session(self) -> dict[str, Any]:
        """Close login and end the asking (``session.close``).

        Returns ``{active, login, channel, anonymity, ask}``.
        """
        return self.cmd("session.close")

    def ask(self, on: bool) -> dict[str, Any]:
        """Ask the players to choose name or anonymous, or stop (``session.ask``).

        Returns ``{active, login, channel, anonymity, ask}``.
        """
        return self.cmd("session.ask", {"on": on})

    def set_anonymity(self, mode: str) -> dict[str, Any]:
        """Set the anonymity mode ``hidden`` or ``secret`` (``session.anonymity``).

        It applies from the next round on. Returns ``{active, login,
        channel, anonymity, ask}``.
        """
        return self.cmd("session.anonymity", {"mode": mode})

    def end_session(self) -> dict[str, Any]:
        """Release every buzzer (``session.end``).

        The session is over once ``session.state`` says ``active: false``.
        Returns ``{active, login, channel, anonymity, ask}``.
        """
        return self.cmd("session.end")

    def release_player(self, player: int) -> dict[str, Any]:
        """Let one buzzer leave the session (``player.release``)."""
        return self.cmd("player.release", {"player": player})

    # ── Breakouts ────────────────────────────────────────────────────────────
    def start_breakout(
        self,
        rooms: Sequence[Mapping[str, Any]] | None = None,
        split: Mapping[str, Any] | None = None,
    ) -> dict[str, Any]:
        """Split the players into rooms (``breakout.start``).

        Give either ``rooms``, 1-8 rooms ``{id, name?, players?}``, or
        ``split`` ``{count, players?}``: the players (default every player
        but the lead device) dealt at random into rooms ``"1"`` …
        ``"count"``. The plan replaces the one before. Returns ``{active,
        rooms}``.
        """
        return self.cmd("breakout.start", _given(rooms=rooms, split=split))

    def move_to_room(self, player: int, room: str | None) -> dict[str, Any]:
        """Move one player into a room, or into the plenum with ``None``.

        (``breakout.move``.) Returns ``{active, rooms}``.
        """
        return self.cmd("breakout.move", {"player": player, "room": room})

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

    def start_buzz(self, **opts: Any) -> Round:
        """Start a ``buzz`` round. ``opts`` as for :meth:`start_round`."""
        return self.start_round("buzz", **opts)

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
        under it with the centre key; the round's events are ``input.pick``.
        ``opts`` as for :meth:`start_round`.
        """
        return self.start_round("pick", count=count, cols=cols, **opts)

    # ── Avatars ──────────────────────────────────────────────────────────────
    def set_avatar(self, player: int, avatar: int | None) -> dict[str, Any]:
        """Give ``player`` the avatar 1-250, or take it away with ``None``.

        ``player.avatar``; the number need not have joined yet, so an
        application can restore the avatars of a session. Raises
        :class:`ApiError` with code ``taken`` if another player has it.
        """
        return self.cmd("player.avatar", {"player": player, "avatar": avatar})

    # ── Roles ────────────────────────────────────────────────────────────────
    def set_role(
        self, player: int, *, operator: bool | None = None, kid: bool | None = None
    ) -> dict[str, Any]:
        """Set the roles of ``player`` for the session (``player.role``).

        ``operator`` operates the application between rounds, ``kid`` marks
        a child the application balances for; ``None`` keeps a role. Raises
        :class:`ApiError` with code ``anonymous`` for an operator who plays
        anonymously.
        """
        args: dict[str, Any] = {"player": player}
        if operator is not None:
            args["operator"] = operator
        if kid is not None:
            args["kid"] = kid
        return self.cmd("player.role", args)

    def set_looks(self, looks: Mapping[int | str, Mapping[str, Any] | None]) -> Any:
        """Set how avatars look on the LEDs (``avatar.looks``).

        ``looks`` maps an avatar number to ``{"a", "b", "pattern", "tempo"}``
        or to ``None``, which drops its look. Returns ``{"looks": n}``.
        """
        return self.cmd(
            "avatar.looks", {"looks": {str(k): v for k, v in looks.items()}}
        )

    # ── Scenes ───────────────────────────────────────────────────────────────
    def set_scene(self, show: Sequence[Mapping[str, Any]], target: Any = None) -> Any:
        """Show ``show`` (a list of layers) on the buzzers at rest (``scene.set``).

        ``target``: ``"all"`` (the bridge's default) or ``{"players": [n, …]}``.
        """
        return self.cmd("scene.set", _given(target=target, show=show))

    def clear_scene(self, target: Any = None) -> Any:
        """Take the scene away again (``scene.clear``).

        ``target`` as for :meth:`set_scene`.
        """
        return self.cmd("scene.clear", _given(target=target))

    def flash(
        self, target: Any = None, color: str | None = None, ms: int | None = None
    ) -> Any:
        """Flash the whole device briefly (``effect.play``, effect ``flash``).

        ``target`` as for :meth:`set_scene`, ``color`` a palette name or
        ``#rrggbb`` (white by default), ``ms`` 100-2000 (300 by default).
        """
        return self.cmd(
            "effect.play", _given(target=target, effect="flash", color=color, ms=ms)
        )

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
        ``target`` as for :meth:`set_scene`. Needs the gateway feature
        ``sound``; devices without a piezo (Buzzerboard rev 1) stay silent.
        """
        return self.cmd(
            "sound.play",
            _given(
                target=target,
                sound=sound,
                notes=list(notes) if notes is not None else None,
            ),
        )

    def set_volume(self, level: int) -> Any:
        """Set the volume 0-10 of every device with a piezo (``fleet.volume``).

        0 is silent. Also works during a session.
        """
        return self.cmd("fleet.volume", {"level": level})

    # ── Direct ───────────────────────────────────────────────────────────────
    def begin_direct(self, players: Sequence[int]) -> dict[str, Any]:
        """Take ``players`` into direct mode (``direct.begin``), up to 60 at once.

        Returns ``{players, layout}``: everybody in direct mode and the LED
        layout of the buzzers.
        """
        return self.cmd("direct.begin", {"players": list(players)})

    def leds(
        self,
        player: int,
        *,
        fill: str | None = None,
        column: str | Sequence[str] | None = None,
        ring: str | Sequence[str] | None = None,
        dot: str | None = None,
        keys: Mapping[str, str] | None = None,
    ) -> Any:
        """Set the LEDs of a player in direct mode (``direct.leds``).

        Colours are palette names or ``#rrggbb``; ``column`` and ``ring`` one
        colour or a list (index 0 at the bottom of the column, the ring
        clockwise from the lower left corner), ``keys`` key name to colour.
        ``fill`` goes first, the zones over it.
        """
        return self.cmd(
            "direct.leds",
            _given(
                player=player, fill=fill, column=column, ring=ring, dot=dot, keys=keys
            ),
        )

    def beat(
        self,
        player: int,
        period: int | None,
        *,
        color: str | None = None,
        perfect: int | None = None,
        good: int | None = None,
        keys: Sequence[str] | None = None,
        restart: bool | None = None,
        fill: str | None = None,
        base: int | None = None,
    ) -> Any:
        """Set the beat of a player in direct mode (``direct.beat``).

        The buzzer fills its column over each ``period`` (333-2000 ms) in
        ``color`` and rates presses of ``keys`` (``buzz`` by default) itself,
        reported as ``input.beat``. ``perfect`` and ``good``: ms on either
        side of the full moment, 1 <= perfect <= good <= half the period.
        ``restart`` True starts the beat anew now. ``fill`` ``"center"``
        fills from both ends to the middle; ``base`` (0-100) is the percent
        of the column that stays lit. ``period`` None ends it.
        """
        args: dict[str, Any] = {"player": player, "period": period}
        args.update(
            _given(
                color=color,
                perfect=perfect,
                good=good,
                keys=None if keys is None else list(keys),
                restart=restart,
                fill=fill,
                base=base,
            )
        )
        return self.cmd("direct.beat", args)

    def hold(
        self,
        player: int,
        ms: int | None,
        *,
        key: str | None = None,
        color: str | None = None,
    ) -> Any:
        """Show a hold on a player in direct mode (``direct.hold``).

        While ``key`` is held the column fills over ``ms`` (200-5000) in
        ``color`` (white by default). ``ms`` None ends the hold.
        """
        args: dict[str, Any] = {"player": player, "ms": ms}
        args.update(_given(key=key, color=color))
        return self.cmd("direct.hold", args)

    def tilt(self, player: int, hz: int | None, *, zero: bool | None = None) -> Any:
        """Switch the tilt of a player in direct mode (``direct.tilt``).

        The buzzer takes its posture as zero and reports how far it leans
        from it, at most ``hz`` (5-20) times a second, as ``input.tilt``
        ``{player, x, y}`` (-100 to 100 for 45 degrees). ``zero`` True makes
        the posture now zero again. ``hz`` None ends the tilt.
        """
        args: dict[str, Any] = {"player": player, "hz": hz}
        args.update(_given(zero=zero))
        return self.cmd("direct.tilt", args)

    def end_direct(self, players: Sequence[int] | None = None) -> Any:
        """End direct mode for ``players``, everybody by default (``direct.end``)."""
        return self.cmd(
            "direct.end", _given(players=None if players is None else list(players))
        )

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
            for p in st.get("players", []):
                if p.get("number") == data.get("number"):
                    p.update(copy.deepcopy(data))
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
        elif ev == "control.changed":
            st["control"] = data.get("client")
        elif ev == "bridge.status":
            gateway = st.get("gateway")
            st["gateway"] = {
                **(gateway if isinstance(gateway, dict) else {}),
                **copy.deepcopy(data),
            }
        elif ev == "direct.state":
            st["direct"] = copy.deepcopy(data.get("players"))
        elif ev == "breakout.changed":
            st["breakout"] = {
                "active": data.get("active"),
                "rooms": copy.deepcopy(data.get("rooms")),
            }
        elif ev == "breakout.report":
            for r in st.get("breakout", {}).get("rooms", []):
                if r.get("id") == data.get("room"):
                    r["report"] = copy.deepcopy(data.get("data"))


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

    def press(self, player: int | str, key: str) -> dict[str, Any]:
        """Press ``key`` on a virtual buzzer (``sim.press``).

        ``player`` is the player's number or the buzzer's mac, ``key`` one
        of ``buzz``, ``up``, ``right``, ``down``, ``left``, ``center``,
        ``l1``, ``l2``, ``r1``, ``r2``.
        """
        return self._hub.cmd("sim.press", {"player": player, "key": key})

    def key(self, player: int | str, key: str, edge: str) -> dict[str, Any]:
        """One key edge of a virtual buzzer (``sim.key``).

        ``edge`` ``down`` holds the key, ``up`` lets it go; ``player`` and
        ``key`` as for :meth:`press`.
        """
        return self._hub.cmd("sim.key", {"player": player, "key": key, "edge": edge})

    def tilt(self, player: int | str, x: int, y: int) -> dict[str, Any]:
        """Lean a virtual buzzer (``sim.tilt``).

        ``x`` to the right, ``y`` forward, -100 to 100; with tilt on the
        buzzer reports this against its posture at zeroing.
        """
        return self._hub.cmd("sim.tilt", {"player": player, "x": x, "y": y})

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

    def turn(self, player: int, orientation: str) -> Any:
        """Turn a virtual buzzer (``sim.turn``).

        ``orientation``: ``upright``, ``sideways``, ``sideways-left`` or
        ``flat``.
        """
        return self._hub.cmd(
            "sim.turn", {"player": player, "orientation": orientation}
        )
