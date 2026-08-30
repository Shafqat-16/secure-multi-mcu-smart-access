# State Machines

Every state machine in this project is built on the same generic engine
(`common/include/fsm.h`): a static, `const` transition table of
`(from_state, event) -> to_state`, checked via `fsm_step()`. An event
with no matching table entry is rejected (`MCU_ERR_STATE_TRANSITION`)
and the state is left unchanged -- there is no "default" fallthrough
transition anywhere in this project. This section documents the four
state machines built on that engine.

## 1. Access control (nRF52840)

`nrf52840/access_control/access_control_sm.h/.c` -- the authoritative
lock-workflow state machine, tested by `common/tests/test_access_control.c`
(45 assertions).

```
                 UNLOCK_REQUEST                AUTH_START                AUTH_SUCCESS
   LOCKED ----------------------> UNLOCK_REQUESTED ----------> AUTHENTICATING ----------> AUTHORIZED
     ^                                    |  ^                        |                        |
     | ACTUATOR_LOCKED                    |  |TIMEOUT                 | AUTH_FAILURE           | ACTUATOR_CMD_SENT
     |                                TIMEOUT +---------------------- +                        v
   LOCKING <---- ACTUATOR_CMD_SENT ---- LOCK_REQUESTED <--- LOCK_REQUEST/TIMEOUT --- UNLOCKED <---- ACTUATOR_UNLOCKED ---- UNLOCKING
     |                                                                                                                       |
     | ACTUATOR_TIMEOUT/FAULT                                                                              ACTUATOR_TIMEOUT/FAULT
     v                                                                                                                       v
   FAULT <------------------------------------------------------------------------------------------------------------------+
     | FAULT_CLEARED
     v
   LOCKED

   (any active state) -- TAMPER_DETECTED --> ALARM -- ALARM_ACKNOWLEDGED --> LOCKED
   AUTHENTICATING -- AUTH_LOCKOUT (5th consecutive failure) --> ALARM
```

**Design decision** (see `nrf52840/ble/ble_command_handler.h`): the
`AUTHENTICATING` state is entered on every unlock attempt, not once per
BLE session -- it represents per-command cryptographic re-validation
(HMAC tag + sequence + session-not-expired), which is a fast,
synchronous check against the already-established session, not a new
network round trip. Re-locking is the fail-safe direction and is gated
by the same validation without a dedicated FSM state, since the risk
asymmetry doesn't warrant one.

**Safety invariant**: `UNLOCKING`/`LOCKING` can only be left via
`ACTUATOR_*` confirmation events (from the ESP32) or `ACTUATOR_TIMEOUT`/
`ACTUATOR_FAULT` -> `FAULT`. There is no transition from either state
back to `LOCKED`/`UNLOCKED` on any kind of timeout or communication
failure that *isn't* routed through `FAULT` first -- see
`nrf52840/tests/test_device_app.c::test_esp32_comm_timeout_never_implies_unlock`.

**Auth lockout**: see `docs/security_architecture.md`.

## 2. Lock/door (ESP32)

`esp32/safety/lock_sm.h/.c` -- tested by `esp32/tests/test_lock_sm.c`
(117 assertions, the most heavily tested single module in the project).

States: `LOCKED, UNLOCKING, UNLOCKED, LOCKING, JAMMED, FAULT`. Door
position (`UNKNOWN, CLOSED, OPEN`) is tracked as a **guard input**, not
a primary state, because the door can open/close in almost any lock
state and only its *interaction* with the commanded lock state matters.

```
LOCKED --CMD_UNLOCK--> UNLOCKING --CONFIRMED_UNLOCKED--> UNLOCKED --CMD_LOCK--> LOCKING --CONFIRMED_LOCKED--> LOCKED
            |                                                |                     |
      TIMEOUT/FAULT                                    (door not closed)     TIMEOUT/FAULT
            v                                                v                     v
          FAULT                                           JAMMED                 FAULT
                                                              | JAM_CLEARED
                                                              v
                                                            LOCKED
```

Five safety invariants are enforced directly in the transition logic
(full rationale in `esp32/safety/lock_sm.h`'s header comment):

1. **LOCK only drives the motor when the door is *positively* confirmed
   closed.** `DOOR_STATE_UNKNOWN` counts as "not closed" -- absence of a
   CLOSED reading is not proof of anything.
2. **The door opening while nominally `LOCKED` always forces `FAULT`**
   (tamper-adjacent; never silently accepted).
3. **A communication timeout from the nRF52840 link can never produce an
   implicit `UNLOCKED`.** The only reachable destinations from a comms
   timeout are "stay where you are" (already-safe states) or `FAULT`.
4. **Malformed/invalid commands are rejected without a state change**
   (defense in depth -- `command_validator.c` should already have
   filtered them upstream).
5. **A watchdog-reset boot starts in `FAULT`** ("untrusted"), not an
   assumed `LOCKED` -- only an explicit, sensor-corroborated
   confirmation event can leave it.

## 3. Cellular connectivity (nRF9160)

`nrf9160/cellular/cellular_sm.h/.c` -- tested by
`nrf9160/tests/test_cellular_sm.c` (247 assertions).

```
OFFLINE -> INITIALIZING -> SEARCHING -> REGISTERING -> CONNECTED <-> TRANSMITTING
                |               |            |             |  \
          INIT_FAILED    SEARCH_TIMEOUT  REG_FAILED/   LINK_LOST/  SLEEP_REQUEST
                |               |         TIMEOUT     CLOUD_UNAVAILABLE   |
                v               v            v             v             v
              ERROR <-----------+------------+-------------+          SLEEP
                | RECOVER (bounded, escalating backoff)                 | WAKE_IDLE / WAKE_TX
                v                                                       v
            RECOVERY --RETRY--> INITIALIZING                          IDLE/TRANSMITTING
```

**Bounded-retry requirement** (explicit project requirement): after
`CELLULAR_MAX_RECONNECT_ATTEMPTS` (5) consecutive failed recovery
cycles with an escalating backoff (5s doubling to a 5-minute ceiling),
the state machine stops attempting further recovery, remains in
`ERROR`, and raises `EVENT_CELLULAR_FAILURE` exactly once for the
ceiling -- it never retries forever. A successful `CONNECTED` entry
resets the counter.

## 4. OTA (shared across all three MCUs)

`common/include/ota_sm.h/.c` -- tested by `common/tests/test_ota_sm.c`
(19 assertions) and driven per-platform by `nrf9160/ota/ota_manager.c`
(38 more assertions) et al. See `docs/ota_architecture.md` for the full
update flow this state machine sequences.

```
IDLE -> CHECKING -> AVAILABLE -> DOWNLOADING -> VERIFYING -> READY -> INSTALLING -> REBOOTING -> VALIDATING -> SUCCESS -> IDLE
           | NO_UPDATE            | DOWNLOAD_FAILED  | VERIFY_FAILED         | INSTALL_FAILED              | HEALTH_CHECK_FAILED
           v                      v                  v                      v                              v
         IDLE                  FAILED              FAILED                FAILED                        ROLLBACK
                                  | RESET             | RESET                | RESET                        | RESET
                                  v                   v                      v                              v
                                IDLE                IDLE                  IDLE                            IDLE
```

A bounded `OTA_MAX_VALIDATION_ATTEMPTS` counter (advisory, tracked in
`ota_context_t`) prevents an install-retry policy from looping the
`REBOOTING -> VALIDATING -> (fail)` cycle indefinitely; the state
machine's own transition table has no path back into `VALIDATING`
except via a fresh `REBOOTING -> REBOOT`.
