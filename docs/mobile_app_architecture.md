# Mobile Application Architecture

Full detail lives in `mobile/README.md` (including the build-status
honesty statement -- the Flutter SDK was not available in this
development environment, see that file before assuming any of this was
compiled/run). This document is the architectural summary referenced
from the top-level docs set.

## Layering

```
screens/   ---- reads from ----> state/ (ViewModels, ChangeNotifier)
                                       |
                                       v
                              services/ble/ (Authentication, DeviceStatus, Lock services)
                                       |
                                       v
                              services/ble/ble_manager.dart (abstract BleManager)
                                       |
                                       v
                              flutter_reactive_ble  (only ble_manager.dart imports this)

protocol/   ---- pure Dart, no Flutter imports, used by services/ble/* ----
   mcu_frame.dart, crc16.dart, hkdf.dart, messages.dart, session.dart, sequence.dart, byte_utils.dart
```

Screens never hold business logic and never import
`flutter_reactive_ble` directly -- every screen binds to a `ChangeNotifier`
ViewModel via `provider`'s `context.watch`/`context.read`, matching the
project-wide rule of keeping transport-facing code isolated (the same
discipline as `nrf52840/ble/` on the firmware side, see
`docs/system_architecture.md`'s layering section).

## Screens

Splash, DeviceDiscovery, Pairing, Authentication, Home, AccessHistory,
DeviceInformation, FirmwareInformation, Diagnostics, Settings -- see
`mobile/lib/screens/`. Home is the primary screen: live lock/door/
battery/connection status plus the two primary actions, all sourced
from `LockViewModel`/`DeviceConnectionViewModel`, never hardcoded.

## State management

`provider` (`ChangeNotifier` + `MultiProvider`/`Consumer`), composed
once in `mobile/lib/main.dart`. Chosen for minimal boilerplate given no
stated framework preference in the project brief; `bloc`/`riverpod`
would have been equally valid choices. Five ViewModels:

| ViewModel | Owns |
|---|---|
| `DeviceConnectionViewModel` | scan/connect/disconnect, `BleConnectionState` |
| `AuthViewModel` | pairing + the 3-way handshake, `SessionPhase`, the established `AppAuthSession` |
| `LockViewModel` | live lock/door/battery state + lock()/unlock() actions |
| `DeviceDetailsViewModel` | device info + firmware version (static per boot, explicit refresh) |
| `HistoryViewModel` | event log: initial page load + live notification stream |

## Protocol layer fidelity

`mobile/lib/protocol/mcu_frame.dart`'s `encode`/`decode` were written to
match `common/src/mcu_protocol.c`'s `mcu_frame_encode`/`_decode` field
for field: same SYNC bytes, same header layout, same CRC-16/CCITT-FALSE
computation, same HMAC-SHA256-truncated-to-8-bytes authentication tag.
`mobile/lib/protocol/session.dart` implements the same 3-way mutual
challenge/response and HKDF-SHA256 session-key derivation as
`nrf52840/security/session.c` -- see `docs/security_architecture.md`
for the protocol itself and `docs/communication_protocol.md` for the
exact byte layout both sides must agree on.

## GATT reference

`mobile/lib/services/ble/gatt_characteristic.dart` defines the 12
characteristic UUIDs/properties/max-lengths exactly once, sourced from
`docs/ble_gatt_reference.md` -- no screen or service hardcodes a UUID
string anywhere else in the app.

## Known limitations

See `mobile/README.md`'s "Known limitations" section (error-handling
asymmetries between `pair()`/`SecurePairingStore`, the provisional
`DoorState` byte mapping, untyped `LockStatus.reasonCode`, device-clock
vs. wall-clock event timestamps). These are documented explicitly rather
than silently left as bugs for a future maintainer to rediscover.
