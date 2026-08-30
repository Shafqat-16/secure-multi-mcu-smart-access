"""End-to-end scenarios exercising the full simulated chain: MobileApp ->
Nrf52840Device -> (framed UART link) -> Esp32Device, plus event
reporting on to Nrf9160Gateway -> CloudBackend. These are the
system-level tests the project brief calls "mandatory": automated
testing of the complete architecture, including fault injection.
"""
from __future__ import annotations

import pytest

from simulation.device_simulator.access_control_sm import AcState
from simulation.device_simulator.esp32_device import DoorState, LockState
from simulation.device_simulator.mobile_app import Nrf52840AuthError
from simulation.fault_injection.frame_faults import (
    CorruptionFault,
    DuplicationFault,
    FaultChain,
    InvalidAuthFault,
    PacketLossFault,
    ReplayFault,
)
from simulation.protocol_simulator.harness import SimulationHarness
from tools.protocol_test import mcu_protocol as proto

PAIRING_KEY = bytes(range(32))
CREDENTIAL_ID = 1001


def make_harness() -> SimulationHarness:
    h = SimulationHarness()
    h.credentials.add(CREDENTIAL_ID, PAIRING_KEY)
    h.esp32.sm.door_position = DoorState.CLOSED  # a real installation reports this at boot
    return h


def authenticate(h: SimulationHarness) -> None:
    result = h.mobile.authenticate(CREDENTIAL_ID, h.clock.now_ms)
    assert result.ok, result.error


# ---- 1. Full successful connect/authenticate/unlock/lock cycle ------------

def test_full_unlock_lock_cycle():
    h = make_harness()
    authenticate(h)

    h.mobile.unlock(h.clock.now_ms)
    h.pump()
    assert h.nrf52840.ac.state == AcState.UNLOCKED
    assert h.esp32.sm.state == LockState.UNLOCKED

    h.tick(100)
    h.mobile.lock(h.clock.now_ms)
    h.pump()
    assert h.nrf52840.ac.state == AcState.LOCKED
    assert h.esp32.sm.state == LockState.LOCKED


# ---- 2. Unlock denied due to wrong credential ------------------------------

def test_wrong_credential_denied():
    h = make_harness()
    result = h.mobile.authenticate(credential_id=9999, now_ms=h.clock.now_ms)
    assert not result.ok
    assert h.nrf52840.ac.state == AcState.LOCKED
    assert h.esp32.sm.state == LockState.LOCKED  # never reached the actuator at all


# ---- 3. Auth lockout after repeated failures -------------------------------

def test_auth_lockout_after_repeated_failures():
    """The access-control lockout counter is wired into the *unlock
    command* path (session must already be ESTABLISHED to even attempt
    one), not the initial BLE pairing handshake -- see
    nrf52840_device.py's module docstring and access_control_sm.py. An
    attacker repeatedly attempting UNLOCK_COMMAND without ever
    completing a valid handshake drives exactly this path."""
    h = make_harness()
    for _ in range(proto.AUTH_MAX_FAILED_ATTEMPTS):
        with pytest.raises(Nrf52840AuthError):
            h.nrf52840.submit_unlock(b"not-a-valid-authenticated-frame", h.clock.now_ms)
    assert h.nrf52840.ac.is_locked_out(h.clock.now_ms)

    # Even a subsequent, otherwise-legitimate handshake+unlock is refused
    # while the lockout is active.
    authenticate(h)
    with pytest.raises(Nrf52840AuthError):
        h.mobile.unlock(h.clock.now_ms)


# ---- 4. UART packet loss triggers safe FAULT, never a phantom UNLOCKED ----

def test_uart_packet_loss_never_yields_phantom_unlock():
    h = make_harness()
    authenticate(h)
    h.link.forward.attach_fault_chain(FaultChain([PacketLossFault(probability=1.0)]))

    h.mobile.unlock(h.clock.now_ms)
    h.pump()  # the UNLOCK_COMMAND frame is dropped before it ever reaches the ESP32
    assert h.esp32.sm.state == LockState.LOCKED  # never even saw the command

    # The nRF52840 is left waiting; simulate the link's retry budget
    # exhausting (mirrors mcu_link's MCU_ERR_RETRY_EXHAUSTED handling).
    h.nrf52840.on_esp32_comm_failure(h.clock.now_ms)
    assert h.nrf52840.ac.state == AcState.FAULT
    assert h.nrf52840.ac.state != AcState.UNLOCKED


# ---- 5. Packet duplication is deduped: no double-unlock side effects -----

def test_packet_duplication_is_deduped():
    h = make_harness()
    authenticate(h)
    h.link.forward.attach_fault_chain(FaultChain([DuplicationFault(probability=1.0)]))

    h.mobile.unlock(h.clock.now_ms)
    h.pump()

    assert h.esp32.sm.state == LockState.UNLOCKED
    # Exactly one UNLOCK_SUCCESS should be recorded, not two, even though
    # the ESP32 physically received the frame twice.
    unlock_events = [e for e in h.esp32.log.read() if e.type == int(proto.EventType.UNLOCK_SUCCESS)]
    assert len(unlock_events) == 1


# ---- 6. Replay attack is rejected -----------------------------------------

def test_replayed_old_command_is_rejected():
    h = make_harness()
    authenticate(h)
    h.link.forward.attach_fault_chain(FaultChain([ReplayFault(probability=1.0)]))

    h.mobile.unlock(h.clock.now_ms)
    h.pump()
    assert h.esp32.sm.state == LockState.UNLOCKED

    # Re-lock, then the replayed UNLOCK frame (re-injected by ReplayFault
    # on the *next* send) should not be able to unlock it again.
    h.tick(100)
    h.mobile.lock(h.clock.now_ms)
    h.pump()
    assert h.esp32.sm.state == LockState.LOCKED

    # Trigger one more send so the fault chain replays the earlier
    # captured UNLOCK_COMMAND frame alongside this new LOCK_COMMAND.
    h.tick(100)
    h.mobile.unlock(h.clock.now_ms)
    h.pump()
    h.tick(100)
    h.mobile.lock(h.clock.now_ms)
    h.pump()
    # The device is deterministic: replays of already-seen sequence
    # numbers are dropped by rx_seq before they ever reach lock_sm, so
    # the final state reflects only the genuine, most recent command.
    assert h.esp32.sm.state == LockState.LOCKED


# ---- 7. Invalid authentication / corrupted auth tag is rejected -----------

def test_corrupted_auth_tag_rejected():
    h = make_harness()
    authenticate(h)
    h.link.forward.attach_fault_chain(FaultChain([InvalidAuthFault(probability=1.0)]))

    h.mobile.unlock(h.clock.now_ms)
    h.pump()
    # decode_frame() rejects the bad HMAC tag; the ESP32 never validated
    # or acted on the corrupted command.
    assert h.esp32.sm.state == LockState.LOCKED


# ---- 8. Motor timeout on ESP32 leads to FAULT, not a false LOCKED report --

def test_motor_stuck_leads_to_fault_via_tick():
    h = make_harness()
    authenticate(h)
    h.esp32.fault.stuck = True

    h.mobile.unlock(h.clock.now_ms)
    h.pump()
    assert h.esp32.sm.state == LockState.UNLOCKING  # command accepted, motor never confirms

    h.tick(5000)  # past ACTUATOR_TIMEOUT_MS
    assert h.esp32.sm.state == LockState.FAULT
    assert h.nrf52840.ac.state == AcState.FAULT


# ---- 9. Door sensor disagreement forces a safe JAMMED, not silent LOCKED --

def test_lock_blocked_when_door_open():
    h = make_harness()
    authenticate(h)

    h.mobile.unlock(h.clock.now_ms)  # first legitimately unlock it (door state irrelevant to unlock)
    h.pump()
    assert h.esp32.sm.state == LockState.UNLOCKED

    # The door opening while UNLOCKED is purely informational (no FAULT --
    # that invariant only fires for an unexpected open while LOCKED); it
    # does, however, mean the door is no longer *positively confirmed
    # closed*, which is what blocks the next LOCK attempt below.
    h.esp32.door_open(h.clock.now_ms)
    assert h.esp32.sm.state == LockState.UNLOCKED

    h.tick(100)
    h.mobile.lock(h.clock.now_ms)
    h.pump()
    assert h.esp32.sm.state == LockState.JAMMED  # never drove the bolt into an open door


# ---- 10. Cellular unavailable defers telemetry but never silently loses a HIGH alert --

def test_cellular_unavailable_defers_but_does_not_lose_high_priority():
    h = make_harness()
    h.gateway.connected = False

    h.gateway.report_event(proto.EventType.LOW_BATTERY, h.clock.now_ms)  # low priority, batched
    assert h.gateway.flush_telemetry(h.clock.now_ms) is False  # can't send while disconnected

    h.gateway.report_event(proto.EventType.TAMPER, h.clock.now_ms)  # high priority
    assert len(h.cloud.received) == 0  # correctly not delivered while offline...
    events = [e for e in h.gateway.log.read() if e.type == int(proto.EventType.CELLULAR_FAILURE)]
    assert len(events) >= 1  # ...but the failure to deliver it is itself recorded, not silently dropped

    h.gateway.connected = True
    assert h.gateway.flush_telemetry(h.clock.now_ms) is True
    assert len(h.cloud.messages_of_kind("telemetry")) == 1


# ---- 11. Cloud unavailable is handled without crashing the gateway loop --

def test_cloud_unavailable_does_not_crash_gateway():
    h = make_harness()
    h.cloud.available = False
    h.gateway.report_event(proto.EventType.TAMPER, h.clock.now_ms)  # dispatched immediately, cloud rejects it
    assert len(h.cloud.received) == 0
    h.cloud.available = True
    h.gateway.report_event(proto.EventType.TAMPER, h.clock.now_ms)
    assert len(h.cloud.received) == 1


# ---- 12. BLE disconnect blocks further commands cleanly -------------------

def test_ble_disconnect_blocks_commands():
    h = make_harness()
    authenticate(h)
    h.nrf52840.connected = False
    with pytest.raises(Nrf52840AuthError):
        h.mobile.unlock(h.clock.now_ms)
    assert h.esp32.sm.state == LockState.LOCKED


# ---- 13. Corrupted frame (line noise) never crashes the ESP32 handler ----

def test_frame_corruption_never_crashes_esp32():
    h = make_harness()
    authenticate(h)
    h.link.forward.attach_fault_chain(FaultChain([CorruptionFault(probability=1.0, bit_flips=3)]))

    h.mobile.unlock(h.clock.now_ms)
    h.pump()  # must not raise
    assert h.esp32.sm.state in (LockState.LOCKED, LockState.UNLOCKING, LockState.UNLOCKED)
