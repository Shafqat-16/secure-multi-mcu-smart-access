"""In-process byte-level transport objects representing a single
direction of a physical link (BLE characteristic write/notify channel,
or a UART wire) between two simulated devices.

Why bytes, not Python method calls: the project spec requires fault
injection to be meaningful at the byte level (corruption, truncation,
sequence tampering, ...), which is only possible if devices genuinely
hand each other encoded MCU_PROTOCOL frames through something that can
be intercepted and mutated -- calling `other_device.on_unlock(...)`
directly would make half the fault-injection matrix (packet loss,
duplication, corruption, replay) inexpressible. Every Transport carries
raw `bytes`; devices are responsible for encode_frame()/decode_frame().

Deliberately simple (no discrete-event heap-based delivery-time
scheduling): `send()` immediately runs the frame through this
transport's attached FaultChain and appends whatever comes out to a
FIFO queue; `receive_all()` drains it. Reordering is achieved by the
ReorderFault holding a frame back for one send cycle (see
fault_injection/frame_faults.py) rather than by timestamped delivery,
which keeps the whole simulation step-driven and trivially
deterministic under a fixed seed.
"""
from __future__ import annotations

import random
from collections import deque
from dataclasses import dataclass, field
from typing import Deque, List

from simulation.device_simulator.clock import SimClock
from simulation.fault_injection.frame_faults import FaultChain


@dataclass
class TransportStats:
    frames_sent: int = 0
    frames_delivered: int = 0
    frames_lost: int = 0
    frames_duplicated: int = 0
    frames_dropped_disconnected: int = 0
    disconnects: int = 0


class Transport:
    """One direction of a link. `name` is purely for logging/debugging."""

    def __init__(self, clock: SimClock, name: str, seed: int = 0) -> None:
        self.clock = clock
        self.name = name
        self.connected = True
        self.fault_chain: FaultChain = FaultChain([])
        self._queue: Deque[bytes] = deque()
        self._rng = random.Random(seed)
        self.stats = TransportStats()

    def attach_fault_chain(self, chain: FaultChain) -> None:
        self.fault_chain = chain

    def send(self, raw: bytes) -> None:
        """Enqueue `raw` for delivery, after running it through this
        transport's fault chain. A disconnected transport drops
        everything (models both a forced BLE disconnect and a UART link
        that has gone silent)."""
        self.stats.frames_sent += 1
        if not self.connected:
            self.stats.frames_dropped_disconnected += 1
            return

        outputs = self.fault_chain.apply(raw, self._rng)
        if not outputs:
            self.stats.frames_lost += 1
        elif len(outputs) > 1:
            self.stats.frames_duplicated += len(outputs) - 1
        self._queue.extend(outputs)

    def receive_all(self) -> List[bytes]:
        """Drain everything currently queued for delivery. Called once
        per simulation tick by the receiving device."""
        items = list(self._queue)
        self._queue.clear()
        self.stats.frames_delivered += len(items)
        return items

    def has_pending(self) -> bool:
        return bool(self._queue)

    def force_disconnect(self) -> None:
        self.connected = False
        self.stats.disconnects += 1

    def force_reconnect(self) -> None:
        self.connected = True


@dataclass
class BidirectionalLink:
    """A named pair of Transports representing a full-duplex physical
    link -- e.g. the BLE connection between MobileApp and Nrf52840Device,
    or the UART wire between Nrf52840Device and Esp32Device. Kept as a
    thin pairing rather than a special class with its own send/receive
    API, since each direction genuinely is an independent Transport that
    fault injection can target separately (a real UART fault often only
    affects one direction, e.g. a chip that can send but has a stuck RX
    line)."""

    name: str
    forward: Transport  # e.g. A -> B
    backward: Transport  # e.g. B -> A

    @classmethod
    def create(cls, clock: SimClock, name: str, seed: int = 0) -> "BidirectionalLink":
        return cls(
            name=name,
            forward=Transport(clock, f"{name}.fwd", seed=seed),
            backward=Transport(clock, f"{name}.bwd", seed=seed + 1),
        )

    def disconnect(self) -> None:
        self.forward.force_disconnect()
        self.backward.force_disconnect()

    def reconnect(self) -> None:
        self.forward.force_reconnect()
        self.backward.force_reconnect()
