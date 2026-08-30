import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../state/device_details_view_model.dart';

class FirmwareInformationScreen extends StatelessWidget {
  const FirmwareInformationScreen({super.key});

  @override
  Widget build(BuildContext context) {
    final details = context.watch<DeviceDetailsViewModel>();
    final firmware = details.firmwareInfo;

    return Scaffold(
      appBar: AppBar(title: const Text('Firmware Information')),
      body: firmware == null
          ? Center(child: Text(details.error ?? 'No firmware information loaded yet'))
          : ListView(
              children: [
                ListTile(title: const Text('Version'), subtitle: Text(firmware.versionString)),
                ListTile(title: const Text('Major'), subtitle: Text('${firmware.major}')),
                ListTile(title: const Text('Minor'), subtitle: Text('${firmware.minor}')),
                ListTile(title: const Text('Patch'), subtitle: Text('${firmware.patch}')),
                ListTile(title: const Text('Build ID'), subtitle: Text('${firmware.buildId}')),
              ],
            ),
    );
  }
}
