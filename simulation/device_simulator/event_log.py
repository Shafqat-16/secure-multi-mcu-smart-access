"""Fixed-capacity FIFO event log, mirroring common/include/event_log.h.

Every simulated MCU-role device (nRF52840, ESP32, nRF9160) owns one of
these, and scenario tests assert on its contents as one of the primary
"observable outcomes" the project spec calls for -- e.g. "tamper
triggers ALARM" is verified by checking an EVENT_TAMPER record actually
landed in the log, not just by inspecting internal state.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import List

from tools.protocol_test.mcu_protocol import EventRecord, EventType

EVENT_LOG_CAPACITY = 64  # matches common/include/mcu_types.h EVENT_LOG_CAPACITY


@dataclass
class EventLog:
    capacity: int = EVENT_LOG_CAPACITY
    _entries: List[EventRecord] = field(default_factory=list)
    dropped: int = 0

    def push(self, event_type: EventType, timestamp: int, metadata: int = 0) -> None:
        """Append a record, evicting the oldest if full. Never fails/blocks,
        matching event_log_push()'s no-fail contract -- a full log must
        never be a reason to lose track of *new* security events."""
        record = EventRecord(int(event_type), timestamp, metadata)
        if len(self._entries) >= self.capacity:
            self._entries.pop(0)
            self.dropped += 1
        self._entries.append(record)

    def count(self) -> int:
        return len(self._entries)

    def read(self, max_count: int | None = None) -> List[EventRecord]:
        """Oldest-first, matching event_log_read()."""
        if max_count is None:
            return list(self._entries)
        return list(self._entries[:max_count])

    def latest(self) -> EventRecord | None:
        return self._entries[-1] if self._entries else None

    def clear(self) -> None:
        self._entries.clear()
        self.dropped = 0

    def types_seen(self) -> List[EventType]:
        """Convenience for tests: the sequence of event types recorded,
        as EventType enum members (falls back to the raw int for any
        value outside the known enum, though that should never happen
        for records this simulator itself produced)."""
        out = []
        for rec in self._entries:
            try:
                out.append(EventType(rec.type))
            except ValueError:
                out.append(rec.type)
        return out
