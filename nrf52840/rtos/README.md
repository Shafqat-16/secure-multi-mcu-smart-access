# nRF52840 RTOS Task Architecture

Target RTOS: Zephyr (as provided by the nRF Connect SDK), using Zephyr
kernel threads (`k_thread`) rather than raw FreeRTOS, since that is the
native RTOS for this SoC family in Nordic's current SDK. The task
responsibilities below map directly onto FreeRTOS-style tasks if ported
to a FreeRTOS-based build; the naming from the project brief is kept for
clarity.

Every task calls into the portable, host-tested logic in
`nrf52840/src/device_app.c` and friends -- no business logic lives in a
task function or in a BLE callback; tasks only own scheduling,
synchronization, and marshaling data between the RTOS world and the
portable core.

| Task | Priority | Stack (design target) | Period / Trigger | Inputs | Outputs | Sync |
|---|---|---|---|---|---|---|
| **WatchdogTask** | Highest (cooperative, rarely preempted) | 512B | 1s periodic | Liveness tokens from every other task | Watchdog peripheral feed | `k_event` liveness bitmask, one bit per task |
| **BLETask** | High | 2048B | Zephyr BT callback-driven (event, not polled) | GATT write callbacks, connect/disconnect events | Calls `device_app_ble_write()`; queues notifications | `k_msgq` from BT callback context into task context (BT callbacks run in the BT stack's own context and must not block) |
| **SecurityTask** | High | 1536B | Invoked synchronously by BLETask (auth is a bounded, non-blocking computation: HKDF + 2x SHA-256) | Auth/command frames from BLETask | Session state, authenticated frames | Guarded by a `k_mutex` around `session_context_t` since both BLETask and CommunicationTask read session state |
| **AccessControlTask** | High | 1024B | Event-driven (queue) + 100ms tick for `access_control_tick()` | Events from SecurityTask/CommunicationTask | State transitions, event log writes, BLE status notifications | `k_msgq` of `access_control_event_t` + a `k_timer` for the 100ms tick |
| **CommunicationTask** | High | 1536B | UART RX interrupt-driven + `mcu_link_tick()` on a 50ms timer | Bytes from the ESP32 UART, `uart_framer_poll()` | Frames to `device_app_esp32_receive()`; outbound command frames | `k_fifo` of received frames from ISR to task context |
| **StorageTask** | Low | 1024B | Triggered on credential provisioning/revocation (rare) | Credential store mutations | NVS writes via `storage_save_credentials()` | `k_mutex` around flash access (Zephyr's flash driver already serializes, but the app-level store snapshot must be consistent) |
| **PowerTask** | Low | 512B | 1s periodic + wake-event driven | BLE connection state, last wake timestamp | Advertising interval updates, sleep mode requests (`power_policy_evaluate()`) | none (reads volatile state, no shared mutable state of its own) |

## Why these seven and not more

Every task exists because it owns a distinct timing domain or blocking
resource: BLE stack callbacks, UART interrupts, a periodic tick, or rare
flash I/O. Nothing here was added "to have more tasks" -- e.g. there is
no separate "EventLogTask" because writing to `event_log_t` is an O(1),
non-blocking, ISR-safe-by-construction ring-buffer push (see
`common/src/event_log.c`) that any task can call directly under the
AccessControlTask's existing state-transition path; giving it its own
task would only add an unnecessary queue hop.

## Stack sizes

Marked "design target" because they have not been measured via Zephyr's
`CONFIG_THREAD_ANALYZER` / stack-usage tooling on real hardware in this
environment (no physical nRF52840 was available to run on). They are
sized conservatively based on the call depth and local-variable
footprint visible in the corresponding portable modules (the largest
single stack frame in the hot paths is `session.c`'s handshake, which
uses a handful of 16/32/48-byte buffers -- see
`docs/memory_architecture.md` for the exact `sizeof()` figures the
estimate is based on).
