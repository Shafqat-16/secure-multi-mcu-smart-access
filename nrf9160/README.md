# nRF9160 -- Cellular IoT Gateway

The nRF9160 is the system's LTE-M/NB-IoT gateway: it owns cellular
connectivity, batches and prioritizes telemetry/events for upload,
dispatches high-priority security alerts immediately, talks to the
cloud backend, and drives firmware updates via the shared OTA state
machine (`common/include/ota_sm.h`).

## Directory guide

| Directory | Contents |
|---|---|
| `cellular/` | `cellular_sm.h/.c`: connectivity state machine (OFFLINE..CONNECTED..SLEEP..ERROR/RECOVERY) with bounded, escalating-backoff reconnect (never retries forever) |
| `telemetry/` | `telemetry_batcher.h/.c`: HIGH/MEDIUM/LOW priority event queue -- HIGH bypasses batching entirely (immediate `MSG_ALERT`), LOW/MEDIUM batch into `MSG_TELEMETRY` (up to 8 samples) with a bounded, drop-oldest overflow policy |
| `alerts/` | `alert_manager.h/.c`: wraps the batcher's HIGH-priority path with dedup/rate-limiting so a flapping fault doesn't spam identical alerts |
| `cloud/` | `cloud_client.h/.c`: transport-agnostic cloud message builders (heartbeat, security event, telemetry, device/firmware info) + a mock transport for tests; `cloud_config.example.json` is a placeholder config, never real credentials |
| `ota/` | `ota_manager.h/.c`: thin wrapper driving the shared `ota_sm.h` state machine for nRF9160 firmware updates, with a mock download/verify harness for host tests |
| `power/` | Design-target PSM/eDRX scheduling notes tied to the batching cadence (no fabricated current-consumption figures) |
| `platform/` | nRF Connect SDK (Zephyr) application: `main.c`, MQTT cloud transport, OTA platform ops, `prj.conf` |
| `tests/` | Host-side test suite (gcc + plain Makefile, no cmake) |

## RTOS task architecture

Exact priorities/stacks/periods as created in `platform/src/main.c`
(design targets -- not measured on real hardware, see the build-status
note below). Lower priority number = higher priority (Zephyr
convention).

| Task | Priority | Stack | Period / Trigger | Inputs | Outputs |
|---|---|---|---|---|---|
| **AlertTask** | 3 (highest) | 1024B | Event-driven + 500ms poll | UART gateway link events (`k_msgq`) | `alert_manager_raise()` -> event log + telemetry HIGH queue |
| **CellularTask** | 5 | 2048B | 100ms | `lte_lc` event callback queue | `cellular_sm_handle_event()`/`_tick()` |
| **CloudTask** | 6 | 4096B | 200ms | Telemetry batcher's ready batches/alerts | MQTT publish via `cloud_client`/`cloud_transport_mqtt` |
| **TelemetryTask** | 7 | 1536B | 1000ms | MEDIUM/LOW sample submit queue | `telemetry_batcher_submit()`/`_tick()` |
| **PowerTask** | 8 | 1024B | 1000ms | Telemetry batcher + cellular state | Cellular sleep/wake requests |
| **OTATask** | 10 (lowest) | 4096B | 60s check + per-step delay | Cellular `CONNECTED` state | `ota_manager_process()` -- the one thread allowed to block for extended periods during a download |

Synchronization: a single `k_mutex` guards every shared module instance
touched by more than one task (e.g. `CloudTask` drains a
`telemetry_batcher_t` that `TelemetryTask`/`AlertTask` also write to),
held only per-call, never across blocking I/O; fixed-depth `k_msgq`
queues decouple producer contexts (UART RX, periodic sampling) from
each consumer task's own cadence, matching this project's no-unbounded-queues
rule; `k_work_delayable` paces the OTA per-step loop so `OTATask` yields
between steps instead of tight-polling. Full rationale in the header
comment of `platform/src/main.c`.

## Bounded-retry and bounded-queue guarantees

Two explicit project requirements this subsystem is built around:

- **No infinite retry.** `cellular_sm.c` caps reconnect attempts at
  `CELLULAR_MAX_RECONNECT_ATTEMPTS` (5) with escalating backoff (5s
  doubling to a 5-minute ceiling); past that it stays in `ERROR` and
  raises `EVENT_CELLULAR_FAILURE` exactly once rather than looping.
- **No unbounded queues.** `telemetry_batcher.c`'s LOW-priority queue
  drops the oldest sample (counted, not silently discarded) once full;
  HIGH-priority alerts are never subject to that policy since they
  bypass the queue entirely.

## Build (real hardware)

Requires the nRF Connect SDK and `west`:

```sh
west build -b nrf9160dk/nrf9160/ns -d build/nrf9160 nrf9160/platform
west flash -d build/nrf9160
```

The Zephyr-specific files under `platform/` (MQTT transport, OTA
platform ops, `main.c`) were written to nRF Connect SDK v3.4 API
conventions but were **not** independently `west build`-verified in
this development environment in this pass -- treat them as an
architecturally-correct starting point. The portable logic everywhere
else in this directory **is** build- and test-verified via the host
Makefile below.

## Run host tests

```sh
cd nrf9160/tests
make test
```
