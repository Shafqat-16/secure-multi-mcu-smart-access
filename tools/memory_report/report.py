"""Generate a memory-footprint report by asking a real C compiler for
real sizeof() values, plus the independently-known wire-format sizes
from the protocol spec.

Why this is worth doing instead of just hardcoding numbers: static RAM
budget is exactly the kind of fact that silently drifts out of date the
moment someone adds a field to a struct, and a hand-maintained doc would
never catch that. Shelling out to `gcc -I common/include ...` to compile
a tiny probe program that calls sizeof() on the real project headers
means this report is regenerated from the actual current source, not
from what the source looked like when someone last updated a table by
hand.

Two categories of numbers are reported, and they are NOT the same thing
-- conflating them is a classic embedded-systems mistake:

  1. "Wire size" -- the number of bytes a message actually occupies on
     the UART/BLE link, per docs/communication_protocol.md and
     mcu_messages.c's mcu_pack_*/mcu_unpack_* helpers. These are taken
     directly from tools/protocol_test/mcu_protocol.py's *_MSG.WIRE_SIZE
     constants, which are themselves unit-tested against the C pack
     functions (see tools/protocol_test/test_mcu_protocol.py). No struct
     padding applies here because the wire format is manually packed
     byte by byte.

  2. "In-memory sizeof()" -- what a C compiler actually allocates for the
     corresponding struct (mcu_frame_t, event_log_t, access_control_t,
     ...) once natural alignment/padding is taken into account. This is
     the number that matters for the embedded targets' static RAM
     budget, and it is *always* >= the wire size for structs with mixed
     u8/u32 fields, because of alignment padding. This category is
     GCC-VERIFIED (real numbers from a real compiler on this host) --
     not hardcoded.

Caveat, stated plainly rather than glossed over: this probe compiles
with the *host* gcc (typically x86-64), not the target cross-compilers
(ARM GCC for nRF52840/nRF9160, Xtensa GCC for ESP32). All types involved
here are plain fixed-width (stdint.h) fields with no floating point and
no pointers inside the reported structs' payload-relevant portions, and
all three targets use standard 1/2/4-byte natural alignment for
u8/u16/u32 -- so in practice these sizes match the target builds. But
this is a documented assumption, not something this tool independently
verifies; a truly authoritative number would come from compiling with
each target's actual cross-compiler and flags.
"""
from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import List

REPO_ROOT = Path(__file__).resolve().parents[2]
COMMON_INCLUDE = REPO_ROOT / "common" / "include"
NRF52840_ACCESS_CONTROL = REPO_ROOT / "nrf52840" / "access_control"
NRF52840_SECURITY = REPO_ROOT / "nrf52840" / "security"
NRF9160_CELLULAR = REPO_ROOT / "nrf9160" / "cellular"
NRF9160_TELEMETRY = REPO_ROOT / "nrf9160" / "telemetry"
NRF9160_ALERTS = REPO_ROOT / "nrf9160" / "alerts"
ESP32_SAFETY = REPO_ROOT / "esp32" / "safety"
ESP32_STORAGE = REPO_ROOT / "esp32" / "storage"

sys.path.insert(0, str(REPO_ROOT)) if str(REPO_ROOT) not in sys.path else None
from tools.protocol_test import mcu_protocol as proto  # noqa: E402


@dataclass
class ProbeStruct:
    label: str
    c_type: str
    header: str
    note: str


# Structs probed via a real gcc compile (see build_and_run_probe()).
# `header` is the single #include needed to bring `c_type` into scope;
# header search paths are set up so every one of these resolves.
PROBE_STRUCTS: List[ProbeStruct] = [
    ProbeStruct("mcu_frame_header_t", "mcu_frame_header_t", "mcu_protocol.h", "Decoded frame header only (no payload)."),
    ProbeStruct("mcu_frame_t", "mcu_frame_t", "mcu_protocol.h", "Full decoded frame incl. max-size payload + auth tag buffers."),
    ProbeStruct("mcu_sequence_tracker_t", "mcu_sequence_tracker_t", "mcu_sequence.h", "Per-link inbound replay window."),
    ProbeStruct("mcu_sequence_generator_t", "mcu_sequence_generator_t", "mcu_sequence.h", "Per-link outbound sequence counter."),
    ProbeStruct("mcu_link_t", "mcu_link_t", "mcu_link.h", "Full reliable-link engine incl. one pending frame buffer."),
    ProbeStruct("event_record_t", "event_record_t", "event_log.h", "Single event-log entry (wire-identical to msg_event_t payload)."),
    ProbeStruct("event_log_t", "event_log_t", "event_log.h", f"Full ring buffer, EVENT_LOG_CAPACITY={proto.EVENT_LOG_CAPACITY} entries."),
    ProbeStruct("msg_hello_t", "msg_hello_t", "mcu_messages.h", "In-memory decoded HELLO payload struct."),
    ProbeStruct("msg_device_status_t", "msg_device_status_t", "mcu_messages.h", "In-memory decoded DEVICE_STATUS payload struct."),
    ProbeStruct("msg_auth_request_t", "msg_auth_request_t", "mcu_messages.h", "In-memory decoded AUTH_REQUEST payload struct."),
    ProbeStruct("msg_auth_response_t", "msg_auth_response_t", "mcu_messages.h", "In-memory decoded AUTH_RESPONSE payload struct."),
    ProbeStruct("msg_lock_command_t", "msg_lock_command_t", "mcu_messages.h", "In-memory decoded LOCK/UNLOCK_COMMAND payload struct."),
    ProbeStruct("msg_telemetry_t", "msg_telemetry_t", "mcu_messages.h", "In-memory decoded TELEMETRY payload struct, max 8 samples."),
    ProbeStruct("credential_t", "credential_t", "credential_store.h", "Single provisioned credential entry."),
    ProbeStruct("credential_store_t", "credential_store_t", "credential_store.h", "Full credential table, CREDENTIAL_STORE_MAX_ENTRIES entries."),
    ProbeStruct("session_context_t", "session_context_t", "session.h", "nRF52840 secure session state (keys, nonces, sequence trackers)."),
    ProbeStruct("access_control_t", "access_control_t", "access_control_sm.h", "nRF52840 lock-workflow state machine instance."),
    ProbeStruct("cellular_sm_t", "cellular_sm_t", "cellular_sm.h", "nRF9160 cellular connectivity state machine instance."),
    ProbeStruct("telemetry_batcher_t", "telemetry_batcher_t", "telemetry_batcher.h", "nRF9160 event-prioritization/batching queue (HIGH/MEDIUM/LOW)."),
    ProbeStruct("alert_manager_t", "alert_manager_t", "alert_manager.h", "nRF9160 HIGH-priority alert dedup/rate-limit table."),
    ProbeStruct("ota_context_t", "ota_context_t", "ota_sm.h", "Shared OTA state machine instance (used by all three MCU targets)."),
    ProbeStruct("lock_sm_t", "lock_sm_t", "lock_sm.h", "ESP32 lock/door state machine instance."),
    ProbeStruct("local_event_buffer_t", "local_event_buffer_t", "local_event_buffer.h", "ESP32 local event buffer (wraps event_log_t for offline diagnostics)."),
]

_HEADER_TO_EXTRA_INCLUDE_DIR = {
    "credential_store.h": NRF52840_SECURITY,
    "session.h": NRF52840_SECURITY,
    "access_control_sm.h": NRF52840_ACCESS_CONTROL,
    "cellular_sm.h": NRF9160_CELLULAR,
    "telemetry_batcher.h": NRF9160_TELEMETRY,
    "alert_manager.h": NRF9160_ALERTS,
    "lock_sm.h": ESP32_SAFETY,
    "local_event_buffer.h": ESP32_STORAGE,
}


class GccUnavailableError(RuntimeError):
    pass


def _generate_probe_source(structs: List[ProbeStruct]) -> str:
    headers = sorted({s.header for s in structs})
    include_lines = "\n".join(f"#include <{h}>" for h in headers)
    print_lines = "\n".join(
        f'    printf("{s.label}\\t%zu\\n", sizeof({s.c_type}));' for s in structs
    )
    return f"""/* Auto-generated by tools/memory_report/report.py -- do not edit by hand. */
#include <stdio.h>
{include_lines}

int main(void) {{
{print_lines}
    return 0;
}}
"""


def build_and_run_probe(structs: List[ProbeStruct] = PROBE_STRUCTS) -> dict[str, int]:
    """Compile and run the sizeof() probe with real gcc. Returns
    {label: size_in_bytes}. Raises GccUnavailableError if gcc is missing
    (callers may fall back to the wire-size-only report in that case)."""
    if shutil.which("gcc") is None:
        raise GccUnavailableError("gcc not found on PATH")

    include_dirs = {COMMON_INCLUDE}
    for s in structs:
        extra = _HEADER_TO_EXTRA_INCLUDE_DIR.get(s.header)
        if extra:
            include_dirs.add(extra)

    source = _generate_probe_source(structs)

    with tempfile.TemporaryDirectory(prefix="mcu_memory_probe_") as tmpdir:
        tmp = Path(tmpdir)
        c_file = tmp / "probe.c"
        bin_file = tmp / "probe"
        c_file.write_text(source)

        cmd = ["gcc", "-std=c11", "-Wall", "-o", str(bin_file), str(c_file)]
        for d in sorted(include_dirs):
            cmd += ["-I", str(d)]

        compile_result = subprocess.run(cmd, capture_output=True, text=True)
        if compile_result.returncode != 0:
            raise GccUnavailableError(
                f"gcc compile failed:\ncmd={' '.join(cmd)}\nstdout={compile_result.stdout}\nstderr={compile_result.stderr}"
            )

        run_result = subprocess.run([str(bin_file)], capture_output=True, text=True, check=True)

    sizes: dict[str, int] = {}
    for line in run_result.stdout.splitlines():
        label, _, size_str = line.partition("\t")
        if label:
            sizes[label] = int(size_str)
    return sizes


# ---------------------------------------------------------------------------
# Wire sizes (independently known from the protocol spec / mcu_messages.c,
# cross-checked by tools/protocol_test/test_mcu_protocol.py's round-trip
# tests -- not gcc-verified, since there's no "compiling" a wire format).
# ---------------------------------------------------------------------------
WIRE_SIZE_TABLE = [
    ("HELLO", proto.HelloMsg.WIRE_SIZE),
    ("DEVICE_STATUS", proto.DeviceStatusMsg.WIRE_SIZE),
    ("AUTH_REQUEST", proto.AuthRequestMsg.WIRE_SIZE),
    ("AUTH_RESPONSE", proto.AuthResponseMsg.WIRE_SIZE),
    ("LOCK_COMMAND / UNLOCK_COMMAND", proto.LockCommandMsg.WIRE_SIZE),
    ("LOCK_STATUS", proto.LockStatusMsg.WIRE_SIZE),
    ("DOOR_STATUS", proto.DoorStatusMsg.WIRE_SIZE),
    ("EVENT", proto.EventMsg.WIRE_SIZE),
    ("CONFIGURATION", proto.ConfigurationMsg.WIRE_SIZE),
    ("NACK", proto.NackMsg.WIRE_SIZE),
    ("ACK", proto.AckMsg.WIRE_SIZE),
    ("HEARTBEAT", proto.HeartbeatMsg.WIRE_SIZE),
    ("ERROR", proto.ErrorMsg.WIRE_SIZE),
    ("FIRMWARE_INFO", proto.FirmwareInfoMsg.WIRE_SIZE),
    ("OTA_STATUS", proto.OtaStatusMsg.WIRE_SIZE),
    ("TELEMETRY (1 sample)", 1 + proto.TelemetrySample.WIRE_SIZE),
    (f"TELEMETRY (max {proto.TELEMETRY_MAX_SAMPLES} samples)", 1 + proto.TELEMETRY_MAX_SAMPLES * proto.TelemetrySample.WIRE_SIZE),
    ("ALERT", proto.AlertMsg.WIRE_SIZE),
    ("TIME_SYNC", proto.TimeSyncMsg.WIRE_SIZE),
    ("Frame header (before payload)", proto.HEADER_LEN),
    ("Frame header + AUTH_TAG overhead", proto.HEADER_LEN + proto.AUTH_TAG_LEN),
    ("Max total frame (header + max payload + auth tag)", proto.MAX_FRAME_LEN),
]


def render_markdown(gcc_sizes: dict[str, int] | None, gcc_error: str | None) -> str:
    lines: List[str] = []
    lines.append("# Memory / Wire-Size Report")
    lines.append("")
    lines.append(
        "Generated by `tools/memory_report/report.py`. See that module's docstring "
        "for the full methodology and caveats; summary below."
    )
    lines.append("")

    lines.append("## Wire sizes (on-the-wire byte counts, independently known from the protocol spec)")
    lines.append("")
    lines.append("These come from `tools/protocol_test/mcu_protocol.py`'s `*_MSG.WIRE_SIZE` "
                  "constants, which are round-trip tested against the C `mcu_pack_*`/`mcu_unpack_*` "
                  "byte layouts in `tools/protocol_test/test_mcu_protocol.py`. No struct padding "
                  "applies -- the wire format is manually packed byte by byte.")
    lines.append("")
    lines.append("| Message | Wire size (bytes) |")
    lines.append("|---|---|")
    for name, size in WIRE_SIZE_TABLE:
        lines.append(f"| {name} | {size} |")
    lines.append("")

    lines.append("## In-memory `sizeof()` (GCC-verified on this host)")
    lines.append("")
    if gcc_sizes is not None:
        lines.append(
            f"Verified by compiling a generated probe with the real host `gcc` against the "
            f"actual headers in `common/include/`, `nrf52840/access_control/`, "
            f"`nrf52840/security/`, `nrf9160/cellular/`, `nrf9160/telemetry/`, "
            f"`nrf9160/alerts/`, `esp32/safety/` and `esp32/storage/` -- these are genuine "
            f"compiler output, not hardcoded. Host toolchain: see `gcc --version` at report-generation "
            f"time. Cross-compiler sizes for the ARM/Xtensa targets are expected to match "
            f"(all fields are fixed-width stdint types with standard alignment) but were **not** "
            f"independently verified by this run -- see the module docstring caveat."
        )
        lines.append("")
        lines.append("| Struct | sizeof (bytes) | Note |")
        lines.append("|---|---|---|")
        for s in PROBE_STRUCTS:
            size = gcc_sizes.get(s.label, "?")
            lines.append(f"| `{s.c_type}` | {size} | {s.note} |")
    else:
        lines.append(
            "**gcc was not available / the probe failed to compile** -- in-memory sizeof() "
            "figures below are NOT independently verified and are omitted rather than guessed. "
            f"Error: `{gcc_error}`"
        )
    lines.append("")

    return "\n".join(lines) + "\n"


def generate_report() -> str:
    try:
        sizes = build_and_run_probe()
        return render_markdown(sizes, None)
    except GccUnavailableError as exc:
        return render_markdown(None, str(exc))


def main() -> int:
    report = generate_report()
    out_path = Path(__file__).parent / "report_output.md"
    out_path.write_text(report)
    print(f"wrote {out_path}")
    print()
    print(report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
