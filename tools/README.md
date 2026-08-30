# Developer Tools

Python tooling built on `tools/protocol_test/mcu_protocol.py`, the
canonical Python mirror of the C wire protocol
(`common/include/mcu_protocol.h` / `mcu_messages.h`).

| Tool | Purpose | Example |
|---|---|---|
| `protocol_test/` | The wire-format codec itself (encode/decode, CRC-16, sequence tracking, every payload struct) plus its own test suite | `pytest tools/protocol_test` |
| `packet_generator/` | Build valid or intentionally-malformed frames from the CLI or a JSON spec; generates cross-checkable test vectors | `python -m tools.packet_generator.cli build --msg-type HEARTBEAT --field uptime_seconds=3600 --field free_resource_percent=80` |
| `packet_fuzzer/` | Mutates valid frames (bit flips, truncation, corrupted length/sync/sequence) and feeds them through `decode_frame()`, asserting it never crashes -- only ever returns a well-defined error | `python -m tools.packet_fuzzer.fuzzer --iterations 2000` |
| `log_decoder/` | Decodes a captured hex/raw byte stream (or compact event-log records) into a human-readable log | `python -m tools.log_decoder.cli capture.hex --format hex` |
| `memory_report/` | Compiles a real `gcc` probe against the actual C headers and reports genuine `sizeof()` figures -- see `docs/memory_architecture.md` | `python -m tools.memory_report.report` |

All five deliberately share nothing but the protocol module -- no tool
depends on another tool, so each is usable standalone.

## Run everything

```sh
pip install -r requirements.txt
pytest tools
```
