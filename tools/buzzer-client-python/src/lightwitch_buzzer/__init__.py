"""Python client for the Buzzer API v1 of the LightWitch quiz buzzers.

Start with :func:`connect`; docs/buzzer-api/python.md describes the library.
"""

from .errors import ApiError
from .hub import DEFAULT_URL, Hub, Simulator, connect
from .round import Round

__all__ = ["DEFAULT_URL", "ApiError", "Hub", "Round", "Simulator", "connect"]
__version__ = "0.1.0"
