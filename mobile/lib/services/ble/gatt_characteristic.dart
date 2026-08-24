/// Characteristic UUIDs and metadata for the Secure Access Service, per
/// the authoritative table in `docs/ble_gatt_reference.md`. Every UUID in
/// the app is defined exactly once here -- no other file should hardcode
/// a `6e6c...` string.
library;

enum GattProperty { read, write, notify }

/// The 12 characteristics of the Secure Access Service
/// (`6e6c0001-...`), in the same order as `docs/ble_gatt_reference.md`.
enum GattCharacteristicId {
  deviceInformation(
    uuid: '6e6c0002-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read},
    maxLength: 6,
  ),
  firmwareVersion(
    uuid: '6e6c0003-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read},
    maxLength: 7,
  ),
  lockStatus(
    uuid: '6e6c0004-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read, GattProperty.notify},
    maxLength: 6,
  ),
  doorStatus(
    uuid: '6e6c0005-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read, GattProperty.notify},
    maxLength: 1,
  ),
  batteryStatus(
    uuid: '6e6c0006-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read, GattProperty.notify},
    maxLength: 1,
  ),
  authentication(
    uuid: '6e6c0007-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.write},
    maxLength: 20,
  ),
  challenge(
    uuid: '6e6c0008-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.notify},
    maxLength: 48,
  ),
  authenticationResponse(
    uuid: '6e6c0009-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.write},
    maxLength: 48,
  ),
  lockCommand(
    uuid: '6e6c000a-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.write},
    maxLength: 160,
  ),
  unlockCommand(
    uuid: '6e6c000b-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.write},
    maxLength: 160,
  ),
  eventLog(
    uuid: '6e6c000c-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read, GattProperty.notify},
    maxLength: 9,
  ),
  configuration(
    uuid: '6e6c000d-0000-4b1e-9a3d-8f1c2e4b7a00',
    properties: {GattProperty.read, GattProperty.write},
    maxLength: 5,
  );

  const GattCharacteristicId({
    required this.uuid,
    required this.properties,
    required this.maxLength,
  });

  final String uuid;
  final Set<GattProperty> properties;
  final int maxLength;

  bool get isReadable => properties.contains(GattProperty.read);
  bool get isWritable => properties.contains(GattProperty.write);
  bool get isNotifiable => properties.contains(GattProperty.notify);
}
