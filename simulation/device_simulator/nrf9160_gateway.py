"""Simulated nRF9160 cellular/cloud gateway.

Scope note: the real cellular connectivity state machine
(nrf9160/cellular/cellular_sm.c) is exhaustively unit-tested in C (247
assertions covering bring-up, search/registration timeouts, bounded
reconnect backoff, sleep/wake) -- re-deriving that entire transition
table in Python would duplicate coverage without adding scenario value.
This simulator models the externally observable behavior the rest of
the system actually depends on: whether the gateway is currently able
to reach the cloud, and the event-prioritization/batching policy that
sits in front of that link (nrf9160/telemetry/telemetry_batcher.c). A
`connected` flag stands in for "somewhere in CONNECTED/IDLE/TRANSMITTING
vs. OFFLINE/ERROR/SLEEP" for scenario purposes.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import List, Optional

from simulation.device_simulator.cloud_backend import CloudBackend
from simulation.device_simulator.event_log import EventLog
from tools.protocol_test import mcu_protocol as proto

TELEMETRY_MAX_BATCH = proto.TELEMETRY_MAX_SAMPLES
HIGH_PRIORITY_EVENT_TYPES = frozenset(
    {
        proto.EventType.TAMPER,
        proto.EventType.AUTH_LOCKOUT,
        proto.EventType.MOTOR_FAULT,
        proto.EventType.WATCHDOG_RESET,
    }
)


@dataclass
class Nrf9160Gateway:
    cloud: CloudBackend
    log: EventLog = field(default_factory=EventLog)
    device_id: str = "gateway-1"
    connected: bool = True
    _low_priority_batch: List[proto.TelemetrySample] = field(default_factory=list, init=False)
    dropped_low_priority: int = field(default=0, init=False)

    def report_event(self, event_type: proto.EventType, now_ms: int, metadata: int = 0) -> None:
        """Mirrors alert_manager.c's priority split: HIGH priority events
        (tamper, lockout, motor fault, watchdog reset) are dispatched
        immediately as a security/access alert; everything else is
        batched into the periodic telemetry upload rather than sent
        individually, per the project's "do not transmit every local
        event individually" requirement."""
        if event_type in HIGH_PRIORITY_EVENT_TYPES:
            self._dispatch_alert(event_type, now_ms)
        else:
            self._enqueue_telemetry(event_type, now_ms, metadata)

    def _dispatch_alert(self, event_type: proto.EventType, now_ms: int) -> bool:
        if not self.connected:
            self.log.push(proto.EventType.CELLULAR_FAILURE, now_ms, int(event_type))
            return False
        ok = self.cloud.publish_security_event(self.device_id, event_type, proto.Priority.HIGH, now_ms)
        if not ok:
            self.log.push(proto.EventType.CLOUD_FAILURE, now_ms, int(event_type))
        return ok

    def _enqueue_telemetry(self, event_type: proto.EventType, now_ms: int, metadata: int) -> None:
        sample = proto.TelemetrySample(timestamp=now_ms, sample_type=int(event_type), value=metadata)
        if len(self._low_priority_batch) >= TELEMETRY_MAX_BATCH:
            self._low_priority_batch.pop(0)  # drop oldest, never block/grow unbounded
            self.dropped_low_priority += 1
        self._low_priority_batch.append(sample)

    def flush_telemetry(self, now_ms: int) -> Optional[bool]:
        """Call periodically (or when the batch is full) to upload the
        current low-priority batch. Returns None if there was nothing to
        send, else whether the publish succeeded."""
        if not self._low_priority_batch:
            return None
        if not self.connected:
            self.log.push(proto.EventType.CELLULAR_FAILURE, now_ms, len(self._low_priority_batch))
            return False
        ok = self.cloud.publish_telemetry(self.device_id, self._low_priority_batch, now_ms)
        if ok:
            self._low_priority_batch = []
        else:
            self.log.push(proto.EventType.CLOUD_FAILURE, now_ms, 0)
        return ok

    def send_heartbeat(self, now_ms: int, uptime_seconds: int) -> bool:
        if not self.connected:
            return False
        return self.cloud.publish_heartbeat(self.device_id, uptime_seconds, now_ms)
