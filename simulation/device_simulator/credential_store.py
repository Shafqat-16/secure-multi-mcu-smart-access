"""Mirrors nrf52840/security/credential_store.h: a small table mapping a
credential id to its provisioned pairing key and active/revoked status.

Kept deliberately separate from session/auth logic (which verifies a
proof against the key looked up here) and from access-control
authorization policy, matching the layering the C header documents.
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, Optional

CREDENTIAL_STORE_MAX_ENTRIES = 8
CREDENTIAL_KEY_LEN = 32


@dataclass
class Credential:
    credential_id: int
    pairing_key: bytes
    in_use: bool = True
    revoked: bool = False


class CredentialStore:
    def __init__(self, max_entries: int = CREDENTIAL_STORE_MAX_ENTRIES) -> None:
        self.max_entries = max_entries
        self._entries: Dict[int, Credential] = {}

    def add(self, credential_id: int, pairing_key: bytes) -> bool:
        """Returns False (mirrors MCU_ERR_QUEUE_FULL) once max_entries is reached."""
        if credential_id not in self._entries and len(self._entries) >= self.max_entries:
            return False
        self._entries[credential_id] = Credential(credential_id, pairing_key)
        return True

    def find(self, credential_id: int) -> Optional[Credential]:
        return self._entries.get(credential_id)

    def is_authorized(self, credential_id: int) -> bool:
        cred = self._entries.get(credential_id)
        return cred is not None and cred.in_use and not cred.revoked

    def revoke(self, credential_id: int) -> bool:
        cred = self._entries.get(credential_id)
        if cred is None:
            return False
        cred.revoked = True
        return True
