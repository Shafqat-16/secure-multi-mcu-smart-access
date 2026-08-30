# Mobile App (Flutter)

Companion app for the Secure Multi-MCU Smart Access System: discovers
the lock over BLE, runs the mutual challenge/response handshake,
displays live lock/door/battery/connection status, and issues signed
lock/unlock commands.

## Build status -- read this first

**The Flutter/Dart SDK is not installed in the environment this app was
developed in.** No `flutter pub get`, `flutter analyze`, `flutter test`,
or `flutter run` was executed against this code. Every file was written
and manually re-reviewed for syntax, null-safety, and import
correctness, and the wire-format logic in `lib/protocol/` was
cross-checked field-by-field against the C implementation in
`common/include/mcu_messages.h` / `common/src/mcu_messages.c` and the
Python mirror in `tools/protocol_test/mcu_protocol.py` -- but none of
that is a substitute for an actual compile. Treat this as a complete,
carefully-written starting point, not as verified-working code, until
someone runs:

```sh
cd mobile
flutter pub get
flutter analyze
flutter test
flutter run
```

Flutter 3.19+ / Dart 3.3+ (`environment:` in `pubspec.yaml`), null-safety
throughout.

## Architecture

```
lib/
  protocol/    pure Dart, zero Flutter imports: wire frame encode/decode,
               CRC-16, payload structs, HKDF, the 3-way handshake state
               machine (session.dart). Unit-testable without a device.
  services/
    ble/       BleManager abstraction (only ble_manager.dart imports
               flutter_reactive_ble) + Authentication/DeviceStatus/Lock
               services built on it.
    secure_pairing_store.dart   encrypted-at-rest pairing key storage
  models/      plain data classes the UI binds to (LockState, DoorState,
               BatteryStatus, DeviceInfo, FirmwareInfo, AccessEvent, ...)
  state/       ChangeNotifier ViewModels: DeviceConnectionViewModel,
               AuthViewModel, LockViewModel, DeviceDetailsViewModel,
               HistoryViewModel
  screens/     Splash, DeviceDiscovery, Pairing, Authentication, Home,
               AccessHistory, DeviceInformation, FirmwareInformation,
               Diagnostics, Settings
  widgets/     small reusable pieces (StatusPill, PrimaryActionButton,
               ConnectionIndicator)
  main.dart    composition root (Provider wiring)
```

Screens never talk to BLE directly and never hold business logic --
they read from a ViewModel and call its methods. ViewModels never touch
`flutter_reactive_ble` directly -- they call a `BleManager`/service.
This is the same "no logic in the transport-facing layer" discipline as
`nrf52840/ble/` on the firmware side.

## Protocol & GATT reference

See `docs/ble_gatt_reference.md` for the authoritative characteristic
table (UUIDs, properties, payload sizes) and
`docs/communication_protocol.md` for the underlying wire format. This
app is a direct client of both -- `lib/services/ble/gatt_characteristic.dart`
defines the UUID constants once, and `lib/protocol/` implements the
exact same frame layout as the firmware.

## Security model (summary)

Pairing establishes a long-lived, per-device pairing key (provisioned
out-of-band -- see the Pairing screen -- and stored via
`flutter_secure_storage`, i.e. Keychain/Keystore-backed). Every
connection then runs a fresh 3-way mutual challenge/response
(`lib/protocol/session.dart`) deriving a new session key via
HKDF-SHA256, so a compromised session key from one connection never
exposes the pairing key or any other session. Lock/unlock commands
carry their own HMAC-SHA256 tag and replay-protected sequence number
under that session key -- BLE Secure Connections pairing (if used at
the OS/plugin level) is defense-in-depth on top of this, not a
substitute for it. A lost phone or leaked pairing key is a real
compromise of that one credential; revoking it is a `credential_store`
operation on the nRF52840 (see `nrf52840/security/credential_store.h`),
not something this app can undo remotely by itself. Full threat
modeling lives in `docs/threat_model.md`.

## Known limitations

- `AuthViewModel.pair()` does not catch `SecurePairingStore` failures
  internally (by design, to keep storage errors distinct from
  authentication errors) -- `PairingScreen` wraps the call itself. Any
  future caller of `pair()` must do the same.
- `DoorState` and `LockStatus.reason` now mirror the firmware's real
  `lock_door_state_t` / `actuator_result_t` enums (see the doc comments
  in `lib/models/door_state.dart` / `lib/models/lock_state.dart`) --
  both were provisional guesses in an earlier pass and were corrected
  once the ESP32/nRF52840 code defining them was available.
- Event timestamps are device-clock seconds, not wall-clock -- see
  `AccessEvent.rawTimestamp`'s doc comment before formatting them as a
  calendar date anywhere new.

## Run tests (once Flutter is available)

```sh
cd mobile
flutter test                 # widget/integration tests (none require real BLE hardware)
dart test test/protocol      # pure-Dart protocol tests via package:test
```
