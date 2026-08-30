import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../models/paired_device.dart';
import '../state/auth_view_model.dart';
import '../widgets/primary_action_button.dart';
import 'home_screen.dart';

/// Runs the challenge/response handshake against an already-paired
/// device (the pairing key was already established and is read from
/// secure storage by [AuthViewModel.authenticate]; the user never
/// re-enters it here).
class AuthenticationScreen extends StatefulWidget {
  const AuthenticationScreen({super.key, required this.device});

  final PairedDevice device;

  @override
  State<AuthenticationScreen> createState() => _AuthenticationScreenState();
}

class _AuthenticationScreenState extends State<AuthenticationScreen> {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => _attempt());
  }

  Future<void> _attempt() async {
    final authViewModel = context.read<AuthViewModel>();
    await authViewModel.authenticate(bleDeviceId: widget.device.bleDeviceId, credentialId: widget.device.credentialId);
    if (!mounted) return;
    if (authViewModel.isAuthenticated) {
      Navigator.of(context).pushAndRemoveUntil(
        MaterialPageRoute(builder: (_) => const HomeScreen()),
        (route) => false,
      );
    }
  }

  @override
  Widget build(BuildContext context) {
    final authViewModel = context.watch<AuthViewModel>();

    return Scaffold(
      appBar: AppBar(title: Text(widget.device.displayName)),
      body: Center(
        child: Padding(
          padding: const EdgeInsets.all(24),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              const Icon(Icons.lock_outline, size: 56),
              const SizedBox(height: 16),
              Text('Authenticating with ${widget.device.displayName}...', textAlign: TextAlign.center),
              const SizedBox(height: 24),
              if (authViewModel.isBusy) const CircularProgressIndicator(),
              if (!authViewModel.isBusy && authViewModel.error != null) ...[
                Text(authViewModel.error!, style: const TextStyle(color: Colors.red), textAlign: TextAlign.center),
                const SizedBox(height: 16),
                PrimaryActionButton(label: 'Retry', onPressed: _attempt),
              ],
            ],
          ),
        ),
      ),
    );
  }
}
