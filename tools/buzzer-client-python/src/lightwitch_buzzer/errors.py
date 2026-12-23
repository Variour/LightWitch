"""The error a command answers with."""

from __future__ import annotations


class ApiError(Exception):
    """An error reply of the bridge: ``{code, message}``.

    ``code`` is one of the error codes of the Buzzer API v1, such as
    ``bad_args`` or ``control_taken`` (docs/buzzer-api/commands.md#errors).
    """

    def __init__(self, code: str, message: str) -> None:
        """Keep the error's ``code`` and ``message``."""
        super().__init__(f"{code}: {message}")
        self.code = code
        self.message = message
