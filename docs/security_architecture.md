# Security Architecture

## Design principle: separate the four concerns

A naive BLE lock conflates "the phone is paired" with "this specific
command is legitimate." This project keeps four concerns explicitly
separate (see `nrf52840/security/session.h`'s module docstring):

| Concern | Where it lives | What it answers |
|---|---|---|
| Authentication | `nrf52840/security/session.c` | Does this peer possess the pairing key for the credential it claims? |
| Authorization | `nrf52840/security/credential_store.c` | Is that credential currently active and not revoked? |
| Integrity & replay | `common/include/mcu_protocol.h` + `mcu_sequence.h` | Was this exact frame produced by someone holding the session key, and is it fresh (not a replay)? |
| Credential management | `nrf52840/security/credential_store.c` + `nrf52840/storage/nvs_storage.c` | Provisioning/revocation lifecycle, persisted storage |

## No custom cryptography

Every primitive used is a standard, published algorithm with a portable
reference implementation, not an invented construction:

- **SHA-256** (`common/src/sha256.c`) -- FIPS 180-4, implemented directly
  from the specification, verified against NIST/RFC test vectors
  (`common/tests/test_sha256.c`).
- **HMAC-SHA256** -- RFC 2104 / FIPS 198-1, verified against RFC 4231 test
  vectors.
- **HKDF-SHA256** (`common/src/hkdf.c`) -- RFC 5869, extract-then-expand,
  built on the HMAC primitive above.
- **CRC-16/CCITT-FALSE** -- standard integrity check (not a security
  primitive by itself; paired with the HMAC tag for authenticated frames).

This is a **portable software fallback**, explicitly documented in
`common/include/sha256.h` as such: production nRF52840/nRF9160 builds
should route through the PSA Crypto API backed by the Oberon/CryptoCell
hardware crypto engine bundled with the nRF Connect SDK, and ESP32
builds should use mbedTLS as bundled with ESP-IDF (hardware-accelerated
SHA). The call shapes were kept close to a typical PSA/mbedTLS one-shot
HMAC API specifically to make that swap mechanical later.

## Session establishment (mutual challenge/response)

Full sequence diagram and byte layout: `docs/communication_protocol.md`
"Authentication flow" section. Summary of the security properties:

- **Mutual**: the peer verifies the device's proof (step 2) before
  revealing its own (step 3) -- a rogue/unpaired device cannot complete
  the handshake even against a legitimate app.
- **Fresh per session**: `session_key = HKDF(salt=nonce_a||nonce_b,
  ikm=pairing_key)` is derived from two freshly-generated nonces every
  time, so a leaked session key from one connection never exposes the
  long-lived pairing key or any other session.
- **No existence oracle**: an unknown/revoked `credential_id` still
  produces a structurally identical challenge (using a synthetic,
  unknown-to-the-peer key derived from the credential id) rather than an
  early rejection, so an attacker enumerating credential ids can't
  distinguish "doesn't exist" from "exists but I have the wrong key" by
  timing/response shape (`nrf52840/security/session.c:session_begin_auth`).
- **Anti-reflection**: the two proofs use the nonces in opposite byte
  order (`HMAC(key, a||b)` vs `HMAC(key, b||a)`), so the device's own
  step-2 message can never be replayed back as a valid step-3 response.

## Per-command integrity and replay protection

Every `LOCK_COMMAND`/`UNLOCK_COMMAND`/`CONFIGURATION` frame carries:

1. An 8-byte truncated HMAC-SHA256 tag over the full frame (sync + header
   + payload), keyed by the session key. See
   `docs/communication_protocol.md` for the exact byte range.
2. A 16-bit sequence number validated against a 32-entry sliding replay
   window (`common/include/mcu_sequence.h`) -- rejects exact duplicates,
   rejects anything older than the window, and tolerates limited
   reordering (two racing retransmits) without opening a replay hole.

A session additionally expires after `SESSION_TIMEOUT_MS` (5 minutes) of
inactivity (`session_check_timeout`), bounding how long a captured
session key (if somehow exfiltrated) remains useful.

## Authentication lockout

`nrf52840/access_control/access_control_sm.c` tracks consecutive
authentication failures on the access-control state machine itself
(not the BLE pairing handshake -- see the design note in
`simulation/device_simulator/nrf52840_device.py`'s module docstring for
why: pairing and command-authorization are different operations).
After `AUTH_MAX_FAILED_ATTEMPTS` (5) consecutive failures, the device
enters `ALARM` and a lockout window opens, starting at 30 seconds and
doubling on each further violation up to a 15-minute ceiling
(`AUTH_LOCKOUT_DURATION_MS` / `AUTH_LOCKOUT_MAX_DURATION_MS`). A
successful authentication resets the counter and the backoff. This is
exhaustively tested in `common/tests/test_access_control.c`
(`test_lockout_after_threshold_and_escalating_backoff`).

## Credential storage

`credential_store_t` (`nrf52840/security/credential_store.h`) is a
fixed-size (`CREDENTIAL_STORE_MAX_ENTRIES = 8`), statically-allocated
table -- no dynamic allocation, no unbounded growth. Persistence
(`nrf52840/storage/nvs_storage.c`) serializes it to/from a byte blob via
a backend-agnostic `storage_ops_t`, with a corrupted-blob detector
(`MCU_ERR_STORAGE_CORRUPT`) so a torn/garbage flash write is never
silently loaded as valid credentials. Production storage should encrypt
this blob at rest (see the header comment in `nvs_storage.h`) -- this
project does not implement flash encryption itself, that's a platform
(Zephyr Settings + hardware KMU) concern.

## What this project does NOT claim

- It does not implement or claim BLE Secure Connections' ECDH pairing
  itself -- that's provided by the platform Bluetooth stack
  (`CONFIG_BT_SMP=y` in `nrf52840/platform/prj.conf`) and treated as
  defense-in-depth, not the sole security boundary (see
  `nrf52840/README.md`'s security summary).
- It does not implement secure boot / flash encryption / hardware key
  storage itself -- those are platform (MCUboot, PSA, ESP-IDF secure
  boot) responsibilities, referenced but not reimplemented.
- It is not claimed to be "unhackable." See `docs/threat_model.md` for
  the explicit threat list and mitigations, including known residual
  risks.
