"""Create the OPC UA username/password database."""
import getpass
import hashlib
import json
import secrets
from pathlib import Path


OUTPUT_FILE = Path("pki/users.json")
ITERATIONS = 600_000

ACCOUNTS = {
    "admin": "admin",
    "operator": "operator",
    "viewer": "viewer",
}


def main():
    users = {}

    for username, role in ACCOUNTS.items():
        print(f"\nCreate password for {username}")

        password = getpass.getpass("Password: ")
        confirmation = getpass.getpass("Confirm password: ")

        if not password:
            raise ValueError("Password cannot be empty.")

        if password != confirmation:
            raise ValueError("Passwords do not match.")

        salt = secrets.token_bytes(16)

        password_hash = hashlib.pbkdf2_hmac(
            "sha256",
            password.encode("utf-8"),
            salt,
            ITERATIONS,
        )

        users[username] = {
            "role": role,
            "salt": salt.hex(),
            "password_hash": password_hash.hex(),
        }

    OUTPUT_FILE.parent.mkdir(parents=True, exist_ok=True)

    with OUTPUT_FILE.open("w", encoding="utf-8") as file:
        json.dump(users, file, indent=4)

    OUTPUT_FILE.chmod(0o600)

    print(f"\nUser database created: {OUTPUT_FILE}")


if __name__ == "__main__":
    main()
