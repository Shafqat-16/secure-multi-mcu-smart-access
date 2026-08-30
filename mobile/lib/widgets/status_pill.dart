import 'package:flutter/material.dart';

/// Small rounded label used throughout the Home/Diagnostics screens for
/// "LOCKED" / "CLOSED" / "CONNECTED" style status readouts, so every
/// screen renders these consistently instead of each hand-rolling a
/// Container/BoxDecoration.
class StatusPill extends StatelessWidget {
  const StatusPill({super.key, required this.label, required this.color});

  final String label;
  final Color color;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
      decoration: BoxDecoration(
        color: color.withOpacity(0.15),
        borderRadius: BorderRadius.circular(999),
        border: Border.all(color: color, width: 1),
      ),
      child: Text(
        label,
        style: TextStyle(color: color, fontWeight: FontWeight.w600, letterSpacing: 0.5),
      ),
    );
  }
}
