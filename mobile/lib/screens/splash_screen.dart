import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../services/secure_pairing_store.dart';
import 'device_discovery_screen.dart';

/// Branding splash while we check whether a device has been paired
/// before. Does NOT attempt to auto-connect here -- BLE connect/auth
/// always happens explicitly from [DeviceDiscoveryScreen] /
/// AuthenticationScreen so the user can see and control that flow.
class SplashScreen extends StatefulWidget {
  const SplashScreen({super.key});

  @override
  State<SplashScreen> createState() => _SplashScreenState();
}

class _SplashScreenState extends State<SplashScreen> {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => _proceed());
  }

  Future<void> _proceed() async {
    // Touch the pairing store once so any storage-initialization error
    // surfaces here, on a screen with nothing else in flight, rather
    // than the first time a deeper screen happens to need it.
    try {
      await context.read<SecurePairingStore>().listPairedDevices();
    } catch (_) {
      // Non-fatal for the splash screen itself -- DeviceDiscoveryScreen
      // will surface it again if it actually needs the store.
    }
    if (!mounted) return;
    Navigator.of(context).pushReplacement(
      MaterialPageRoute(builder: (_) => const DeviceDiscoveryScreen()),
    );
  }

  @override
  Widget build(BuildContext context) {
    return const Scaffold(
      body: Center(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(Icons.lock_outline, size: 64),
            SizedBox(height: 16),
            Text('SMART LOCK', style: TextStyle(fontSize: 22, fontWeight: FontWeight.bold, letterSpacing: 2)),
            SizedBox(height: 24),
            CircularProgressIndicator(),
          ],
        ),
      ),
    );
  }
}
