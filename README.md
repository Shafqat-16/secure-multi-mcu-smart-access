# Secure Multi-MCU Smart Access System

A production-oriented connected smart-lock platform spanning three
microcontroller architectures, a Flutter mobile app, and a complete
host-side simulation and fault-injection test harness. Built as a
demonstration of professional embedded systems engineering: layered
architecture, authenticated/replay-protected protocols, formally
specified state machines, static memory budgets, and an honest,
non-fabricated account of what has and hasn't been validated.

![C](https://img.shields.io/badge/C-C11-blue)
![Python](https://img.shields.io/badge/Python-3.10%2B-blue)
![Flutter](https://img.shields.io/badge/Flutter-3.19%2B-blue)
![Tests](https://img.shields.io/badge/C%20assertions-918%20passing-brightgreen)
![Tests](https://img.shields.io/badge/pytest-118%20passing-brightgreen)
![License](https://img.shields.io/badge/license-MIT-lightgrey)

```
 Mobile App (Flutter)
        |  BLE -- custom GATT service, mutual challenge/response auth
        v
 nRF52840  --  BLE peripheral, access control, security session
        |  UART -- framed, sequenced, HMAC-authenticated binary protocol
        v
 ESP32  --  physical lock actuator, door sensor, safety monitor
        |  UART -- same protocol, independent link key
        v
 nRF9160  --  LTE-M/NB-IoT gateway, telemetry batching, OTA
        |  MQTT/HTTPS (transport-agnostic)
        v
      Cloud
```

## Key Capabilities

- **BLE**: custom 12-characteristic GATT service, MTU-aware framing (`docs/ble_gatt_reference.md`)
- **Embedded Security**: mutual challenge/response, HKDF-SHA256 per-session keys, HMAC-authenticated + replay-protected commands, escalating auth lockout (`docs/security_architecture.md`, `docs/threat_model.md`)
- **FreeRTOS/Zephyr architecture**: documented per-MCU task tables (priority/stack/period/sync) built on portable, host-tested application logic
- **nRF52840**: BLE + access-control state machine + credential management
- **ESP32**: safety-critical lock/door state machine with 5 documented, tested safety invariants
- **nRF9160**: cellular state machine, HIGH/MEDIUM/LOW event prioritization and batching, OTA
- **Cellular IoT**: bounded-retry connectivity state machine (never retries forever), PSM/eDRX-oriented power design
- **Mobile App**: real BLE service/protocol layers, ChangeNotifier state management, 10 screens, nothing hardcoded
- **Memory Optimization**: static allocation throughout, gcc-verified `sizeof()` report (`docs/memory_architecture.md`)
- **Low Power**: documented design targets, explicitly separated from (nonexistent, honestly labeled) measurements (`docs/power_management.md`)
- **OTA**: 12-state update state machine shared by all three MCUs, MCUboot/ESP-IDF-secure-boot-delegated verification, bounded rollback (`docs/ota_architecture.md`)
- **Fault Injection**: 13 end-to-end scenarios covering packet loss/duplication/corruption/replay/invalid-auth/timeouts/motor & sensor faults/cellular & cloud outages
- **Protocol Testing**: 918 C assertions + 118 Python tests + a 2000-iteration crash-free fuzz campaign against the frame decoder

## System Architecture

Full detail: `docs/system_architecture.md`. Each MCU has the same
internal shape -- portable, host-tested C core + a thin platform-SDK
adapter -- so the exact same protocol/security/state-machine code is
what's unit-tested on a development machine and what would run on
target hardware:

```
BLE/Comm layer  ->  Protocol layer  ->  Security layer  ->  Access-control/Safety layer  ->  Application state
```

## MCU Responsibilities

| MCU | Role | Never does |
|---|---|---|
| **nRF52840** | BLE GATT server, mobile authentication, access-control workflow, relays validated commands to the ESP32 | Trust a command without independently verifying its HMAC tag, sequence number, and credential authorization |
| **ESP32** | Physical actuator + door sensor + safety cross-checks | Blindly execute a command -- every command is revalidated against current physical state before the motor moves |
| **nRF9160** | Cellular connectivity, telemetry batching, security alerts, cloud, OTA | Actuate the lock -- it has no path to do so, by design |

## BLE GATT

12 characteristics under a custom 128-bit service UUID. Full table
(UUIDs, properties, payload sizes, error handling) in
`docs/ble_gatt_reference.md`. Summary:

| Characteristic | Properties | Payload |
|---|---|---|
| Device Information | Read | 6B |
| Firmware Version | Read | 7B |
| Lock Status | Read, Notify | 6B |
| Door Status | Read, Notify | 1B |
| Battery Status | Read, Notify | 1B |
| Authentication | Write | 20B |
| Challenge | Notify | 48B |
| Authentication Response | Write | 48B |
| Lock Command | Write | up to 160B (full authenticated frame) |
| Unlock Command | Write | up to 160B (full authenticated frame) |
| Event Log | Read, Notify | 9B |
| Configuration | Read, Write | 5B |

## Security Architecture

No custom cryptography -- standard, test-vector-verified primitives only
(SHA-256/FIPS 180-4, HMAC-SHA256/RFC 2104, HKDF-SHA256/RFC 5869, all
implemented from the published specifications and checked against
official test vectors in `common/tests/test_sha256.c`). Authentication,
authorization, integrity/replay, and credential management are four
explicitly separate concerns -- see `docs/security_architecture.md`.
Full threat model with mitigations and honestly-labeled residual risk:
`docs/threat_model.md`.

## Authentication Flow

```
Peer                                   nRF52840
 |--- AUTH_REQUEST{credential_id, nonce_a} -------------------->|
 |                                                               | derive session_key = HKDF(nonce_a||nonce_b, pairing_key)
 |<-- AUTH_RESPONSE{nonce_b, HMAC(session_key, nonce_a||nonce_b)}|
 | verify device's proof independently  |
 |--- AUTH_RESPONSE{nonce_a, HMAC(session_key, nonce_b||nonce_a)} ->|
 |                                                               | verify peer's proof (reversed nonce order -- defeats reflection)
 |<===================== session ESTABLISHED ====================>|
```

## MCU Communication Protocol

Custom binary framed protocol -- not plaintext commands -- shared by
every physical hop below the mobile app. Full spec:
`docs/communication_protocol.md`.

```
SYNC(2) VERSION(1) TYPE(1) FLAGS(1) SEQ(2) LEN(1) HEADER_CRC16(2) [PAYLOAD(0-128)] [AUTH_TAG(8)]
```

CRC-16/CCITT-FALSE header integrity (every frame) + HMAC-SHA256
truncated-to-8-byte authentication (state-changing frames) + a
32-entry sliding-window sequence tracker (replay protection, u16
wraparound-safe) + bounded stop-and-wait retry (3 attempts, linear
backoff, never infinite). 19 message types, 9 NACK reason codes.

## Lock State Machine

ESP32's `lock_sm.c` -- the most heavily tested single module in the
project (117 assertions). Full diagram and the 5 documented safety
invariants: `docs/state_machines.md`. Headline invariant: **a
communication or actuator failure can never produce an implicit
`UNLOCKED`** -- pinned down by
`nrf52840/tests/test_device_app.c::test_esp32_comm_timeout_never_implies_unlock`
and `simulation/scenarios/test_end_to_end.py::test_uart_packet_loss_never_yields_phantom_unlock`.

The nRF52840's 10-state access-control workflow and the nRF9160's
10-state cellular connectivity and shared 12-state OTA machines are
documented alongside it in the same file.

## FreeRTOS Architecture

Documented task tables (priority, stack, period, inputs/outputs,
synchronization) for all three MCUs: `nrf52840/rtos/README.md`,
`esp32/README.md`, `nrf9160/README.md`. Every task calls into portable,
independently host-tested application logic -- no business logic lives
in a task function or a BLE/UART interrupt callback anywhere in this
project.

## Memory Optimization

Static allocation throughout; zero dynamic allocation in the portable
application core. `docs/memory_architecture.md` reports real,
`gcc`-compiled `sizeof()` figures (not hand-computed) for every core
structure across all three MCUs, plus every message's exact wire size.
Regenerate anytime: `python -m tools.memory_report.report`.

## Power Management

Design-target-only, explicitly and structurally separated from
measurements (`docs/power_management.md`) -- no current consumption,
battery life, or RF range figures are claimed anywhere in this
repository, because none were measured (no physical hardware was
available in the development environment).

## Cellular IoT

`nrf9160/cellular/cellular_sm.c`: OFFLINE -> INITIALIZING -> SEARCHING
-> REGISTERING -> CONNECTED/TRANSMITTING/IDLE -> SLEEP, with a bounded
(5-attempt, escalating-backoff-to-5-minutes) ERROR/RECOVERY path that
never retries forever (247 test assertions). Event prioritization
(`nrf9160/telemetry/telemetry_batcher.c`): HIGH-priority security
events bypass batching entirely; MEDIUM/LOW batch into `MSG_TELEMETRY`
with a bounded, drop-oldest overflow policy.

## Cloud

Transport-agnostic message builders (`nrf9160/cloud/cloud_client.c`)
for heartbeat, security event, telemetry, device/firmware info.
Example (non-production) configuration:
`nrf9160/cloud/cloud_config.example.json`. No real credentials are
committed anywhere in this repository.

## OTA

12-state update flow shared by all three MCUs (`common/include/ota_sm.h`,
57 combined test assertions). No custom cryptographic verification --
image authenticity is delegated to MCUboot (nRF52840/nRF9160) / ESP-IDF
secure boot (ESP32), matching the project's no-custom-crypto policy.
Full flow: `docs/ota_architecture.md`.

## Mobile Application

Flutter app with a real, layered BLE client: `protocol/` (pure Dart
wire codec + session handshake, unit-testable without a device),
`services/ble/` (BleManager abstraction + Authentication/DeviceStatus/
Lock services), `state/` (5 ChangeNotifier ViewModels), `screens/` (10
screens, nothing hardcoded). **The Flutter SDK was not available in
this development environment** -- see `mobile/README.md`'s explicit
build-status section before assuming any of it was compiled or run.

## Fault Handling

The default failure behavior is always safe. Full fault -> mitigation
-> test mapping for BLE disconnects, invalid commands, auth failures,
replay attacks, malformed/corrupted packets, packet loss/duplication,
every kind of link timeout, motor/sensor faults, cellular/cloud
outages, low battery, watchdog resets, OTA failures, and storage
corruption: `docs/fault_handling.md`.

## Simulation

`simulation/` is a complete host-side model of the full chain (Mobile
App -> nRF52840 -> [framed UART, fault-injectable] -> ESP32, plus
nRF9160 -> Cloud), built on the same wire protocol as the firmware (not
a shortcut that bypasses it). 13 end-to-end scenarios drive it,
including deliberate packet loss, duplication, corruption, replay,
invalid authentication, motor/sensor faults, and cellular/cloud
outages -- see `simulation/scenarios/test_end_to_end.py`.

## Testing

| Suite | Count | Command |
|---|---|---|
| `common/tests` | 180 assertions, 12 binaries | `cd common/tests && make test` |
| `nrf52840/tests` | 79 assertions, 6 binaries | `cd nrf52840/tests && make test` |
| `esp32/tests` | 262 assertions, 6 binaries | `cd esp32/tests && make test` |
| `nrf9160/tests` | 397 assertions, 6 binaries | `cd nrf9160/tests && make test` |
| Python (`simulation` + `tools`) | 118 tests | `pytest` (from repo root) |
| Packet fuzzer | 2000+ iterations, 0 crashes | `python -m tools.packet_fuzzer.fuzzer --iterations 2000` |
| Flutter (`mobile/`) | written, **not executed** (no SDK in this environment) | `cd mobile && flutter test` |

**Total: 918 C assertions across 30 host-built test binaries, plus 118
Python tests, all passing as of the last run in this repository's git
history.** Full methodology and the "why no CMake/Unity" rationale:
`docs/testing_strategy.md`.

## Results

These are the only numbers this README claims, and every one is
reproducible by running the command in the table above -- nothing here
is asserted without a command you can run to check it yourself:

- 918/918 C test assertions passing (common + all three MCU targets)
- 118/118 Python tests passing (simulation + tooling)
- 0 crashes across a 2000-iteration adversarial fuzz campaign against the frame decoder
- 13/13 end-to-end fault-injection scenarios passing
- Max wire frame size: 160 bytes; max BLE characteristic payload: 160 bytes (Lock/Unlock Command)
- `event_log_t`: 792 bytes for a 64-entry ring buffer (gcc-verified)
- Not claimed anywhere: BLE/cellular range, battery life, current consumption, motor torque, RF performance, or any hardware-measured latency/reliability figure -- none were measured, because no physical hardware was available in this development environment.

## Repository Structure

```
common/       shared C: protocol, security primitives, generic FSM engine, event log, OTA state machine
nrf52840/     BLE + access control + security session      (ble/ security/ access_control/ communication/ storage/ power/ rtos/ platform/ tests/)
esp32/        lock actuator + door sensor + safety monitor  (actuator/ sensors/ communication/ safety/ storage/ power/ platform/ tests/)
nrf9160/      cellular + telemetry + cloud + OTA            (cellular/ telemetry/ alerts/ cloud/ ota/ power/ platform/ tests/)
mobile/       Flutter app                                   (lib/{protocol,services,models,state,screens,widgets}, test/)
simulation/   host-side simulator + fault injection + scenarios
tools/        protocol codec, packet generator/fuzzer, log decoder, memory report
docs/         architecture documentation (12 documents)
.github/      CI workflows (firmware-tests, python-tests, mobile-tests)
```

## Build

```sh
# Common + all three MCU targets (host, no vendor SDK required):
(cd common/tests && make test)
(cd nrf52840/tests && make test)
(cd esp32/tests && make test)
(cd nrf9160/tests && make test)

# Python:
pip install -r requirements.txt
pytest

# Mobile (requires the Flutter SDK -- not verified in this environment):
cd mobile && flutter pub get && flutter test

# Real hardware (requires the nRF Connect SDK / west, or ESP-IDF; NOT build-verified
# in this environment -- see nrf52840/README.md, esp32/README.md, nrf9160/README.md):
west build -b nrf52840dk/nrf52840 -d build/nrf52840 nrf52840/platform
west build -b nrf9160dk/nrf9160/ns -d build/nrf9160 nrf9160/platform
idf.py -C esp32/platform build -DIDF_TARGET=esp32
```

## Run

```sh
# Host-side end-to-end simulation:
pytest simulation/scenarios -v

# Decode a captured protocol log:
python -m tools.log_decoder.cli capture.hex --format hex

# Generate a test frame:
python -m tools.packet_generator.cli build --msg-type HEARTBEAT --field uptime_seconds=3600 --field free_resource_percent=80
```

## Engineering Decisions

Notable decisions made autonomously during development, each documented
in place with its rationale:

- **No CMake for host tests** -- plain per-directory Makefiles + a
  ~30-line dependency-free test harness, since this environment has
  `gcc`/`make` but no CMake and no vendored test framework
  (`docs/testing_strategy.md`).
- **Truncated 8-byte HMAC tag, not the full 32 bytes** -- trades
  2^-256 forgery resistance for 2^-64 (still infeasible for a
  low-bandwidth attacker) in exchange for wire-size, given the 128-byte
  max payload constraint (`docs/communication_protocol.md`).
- **`AUTHENTICATING` re-entered per unlock attempt, not per BLE session**
  -- models per-command cryptographic re-validation rather than a new
  network round trip; re-locking (the fail-safe direction) skips this
  state since the risk asymmetry doesn't warrant one
  (`docs/state_machines.md`).
- **Door position as a state-machine guard input, not a primary state**
  -- the door can open/close in almost any lock state; only its
  *interaction* with the commanded transition matters
  (`esp32/safety/lock_sm.h`).
- **A single shared `fsm.h` engine for four independent state machines**
  -- one static-transition-table validator, reused (not copy-pasted)
  across access-control, lock/door, cellular, and OTA.

## Security Considerations

Summarized in `docs/security_architecture.md` and `docs/threat_model.md`.
Headline points: application-layer authentication/integrity/replay
protection exists independently of and in addition to BLE link-layer
security; no custom cryptographic algorithms are used anywhere; OTA
image authenticity is delegated to the platform bootloader, not
reimplemented; residual risks (lost-phone credential compromise, RF
jamming, side-channel resistance, provisioning-process integrity) are
explicitly listed rather than glossed over.

## Limitations and Validation Scope

Stated plainly, once, here, rather than scattered as surprises:

- **No physical hardware was used at any point.** Every claim in this
  README about the three MCU targets refers to portable C code that
  builds and passes its test suite with host `gcc` -- not a firmware
  image flashed to and measured on real silicon.
- **The Zephyr/ESP-IDF platform-integration code** (`*/platform/`) was
  written to correct SDK API conventions but was not compiled against a
  real toolchain build in this pass (the nRF Connect SDK v3.4.0 toolchain
  IS installed in this development environment, but a full `west build`
  was judged out of scope for the time available; see each subsystem's
  README for the precise status).
- **The Flutter mobile app** was written and manually reviewed but never
  compiled, analyzed, or run -- no Flutter/Dart SDK was available.
- **No current consumption, battery life, BLE/cellular range, motor
  torque, or RF performance figures are claimed anywhere.** These
  require physical measurement equipment this environment did not have.
- What **is** validated: 918 C assertions, 118 Python tests, a
  2000-iteration fuzz campaign, and 13 end-to-end fault-injection
  scenarios, all runnable with the commands in this README.

## License

MIT -- see `LICENSE`.
