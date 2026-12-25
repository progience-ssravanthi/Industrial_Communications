"""Generate OPC UA server and client application certificates."""

import asyncio
from pathlib import Path

from cryptography.x509.oid import ExtendedKeyUsageOID
from asyncua.crypto.cert_gen import setup_self_signed_certificate


PKI_DIR = Path("pki")

# Raspberry Pi hostname
HOSTNAME = "raspberrypi"

# Unique application identities
SERVER_URI = "urn:raspberrypi:industrial:opcua:server"
CLIENT_URI = "urn:raspberrypi:industrial:opcua:client"

SUBJECT = {
    "commonName": "OPC UA Industrial Monitoring",
    "organizationName": "Industrial Monitoring",
}


async def main() -> None:
    server_dir = PKI_DIR / "server"
    client_dir = PKI_DIR / "client"

    server_dir.mkdir(parents=True, exist_ok=True)
    client_dir.mkdir(parents=True, exist_ok=True)

    # Generate the OPC UA server certificate and private key.
    await setup_self_signed_certificate(
        server_dir / "server_key.pem",
        server_dir / "server_cert.der",
        SERVER_URI,
        HOSTNAME,
        [ExtendedKeyUsageOID.SERVER_AUTH],
        SUBJECT,
    )

    print("Server certificate generated.")

    # Generate the OPC UA client certificate and private key.
    await setup_self_signed_certificate(
        client_dir / "client_key.pem",
        client_dir / "client_cert.der",
        CLIENT_URI,
        HOSTNAME,
        [ExtendedKeyUsageOID.CLIENT_AUTH],
        SUBJECT,
    )

    print("Client certificate generated.")
    print("Certificate generation completed successfully.")


if __name__ == "__main__":
    asyncio.run(main())
