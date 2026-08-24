"""Python mirror of nrf52840/access_control/access_control_sm.c.

This is a from-scratch reimplementation for host-side simulation (it
does not call into the C code), but preserves the same states, events,
transition table shape and -- most importantly -- the same safety
invariants called out in the project spec:

  * A communication/actuator failure NEVER causes an implicit UNLOCKED
    state; ACTUATOR_TIMEOUT/ACTUATOR_FAULT always land in FAULT, from
    either UNLOCKING or LOCKING. There is no code path that sets
    AcState.UNLOCKED except the explicit ACTUATOR_UNLOCKED success event.
  * TAMPER_DETECTED forces AcState.ALARM from *any* state, bypassing the
    normal transition table entirely (checked first in handle_event()).
  * 5 consecutive AUTH_FAILURE events trigger an escalating lockout
    (30s, 60s, 120s, ... capped at 15 minutes) before returning to
    LOCKED with the lockout active; UNLOCK_REQUEST is rejected outright
    while a lockout is in effect.

Every accepted transition pushes a record to the shared EventLog, which
is what the end-to-end scenario tests in simulation/scenarios/ assert
against (observable outcomes, not internal state pokes).
"""
from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum
from typing import Dict, Optional, Tuple

from simulation.device_simulator.event_log import EventLog
from tools.protocol_test.mcu_protocol import EventType, McuStatus, AUTH_MAX_FAILED_ATTEMPTS, AUTH_LOCKOUT_DURATION_MS, AUTH_LOCKOUT_MAX_DURATION_MS


class AcState(IntEnum):
    LOCKED = 0
    UNLOCK_REQUESTED = 1
    AUTHENTICATING = 2
    AUTHORIZED = 3
    UNLOCKING = 4
    UNLOCKED = 5
    LOCK_REQUESTED = 6
    LOCKING = 7
    FAULT = 8
    ALARM = 9


class AcEvent(IntEnum):
    UNLOCK_REQUEST = 0
    LOCK_REQUEST = 1
    AUTH_START = 2
    AUTH_SUCCESS = 3
    AUTH_FAILURE = 4
    AUTH_LOCKOUT = 5
    ACTUATOR_CMD_SENT = 6
    ACTUATOR_UNLOCKED = 7
    ACTUATOR_LOCKED = 8
    ACTUATOR_TIMEOUT = 9
    ACTUATOR_FAULT = 10
    TAMPER_DETECTED = 11
    FAULT_CLEARED = 12
    ALARM_ACKNOWLEDGED = 13
    TIMEOUT = 14


# Per-state dwell timeout in ms before AC_EVT_TIMEOUT is synthesized by
# tick(); 0/absent means "no timeout, must be left by an explicit event".
DWELL_TIMEOUT_MS: Dict[AcState, int] = {
    AcState.UNLOCK_REQUESTED: 5000,
    AcState.AUTHENTICATING: 5000,
    AcState.UNLOCKED: 10000,  # auto re-lock after hold
    AcState.LOCK_REQUESTED: 2000,
    AcState.UNLOCKING: 4000,  # actuator command ack ceiling
    AcState.LOCKING: 4000,
}

# (state, event) -> next_state for the "plain" transitions -- i.e. the
# ones with no side effect beyond moving state and logging. TAMPER and
# the AUTH_FAILURE/lockout bookkeeping are handled explicitly in
# handle_event() because they need extra logic beyond a table lookup.
_TRANSITIONS: Dict[Tuple[AcState, AcEvent], AcState] = {
    (AcState.LOCKED, AcEvent.UNLOCK_REQUEST): AcState.UNLOCK_REQUESTED,
    (AcState.UNLOCK_REQUESTED, AcEvent.AUTH_START): AcState.AUTHENTICATING,
    (AcState.UNLOCK_REQUESTED, AcEvent.TIMEOUT): AcState.LOCKED,
    (AcState.AUTHENTICATING, AcEvent.AUTH_SUCCESS): AcState.AUTHORIZED,
    (AcState.AUTHENTICATING, AcEvent.AUTH_FAILURE): AcState.LOCKED,
    (AcState.AUTHENTICATING, AcEvent.TIMEOUT): AcState.LOCKED,
    (AcState.AUTHORIZED, AcEvent.ACTUATOR_CMD_SENT): AcState.UNLOCKING,
    (AcState.UNLOCKING, AcEvent.ACTUATOR_UNLOCKED): AcState.UNLOCKED,
    (AcState.UNLOCKING, AcEvent.ACTUATOR_TIMEOUT): AcState.FAULT,
    (AcState.UNLOCKING, AcEvent.ACTUATOR_FAULT): AcState.FAULT,
    (AcState.UNLOCKED, AcEvent.LOCK_REQUEST): AcState.LOCK_REQUESTED,
    (AcState.UNLOCKED, AcEvent.TIMEOUT): AcState.LOCK_REQUESTED,
    (AcState.LOCK_REQUESTED, AcEvent.ACTUATOR_CMD_SENT): AcState.LOCKING,
    (AcState.LOCK_REQUESTED, AcEvent.TIMEOUT): AcState.FAULT,
    (AcState.LOCKING, AcEvent.ACTUATOR_LOCKED): AcState.LOCKED,
    (AcState.LOCKING, AcEvent.ACTUATOR_TIMEOUT): AcState.FAULT,
    (AcState.LOCKING, AcEvent.ACTUATOR_FAULT): AcState.FAULT,
    (AcState.FAULT, AcEvent.FAULT_CLEARED): AcState.LOCKED,
    (AcState.ALARM, AcEvent.ALARM_ACKNOWLEDGED): AcState.LOCKED,
}

# Event-log entry emitted on a *successful* transition for a given
# triggering event (independent of state), where one makes sense.
_EVENT_LOG_FOR_EVENT: Dict[AcEvent, EventType] = {
    AcEvent.ACTUATOR_UNLOCKED: EventType.UNLOCK_SUCCESS,
    AcEvent.ACTUATOR_LOCKED: EventType.LOCK_SUCCESS,
    AcEvent.ACTUATOR_TIMEOUT: EventType.MOTOR_FAULT,
    AcEvent.ACTUATOR_FAULT: EventType.MOTOR_FAULT,
    AcEvent.TAMPER_DETECTED: EventType.TAMPER,
}


@dataclass
class AccessControlSM:
    log: EventLog
    state: AcState = AcState.LOCKED
    state_entered_ms: int = 0
    pending_request_id: int = 0
    failed_auth_attempts: int = 0
    lockout_until_ms: int = 0
    lockout_duration_ms: int = 0

    def is_locked_out(self, now_ms: int) -> bool:
        return self.lockout_until_ms > now_ms

    def lockout_remaining_ms(self, now_ms: int) -> int:
        return max(0, self.lockout_until_ms - now_ms)

    def _enter(self, new_state: AcState, now_ms: int) -> None:
        self.state = new_state
        self.state_entered_ms = now_ms

    def handle_event(self, evt: AcEvent, now_ms: int, request_id: int = 0) -> McuStatus:
        """Mirrors access_control_handle_event()'s contract exactly:
        MCU_OK if applied, MCU_ERR_STATE_TRANSITION if illegal in the
        current state (state unchanged), MCU_ERR_AUTH_LOCKED_OUT if
        UNLOCK_REQUEST arrives during an active lockout.
        """
        # Tamper is an override: it preempts the normal transition table
        # and is legal from any state (including FAULT/ALARM itself).
        if evt == AcEvent.TAMPER_DETECTED:
            self._enter(AcState.ALARM, now_ms)
            self.log.push(EventType.TAMPER, now_ms, request_id)
            return McuStatus.OK

        if evt == AcEvent.UNLOCK_REQUEST and self.is_locked_out(now_ms):
            self.log.push(EventType.UNLOCK_DENIED, now_ms, request_id)
            return McuStatus.ERR_AUTH_LOCKED_OUT

        if evt == AcEvent.AUTH_FAILURE and self.state == AcState.AUTHENTICATING:
            self.state = AcState.LOCKED
            self.state_entered_ms = now_ms
            self.failed_auth_attempts += 1
            if self.failed_auth_attempts >= AUTH_MAX_FAILED_ATTEMPTS:
                self.lockout_duration_ms = (
                    AUTH_LOCKOUT_DURATION_MS
                    if self.lockout_duration_ms == 0
                    else min(self.lockout_duration_ms * 2, AUTH_LOCKOUT_MAX_DURATION_MS)
                )
                self.lockout_until_ms = now_ms + self.lockout_duration_ms
                self.failed_auth_attempts = 0
                self.log.push(EventType.AUTH_LOCKOUT, now_ms, self.lockout_duration_ms)
            else:
                self.log.push(EventType.AUTH_FAILURE, now_ms, request_id)
            return McuStatus.OK

        key = (self.state, evt)
        next_state = _TRANSITIONS.get(key)
        if next_state is None:
            return McuStatus.ERR_STATE_TRANSITION

        self._enter(next_state, now_ms)
        if request_id:
            self.pending_request_id = request_id

        # A successful AUTH_SUCCESS clears the failure counter -- only a
        # run of *consecutive* failures should escalate toward lockout.
        if evt == AcEvent.AUTH_SUCCESS:
            self.failed_auth_attempts = 0

        log_type = _EVENT_LOG_FOR_EVENT.get(evt)
        if log_type is not None:
            self.log.push(log_type, now_ms, request_id or self.pending_request_id)

        return McuStatus.OK

    def tick(self, now_ms: int) -> Optional[McuStatus]:
        """Synthesize AC_EVT_TIMEOUT if the current state has overstayed
        its configured dwell time. Returns the handle_event() result if a
        timeout fired, else None."""
        timeout_ms = DWELL_TIMEOUT_MS.get(self.state)
        if timeout_ms and (now_ms - self.state_entered_ms) >= timeout_ms:
            return self.handle_event(AcEvent.TIMEOUT, now_ms)
        return None

    def state_name(self) -> str:
        return self.state.name
