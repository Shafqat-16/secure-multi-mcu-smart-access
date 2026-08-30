# Power Management

## Honesty convention (read this first)

Every figure in this document is a **design target** -- an
architectural intent expressed in configurable intervals/thresholds --
never a measured current draw, battery life, or duty cycle. No physical
nRF52840, ESP32, or nRF9160 board was available in the environment this
project was built in, so **no current-consumption measurement was ever
possible or performed**. Where this document says "target," "strategy,"
or "design intent," that is deliberate; nothing here should be read as
"tested on hardware" or "measured." When this project is built and
run on real hardware, this document should be updated with an explicit,
separate **Measured** section (current traces, battery-life estimates
from real discharge curves) rather than editing the design targets
below in place -- keep the two visually and structurally separate so a
reader can never confuse a target with a result.

## nRF52840 (BLE)

Implemented in `nrf52840/power/power.h/.c` (host-tested,
`nrf52840/tests/test_power.c`) as a pure decision function --
`power_policy_evaluate(current_mode, ms_since_wake_event, ble_connected)`
-- deliberately kept free of any hardware register access so the
*policy* is testable independent of the platform.

- **Advertising**: fast interval (Nordic's recommended ~20-40ms pattern)
  for a bounded window after a wake event (button press, a door-sensor
  change relayed from the ESP32, or a just-completed lock/unlock cycle),
  falling back to a slow interval (~1-2s) the rest of the time.
- **Connection interval**: negotiate a longer interval (~100-200ms) once
  a session is idle (no pending command), shortening only transiently
  during the auth handshake or an active lock/unlock command.
- **CPU sleep**: relies on Zephyr's tickless idle / System ON low-power
  mode between RTOS task wakeups -- a prerequisite enforced by this
  project's coding standard of no busy-wait polling loops anywhere in
  the portable application logic (`access_control_sm.c`, `session.c`,
  etc. are all purely event/tick-driven).
- **Wake sources**: BLE connection/notification events, a GPIO wake pin,
  UART RX activity from the ESP32 link.

## ESP32 (actuator/sensor controller)

Implemented in `esp32/power/power.h/.c`.

- **Idle**: the actuator and sensor polling tasks are tick-driven (see
  `esp32/rtos` task table in `esp32/README.md`), not busy-waiting, so
  the platform's own light/modem-sleep between ticks is available by
  construction.
- **Wi-Fi**: the ESP32 role in this project doesn't require Wi-Fi for
  its core actuator/sensor duties (all lock control goes over the UART
  link to the nRF52840); if Wi-Fi is enabled for diagnostics/local
  admin, it should use ESP-IDF's modem-sleep power-save mode when idle.
  This is a design note, not an implemented feature in this pass.

## nRF9160 (cellular)

Implemented conceptually in `nrf9160/power/power.h/.c`, tied directly to
the telemetry batching cadence (`nrf9160/telemetry/telemetry_batcher.c`):

- **PSM (Power Saving Mode) / eDRX**: the modem should only need to wake
  for (a) a batch of LOW/MEDIUM-priority telemetry becoming ready to
  send, or (b) a HIGH-priority alert that bypasses batching entirely.
  Tying the wake schedule to "is there something to actually transmit"
  rather than a fixed short poll interval is the core design lever for
  cellular power efficiency, and is exactly what the batcher's
  bounded-queue, priority-split design (`docs/state_machines.md` #3,
  `docs/communication_protocol.md`'s event-prioritization section)
  exists to make possible.
- **SLEEP state**: `cellular_sm.c`'s `CELL_STATE_SLEEP` has its own
  dwell timeout (`CELL_TIMEOUT_SLEEP_MS = 120000`, i.e. a periodic
  eDRX/PSM keep-alive wake target) distinct from the batching-driven
  wake -- see `docs/state_machines.md` section 3.

## What would need to happen before real numbers exist here

1. Physical hardware (nRF52840 DK, ESP32 dev board, nRF9160 DK or
   equivalent) and a current-measurement rig (e.g. Nordic Power Profiler
   Kit II or equivalent shunt-based profiler).
2. Real advertising/connection-interval/PSM/eDRX parameters configured
   via the platform SDK (not yet wired into `platform/prj.conf` beyond
   placeholder Kconfig entries).
3. A representative usage profile (connections/day, unlocks/day,
   telemetry batch frequency) to translate measured currents into a
   battery-life estimate -- battery life is a function of usage pattern,
   not just idle current, and should never be quoted without stating
   the assumed profile.

None of the above was performed in this development pass.
