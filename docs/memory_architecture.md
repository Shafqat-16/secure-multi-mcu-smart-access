# Memory Architecture

Memory optimization is a first-class engineering concern in this
project: every core structure uses static allocation, fixed-width
integer types, and bounded capacity constants. This document reports
**actual, tool-verified** figures -- see `tools/memory_report/report.py`,
which compiles a small generated probe with the real host `gcc` against
the project's own headers and prints genuine `sizeof()` output (not
hand-computed or hardcoded numbers). Regenerate anytime with:

```sh
python -m tools.memory_report.report
```

Cross-compiler sizes for the actual ARM Cortex-M (nRF52840/nRF9160) and
Xtensa (ESP32) targets are expected to match, since every field is a
fixed-width `stdint.h` type with standard alignment and no
compiler-specific packing -- but that expectation has **not** been
independently verified by compiling with the ARM/Xtensa cross-toolchains
in this environment. Treat the numbers below as host-`gcc`-verified,
cross-compiler-consistent-by-design, not cross-compiler-measured.

## Wire sizes (on-the-wire byte counts)

No struct padding applies on the wire -- every message is manually
packed byte-by-byte in `common/src/mcu_messages.c` (and mirrored in
`tools/protocol_test/mcu_protocol.py`), independent of any particular
compiler's struct layout.

| Message | Wire size (bytes) |
|---|---|
| HELLO | 6 |
| DEVICE_STATUS | 8 |
| AUTH_REQUEST | 20 |
| AUTH_RESPONSE | 48 |
| LOCK_COMMAND / UNLOCK_COMMAND | 5 |
| LOCK_STATUS | 6 |
| DOOR_STATUS | 1 |
| EVENT | 9 |
| CONFIGURATION | 5 |
| NACK | 3 |
| ACK | 2 |
| HEARTBEAT | 5 |
| ERROR | 5 |
| FIRMWARE_INFO | 7 |
| OTA_STATUS | 3 |
| TELEMETRY (1 sample) | 10 |
| TELEMETRY (max 8 samples) | 73 |
| ALERT | 6 |
| TIME_SYNC | 4 |
| Frame header (before payload) | 10 |
| Frame header + AUTH_TAG overhead | 18 |
| **Max total frame** (header + max 128B payload + auth tag) | **160** |

This 160-byte ceiling (`MCU_PROTO_MAX_FRAME_LEN`) is deliberately small
enough to fit comfortably within a single BLE ATT write at a negotiated
MTU of 185+ and within a modest UART RX buffer, without fragmentation
support being load-bearing for the primary flows (see
`docs/ble_gatt_reference.md`'s MTU section).

## In-memory `sizeof()` (GCC-verified)

| Struct | sizeof (bytes) | Note |
|---|---|---|
| `mcu_frame_header_t` | 8 | Decoded frame header only. |
| `mcu_frame_t` | 144 | Full decoded frame incl. max-size payload + auth tag buffers -- this is the dominant per-frame RAM cost, by design (one fixed buffer, no dynamic sizing). |
| `mcu_sequence_tracker_t` | 16 | Per-link inbound replay window (32-bit window bitmap stored in a 64-bit field + bookkeeping). |
| `mcu_sequence_generator_t` | 2 | Per-link outbound sequence counter -- trivial. |
| `mcu_link_t` | 256 | Full reliable-link engine, dominated by its one embedded `pending_frame[160]` retry buffer. |
| `event_record_t` | 12 | Single event-log entry. |
| `event_log_t` | 792 | Full 64-entry ring buffer (`EVENT_LOG_CAPACITY`) -- see "Event log sizing" below. |
| `credential_t` | 40 | Single provisioned credential (32-byte key + id + flags). |
| `credential_store_t` | 328 | Full 8-entry credential table (`CREDENTIAL_STORE_MAX_ENTRIES`). |
| `session_context_t` | 144 | nRF52840 secure session (keys, nonces, sequence trackers) -- one instance per device, not per connection attempt. |
| `access_control_t` | 32 | nRF52840 lock-workflow state machine instance. |
| `cellular_sm_t` | 32 | nRF9160 cellular connectivity state machine instance. |
| `telemetry_batcher_t` | 520 | nRF9160 HIGH/MEDIUM/LOW priority queue -- the largest single nRF9160 structure, dominated by its fixed sample arrays (bounded, never dynamically grown). |
| `alert_manager_t` | 416 | nRF9160 dedup/rate-limit table for HIGH-priority alerts. |
| `ota_context_t` | 56 | Shared OTA state machine instance (one per MCU that supports OTA). |
| `lock_sm_t` | 32 | ESP32 lock/door state machine instance. |
| `local_event_buffer_t` | 792 | ESP32's own local event log (same ring-buffer shape as `event_log_t`). |

## Per-target static footprint estimate

These are **sums of the structures each target's application actually
instantiates once**, not a linker-verified `.bss`/`.data` report (no
cross-compiler build was performed in this environment -- see the
caveat above). They illustrate the intended static-allocation budget.

**nRF52840** (`device_app_t`, see `nrf52840/src/device_app.h`):
`credential_store_t` (328) + `session_context_t` (144) + `access_control_t`
(32) + `event_log_t` (792) + `mcu_link_t` (256, the ESP32 UART link) ≈
**~1.55 KB** of static application state, plus whatever the Zephyr
Bluetooth stack itself reserves (not part of this project's code).

**ESP32** (`esp32/safety/lock_sm.h` + `esp32/storage/local_event_buffer.h`):
`lock_sm_t` (32) + `local_event_buffer_t` (792) ≈ **~0.8 KB**, plus one
`mcu_link_t` (256) for the nRF52840 UART link ≈ **~1.1 KB** total.

**nRF9160**: `cellular_sm_t` (32) + `telemetry_batcher_t` (520) +
`alert_manager_t` (416) + `ota_context_t` (56) ≈ **~1.0 KB**, plus one
`mcu_link_t` (256) for the local gateway UART link ≈ **~1.3 KB** total.

None of these targets come close to nRF52840/ESP32/nRF9160's RAM
budgets (256KB / 320KB+external / 256KB respectively) even before
accounting for RTOS/stack/heap overhead -- the design goal here was
*bounded and analyzable*, not "as small as physically possible."

## Event log sizing rationale

`EVENT_LOG_CAPACITY = 64` entries × 12 bytes (`sizeof(event_record_t)`,
including struct alignment padding -- the wire format itself is 9 bytes)
+ bookkeeping fields = 792 bytes per instance. This capacity was chosen
to hold roughly a full day of typical access events without eviction in
normal operation, while keeping the ring buffer small enough to embed
directly in each device's static state rather than requiring a
dedicated allocator.

## RTOS stack sizes (design targets, not measured)

Per-task stack sizes documented in `nrf52840/rtos/README.md` are
**design targets** based on the call depth and local-variable footprint
visible in the corresponding portable modules (e.g. `session.c`'s
handshake, the largest single-frame hot path, uses a handful of
16/32/48-byte stack buffers) -- they have **not** been measured with
Zephyr's stack-usage/`CONFIG_THREAD_ANALYZER` tooling on physical
hardware, since no physical nRF52840/ESP32/nRF9160 board was available
in this environment. See `docs/power_management.md` for the same
design-target-vs-measured distinction applied to power figures.

## What is NOT fabricated here

Every number in the two tables above came directly from a `gcc`
compilation of the actual project headers, executed by
`tools/memory_report/report.py`, with the exact command shown at the
top of this document -- re-run it yourself to reproduce. The
per-target sums and RTOS stack sizes are explicitly labeled as
estimates/design targets, not measurements, per this project's
honesty convention (`docs/power_management.md` explains the convention
in full).
