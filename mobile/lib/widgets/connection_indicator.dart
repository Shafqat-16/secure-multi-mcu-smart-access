import 'package:flutter/material.dart';

import '../models/connection_state.dart';
import 'status_pill.dart';

/// Renders a [BleConnectionState] as a colored [StatusPill] -- the one
/// place that maps connection states to colors, so Home/Diagnostics
/// never disagree on what "connected" looks like.
class ConnectionIndicator extends StatelessWidget {
  const ConnectionIndicator({super.key, required this.state});

  final BleConnectionState state;

  @override
  Widget build(BuildContext context) {
    final Color color;
    switch (state) {
      case BleConnectionState.connected:
        color = Colors.green;
        break;
      case BleConnectionState.connecting:
      case BleConnectionState.scanning:
        color = Colors.orange;
        break;
      case BleConnectionState.disconnecting:
      case BleConnectionState.disconnected:
        color = Colors.grey;
        break;
    }
    return StatusPill(label: state.displayName.toUpperCase(), color: color);
  }
}
