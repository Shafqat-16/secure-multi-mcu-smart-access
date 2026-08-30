import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../models/connection_state.dart';
import '../services/ble/ble_device.dart';
import '../services/secure_pairing_store.dart';
import '../state/device_connection_view_model.dart';
import 'authentication_screen.dart';
import 'pairing_screen.dart';

/// Lists nearby BLE devices advertising the Secure Access Service and
/// lets the user pick one to connect to. What happens after connecting
/// depends on whether we've paired with that device id before.
class DeviceDiscoveryScreen extends StatefulWidget {
  const DeviceDiscoveryScreen({super.key});

  @override
  State<DeviceDiscoveryScreen> createState() => _DeviceDiscoveryScreenState();
}

class _DeviceDiscoveryScreenState extends State<DeviceDiscoveryScreen> {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      context.read<DeviceConnectionViewModel>().startScan();
    });
  }

  Future<void> _onDeviceTapped(DiscoveredBleDevice device) async {
    final connection = context.read<DeviceConnectionViewModel>();
    final pairingStore = context.read<SecurePairingStore>();

    try {
      await connection.connect(device.id);
    } catch (e) {
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Connection failed: $e')));
      }
      return;
    }
    if (!mounted) return;

    final paired = await pairingStore.readPairedDevice(device.id);
    if (!mounted) return;

    if (paired != null) {
      Navigator.of(context).push(MaterialPageRoute(builder: (_) => AuthenticationScreen(device: paired)));
    } else {
      Navigator.of(context).push(
        MaterialPageRoute(builder: (_) => PairingScreen(bleDeviceId: device.id, suggestedName: device.name)),
      );
    }
  }

  @override
  Widget build(BuildContext context) {
    final connection = context.watch<DeviceConnectionViewModel>();

    return Scaffold(
      appBar: AppBar(title: const Text('Nearby Locks')),
      body: Column(
        children: [
          if (connection.lastError != null)
            Padding(
              padding: const EdgeInsets.all(12),
              child: Text(connection.lastError!, style: const TextStyle(color: Colors.red)),
            ),
          if (connection.connectionState == BleConnectionState.scanning)
            const LinearProgressIndicator(),
          Expanded(
            child: connection.discoveredDevices.isEmpty
                ? const Center(child: Text('Searching for locks...'))
                : ListView.builder(
                    itemCount: connection.discoveredDevices.length,
                    itemBuilder: (context, index) {
                      final device = connection.discoveredDevices[index];
                      return ListTile(
                        leading: const Icon(Icons.lock_outline),
                        title: Text(device.name.isEmpty ? '(unnamed device)' : device.name),
                        subtitle: Text('${device.id} • RSSI ${device.rssi} dBm'),
                        trailing: connection.connectionState.isBusy
                            ? const SizedBox(width: 20, height: 20, child: CircularProgressIndicator(strokeWidth: 2))
                            : const Icon(Icons.chevron_right),
                        onTap: connection.connectionState.isBusy ? null : () => _onDeviceTapped(device),
                      );
                    },
                  ),
          ),
        ],
      ),
      floatingActionButton: FloatingActionButton(
        onPressed: () => context.read<DeviceConnectionViewModel>().startScan(),
        child: const Icon(Icons.refresh),
      ),
    );
  }
}
