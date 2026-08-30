import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../services/secure_pairing_store.dart';
import '../state/auth_view_model.dart';
import '../state/device_connection_view_model.dart';
import 'device_discovery_screen.dart';

class SettingsScreen extends StatelessWidget {
  const SettingsScreen({super.key});

  Future<void> _disconnect(BuildContext context) async {
    await context.read<DeviceConnectionViewModel>().disconnect();
    context.read<AuthViewModel>().reset();
    if (context.mounted) {
      Navigator.of(context).pushAndRemoveUntil(
        MaterialPageRoute(builder: (_) => const DeviceDiscoveryScreen()),
        (route) => false,
      );
    }
  }

  Future<void> _forgetDevice(BuildContext context) async {
    final connection = context.read<DeviceConnectionViewModel>();
    final deviceId = connection.connectedDeviceId;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Forget this lock?'),
        content: const Text('You will need to pair again with the setup key to reconnect.'),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Cancel')),
          TextButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Forget')),
        ],
      ),
    );
    if (confirmed != true) return;

    if (deviceId != null) {
      await context.read<SecurePairingStore>().forgetDevice(deviceId);
    }
    if (context.mounted) {
      await _disconnect(context);
    }
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: const Text('Settings')),
      body: ListView(
        children: [
          ListTile(
            leading: const Icon(Icons.bluetooth_disabled),
            title: const Text('Disconnect'),
            onTap: () => _disconnect(context),
          ),
          ListTile(
            leading: const Icon(Icons.delete_outline, color: Colors.red),
            title: const Text('Forget this lock', style: TextStyle(color: Colors.red)),
            onTap: () => _forgetDevice(context),
          ),
        ],
      ),
    );
  }
}
