/// App-specific BLE link lifecycle state (scan/connect/disconnect only).
///
/// This is NOT part of the wire protocol -- it is a mobile-UX state
/// machine layered on top of [BleManager]'s raw connection events, owned
/// by `DeviceConnectionViewModel`. Authentication is a deliberately
/// separate concern owned by `AuthViewModel` (see `protocol/session.
/// dart`'s `SessionPhase`) -- a device can be [connected] at the BLE
/// level while still being unauthenticated, which is exactly the state
/// `HomeScreen` uses to decide whether to route to `AuthenticationScreen`.
library;

enum BleConnectionState {
  disconnected,
  scanning,
  connecting,
  connected,
  disconnecting;

  bool get isBusy => switch (this) {
        BleConnectionState.scanning || BleConnectionState.connecting || BleConnectionState.disconnecting => true,
        _ => false,
      };

  String get displayName => switch (this) {
        BleConnectionState.disconnected => 'Disconnected',
        BleConnectionState.scanning => 'Scanning',
        BleConnectionState.connecting => 'Connecting',
        BleConnectionState.connected => 'Connected',
        BleConnectionState.disconnecting => 'Disconnecting',
      };
}
