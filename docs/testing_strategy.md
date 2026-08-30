# Testing Strategy

## Why no CMake, no Unity/CMock

This environment has `gcc`, `make`, and `python3`, but no `cmake` and no
vendored C test framework. Rather than fight the environment, every C
test binary is built with a plain per-directory `Makefile` (see
`common/tests/Makefile` for the canonical pattern, copied into
`nrf52840/tests/`, `esp32/tests/`, `nrf9160/tests/`) and a ~30-line
dependency-free test harness (`common/tests/test_framework.h`:
`TEST_ASSERT`, `TEST_ASSERT_EQ`, `RUN_TEST`, `TEST_SUMMARY`). This is
intentionally simple: it has zero setup cost, works identically in CI
and locally, and every test binary is a single `gcc` invocation you can
copy-paste and run standalone.

## Test layers

```
                    simulation/scenarios/          (13 end-to-end, Python)
                           ^
        simulation/device_simulator/ + fault_injection/  (Python, mirrors the C logic)
                           ^
   tools/protocol_test/, packet_fuzzer/, packet_generator/, log_decoder/, memory_report/
                           ^
common/tests/  nrf52840/tests/  esp32/tests/  nrf9160/tests/    (C, host gcc, one Makefile each)
```

Lower layers test units in isolation (a single state machine, a single
codec function); the scenario layer tests the *composition* of those
units across simulated node boundaries, including deliberate fault
injection. Both layers matter: a unit test proves `lock_sm.c`'s
door-open guard works in isolation; a scenario test proves the mobile
app, the nRF52840, and the ESP32 actually agree on what "a legitimate
unlock command" looks like end-to-end, including when the link between
them is lossy.

## Current results (regenerate any time -- these are not static claims)

```sh
# C, per subsystem:
(cd common/tests   && make test)   # 12 binaries, 180 assertions
(cd nrf52840/tests && make test)   #  6 binaries,  79 assertions
(cd esp32/tests    && make test)   #  6 binaries, 262 assertions
(cd nrf9160/tests  && make test)   #  6 binaries, 397 assertions
# Total: 30 C test binaries, 918 assertions, 0 failures.

# Python (from repo root):
pytest tools simulation             # 118 tests, 0 failures
```

The counts above were produced by actually running these commands in
this environment as part of building this repository -- see the git
history for the commits where each subsystem's suite went green. If you
add a module, add its test binary/pytest file and these counts will
change; don't hand-edit this table without re-running the commands.

## Fuzz testing

`tools/packet_fuzzer/` feeds `decode_frame()` deliberately mutated
frames (bit flips, truncation, sync/length/sequence corruption) and
asserts it **only ever** returns a well-defined `McuStatus` error or a
successfully-decoded frame -- never an unhandled exception, never a
hang. A representative run:

```sh
python -m tools.packet_fuzzer.fuzzer --iterations 2000
# fuzzer: 2000 iterations, seed=1234, accepted=138, rejected=1862, crashes=0
```

This directly validates the "malformed MCU packet" fault-handling
requirement (`docs/fault_handling.md`) against a much larger and more
adversarial input space than the hand-written unit tests alone.

## Mobile (Flutter) -- not executed in this environment

`mobile/test/` contains pure-Dart protocol/model tests
(`package:test`, no Flutter widget harness needed for those) written to
the same standard as the rest of the suite, but **no Flutter/Dart SDK
was installed in this development environment**, so `flutter test` was
never actually run. See `mobile/README.md`'s "Build status" section for
the full honesty statement and the exact commands to run once a real
SDK is available. Do not read the existence of `mobile/test/` files as
evidence they currently pass -- they were written carefully and
cross-checked by hand against the C/Python wire-format implementations,
which is a meaningfully weaker guarantee than a real compiler/test run.

## What CI actually runs

See `.github/workflows/`. CI is deliberately hardware-independent: it
installs gcc/python/(where available) flutter, builds and runs the
same commands listed above, and fails the build on any non-zero exit
code. No physical device, emulator flashing, or hardware-in-the-loop
step exists anywhere in this project's CI, consistent with the honesty
convention that nothing here claims to be hardware-tested.
