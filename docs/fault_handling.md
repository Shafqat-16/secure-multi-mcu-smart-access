# Fault Handling

Guiding principle applied everywhere in this project: **the default
failure behavior must be safe**, and "safe" for a door lock specifically
means *never implicitly unlocking* on any kind of failure. Every row
below is backed by an actual test, not just a design intent.

| Fault | Handling | Verified by |
|---|---|---|
| BLE disconnect | `Nrf52840Device`/session drops to unauthenticated; any in-flight command is simply never received again -- no state assumed | `simulation/scenarios/test_end_to_end.py::test_ble_disconnect_blocks_commands` |
| Invalid BLE command | Rejected at `mcu_frame_decode`/session validation before it ever reaches the access-control FSM | `common/tests/test_protocol.c`, `nrf52840/tests/test_device_app.c` |
| Authentication failure | Access-control FSM `AUTH_FAILURE` -> back to `LOCKED`; 5 consecutive failures -> escalating lockout | `common/tests/test_access_control.c` |
| Replay attack | Sequence-window rejection (`MCU_ERR_SEQUENCE_DUPLICATE`/`_OLD`) at both the session layer and the raw link layer | `common/tests/test_sequence.c`, `nrf52840/tests/test_session.c`, `simulation/scenarios/test_end_to_end.py::test_replayed_old_command_is_rejected` |
| Malformed packet | `mcu_frame_decode` validates length/sync/version/CRC/type/tag in strict order, never reads past the declared length; the byte-stream framer resyncs on a bad header rather than desyncing the whole stream | `common/tests/test_protocol.c`, `nrf52840/tests/test_uart_framer.c`, `tools/packet_fuzzer/` (0 crashes across thousands of fuzzed inputs) |
| UART corruption | Header CRC-16 catches header corruption; HMAC tag catches payload corruption on authenticated frames | `common/tests/test_protocol.c::test_decode_rejects_corrupted_header`, `simulation/scenarios/test_end_to_end.py::test_frame_corruption_never_crashes_esp32` |
| Packet loss | Bounded retry (3 attempts, linear backoff) via `mcu_link.c`; exhaustion reported as `MCU_ERR_RETRY_EXHAUSTED`, routed to `FAULT` (never `UNLOCKED`) | `common/tests/test_link.c`, `simulation/scenarios/test_end_to_end.py::test_uart_packet_loss_never_yields_phantom_unlock` |
| Packet duplication | Sequence-window dedup -- a duplicated frame is processed exactly once | `simulation/scenarios/test_end_to_end.py::test_packet_duplication_is_deduped` |
| Timeout (any link) | Same bounded-retry mechanism as packet loss; every link (BLE session, nRF52840<->ESP32, nRF9160 cellular) has an explicit dwell/ack timeout, none block forever | `common/include/mcu_link.h`, `nrf9160/cellular/cellular_sm.h` |
| ESP32 unavailable | Same as "packet loss"/"timeout" above from the nRF52840's perspective -- `device_app_tick()`'s `MCU_ERR_RETRY_EXHAUSTED` handling | `nrf52840/tests/test_device_app.c::test_esp32_comm_timeout_never_implies_unlock` |
| Motor timeout | ESP32 `lock_sm.c`: `LOCK_EVT_ACTUATOR_TIMEOUT` -> `FAULT` from either `LOCKING` or `UNLOCKING`, synthesized by `lock_sm_tick()` after `LOCK_ACTUATOR_TIMEOUT_MS` (4s) | `esp32/tests/test_lock_sm.c::test_actuator_timeout_during_unlocking_goes_to_fault` (+ locking variant) |
| Sensor failure / disagreement | `LOCK_EVT_SENSOR_DISAGREEMENT` -> `JAMMED`; a LOCK command is diverted to `JAMMED` rather than driving the bolt when the door isn't positively confirmed closed | `esp32/tests/test_safety_monitor.c`, `esp32/tests/test_lock_sm.c::test_sensor_disagreement_while_locked_goes_to_jammed` |
| Cellular failure | Bounded reconnect (5 attempts, escalating backoff to a 5-minute ceiling) then `ERROR` with `EVENT_CELLULAR_FAILURE` raised once, not looped | `nrf9160/tests/test_cellular_sm.c::test_bounded_reconnect_never_retries_forever` |
| Cloud failure | Independent of cellular connectivity (a live link, unreachable cloud, is handled distinctly) -- publish failures are reported, never crash the gateway loop | `nrf9160/tests/test_cloud_client.c`, `simulation/scenarios/test_end_to_end.py::test_cloud_unavailable_does_not_crash_gateway` |
| Low battery | `FAULT_LOW_BATTERY` bit in `mcu_fault_flags_t`, `EVENT_LOW_BATTERY` logged; surfaced via `MSG_DEVICE_STATUS`/BLE Battery Status characteristic | `common/include/mcu_messages.h` |
| Watchdog reset | ESP32 `lock_sm_init(..., booted_after_watchdog_reset=true)` boots into `FAULT` ("untrusted"), not an assumed `LOCKED`; nRF52840 side logs `EVENT_WATCHDOG_RESET` | `esp32/tests/test_lock_sm.c::test_watchdog_reset_boots_untrusted_and_logs` |
| OTA failure (any stage) | Each stage's failure maps to a distinct `ota_error_t` and drives the shared OTA state machine to `FAILED`/`ROLLBACK`, always funneling back to `IDLE` via an explicit reset -- never stuck, never silently retried | `common/tests/test_ota_sm.c`, `nrf9160/tests/test_ota_manager.c` |
| Configuration corruption | `storage_load_credentials()` validates blob shape/count before trusting it, returning `MCU_ERR_STORAGE_CORRUPT` rather than loading garbage as valid credentials | `nrf52840/tests/test_nvs_storage.c::test_corrupted_blob_rejected` |

## The one invariant that recurs everywhere

Nearly every row above ultimately reduces to the same rule, enforced
independently at three different layers (ESP32 `lock_sm.c`, nRF52840
`access_control_sm.c`, and the end-to-end simulation): **a failure of
any kind (comms, actuator, sensor, or otherwise) must never be
interpretable as "the door is now unlocked."** Where a failure occurs
mid-unlock, the destination state is always `FAULT` (or `JAMMED` for a
physical-condition mismatch), never a state that a client could mistake
for success. This is deliberately tested at all three layers rather
than assumed to hold transitively.
