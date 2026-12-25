"""Username and password authentication for the OPC UA server."""
import hashlib
import hmac
import json
from pathlib import Path

from asyncua.crypto.permission_rules import User, UserRole
from asyncua.server.user_managers import UserManager


class PasswordUserManager(UserManager):
    """Authenticate OPC UA users using salted PBKDF2 password hashes."""

    ITERATIONS = 600_000

    def __init__(self, users_file: str):
        self.users_file = Path(users_file)
        self.users = self._load_users()

    def _load_users(self) -> dict:
        """Load user records from the JSON file."""

        with self.users_file.open("r", encoding="utf-8") as file:
            return json.load(file)

    def get_user(
        self,
        iserver,
        username=None,
        password=None,
        certificate=None,
    ):
        """Return an authenticated OPC UA user or None."""

        if not username or not password:
            return None

        record = self.users.get(username)

        if record is None:
            return None

        try:
            salt = bytes.fromhex(record["salt"])
            expected_hash = bytes.fromhex(record["password_hash"])

            actual_hash = hashlib.pbkdf2_hmac(
                "sha256",
                password.encode("utf-8"),
                salt,
                self.ITERATIONS,
            )

        except (KeyError, TypeError, ValueError):
            return None

        if not hmac.compare_digest(actual_hash, expected_hash):
            return None

        role_name = record.get("role", "").lower()

        if role_name not in {"admin", "operator", "viewer"}:
            return None

        role = (
            UserRole.Admin
            if role_name == "admin"
            else UserRole.User
        )

        return User(role=role, name=username)
