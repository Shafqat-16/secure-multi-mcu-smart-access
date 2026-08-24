# BLE GATT Reference (authoritative)

This is the single source of truth for the custom GATT service exposed by
the nRF52840. Both the nRF52840 firmware (`nrf52840/ble/`) and the mobile
app (`mobile/lib/services/ble/`) must agree with this table exactly.

Base UUID pattern: `6e6cXXXX-0000-4b1e-9a3d-8f1c2e4b7a00` (a randomly
chosen, project-specific 128-bit base -- not a registered SIG UUID, which
is correct practice for a custom/vendor-specific service).

## Service

| Name | UUID |
|---|---|
| Secure Access Service | `6e6c0001-0000-4b1e-9a3d-8f1c2e4b7a00` |

## Characteristics

| # | Name | UUID | Properties | Payload | Max Len | Notes |
|---|---|---|---|---|---|---|
| 1 | Device Information | `6e6c0002-...` | Read | `msg_hello_t` (6B: protocol_version, device_role, device_id) | 6B | Static per boot |
| 2 | Firmware Version | `6e6c0003-...` | Read | `msg_firmware_info_t` (7B) | 7B | major.minor.patch + build_id |
| 3 | Lock Status | `6e6c0004-...` | Read, Notify | `msg_lock_status_t` (6B) | 6B | Notifies on every access-control state change |
| 4 | Door Status | `6e6c0005-...` | Read, Notify | `msg_door_status_t` (1B) | 1B | Mirrors ESP32 door sensor via nRF52840<->ESP32 link |
| 5 | Battery Status | `6e6c0006-...` | Read, Notify | 1B `battery_percent` (0-100, 0xFF=unknown) | 1B | |
| 6 | Authentication | `6e6c0007-...` | Write | `msg_auth_request_t` (20B: credential_id, peer_nonce) | 20B | Step 1 of the 3-way handshake, see `nrf52840/security/session.h` |
| 7 | Challenge | `6e6c0008-...` | Notify | `msg_auth_response_t` (48B: device_nonce, device_proof) | 48B | Step 2; requires ATT_MTU >= 51 (negotiate MTU before auth) or app-level reassembly across two notifications |
| 8 | Authentication Response | `6e6c0009-...` | Write | `msg_auth_response_t` (48B: peer_nonce echo, peer_proof) | 48B | Step 3; completes mutual auth, see `session_complete_auth()` |
| 9 | Lock Command | `6e6c000a-...` | Write | Full authenticated `mcu_frame_t` wire bytes wrapping `MSG_LOCK_COMMAND` | up to 160B | Rejected (no-op) if no established session |
| 10 | Unlock Command | `6e6c000b-...` | Write | Full authenticated `mcu_frame_t` wire bytes wrapping `MSG_UNLOCK_COMMAND` | up to 160B | Same as above |
| 11 | Event Log | `6e6c000c-...` | Read, Notify | One `event_record_t` (9B) per read/notify | 9B | Client reads sequentially to page through history; new events notify |
| 12 | Configuration | `6e6c000d-...` | Read, Write | `msg_configuration_t` (5B) | 5B | Write requires an established, authenticated session |

## Payload format & error handling

All characteristic payloads use the exact little-endian struct layouts
defined in `common/include/mcu_messages.h` / `common/src/mcu_messages.c`
-- there is no separate "BLE encoding", the same wire structs are reused
so the same C/Python packing code applies everywhere. Lock/Unlock/
Configuration ride inside a full authenticated `mcu_frame_t` (SYNC +
header + CRC + HMAC tag) rather than a bare struct, because those are the
security-sensitive operations that must carry replay protection and an
integrity tag end-to-end from the phone to the access-control state
machine; the read-only status/info characteristics do not need framing
overhead since a stale or corrupted read is not a safety issue (the app
can just re-read).

A write to Lock Command/Unlock Command/Configuration that fails
authentication, integrity, or sequence validation is rejected at the GATT
write-response level (`BLE_GATT_ERR_*`, mapped from `mcu_status_t`) --
the access-control state machine never even sees an invalid command.

## MTU

Default ATT_MTU is 23 bytes (20-byte payload). The app should request an
MTU exchange up to at least 64 bytes (185+ preferred) immediately after
connecting so Challenge/Authentication Response (48B) and command frames
fit in one write/notification; if the peer refuses, `MCU_FLAG_FRAGMENT`
is reserved in the wire protocol for a future multi-notification
reassembly scheme (not required for the primary flows, since BLE 4.2+
stacks on both nRF52840 and modern phones commonly support MTU >= 185).
