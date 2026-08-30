"""Mock cloud ingestion endpoint: records every message the nRF9160
gateway publishes, and lets tests/scenarios simulate the cloud being
temporarily unreachable (independent of cellular connectivity -- a
gateway can have a live cellular link while the cloud backend itself is
down, e.g. a maintenance window)."""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import List, Sequence

from tools.protocol_test import mcu_protocol as proto


@dataclass
class CloudMessage:
    device_id: str
    kind: str  # "heartbeat" | "security_event" | "telemetry"
    timestamp: int
    payload: dict


@dataclass
class CloudBackend:
    available: bool = True
    received: List[CloudMessage] = field(default_factory=list)

    def publish_heartbeat(self, device_id: str, uptime_seconds: int, now_ms: int) -> bool:
        if not self.available:
            return False
        self.received.append(CloudMessage(device_id, "heartbeat", now_ms, {"uptime_seconds": uptime_seconds}))
        return True

    def publish_security_event(
        self, device_id: str, event_type: proto.EventType, priority: proto.Priority, now_ms: int
    ) -> bool:
        if not self.available:
            return False
        self.received.append(
            CloudMessage(device_id, "security_event", now_ms, {"event_type": event_type, "priority": priority})
        )
        return True

    def publish_telemetry(self, device_id: str, samples: Sequence[proto.TelemetrySample], now_ms: int) -> bool:
        if not self.available:
            return False
        self.received.append(CloudMessage(device_id, "telemetry", now_ms, {"count": len(samples)}))
        return True

    def messages_of_kind(self, kind: str) -> List[CloudMessage]:
        return [m for m in self.received if m.kind == kind]
