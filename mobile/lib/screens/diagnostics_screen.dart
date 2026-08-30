import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../state/auth_view_model.dart';
import '../state/device_connection_view_model.dart';
import '../state/lock_view_model.dart';

/// Raw connection/session diagnostics -- intended for support/debugging,
/// not the everyday user. Shows exactly what the app currently believes
/// about the link and session, including the last error text from each
/// layer, so a support call can ask "what does Diagnostics say?"
class DiagnosticsScreen extends StatelessWidget {
  const DiagnosticsScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final connection = context.watch<DeviceConnectionViewModel>();
    final auth = context.watch<AuthViewModel>();
    final lock = context.watch<LockViewModel>();

    Widget row(String label, String value) => ListTile(
          dense: true,
          title: Text(label),
          trailing: Text(value, style: const TextStyle(fontFamily: 'monospace')),
        );

    return Scaffold(
      appBar: AppBar(title: const Text('Diagnostics')),
      body: ListView(
        children: [
          const Padding(padding: EdgeInsets.all(16), child: Text('Connection', style: TextStyle(fontWeight: FontWeight.bold))),
          row('State', connection.connectionState.name),
          row('Connected device', connection.connectedDeviceId ?? '--'),
          row('Last connection error', connection.lastError ?? '--'),
          const Divider(),
          const Padding(padding: EdgeInsets.all(16), child: Text('Session', style: TextStyle(fontWeight: FontWeight.bold))),
          row('Phase', auth.phase.name),
          row('Authenticated', auth.isAuthenticated.toString()),
          row('Last auth error', auth.error ?? '--'),
          const Divider(),
          const Padding(padding: EdgeInsets.all(16), child: Text('Lock/Door/Battery', style: TextStyle(fontWeight: FontWeight.bold))),
          row('Lock state (raw)', lock.lockStatus?.state?.name ?? '--'),
          row('Lock reason code', '${lock.lockStatus?.reasonCode ?? '--'}'),
          row('Last request id', '${lock.lockStatus?.requestId ?? '--'}'),
          row('Door state (raw)', lock.doorState?.name ?? '--'),
          row('Battery percent (raw)', lock.batteryStatus?.percent?.toString() ?? 'unknown'),
          row('Last lock/door/battery error', lock.error ?? '--'),
        ],
      ),
    );
  }
}
