"""Wires every simulated node together into the full chain described in
the project brief:

    MobileApp -> [reliable calls] -> Nrf52840Device
                                          |
                                   [Transport/UART, fault-injectable]
                                          v
                                      Esp32Device
                                          |
                                   (device-level fault hooks)

    Nrf52840Device -----------------> Nrf9160Gateway -> CloudBackend
        (event reporting, direct call: see module docstring in
         nrf9160_gateway.py for why this hop isn't byte-framed here)

The nRF52840<->ESP32 hop is the one modeled at the raw-byte level via
`Transport`/`FaultChain` (see protocol_simulator/transport.py and
fault_injection/frame_faults.py), because that is the custom framed
protocol whose loss/duplication/corruption/replay/sequence handling this
project needs to demonstrate end-to-end. `pump()` must be called after
every command so frames actually cross the (possibly lossy) link -- this
mirrors a real system where nothing is delivered synchronously either.
"""
from __future__ import annotations

from dataclasses import dataclass, field

from simulation.device_simulator.clock import SimClock
from simulation.device_simulator.cloud_backend import CloudBackend
from simulation.device_simulator.credential_store import CredentialStore
from simulation.device_simulator.esp32_device import Esp32Device
from simulation.device_simulator.mobile_app import MobileApp
from simulation.device_simulator.nrf52840_device import Nrf52840Device
from simulation.device_simulator.nrf9160_gateway import Nrf9160Gateway
from simulation.protocol_simulator.transport import BidirectionalLink


@dataclass
class SimulationHarness:
    clock: SimClock = field(default_factory=SimClock)
    credentials: CredentialStore = field(default_factory=CredentialStore)
    link: BidirectionalLink = field(init=False)
    nrf52840: Nrf52840Device = field(init=False)
    esp32: Esp32Device = field(init=False)
    cloud: CloudBackend = field(default_factory=CloudBackend)
    gateway: Nrf9160Gateway = field(init=False)
    mobile: MobileApp = field(init=False)

    def __post_init__(self) -> None:
        self.link = BidirectionalLink.create(self.clock, "nrf52840-esp32")
        from simulation.device_simulator.nrf52840_device import DEFAULT_ESP32_LINK_KEY

        self.esp32 = Esp32Device(link_key=DEFAULT_ESP32_LINK_KEY)
        self.nrf52840 = Nrf52840Device(
            credentials=self.credentials, send_to_esp32=self._send_to_esp32, esp32_link_key=DEFAULT_ESP32_LINK_KEY
        )
        self.gateway = Nrf9160Gateway(cloud=self.cloud)
        self.mobile = MobileApp(device=self.nrf52840)

    def _send_to_esp32(self, frame: bytes) -> None:
        self.link.forward.send(frame)

    def pump(self) -> None:
        """Deliver everything currently in flight on the nRF52840<->ESP32
        link in both directions. Call after any action that sends a
        frame (a lock/unlock command, an ESP32 status/door update)."""
        now = self.clock.now_ms
        for frame in self.link.forward.receive_all():
            response = self.esp32.handle_uart_frame(frame, now)
            if response is not None:
                self.link.backward.send(response)
        for frame in self.link.backward.receive_all():
            self.nrf52840.on_esp32_frame(frame, now)

    def tick(self, delta_ms: int) -> None:
        """Advance the shared clock and run every node's periodic
        housekeeping (dwell timeouts, actuator timeouts, session expiry),
        then pump the link once more since a tick can itself produce
        traffic (e.g. an ESP32 actuator-timeout status push)."""
        self.clock.advance(delta_ms)
        now = self.clock.now_ms
        esp32_status = self.esp32.tick(now)
        if esp32_status is not None:
            self.link.backward.send(esp32_status)
        self.nrf52840.tick(now)
        self.pump()

    def report_esp32_events_to_cloud(self) -> None:
        """Drains the ESP32's local event log into the cellular gateway,
        exercising the priority/batching split (see nrf9160_gateway.py).
        In firmware this would be the nRF52840 relaying ESP32 events it
        already knows about; simulated here as a direct drain for
        simplicity since the transport-level fault injection that matters
        for this hop already lives on the nRF52840<->ESP32 link."""
        now = self.clock.now_ms
        for record in self.esp32.log.read():
            self.gateway.report_event(_int_to_event_type(record.type), now, record.metadata)
        self.esp32.log.clear()


def _int_to_event_type(value: int):
    from tools.protocol_test import mcu_protocol as proto

    try:
        return proto.EventType(value)
    except ValueError:
        return proto.EventType.MALFORMED_PACKET
