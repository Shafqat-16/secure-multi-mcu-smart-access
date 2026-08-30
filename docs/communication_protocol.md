# MCU Communication Protocol

This document is the authoritative specification of the binary framed
protocol used on every physical hop below the mobile app: nRF52840 <->
ESP32 (UART) and the ESP32/nRF52840 <-> nRF9160 gateway link (UART). The
BLE hop (mobile <-> nRF52840) reuses the same message payload structs
inside GATT characteristics -- see `docs/ble_gatt_reference.md`.

Reference implementations (kept numerically identical by hand, not code
generation -- see `common/tests/test_protocol.c` and
`common/tests/test_messages.c` for the C side's own round-trip tests,
and `tools/protocol_test/mcu_protocol.py` for the Python mirror used by
the simulator and tooling):

- C: `common/include/mcu_protocol.h`, `common/include/mcu_messages.h`,
  `common/src/mcu_protocol.c`, `common/src/mcu_messages.c`
- Python: `tools/protocol_test/mcu_protocol.py`

## Why a custom binary frame instead of plaintext commands

A plaintext line protocol (`UNLOCK\n`) has no integrity check, no replay
protection, no way to distinguish a genuine command from line noise, and
no room to carry an authentication tag. Every one of those properties is
required by the threat model (`docs/threat_model.md`), so the frame
below exists specifically to carry them cheaply on a low-bandwidth UART
link.

## Frame layout

All multi-byte integers are **little-endian**. Maximum frame size is
160 bytes; maximum payload is 128 bytes -- both bounds are enforced by
the encoder/decoder so no caller can be tricked into an unbounded copy.

```
Offset  Size  Field            Notes
0       1     SYNC0            0x5A
1       1     SYNC1            0xA5
2       1     VERSION          1 (MCU_PROTO_VERSION)
3       1     MESSAGE_TYPE     see table below
4       1     FLAGS            bit0 AUTHENTICATED, bit1 RETRANSMIT,
                                bit2 REQUIRES_ACK, bit3 FRAGMENT (reserved),
                                bit4 PRIORITY_HIGH
5-6     2     SEQUENCE_NUMBER  u16, wraps 65535 -> 0
7       1     PAYLOAD_LENGTH   0..128
8-9     2     HEADER_CRC16     CRC-16/CCITT-FALSE over bytes [0..8)
10..    N     PAYLOAD          N = PAYLOAD_LENGTH
10+N    8     AUTH_TAG         present iff FLAG_AUTHENTICATED; first 8
                                bytes of HMAC-SHA256(key, bytes[0..10+N))
```

Total wire length = `10 + PAYLOAD_LENGTH` (+8 if authenticated).

### Endianness

Little-endian throughout, matching the native byte order of all three
target MCUs (ARM Cortex-M33/M4 on the Nordic parts, Xtensa LX6/LX7 on
ESP32) -- this avoids any byte-swapping on the hot path.

### Integrity strategy: two independent layers

1. **Header CRC-16/CCITT-FALSE** (poly `0x1021`, init `0xFFFF`, no
   reflect, no xorout) covers the 8-byte header and is present on
   *every* frame, authenticated or not. This catches UART line noise and
   bit errors cheaply, and lets the byte-stream framer
   (`nrf52840/communication/uart_framer.c`) tell a genuine frame apart
   from a coincidental SYNC-byte match in garbage data without needing
   the (comparatively expensive) HMAC.
2. **HMAC-SHA256 authentication tag** (truncated to 8 bytes on the wire)
   covers the full frame (sync + header + payload) and is present only
   on frames that carry `FLAG_AUTHENTICATED` -- i.e. anything that
   changes lock state or configuration. The full 32-byte HMAC is
   computed and only the first 8 bytes are transmitted, trading a small
   amount of forgery resistance (2^-64 vs 2^-256, still cryptographically
   infeasible for a low-bandwidth UART attacker) for wire-size. Read-only
   status frames (HEARTBEAT, DEVICE_STATUS, LOCK_STATUS notifications on
   the ESP32<->nRF52840 link) do not need this since a forged status read
   is not a safety issue -- see `docs/security_architecture.md`.

### Authentication strategy

The AUTH_TAG key is context-dependent per link, never a single global
secret:
- Mobile <-> nRF52840: a session key derived per-session via
  HKDF-SHA256 from a provisioned pairing key and both parties' nonces
  (`nrf52840/security/session.h`).
- nRF52840 <-> ESP32: a manufacturing-provisioned pre-shared key,
  distinct from any mobile credential (`ESP32_LINK_KEY_LEN` in
  `nrf52840/src/device_app.h`).

## Message types

| Value | Name | Direction(s) | Payload |
|---|---|---|---|
| 0x01 | `HELLO` | any -> any | `device_role`, `device_id` |
| 0x02 | `DEVICE_STATUS` | ESP32 -> nRF52840 | battery/lock/door/fault snapshot |
| 0x03 | `AUTH_REQUEST` | peer -> nRF52840 | `credential_id`, nonce |
| 0x04 | `AUTH_RESPONSE` | bidirectional (see below) | nonce + HMAC proof |
| 0x05 | `LOCK_COMMAND` | peer -> nRF52840 -> ESP32 | `request_id`, `actor_id` |
| 0x06 | `UNLOCK_COMMAND` | peer -> nRF52840 -> ESP32 | `request_id`, `actor_id` |
| 0x07 | `LOCK_STATUS` | ESP32 -> nRF52840 -> peer | `state`, `reason`, `request_id` |
| 0x08 | `DOOR_STATUS` | ESP32 -> nRF52840 -> peer | `door_state` |
| 0x09 | `EVENT` | any -> any | `event_type`, `timestamp`, `metadata` |
| 0x0A | `CONFIGURATION` | peer -> nRF52840 | `key`, `value` |
| 0x0B | `ACK` | any -> any | `acked_seq` |
| 0x0C | `NACK` | any -> any | `reason`, `rejected_seq` |
| 0x0D | `HEARTBEAT` | any -> any | `uptime_seconds`, `free_resource_percent` |
| 0x0E | `ERROR` | any -> any | `error_code`, `context` |
| 0x0F | `FIRMWARE_INFO` | any -> any | version + build id |
| 0x10 | `OTA_STATUS` | any -> any | OTA state/progress/last error |
| 0x11 | `TELEMETRY` | ESP32/nRF52840 -> nRF9160 -> cloud | batch of up to 8 samples |
| 0x12 | `ALERT` | ESP32/nRF52840 -> nRF9160 -> cloud | high-priority single event |
| 0x13 | `TIME_SYNC` | nRF9160 -> others | `epoch_seconds` |

Exact byte-for-byte payload layouts are documented in
`common/include/mcu_messages.h` and mirrored in
`tools/protocol_test/mcu_protocol.py`.

`AUTH_RESPONSE` is used in both directions during the 3-message
handshake (device -> peer to deliver its challenge+proof, then peer ->
device to return its own) -- see "Authentication Flow" below.

## NACK reason codes

`CRC`(1), `AUTH_TAG`(2), `SEQUENCE`(3), `UNKNOWN_TYPE`(4),
`BAD_PAYLOAD`(5), `NOT_AUTHORIZED`(6), `BUSY`(7), `SESSION_EXPIRED`(8),
`INTERNAL_FAULT`(9).

## Sequence numbers & replay protection

Implemented in `common/include/mcu_sequence.h` / `mcu_sequence.c`
(tested in `common/tests/test_sequence.c`, 14 assertions). Each link
direction has its own monotonically-increasing 16-bit transmit counter
and a receive-side sliding window:

- **New in-order packet**: `seq` is ahead of `highest_seen` -> accept,
  slide the 32-bit window, update `highest_seen`.
- **Duplicate**: `seq == highest_seen`, or `seq` is behind but its
  window bit is already set -> reject (`MCU_ERR_SEQUENCE_DUPLICATE`).
- **Old packet**: `seq` is more than 32 behind `highest_seen` -> reject
  (`MCU_ERR_SEQUENCE_OLD`).
- **Reordered-but-in-window**: `seq` is behind `highest_seen` by <= 32
  and not yet seen -> accept (tolerates two frames racing on a retry).
- **Wrap-around**: the comparison uses a signed 16-bit delta
  (`(int16_t)(seq - highest_seen)`), which is correct across the
  65535 -> 0 wrap without special-casing it.

## Retry logic (bounded, no infinite loops)

Implemented as a stop-and-wait engine in `common/include/mcu_link.h` /
`mcu_link.c` (tested in `common/tests/test_link.c`, 15 assertions):

- One outstanding unacknowledged reliable frame at a time per link
  (`MCU_FLAG_REQUIRES_ACK`); a second send attempt while one is pending
  returns `MCU_ERR_QUEUE_FULL` rather than queuing unboundedly.
- Timeout before the first retry: `MCU_PROTO_ACK_TIMEOUT_MS` (250ms).
- Each subsequent retry waits `ACK_TIMEOUT_MS + retry_count *
  MCU_PROTO_RETRY_BACKOFF_MS` (linear backoff, 100ms per attempt).
- Hard ceiling: `MCU_PROTO_MAX_RETRIES` = 3. After that, the link
  reports `MCU_ERR_RETRY_EXHAUSTED` and stops retrying -- the caller
  (`device_app_tick()`) treats this as a communication failure and
  drives the access-control state machine to `FAULT`, **never**
  `UNLOCKED` (see `docs/state_machines.md` and
  `nrf52840/tests/test_device_app.c::test_esp32_comm_timeout_never_implies_unlock`).
- `MSG_NACK` short-circuits the backoff wait and forces an immediate
  retry on the next tick.

## Malformed-packet handling

`mcu_frame_decode()` validates, in order: buffer length, SYNC bytes,
protocol version, header CRC, payload length bound, message-type
validity, and (if authenticated) the HMAC tag -- returning a specific
`mcu_status_t` for each failure rather than a generic error, and never
reading past the declared frame length. The byte-stream framer
(`uart_framer.c`) additionally resyncs one byte at a time on a header
CRC mismatch so a single corrupted frame cannot desynchronize the whole
stream. Fuzz-testing this path is a project requirement -- see
`tools/packet_fuzzer/` and `docs/testing_strategy.md`.

## Authentication flow

See `nrf52840/security/session.h` for the full rationale. Summary
(`nonce_a` = peer's nonce, `nonce_b` = device's nonce):

```
Peer                                   nRF52840
 |--- AUTH_REQUEST{credential_id, nonce_a} ------------------->|
 |                                                              | look up credential,
 |                                                              | generate nonce_b,
 |                                                              | session_key =
 |                                                              |   HKDF(salt=nonce_a||nonce_b,
 |                                                              |         ikm=pairing_key)
 |<-- AUTH_RESPONSE{nonce_b, HMAC(session_key, nonce_a||nonce_b)} |
 | verify device's proof using its own              |
 | independently-derived session_key                 |
 |--- AUTH_RESPONSE{nonce_a, HMAC(session_key, nonce_b||nonce_a)} ->|
 |                                                              | verify peer's proof
 |                                                              | (reversed nonce order --
 |                                                              |  defeats reflection)
 |<===================== session ESTABLISHED =====================>|
```

Once established, `session_key` + independent per-direction sequence
counters authenticate every `LOCK_COMMAND`/`UNLOCK_COMMAND`/
`CONFIGURATION` frame until `SESSION_TIMEOUT_MS` (5 minutes) elapses.

## Test coverage for this document

`common/tests/test_protocol.c` (18 assertions): round-trip encode/decode,
bad sync/version/CRC/auth-tag/unknown-type/truncated-frame rejection.
`common/tests/test_sequence.c` (14 assertions), `common/tests/test_link.c`
(15 assertions), `nrf52840/tests/test_uart_framer.c` (14 assertions).
