import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import 'services/ble/authentication_service.dart';
import 'services/ble/ble_manager.dart';
import 'services/ble/device_status_service.dart';
import 'services/ble/lock_service.dart';
import 'services/secure_pairing_store.dart';
import 'state/auth_view_model.dart';
import 'state/device_connection_view_model.dart';
import 'state/device_details_view_model.dart';
import 'state/history_view_model.dart';
import 'state/lock_view_model.dart';
import 'screens/splash_screen.dart';

void main() {
  runApp(const SmartLockApp());
}

/// Composition root: one [BleManager] for the whole app lifetime, the
/// stateless BLE services built on top of it, and the ChangeNotifier
/// ViewModels screens actually bind to. Declared in dependency order --
/// each `create` below may safely `context.read` anything declared
/// earlier in this list, since Provider nests them in that order.
class SmartLockApp extends StatelessWidget {
  const SmartLockApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MultiProvider(
      providers: [
        Provider<BleManager>(create: (_) => ReactiveBleManager(), dispose: (_, m) => m.dispose()),
        Provider<SecurePairingStore>(create: (_) => SecurePairingStore()),
        ChangeNotifierProvider<DeviceConnectionViewModel>(
          create: (context) => DeviceConnectionViewModel(bleManager: context.read<BleManager>()),
        ),
        Provider<AuthenticationService>(
          create: (context) => AuthenticationService(bleManager: context.read<BleManager>()),
        ),
        Provider<DeviceStatusService>(
          create: (context) => DeviceStatusService(bleManager: context.read<BleManager>()),
        ),
        Provider<LockService>(
          create: (context) => LockService(bleManager: context.read<BleManager>()),
        ),
        ChangeNotifierProvider<AuthViewModel>(
          create: (context) => AuthViewModel(
            authenticationService: context.read<AuthenticationService>(),
            pairingStore: context.read<SecurePairingStore>(),
          ),
        ),
        ChangeNotifierProvider<LockViewModel>(
          create: (context) => LockViewModel(
            lockService: context.read<LockService>(),
            statusService: context.read<DeviceStatusService>(),
            sessionProvider: () => context.read<AuthViewModel>().session,
          ),
        ),
        ChangeNotifierProvider<DeviceDetailsViewModel>(
          create: (context) => DeviceDetailsViewModel(statusService: context.read<DeviceStatusService>()),
        ),
        ChangeNotifierProvider<HistoryViewModel>(
          create: (context) => HistoryViewModel(statusService: context.read<DeviceStatusService>()),
        ),
      ],
      child: MaterialApp(
        title: 'Smart Lock',
        theme: ThemeData(colorSchemeSeed: Colors.indigo, useMaterial3: true),
        darkTheme: ThemeData(colorSchemeSeed: Colors.indigo, brightness: Brightness.dark, useMaterial3: true),
        home: const SplashScreen(),
      ),
    );
  }
}
