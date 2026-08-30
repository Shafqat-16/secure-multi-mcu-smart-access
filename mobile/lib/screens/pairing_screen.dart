import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../models/paired_device.dart';
import '../state/auth_view_model.dart';
import 'home_screen.dart';

/// One-time pairing flow: the user supplies the credential id and
/// pairing key provisioned for this lock out-of-band (e.g. read from a
/// QR code or NFC tag shown during installation -- provisioning the tag
/// itself is outside this app's scope). This is the only place a
/// pairing key ever enters the app; from here on it lives only in
/// [SecurePairingStore]'s encrypted storage.
class PairingScreen extends StatefulWidget {
  const PairingScreen({super.key, required this.bleDeviceId, required this.suggestedName});

  final String bleDeviceId;
  final String suggestedName;

  @override
  State<PairingScreen> createState() => _PairingScreenState();
}

class _PairingScreenState extends State<PairingScreen> {
  final _formKey = GlobalKey<FormState>();
  final _nameController = TextEditingController();
  final _credentialIdController = TextEditingController();
  final _pairingKeyController = TextEditingController();
  String? _submitError;

  @override
  void initState() {
    super.initState();
    _nameController.text = widget.suggestedName;
  }

  Uint8List? _parseHexKey(String input) {
    final cleaned = input.replaceAll(RegExp(r'\s+'), '');
    if (cleaned.length != 64) return null; // 32 bytes, matching CREDENTIAL_KEY_LEN
    final bytes = Uint8List(32);
    for (var i = 0; i < 32; i++) {
      final byteStr = cleaned.substring(i * 2, i * 2 + 2);
      final value = int.tryParse(byteStr, radix: 16);
      if (value == null) return null;
      bytes[i] = value;
    }
    return bytes;
  }

  Future<void> _submit() async {
    if (!_formKey.currentState!.validate()) return;
    setState(() => _submitError = null);

    final pairingKey = _parseHexKey(_pairingKeyController.text)!;
    final device = PairedDevice(
      bleDeviceId: widget.bleDeviceId,
      displayName: _nameController.text.trim().isEmpty ? 'Smart Lock' : _nameController.text.trim(),
      credentialId: int.parse(_credentialIdController.text.trim()),
      pairedAt: DateTime.now(),
    );

    final authViewModel = context.read<AuthViewModel>();
    try {
      await authViewModel.pair(device: device, pairingKey: pairingKey);
    } catch (e) {
      // pair() does not funnel SecurePairingStore failures into
      // authViewModel.error -- see mobile/README.md "known limitations".
      if (mounted) setState(() => _submitError = e.toString());
      return;
    }

    if (!mounted) return;
    if (authViewModel.isAuthenticated) {
      Navigator.of(context).pushAndRemoveUntil(
        MaterialPageRoute(builder: (_) => const HomeScreen()),
        (route) => false,
      );
    } else {
      setState(() => _submitError = authViewModel.error ?? 'Pairing failed');
    }
  }

  @override
  Widget build(BuildContext context) {
    final authViewModel = context.watch<AuthViewModel>();

    return Scaffold(
      appBar: AppBar(title: const Text('Pair Lock')),
      body: Padding(
        padding: const EdgeInsets.all(16),
        child: Form(
          key: _formKey,
          child: ListView(
            children: [
              Text('Device: ${widget.bleDeviceId}', style: Theme.of(context).textTheme.bodySmall),
              const SizedBox(height: 16),
              TextFormField(
                controller: _nameController,
                decoration: const InputDecoration(labelText: 'Name for this lock'),
              ),
              const SizedBox(height: 12),
              TextFormField(
                controller: _credentialIdController,
                decoration: const InputDecoration(labelText: 'Credential ID'),
                keyboardType: TextInputType.number,
                validator: (value) => int.tryParse(value?.trim() ?? '') == null ? 'Enter a numeric credential id' : null,
              ),
              const SizedBox(height: 12),
              TextFormField(
                controller: _pairingKeyController,
                decoration: const InputDecoration(
                  labelText: 'Pairing key (64 hex chars)',
                  helperText: 'From the QR code / setup card provided with the lock',
                ),
                maxLines: 2,
                validator: (value) => _parseHexKey(value ?? '') == null ? 'Enter exactly 64 hex characters' : null,
              ),
              const SizedBox(height: 24),
              if (_submitError != null)
                Padding(
                  padding: const EdgeInsets.only(bottom: 12),
                  child: Text(_submitError!, style: const TextStyle(color: Colors.red)),
                ),
              ElevatedButton(
                onPressed: authViewModel.isBusy ? null : _submit,
                child: authViewModel.isBusy
                    ? const SizedBox(width: 20, height: 20, child: CircularProgressIndicator(strokeWidth: 2))
                    : const Text('Pair & Continue'),
              ),
            ],
          ),
        ),
      ),
    );
  }

  @override
  void dispose() {
    _nameController.dispose();
    _credentialIdController.dispose();
    _pairingKeyController.dispose();
    super.dispose();
  }
}
