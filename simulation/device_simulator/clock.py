"""A simulated monotonic clock shared by every device in the simulation.

Why a fake clock instead of real time.monotonic()/sleep(): every timeout
in this system (ACK retry backoff, auth-lockout escalation, actuator
timeouts, session expiry, cellular reconnect backoff) is specified in
real milliseconds, but tests must be deterministic and fast. A shared
`SimClock` that only advances when the simulation explicitly calls
`advance()` lets tests jump straight to "301 seconds later" in zero wall
-clock time, with fully reproducible ordering -- no flakiness from
scheduler jitter, no sleep()-based test timing anywhere in this project.
"""
from __future__ import annotations


class SimClock:
    """Millisecond-resolution virtual clock. Every simulated device holds
    a reference to the *same* SimClock instance so their notions of "now"
    never drift apart, which matters for timeout/expiry comparisons."""

    def __init__(self, start_ms: int = 0) -> None:
        self._now_ms = start_ms

    @property
    def now_ms(self) -> int:
        return self._now_ms

    def advance(self, delta_ms: int) -> int:
        if delta_ms < 0:
            raise ValueError("SimClock cannot move backwards")
        self._now_ms += delta_ms
        return self._now_ms
