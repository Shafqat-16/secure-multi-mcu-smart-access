# OTA (Firmware Update) Architecture

## State machine

Shared by all three MCU targets: `common/include/ota_sm.h/.c`, tested by
`common/tests/test_ota_sm.c` (19 assertions) and driven end-to-end for
the nRF9160 by `nrf9160/ota/ota_manager.c` (38 more assertions in
`nrf9160/tests/test_ota_manager.c`). Full transition diagram:
`docs/state_machines.md` section 4.

```
IDLE -> CHECKING -> AVAILABLE -> DOWNLOADING -> VERIFYING -> READY -> INSTALLING -> REBOOTING -> VALIDATING -> SUCCESS -> IDLE
                                       |failed         |failed                |failed                            |failed
                                       v               v                      v                                  v
                                     FAILED          FAILED                 FAILED                           ROLLBACK
                                       (all FAILED/ROLLBACK states return to IDLE via an explicit RESET event)
```

## Why the state machine and the download/verify mechanics are separate modules

`common/include/ota_sm.h` owns **only** the legal-transition graph and a
bounded validation-attempt counter -- it has no knowledge of HTTP,
MQTT, MCUboot, or flash. Each platform's `ota_manager.c`
(`nrf9160/ota/ota_manager.c` is the implemented example) drives that
state machine one step at a time through a small ops/vtable
(`ota_manager_ops_t`), so the actual download/verify/install/reboot
mechanics are pluggable:

- **Host tests** (`nrf9160/ota/ota_mock_ops.c`) inject success/failure at
  each step deterministically, without any network or flash access.
- **On-target**, the same vtable would be backed by the nRF Connect
  SDK's DFU/MCUboot APIs (sketched in `nrf9160/platform/src/ota_platform_ops.c`,
  not build-verified in this environment -- see `nrf9160/README.md`).

## Image metadata

`ota_image_metadata_t` (`common/include/ota_sm.h`): version
(major.minor.patch), a build id, size in bytes, and a SHA-256 content
hash -- mirrors `msg_firmware_info_t` on the wire (`MSG_FIRMWARE_INFO`,
`MSG_OTA_STATUS`) so a device can report exactly what it's running and
what it's about to install.

## Authenticity and integrity verification -- no custom crypto

This project does **not** implement its own image signature or
integrity verification. That is a deliberate, explicit boundary (stated
in both `ota_sm.h` and `ota_manager.h`'s header comments):

- **nRF52840 / nRF9160**: image authenticity is verified by **MCUboot**
  (the nRF Connect SDK's bootloader) during the swap performed after the
  `REBOOTING` state's reboot. `nrf52840/platform/prj.conf` and
  `nrf9160/platform/prj.conf` both enable `CONFIG_BOOTLOADER_MCUBOOT=y`.
  The `VERIFYING` state's `verify` callback in `ota_manager.c` is a
  test/inject hook and a streaming-integrity check on the *downloaded*
  bytes only -- the authoritative accept/reject decision belongs to
  MCUboot at boot time, surfaced back to the application as the
  `VALIDATING` health-check step's outcome.
- **ESP32**: the equivalent role is played by ESP-IDF's native OTA +
  secure boot / flash encryption.

## Update flow

1. **CHECKING**: triggered by `nrf9160/ota/ota_manager.c` once the
   cellular link reaches `CONNECTED` (see `docs/state_machines.md`
   section 3) -- OTA checks piggyback on an already-live connection
   rather than opening a dedicated one.
2. **AVAILABLE -> DOWNLOADING -> VERIFYING**: standard download +
   streaming-integrity check.
3. **READY -> INSTALLING -> REBOOTING**: the new image is written to the
   inactive MCUboot slot and the device reboots into it.
4. **VALIDATING**: post-reboot health check. `OTA_MAX_VALIDATION_ATTEMPTS`
   (3, in `common/include/ota_sm.h`) bounds how many consecutive
   health-check failures are tolerated before...
5. **ROLLBACK**: MCUboot's own swap-revert mechanism (triggered by the
   application declining to confirm the new image, per standard MCUboot
   usage) returns the device to the previously-known-good image.
6. **SUCCESS / FAILED / ROLLBACK all funnel back to IDLE** via an
   explicit `OTA_EVT_RESET`, ready for the next check cycle. There is no
   path that leaves the state machine "stuck" outside `IDLE` after an
   update attempt concludes, verified by
   `nrf9160/tests/test_ota_manager.c::test_second_cycle_after_reset_starts_clean`.

## Fault handling

See `docs/fault_handling.md`'s OTA row. In short: a download failure,
verification failure, install failure, or health-check failure each map
to a distinct `ota_error_t` value and drive the state machine to
`FAILED` or `ROLLBACK` respectively -- never silently retried in a loop,
and never left running the partially-installed image without a health
check.
