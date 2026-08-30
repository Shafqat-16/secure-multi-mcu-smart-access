# System Architecture

## Overview

```
 Mobile App (Flutter)
        |  BLE (custom GATT service, docs/ble_gatt_reference.md)
        v
 nRF52840  --  BLE peripheral, access control, security session
        |  UART (framed binary protocol, docs/communication_protocol.md)
        v
 ESP32  --  physical lock actuator, door sensor, safety monitor
        |  UART (same framed protocol, separate link/PSK)
        v
 nRF9160  --  LTE-M/NB-IoT gateway, telemetry batching, OTA
        |  MQTT/HTTPS (transport-agnostic, docs/communication_protocol.md's cloud section)
        v
      Cloud
```

Responsibilities are deliberately separated by trust boundary and
failure domain, not just by physical wiring:

- **nRF52840** is the only node that talks to the mobile app and the
  only node that authenticates a human. It owns the access-control
  workflow state machine (`docs/state_machines.md`) and never trusts a
  command it hasn't independently validated (integrity + replay +
  authorization), even though the phone already "authenticated."
- **ESP32** is the only node with a direct electrical connection to the
  motor and door sensor. It re-validates every command it receives --
  "the nRF52840 already validated it" is not sufficient, because the
  nRF52840 could be compromised, the link could be corrupted, or the
  command could simply not make sense given the door's current physical
  state (see the door-closed-before-locking invariant in
  `esp32/safety/lock_sm.h`).
- **nRF9160** has no direct control over the lock at all. It is a
  reporting/telemetry/OTA path only -- this is intentional: a compromised
  or spoofed cellular/cloud channel cannot be used to unlock the door,
  only to (at most) receive stale/wrong telemetry or attempt an OTA
  update, which is itself gated by bootloader signature verification
  (`docs/ota_architecture.md`).

## Layering within a single MCU (nRF52840 example)

```
BLE layer            (nrf52840/ble/)              -- wire bytes in/out of GATT characteristics
Protocol layer       (common/include/mcu_protocol.h, mcu_messages.h) -- frame/payload (de)serialization
Security layer       (nrf52840/security/)         -- authentication, session keys, replay protection
Access-control layer (nrf52840/access_control/)   -- the lock workflow state machine
Device comm layer    (nrf52840/communication/)    -- UART link to the ESP32
Application state    (nrf52840/src/device_app.c)  -- wires all of the above together
```

Each layer only depends on the one(s) below it, and every layer except
`platform/` (the concrete Zephyr/BLE-stack glue) is plain, portable
C11 that builds and is unit-tested on a host machine with `gcc` -- see
`nrf52840/tests/`. This is what makes `nrf52840/tests/test_device_app.c`
able to exercise the *entire* authenticate -> unlock -> ESP32-confirms
-> notify-mobile chain without any BLE hardware or SoftDevice/Zephyr BT
stack.

The same shape (portable core + thin platform glue + host tests) is
repeated in `esp32/` and `nrf9160/`.

## Shared foundation (`common/`)

All three MCU targets and the Python simulator/tools build against the
exact same wire format definitions:

- `common/include/mcu_protocol.h` + `mcu_messages.h` -- the binary frame
  and every payload struct (19 message types).
- `common/include/mcu_sequence.h` -- replay-protection sequence window.
- `common/include/mcu_link.h` -- the reliable stop-and-wait link engine
  (retry/backoff/ACK/NACK) used by both UART hops.
- `common/include/fsm.h` -- the generic static-transition-table engine
  every state machine in the project is built on (access control, ESP32
  lock/door, nRF9160 cellular, OTA) -- one engine, four independently
  tested state machines, no duplicated transition-validation logic.
- `common/include/event_log.h` -- the compact ring-buffer event log
  format shared by every MCU and decodable by `tools/log_decoder/`.

## Host-side simulation

`simulation/` re-implements the same protocol and state-machine logic in
Python (`simulation/device_simulator/`), wires simulated nodes together
with real byte-level framing on the nRF52840<->ESP32 hop
(`simulation/protocol_simulator/`), and drives 13 end-to-end scenarios
including fault injection (`simulation/scenarios/`, `simulation/fault_injection/`).
This is what lets the full multi-MCU architecture be exercised and
regression-tested without any physical hardware -- see
`docs/testing_strategy.md`.

## Repository structure

```
common/       shared C: protocol, security primitives, state-machine engine
nrf52840/     BLE + access control + security session
esp32/        lock actuator + door sensor + safety monitor
nrf9160/      cellular + telemetry + cloud + OTA
mobile/       Flutter app
simulation/   host-side simulator + fault injection + scenarios
tools/        Python developer tooling (codec, fuzzer, generator, decoder, memory report)
docs/         this documentation set
.github/      CI workflows
```
