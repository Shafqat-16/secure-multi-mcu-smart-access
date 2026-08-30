import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../state/device_details_view_model.dart';
import 'firmware_information_screen.dart';

class DeviceInformationScreen extends StatefulWidget {
  const DeviceInformationScreen({super.key});

  @override
  State<DeviceInformationScreen> createState() => _DeviceInformationScreenState();
}

class _DeviceInformationScreenState extends State<DeviceInformationScreen> {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => context.read<DeviceDetailsViewModel>().refresh());
  }

  @override
  Widget build(BuildContext context) {
    final details = context.watch<DeviceDetailsViewModel>();
    final info = details.deviceInfo;

    return Scaffold(
      appBar: AppBar(title: const Text('Device Information')),
      body: details.isBusy && info == null
          ? const Center(child: CircularProgressIndicator())
          : details.error != null && info == null
              ? Center(child: Text(details.error!, style: const TextStyle(color: Colors.red)))
              : ListView(
                  children: [
                    ListTile(title: const Text('Role'), subtitle: Text(info?.role?.displayName ?? 'Unknown')),
                    ListTile(title: const Text('Device ID'), subtitle: Text(info?.deviceIdHex ?? '--')),
                    ListTile(title: const Text('Protocol version'), subtitle: Text('${info?.protocolVersion ?? '--'}')),
                    const Divider(),
                    ListTile(
                      title: const Text('Firmware Information'),
                      trailing: const Icon(Icons.chevron_right),
                      onTap: () => Navigator.of(context).push(
                        MaterialPageRoute(builder: (_) => const FirmwareInformationScreen()),
                      ),
                    ),
                  ],
                ),
    );
  }
}
