# Contributing

This is a portfolio/reference project, but it's built to be extended.
If you're picking it up:

## Repository layout

- `common/` -- shared, platform-independent C: wire protocol, crypto
  primitives, sequence/replay protection, generic FSM engine, ring
  buffer, event log, OTA state machine. Anything here must build and
  pass its host tests with plain `gcc`/`make` (no CMake dependency by
  design -- see `docs/testing_strategy.md`).
- `nrf52840/`, `esp32/`, `nrf9160/` -- one directory per MCU target,
  each with the same shape: portable application logic (host-testable),
  a `platform/` directory with the real SDK integration (Zephyr/ESP-IDF),
  and `tests/`.
- `mobile/` -- Flutter app.
- `simulation/` -- host-side simulator modeling the full chain.
- `tools/` -- Python developer tooling (protocol codec, fuzzer, packet
  generator, log decoder, memory report).
- `docs/` -- architecture documentation. Read `docs/system_architecture.md`
  first.

## Coding standards

**C** (`common/`, `nrf52840/`, `esp32/`, `nrf9160/` outside `platform/`):
C11, fixed-width integer types (`stdint.h`), no dynamic allocation, no
unsafe string functions (`strcpy`/`sprintf`/`gets`), explicit
`mcu_status_t` error returns (no silent failures), bounds-checked
buffers, Doxygen-style comments that explain *why* not *what*. Every new
module needs a host test binary under the owning subsystem's `tests/`
directory, added to that directory's `Makefile`, following the pattern
in `common/tests/test_framework.h`.

**Python** (`simulation/`, `tools/`): type hints, dataclasses over bare
dicts, no bare `except:`, `pytest` tests colocated with or under the
module they cover.

**Dart** (`mobile/`): null-safety, no business logic inside widgets
(read from ViewModels only), no hardcoded UUIDs/magic numbers outside
`gatt_service.dart`'s constants.

## Before submitting a change

1. Run the relevant test suite(s):
   - `cd common/tests && make test`
   - `cd nrf52840/tests && make test` (and `esp32/tests`, `nrf9160/tests`)
   - `pytest` from the repo root (simulation + tools)
   - `flutter test` (requires the Flutter SDK, not available in every dev
     environment -- see `mobile/README.md`)
2. If you touch the wire protocol (`common/include/mcu_protocol.h`,
   `mcu_messages.h`), update **all** mirrors in lockstep:
   `tools/protocol_test/mcu_protocol.py`, `mobile/lib/protocol/`,
   `docs/communication_protocol.md`, `docs/ble_gatt_reference.md`.
3. Never commit real credentials/keys. Cloud/config examples belong in
   `*.example.*` files (see `nrf9160/cloud/cloud_config.example.json`).
4. Keep the honesty convention: design targets vs. measured values are
   explicitly labeled everywhere (power, memory, timing). Don't blur
   that line when adding new claims.
