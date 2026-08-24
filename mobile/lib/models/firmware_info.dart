/// App-facing firmware version model, derived from `protocol/messages.
/// dart`'s `FirmwareInfoMessage` (Firmware Version characteristic).
library;

import '../protocol/messages.dart';

class FirmwareInfo {
  const FirmwareInfo({
    required this.major,
    required this.minor,
    required this.patch,
    required this.buildId,
  });

  final int major;
  final int minor;
  final int patch;
  final int buildId;

  factory FirmwareInfo.fromMessage(FirmwareInfoMessage message) {
    return FirmwareInfo(
      major: message.major,
      minor: message.minor,
      patch: message.patch,
      buildId: message.buildId,
    );
  }

  /// e.g. `1.4.2+10021`.
  String get versionString => '$major.$minor.$patch+$buildId';
}
