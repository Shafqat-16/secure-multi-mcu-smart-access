# nRF52840 -- BLE & Access Control Controller

The nRF52840 is the primary local access-control and BLE controller: it
runs the GATT server the mobile app talks to, authenticates and
authorizes every command, owns the access-control state machine, and
relays validated lock/unlock commands to the ESP32 over UART.

## Layered architecture

```
BLE layer (ble/)
    -> Protocol layer (common/include/mcu_protocol.h, mcu_messages.h)
    -> Security layer (security/session.h, security/credential_store.h)
    -> Access-control layer (access_control/access_control_sm.h)
    -> Device communication layer (communication/uart_framer.h, common/include/mcu_link.h)
    -> Application state (src/device_app.h)
```

No layer reaches over another: BLE write callbacks never touch
`access_control_t` directly, they go through the security layer first
(`ble_auth_handler.c`, `ble_command_handler.c`); the access-control state
machine never touches BLE or UART directly, it only knows about events
(`access_control_event_t`) and an `event_log_t` to write to.

## Directory guide

| Directory | Contents |
|---|---|
| `access_control/` | The 10-state access-control FSM (`access_control_sm.h/.c`) -- see `docs/state_machines.md` |
| `security/` | `credential_store.h/.c` (provisioning/revocation) + `session.h/.c` (3-way mutual challenge-response, HKDF session keys, replay protection) |
| `ble/` | GATT service/UUID table (`ble_gatt_service.h`), a transport-agnostic notify abstraction (`ble_server.h`), and handlers gluing GATT writes to the security/access-control layers |
| `communication/` | `uart_framer.h/.c`: extracts candidate frames from the raw ESP32 UART byte stream (resync-on-noise, partial-frame handling) |
| `storage/` | `nvs_storage.h/.c`: credential persistence (de)serialization, backend-agnostic |
| `power/` | Advertising/sleep policy (design targets only, see `docs/power_management.md`) |
| `rtos/README.md` | The 7-task RTOS architecture (priorities, stacks, sync) |
| `src/device_app.h/.c` | Application-state layer wiring everything together |
| `platform/` | Zephyr / nRF Connect SDK application (real board build) |
| `tests/` | Host-side test suite (gcc + plain Makefile, no cmake) |

## What is build-verified vs. not

**Build-verified in this environment** (gcc, no physical hardware
needed): every module under `access_control/`, `security/`,
`ble/*_handler.c` + `ble_server.c` + `ble_gatt_service.c`,
`communication/uart_framer.c`, `storage/nvs_storage.c`, `power/power.c`,
and `src/device_app.c`, via `nrf52840/tests/` (6 binaries, run with
`cd nrf52840/tests && make test`). These cover the full authentication
handshake, authenticated lock/unlock commands, replay rejection, the
"a communication failure must never imply UNLOCKED" safety invariant,
credential persistence, and UART frame extraction from a noisy stream.

**NOT build-verified**: everything under `platform/` (`main.c`,
`zephyr_gatt_service.c`, `zephyr_uart_transport.c`,
`zephyr_storage_backend.c`). These were written against the nRF Connect
SDK / Zephyr v3.4 Bluetooth, UART-async, and NVS API conventions, but a
real `west build` was not run against them in this session (the nRF
Connect SDK toolchain IS present on this machine at `~/ncs/v3.4.0`, but
compiling and debugging a full Zephyr BLE application end-to-end was out
of scope for the time available here). Treat `platform/` as an
architecturally-correct starting point, not as verified firmware --
expect to need minor fixes (attribute-index bookkeeping in particular,
flagged inline in `zephyr_gatt_service.c`) on a first real build.

## Build (real hardware)

Requires the nRF Connect SDK (tested conceptually against v3.4.0) and
its `west` tool:

```sh
west build -b nrf52840dk/nrf52840 -d build/nrf52840 nrf52840/platform
west flash -d build/nrf52840
```

## Run host tests

```sh
cd nrf52840/tests
make test
```

## Security model summary

See `docs/security_architecture.md` for the full picture. In short: BLE
Secure Connections (`CONFIG_BT_SMP=y`) provides link-layer pairing, but
the application does **not** rely on that alone -- every lock/unlock
command additionally carries its own HMAC-SHA256 integrity tag and
replay-protected sequence number under a session key established via an
explicit 3-way challenge-response (`security/session.h`), so a
compromised/downgraded link-layer security mode cannot by itself
authorize a command.
