# Host-Side Simulation

A complete, hardware-free model of the full system chain, built on the
same wire protocol the firmware uses (via `tools/protocol_test/mcu_protocol.py`)
rather than a shortcut that calls into device objects' Python methods
directly for the security-critical hops.

## Layout

- `device_simulator/` -- per-node models: `Nrf52840Device` (session +
  access-control + BLE-facing handshake, mirrors `nrf52840/src/device_app.c`),
  `Esp32Device` (lock/door state machine, mirrors `esp32/safety/lock_sm.c`),
  `Nrf9160Gateway` + `CloudBackend` (telemetry/alert prioritization and
  a mock cloud endpoint), `MobileApp` (the peer side of the 3-way
  handshake), plus shared primitives (`clock.py`, `crypto.py`,
  `credential_store.py`, `event_log.py`, `access_control_sm.py`, `session.py`).
- `protocol_simulator/` -- `transport.py` (a fault-injectable byte
  transport) and `harness.py` (wires every node together and exposes
  `tick()`/`pump()` to drive the simulation).
- `fault_injection/` -- composable per-frame fault modes (packet loss,
  duplication, corruption, invalid-auth-tag corruption, reordering,
  replay) attached to a `Transport` via a `FaultChain`.
- `scenarios/` -- end-to-end pytest scenarios exercising the composed
  system, including the fault modes above and device-level fault hooks
  (motor stuck/fault, door open, BLE disconnect, cellular/cloud
  unavailable).

## Why the nRF52840<->ESP32 hop uses real byte-level framing but the
mobile<->nRF52840 hop uses direct method calls

BLE's ATT layer already provides delivery reliability at the link
level; the interesting fault surface this project needs to demonstrate
is the *custom* UART protocol between the nRF52840 and the ESP32 (and
conceptually, the same protocol on the ESP32/nRF52840<->nRF9160 hop).
Modeling that hop with genuine `encode_frame`/`decode_frame` calls
through a lossy/corrupting `Transport` means fault injection there is
real wire-level fault injection, not a simulated shortcut -- see
`nrf52840_device.py`'s module docstring for the full rationale.

## Run

```sh
pytest simulation/scenarios -v
```
