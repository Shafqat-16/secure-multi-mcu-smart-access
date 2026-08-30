# ESP32 Subsystem -- Physical Lock Actuator Controller

Part of the "Secure Multi-MCU Smart Access System" portfolio project. The
ESP32 in this topology is the physical actuator controller: it drives
the deadbolt motor and reads the door-position sensor, taking commands
over a UART link from the nRF52840 (which owns BLE, authentication and
the authoritative access-control policy). The ESP32's job is narrower
but safety-critical: **never blindly execute a command**, and never let
any single failure (motor fault, sensor disagreement, dead uplink,
unexpected reset) result in an unsafe physical state.

## Responsibilities

- **`safety/lock_sm.{h,c}`** -- the authoritative lock/door state machine
  (`LOCKED / UNLOCKING / UNLOCKED / LOCKING / JAMMED / FAULT`), built on
  `common/include/fsm.h` exactly like
  `nrf52840/access_control/access_control_sm.c`. Encodes every safety
  invariant this subsystem exists to enforce -- see the doc comment at
  the top of `lock_sm.h` for the full list (can't lock an open door,
  door-opens-while-locked is always surfaced, comms loss can never
  imply UNLOCKED, invalid commands are rejected not crashed, a
  watchdog-reset boot never trusts LOCKED without re-verification).
- **`safety/safety_monitor.{h,c}`** -- the periodic (tick-driven, never
  blocking) cross-check between what `lock_sm` believes and what the
  door/actuator sensors actually report; forces `JAMMED`/`FAULT` on
  disagreement or actuator timeout.
- **`actuator/`** -- a platform-independent actuator ops vtable
  (`drive_lock`/`drive_unlock`/`stop`/`get_position`), a deterministic
  fault-injectable host-test backend (`actuator_host_sim.c`), and an
  ESP-IDF `driver/ledc.h` + `driver/gpio.h` backend stub
  (`actuator_esp32_ledc.c`).
- **`sensors/`** -- the same pattern for the door-position sensor:
  `door_sensor.h` ops vtable, `door_sensor_host_sim.c` for tests, and an
  ESP-IDF `driver/gpio.h` debounced backend stub
  (`door_sensor_esp32_gpio.c`).
- **`communication/`** -- `command_validator.{h,c}` is the "every
  command must be validated" gate: msg-type check, payload unpack
  check, and a semantic check against the *current* lock state (reject
  redundant/out-of-context commands with the right `mcu_nack_reason_t`)
  before anything reaches `lock_sm`. `esp32_comm.{h,c}` wires that
  together with `common/include/mcu_link.h` (reused, not
  reimplemented) to send `MSG_ACK`/`MSG_NACK`/`MSG_LOCK_STATUS`/
  `MSG_DOOR_STATUS`/`MSG_HEARTBEAT` and to turn link retry-exhaustion
  into the safe `LOCK_EVT_COMM_TIMEOUT` path.
- **`storage/local_event_buffer.{h,c}`** -- thin wrapper over the shared
  `event_log_t` ring buffer for local diagnostics buffering while the
  uplink is down. Persistence is a real ESP-IDF NVS target that is
  **not implemented** in this host build (see caveats below).
- **`power/power.{h,c}`** -- design-only active/idle mode + Wi-Fi
  power-save toggle abstraction. No current-consumption figures are
  claimed anywhere; every number-shaped statement in the comments is
  explicitly a design target, not a measurement.
- **`platform/`** -- ESP-IDF v5.x project skeleton: top-level and
  `main/` `CMakeLists.txt`, `main/app_main.c` wiring five FreeRTOS
  tasks around the modules above, `sdkconfig.defaults`, and a
  `partitions.csv` sketch with OTA dual-app-slot + rollback notes.

### RTOS task architecture

Exact priorities/stack sizes/periods as created in `main/app_main.c`
(design targets -- see the honesty caveat below; not measured via
FreeRTOS's stack high-water-mark tooling on real hardware):

| Task | Priority | Stack | Period / Trigger | Inputs | Outputs | Sync |
|---|---|---|---|---|---|---|
| **SafetyTask** | `configMAX_PRIORITIES - 2` (highest app priority) | 3072B | ~75ms periodic (`SAFETY_TASK_PERIOD_MS`) | Door/actuator sensor state | `lock_sm_tick()` actuator-timeout synthesis, safety_monitor cross-checks | Reads state written by CommunicationTask/ActuatorTask/SensorTask; the one task allowed to preempt everything else |
| **ActuatorTask** | `configMAX_PRIORITIES - 3` | 3072B | Event-driven (queue from CommunicationTask) | Validated lock/unlock commands | Drives the motor/LEDC, reports actuator confirmation/fault events | Queue from CommunicationTask; reports back via a queue SafetyTask/CommunicationTask read |
| **CommunicationTask** | `configMAX_PRIORITIES - 4` | 4096B (frame decode/pack buffers are stack-resident) | Event-driven, blocks on the UART driver's event queue | Bytes from the nRF52840 UART link | Validated commands to ActuatorTask, `MSG_LOCK_STATUS`/`MSG_ACK`/`MSG_NACK` replies | UART driver event queue |
| **SensorTask** | `configMAX_PRIORITIES - 5` | 2048B | Periodic (`SENSOR_TASK_POLL_PERIOD_MS`) | Raw door GPIO | Debounced door-position reading | None of its own; SafetyTask reads the result via `door_sensor_read()` |
| **DiagnosticsTask** | `configMAX_PRIORITIES - 6` (lowest) | 2560B | Periodic (`DIAGNOSTICS_TASK_PERIOD_MS`, longest interval) | Local event log | Heartbeats, drains `local_event_buffer_t` | None -- lowest priority and longest period by design, since it's the least time-critical task |

Why these five and not more: each owns a distinct timing domain or
blocking resource (a hardware ISR/queue, a periodic safety tick, or a
low-priority housekeeping loop) -- consistent with the same
"no task for the sake of having more tasks" rule applied in
`nrf52840/rtos/README.md`.

## Honesty caveat: what has and hasn't been build-verified here

This development environment has **no ESP-IDF toolchain installed** --
no `idf.py`, no `IDF_PATH`, no xtensa/riscv32 cross-compiler, only
Arduino ESP32 package metadata (which is not a substitute for a real
IDF). As a direct consequence:

- Everything under `safety/`, `actuator/actuator.c` +
  `actuator_host_sim.c`, `sensors/door_sensor.c` +
  `door_sensor_host_sim.c`, `communication/`, `storage/`, and `power/`
  is plain C11 with **zero ESP-IDF dependencies**, and **has been
  compiled and unit-tested on host gcc in this session** (see below).
  This is all the safety-critical decision logic.
- `actuator/actuator_esp32_ledc.c`, `sensors/door_sensor_esp32_gpio.c`,
  and everything under `platform/` (CMake files, `app_main.c`,
  `sdkconfig.defaults`, `partitions.csv`) are architecturally-correct
  ESP-IDF v5.x usage to the best of the author's knowledge, but **have
  never been compiled, linked, flashed, or run** in this session. They
  are excluded from `esp32/tests/Makefile` on purpose. Treat them as a
  reviewed starting point for real hardware bring-up, not as tested
  code. GPIO/LEDC pin assignments in `platform/main/app_main.c` are
  placeholders and must be adjusted to the real board before flashing.

## Building on real hardware

Requires ESP-IDF >= 5.1 installed and sourced (`. $IDF_PATH/export.sh`):

```sh
cd esp32/platform
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

This has not been run in this environment -- see the caveat above.

## Running the host test suite

The portable application logic is fully unit-tested with the same
dependency-free harness used throughout this repo
(`common/tests/test_framework.h` -- no Unity/CMock available):

```sh
cd esp32/tests
make clean && make test
```

`Makefile` mirrors `common/tests/Makefile` and `nrf52840/tests/Makefile`
exactly in style (plain `gcc`/`make`, no CMake, `-std=c11 -Wall -Wextra
-Werror`, per-binary rules, a `test` target that runs every binary and
exits non-zero on any failure).
