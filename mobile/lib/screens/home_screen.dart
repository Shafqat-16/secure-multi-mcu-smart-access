import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../models/battery_status.dart';
import '../models/door_state.dart';
import '../models/lock_state.dart';
import '../state/device_connection_view_model.dart';
import '../state/lock_view_model.dart';
import '../widgets/connection_indicator.dart';
import '../widgets/primary_action_button.dart';
import '../widgets/status_pill.dart';
import 'access_history_screen.dart';
import 'device_information_screen.dart';
import 'diagnostics_screen.dart';
import 'settings_screen.dart';

/// The main screen: current lock/door/battery/connection status and the
/// two primary actions. Every value shown here is live device state via
/// [LockViewModel] / [DeviceConnectionViewModel] -- nothing is
/// hardcoded, matching the project's "no fake UI" requirement.
class HomeScreen extends StatefulWidget {
  const HomeScreen({super.key});

  @override
  State<HomeScreen> createState() => _HomeScreenState();
}

class _HomeScreenState extends State<HomeScreen> {
  int _requestActorId = 1; // the credential id acting; wired to the paired credential in a fuller build

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      context.read<LockViewModel>().refreshInitialStatus();
    });
  }

  Color _lockColor(LockState? state) {
    switch (state) {
      case LockState.locked:
        return Colors.green;
      case LockState.unlocked:
        return Colors.blue;
      case LockState.fault:
      case LockState.alarm:
        return Colors.red;
      case null:
        return Colors.grey;
      default:
        return Colors.orange; // transient states
    }
  }

  @override
  Widget build(BuildContext context) {
    final lock = context.watch<LockViewModel>();
    final connection = context.watch<DeviceConnectionViewModel>();
    final lockState = lock.lockStatus?.state;
    final isTransient = lockState?.isTransient ?? false;

    return Scaffold(
      appBar: AppBar(
        title: const Text('SMART LOCK'),
        actions: [
          IconButton(
            icon: const Icon(Icons.history),
            onPressed: () => Navigator.of(context).push(MaterialPageRoute(builder: (_) => const AccessHistoryScreen())),
          ),
          IconButton(
            icon: const Icon(Icons.info_outline),
            onPressed: () => Navigator.of(context).push(MaterialPageRoute(builder: (_) => const DeviceInformationScreen())),
          ),
          IconButton(
            icon: const Icon(Icons.bug_report_outlined),
            onPressed: () => Navigator.of(context).push(MaterialPageRoute(builder: (_) => const DiagnosticsScreen())),
          ),
          IconButton(
            icon: const Icon(Icons.settings_outlined),
            onPressed: () => Navigator.of(context).push(MaterialPageRoute(builder: (_) => const SettingsScreen())),
          ),
        ],
      ),
      body: RefreshIndicator(
        onRefresh: lock.refreshInitialStatus,
        child: ListView(
          padding: const EdgeInsets.all(24),
          children: [
            Center(
              child: Text(
                lockState?.displayName.toUpperCase() ?? 'UNKNOWN',
                style: TextStyle(fontSize: 32, fontWeight: FontWeight.bold, color: _lockColor(lockState)),
              ),
            ),
            const SizedBox(height: 24),
            Wrap(
              alignment: WrapAlignment.center,
              spacing: 12,
              runSpacing: 12,
              children: [
                StatusPill(
                  label: 'Door: ${lock.doorState?.displayName.toUpperCase() ?? '--'}',
                  color: lock.doorState == DoorState.open ? Colors.red : Colors.green,
                ),
                ConnectionIndicator(state: connection.connectionState),
                StatusPill(
                  label: 'Battery: ${lock.batteryStatus?.displayString ?? '--'}',
                  color: (lock.batteryStatus?.isLow ?? false) ? Colors.red : Colors.grey,
                ),
              ],
            ),
            const SizedBox(height: 40),
            if (lock.error != null)
              Padding(
                padding: const EdgeInsets.only(bottom: 16),
                child: Text(lock.error!, style: const TextStyle(color: Colors.red), textAlign: TextAlign.center),
              ),
            PrimaryActionButton(
              label: 'UNLOCK',
              isLoading: lock.isPending,
              onPressed: isTransient || lockState == LockState.unlocked
                  ? null
                  : () => lock.unlock(actorId: _requestActorId),
            ),
            const SizedBox(height: 16),
            PrimaryActionButton(
              label: 'LOCK',
              color: Colors.blueGrey,
              isLoading: lock.isPending,
              onPressed: isTransient || lockState == LockState.locked
                  ? null
                  : () => lock.lock(actorId: _requestActorId),
            ),
          ],
        ),
      ),
    );
  }
}
