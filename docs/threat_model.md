# Threat Model

This document lists the threats this project was designed against, the
mitigation for each, and — just as important — what is explicitly
**not** mitigated (residual risk), so nobody mistakes this for a claim
of invulnerability.

## Assumptions

- The BLE link may be observed and replayed by a nearby attacker; the
  application-layer session (`docs/security_architecture.md`) does not
  rely solely on BLE link-layer encryption.
- The UART links (nRF52840<->ESP32, ESP32/nRF52840<->nRF9160) are
  physically accessible only to someone with access to the device
  enclosure -- but the protocol is still integrity/replay-protected
  because "physically accessible" and "authorized" are not the same
  thing, and because a firmware bug or fault could itself corrupt the
  link without an attacker present.
- The cellular/cloud channel may be intercepted, delayed, or blocked by
  a network-level adversary; it has no ability to actuate the lock
  regardless (see `docs/system_architecture.md`), so compromising it
  cannot unlock the door.
- Mobile OS-level compromise (a jailbroken/rooted phone with a
  compromised keystore) is out of scope -- `flutter_secure_storage`'s
  guarantees are only as strong as the OS providing them.

## Threats and mitigations

| Threat | Mitigation | Where |
|---|---|---|
| Unauthorized BLE client connects and issues commands | Every lock/unlock command requires a completed mutual challenge/response session before it is even considered; connecting without authenticating gets you read-only status | `nrf52840/security/session.c`, `nrf52840/ble/ble_command_handler.c` |
| BLE packet replay (resend a captured valid command) | Per-session sequence number + 32-entry sliding replay window; exact duplicates and stale sequence numbers are rejected | `common/include/mcu_sequence.h`, tested in `common/tests/test_sequence.c` and `simulation/scenarios/test_end_to_end.py::test_replayed_old_command_is_rejected` |
| Packet modification in transit | HMAC-SHA256 tag over the full frame; any bit flip after signing fails verification | `common/src/mcu_protocol.c:mcu_frame_decode`, `simulation/scenarios/test_end_to_end.py::test_corrupted_auth_tag_rejected` |
| Packet injection (attacker crafts a plausible-looking frame) | Same HMAC requirement -- a forged frame without the session key cannot produce a valid tag | same as above |
| Stolen mobile device | Pairing key lives in OS-backed secure storage, not in plaintext; a stolen *unlocked* phone with the app already paired is a real compromise of that credential -- mitigated operationally by per-credential revocation (`credential_store_revoke`), not preventable by the app alone | `mobile/lib/services/secure_pairing_store.dart`, `nrf52840/security/credential_store.h` |
| Invalid credentials / brute force | Bounded, escalating lockout after 5 consecutive failures (30s doubling to 15min) | `nrf52840/access_control/access_control_sm.c`, `common/tests/test_access_control.c` |
| Compromised communication channel (UART or cellular) | Same integrity/replay protection applies uniformly to every link, not just BLE; the nRF52840<->ESP32 link uses its own manufacturing-provisioned key, distinct from any mobile credential | `nrf52840/src/device_app.h` (`ESP32_LINK_KEY_LEN`), `docs/communication_protocol.md` |
| Malformed MCU packet (fuzzing, line noise, bugs) | `mcu_frame_decode()` validates length/sync/version/CRC/type/tag in order and never reads past the declared length; byte-stream framer resyncs one byte at a time on a bad header rather than desynchronizing | `common/src/mcu_protocol.c`, `nrf52840/communication/uart_framer.c`, fuzzed continuously by `tools/packet_fuzzer/` (2000 iterations, 0 crashes as of the last run recorded in `docs/testing_strategy.md`) |
| Replayed MCU-level packet (ESP32<->nRF52840) | Same sequence-window mechanism as the BLE hop, independent tracker per link direction | `common/include/mcu_link.h` |
| Malicious/tampered firmware | Image authenticity/integrity delegated to the platform bootloader (MCUboot for nRF52840/nRF9160, ESP-IDF secure boot for ESP32) — this project does not implement its own signature verification, by design (no custom crypto); see `docs/ota_architecture.md` | -- |
| Physical tampering with the enclosure/lock | `EVENT_TAMPER` forces the access-control state machine to `ALARM` from any active state, and (via the nRF9160) dispatches a HIGH-priority cloud alert immediately, bypassing telemetry batching | `nrf52840/access_control/access_control_sm.c` (`AC_EVT_TAMPER_DETECTED`), `nrf9160/alerts/alert_manager.c` |
| Communication failure between nRF52840 and ESP32 | Bounded retry (3 attempts, linear backoff) then an explicit `FAULT`/`COMMUNICATION_FAILURE` -- **never** an implicit `UNLOCKED`; this is a pinned safety invariant with a dedicated test | `common/include/mcu_link.h`, `esp32/safety/lock_sm.h` invariant #3, `nrf52840/tests/test_device_app.c::test_esp32_comm_timeout_never_implies_unlock` |
| Cellular/cloud channel compromise assumptions | Assumed observable/blockable by a network adversary; carries no actuation authority, only telemetry/alerts/OTA-check triggers, all independently authenticated/verified at their own layer | `docs/system_architecture.md` |

## Explicitly out of scope / residual risk

- **RF-level attacks on BLE or LTE-M/NB-IoT itself** (jamming, protocol
  downgrade at the radio stack level below this application) are not
  mitigated by this project; that's the platform Bluetooth/modem
  stack's responsibility.
- **Side-channel attacks** (timing/power analysis against the crypto
  implementation) are not hardened against -- the portable SHA-256/HMAC
  implementation prioritizes clarity/portability, not constant-time
  guarantees beyond the explicit constant-time tag comparisons already
  used in `mcu_frame_decode`/`session_complete_auth`.
- **Compromise of the manufacturing/provisioning process** (a
  malicious actor with access to the credential/pairing-key
  provisioning step) is not defended against by any runtime mechanism
  in this codebase.
- **Denial of service via lockout abuse**: an attacker who knows (or
  guesses) a valid `credential_id` can trigger the lockout mechanism
  against a legitimate user by repeatedly failing authentication. This
  is a known, accepted tradeoff of any lockout-based brute-force
  defense; the escalating (not permanent) lockout bounds the impact
  rather than eliminating it.
- **Physical destruction/removal of the device** is a safety and
  installation concern, not something firmware can prevent.

This project does not claim to be "unhackable." It claims to have
implemented reasonable, standard, testable mitigations for the threats
above, and to have been honest about what remains unmitigated.
