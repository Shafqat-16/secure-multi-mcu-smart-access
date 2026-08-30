import 'package:flutter/material.dart';
import 'package:provider/provider.dart';

import '../models/access_event.dart';
import '../state/history_view_model.dart';

/// Access/event history, newest first. Timestamps are shown as
/// "device time" (see AccessEvent.rawTimestamp doc) rather than a
/// calendar date, since the device clock base isn't wall-clock
/// calibrated on every MCU (only the nRF9160, via MSG_TIME_SYNC, is).
class AccessHistoryScreen extends StatefulWidget {
  const AccessHistoryScreen({super.key});

  @override
  State<AccessHistoryScreen> createState() => _AccessHistoryScreenState();
}

class _AccessHistoryScreenState extends State<AccessHistoryScreen> {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => context.read<HistoryViewModel>().refresh());
  }

  IconData _iconFor(AccessEvent event) {
    if (event.type == null) return Icons.help_outline;
    if (event.type!.isSecurityRelevant) return Icons.warning_amber_rounded;
    return Icons.check_circle_outline;
  }

  @override
  Widget build(BuildContext context) {
    final history = context.watch<HistoryViewModel>();
    final events = history.events.reversed.toList();

    return Scaffold(
      appBar: AppBar(title: const Text('Access History')),
      body: RefreshIndicator(
        onRefresh: history.refresh,
        child: history.isBusy && events.isEmpty
            ? const Center(child: CircularProgressIndicator())
            : events.isEmpty
                ? ListView(children: const [Padding(padding: EdgeInsets.all(32), child: Center(child: Text('No events yet')))])
                : ListView.separated(
                    itemCount: events.length,
                    separatorBuilder: (_, __) => const Divider(height: 1),
                    itemBuilder: (context, index) {
                      final event = events[index];
                      return ListTile(
                        leading: Icon(_iconFor(event), color: (event.type?.isSecurityRelevant ?? false) ? Colors.red : Colors.green),
                        title: Text(event.displayName),
                        subtitle: Text('device time: ${event.rawTimestamp}s   metadata: ${event.metadata}'),
                      );
                    },
                  ),
      ),
    );
  }
}
