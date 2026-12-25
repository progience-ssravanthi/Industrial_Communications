"""Interactive OPC UA client matching the supplied C client's explorer operations."""
from __future__ import annotations

import argparse
import asyncio
import getpass
from pprint import pformat
from typing import Any

from asyncua import Client, ua

from opcua_app.constants import (
    CLIENT_ENDPOINT, MACHINE_NODE_ID, NAMESPACE_URI, PRESSURE_NODE_ID,
    MOTOR_SPEED_NODE_ID, START_MOTOR_NODE_ID, STOP_MOTOR_NODE_ID,
    TEMPERATURE_NODE_ID,
)
from pathlib import Path

from asyncua.crypto.security_policies import SecurityPolicyBasic256Sha256
from asyncua.crypto.truststore import TrustStore
from asyncua.crypto.validator import (
    CertificateValidator,
    CertificateValidatorOptions,
)
CLIENT_APPLICATION_URI = "urn:raspberrypi:industrial:opcua:client"
VARIABLES = {
    "Temperature": TEMPERATURE_NODE_ID,
    "Pressure": PRESSURE_NODE_ID,
    "MotorSpeed": MOTOR_SPEED_NODE_ID,
}
METHODS = {"StartMotor": START_MOTOR_NODE_ID, "StopMotor": STOP_MOTOR_NODE_ID}


async def _ainput(prompt: str) -> str:
    """Read terminal input without blocking asyncua's event loop."""
    return await asyncio.to_thread(input, prompt)


async def get_namespace_index(client: Client) -> int:
    """Resolve the application namespace index from its URI."""
    return await client.get_namespace_index(NAMESPACE_URI)


async def browse(client: Client) -> None:
    """Print the application address-space hierarchy and exact NodeIds."""
    namespace_index = await get_namespace_index(client)
    objects = client.nodes.objects
    plant = client.get_node(ua.NodeId("Plant", namespace_index))
    machine = client.get_node(ua.NodeId(MACHINE_NODE_ID, namespace_index))
    print("Objects")
    print(f"  Plant [{plant.nodeid.to_string()}]")
    print(f"    Machine1 [{machine.nodeid.to_string()}]")
    for child in await machine.get_children():
        browse_name = (await child.read_browse_name()).Name
        node_class = await child.read_node_class()
        print(f"      {browse_name} [{node_class.name}] {child.nodeid.to_string()}")
    del objects


async def read_node(node: Any) -> Any:
    """Read and display a Variable's value and data type."""
    data_value = await node.read_data_value()
    variant = data_value.Value
    if variant is None or variant.Value is None:
        print("Server returned an empty value.")
        return None
    print("\n========== READ RESULT ==========")
    print(f"Data Type: {variant.VariantType.name}")
    print(f"Value: {pformat(variant.Value)}")
    if data_value.StatusCode is not None:
        print(f"Status Code: {data_value.StatusCode}")
    print("================================")
    return variant.Value


async def read_variable(client: Client, name: str) -> Any:
    """Read one application variable by its C string NodeId."""
    if name not in VARIABLES:
        raise ValueError(f"Unknown variable: {name}")
    ns = await get_namespace_index(client)
    node = client.get_node(ua.NodeId(VARIABLES[name], ns))
    return await read_node(node)


async def read_all(client: Client) -> None:
    """Read Temperature, Pressure and MotorSpeed."""
    for name in VARIABLES:
        await read_variable(client, name)


async def write_variable_node(node: Any, name: str) -> None:
    """Write a Double value to a selected Variable and read it back."""
    raw = (await _ainput(f"Enter new {name} value (Double): ")).strip()
    try:
        new_value = float(raw)
    except ValueError:
        print("Invalid Double value.")
        return
    await node.write_value(ua.Variant(new_value, ua.VariantType.Double))
    print("\nWrite successful! Verifying written value...")
    await read_node(node)


async def write_variable(client: Client, name: str, value: float) -> None:
    """Write a named application Double variable and read it back."""
    if name not in VARIABLES:
        raise ValueError(f"Unknown variable: {name}")
    ns = await get_namespace_index(client)
    node = client.get_node(ua.NodeId(VARIABLES[name], ns))
    await node.write_value(ua.Variant(float(value), ua.VariantType.Double))
    print(f"Write successful! {name} = {float(value):.2f}")
    print("Verifying written value...")
    await read_node(node)


async def call_method(client: Client, method_name: str) -> None:
    """Invoke StartMotor or StopMotor using Machine1 as the ObjectId."""
    if method_name not in METHODS:
        raise ValueError(f"Unknown method: {method_name}")
    ns = await get_namespace_index(client)
    machine = client.get_node(ua.NodeId(MACHINE_NODE_ID, ns))
    method = client.get_node(ua.NodeId(METHODS[method_name], ns))
    await machine.call_method(method.nodeid)
    print(f"\n{method_name} invoked successfully!")


async def subscribe_node(client: Client, node: Any, name: str, interval_ms: int = 500) -> None:
    """Subscribe to data changes until Ctrl+C, then delete the subscription."""
    class Handler:
        """Print data-change notifications like the C callback."""

        def datachange_notification(self, changed_node: Any, value: Any, data: Any) -> None:
            del changed_node, data
            print(f"\n[SUBSCRIPTION NOTIFICATION]\n{name}: {value}", flush=True)

    subscription = await client.create_subscription(interval_ms, Handler())
    try:
        handle = await subscription.subscribe_data_change(node)
        print("\nSubscription created successfully!")
        print(f"Publishing interval: {interval_ms} ms")
        print(f"Monitored item handle: {handle}")
        print("Monitoring variable. Press Ctrl+C to stop.")
        while True:
            await asyncio.sleep(1)
    finally:
        await subscription.delete()
        print("Subscription deleted.")


async def _variable_menu(client: Client, name: str, node: Any) -> None:
    """Show Read, Write and Subscribe operations for a selected Variable."""
    while True:
        print(f"\n========== SELECTED VARIABLE: {name} ==========")
        print(f"NodeId: {node.nodeid.to_string()}")
        print("1. Read Variable")
        print("2. Write Variable")
        print("3. Subscribe to Variable")
        print("0. Back")
        choice = (await _ainput("Enter your choice: ")).strip()
        if choice == "1":
            await read_node(node)
        elif choice == "2":
            await write_variable_node(node, name)
        elif choice == "3":
            try:
                await subscribe_node(client, node, name, 500)
            except KeyboardInterrupt:
                print("\nSubscription stopped by user.")
        elif choice == "0":
            return
        else:
            print("Invalid choice. Please try again.")


async def _explore_address_space(client: Client) -> None:
    """Navigate Objects and its child Objects; operate on Variables and Methods."""
    current = client.nodes.objects
    parents: list[Any] = []
    while True:
        children = await current.get_children(refs=ua.ObjectIds.HierarchicalReferences)
        print("\n====================================")
        print("          ADDRESS SPACE")
        print("====================================")
        if not children:
            print("No child nodes found.")
        for index, child in enumerate(children, start=1):
            name = (await child.read_browse_name()).Name
            node_class = await child.read_node_class()
            print(f"{index}. {name} [{node_class.name}]")
        print("0. Back")
        raw = (await _ainput("Select a node: ")).strip()
        if raw == "0":
            if parents:
                current = parents.pop()
            else:
                return
            continue
        try:
            selected = children[int(raw) - 1]
        except (ValueError, IndexError):
            print("Invalid selection.")
            continue
        name = (await selected.read_browse_name()).Name
        node_class = await selected.read_node_class()
        if node_class == ua.NodeClass.Object:
            parents.append(current)
            current = selected
        elif node_class == ua.NodeClass.Variable:
            await _variable_menu(client, name, selected)
        elif node_class == ua.NodeClass.Method:
            await selected_method_call(current, selected, name)
        else:
            print(f"Selected node type: {node_class.name}; no operation is implemented.")
async def selected_method_call(
    parent: Any,
    method: Any,
    name: str,
) -> None:
    """Invoke an OPC UA method that does not require input arguments."""

    try:
        await parent.call_method(method.nodeid)
        print(f"\nMethod invoked successfully: {name}")

    except Exception as exc:
        print(f"\nMethod invocation failed: {name}")
        print(f"Reason: {exc}")


async def interactive(client: Client) -> None:
    """Show the same two-option main menu as the C interactive client."""
    while True:
        print("\n====================================")
        print("          OPC UA CLIENT")
        print("====================================")
        print("1. Explore Address Space")
        print("2. Disconnect")
        choice = (await _ainput("Enter your choice: ")).strip()
        if choice == "1":
            await _explore_address_space(client)
        elif choice == "2":
            print("Disconnecting from server...")
            return
        else:
            print("Invalid choice. Please try again.")

"""
async def execute(args: argparse.Namespace) -> None:
#Connect to the server and run the selected client operation.
    print(f"Connecting to: {args.url}")
    async with Client(url=args.url) as client:
        print("Connected to OPC UA Server successfully.")
        if args.command == "interactive":
            await interactive(client)
        elif args.command == "browse":
            await browse(client)
        elif args.command == "read":
            await read_all(client)
        elif args.command == "write":
            await write_variable(client, args.name, args.value)
        elif args.command in {"start", "stop"}:
            await call_method(client, "StartMotor" if args.command == "start" else "StopMotor")
        elif args.command == "subscribe":
            ns = await get_namespace_index(client)
            name = args.name
            node = client.get_node(ua.NodeId(VARIABLES[name], ns))
            await subscribe_node(client, node, name, args.interval)
    print("OPC UA Client disconnected.")
"""


async def execute(args: argparse.Namespace) -> None:
    """Connect securely to the server and run the selected operation."""

    print(f"Connecting to: {args.url}")

    # Create the OPC UA client.
    client = Client(url=args.url)

    # Configure the client application identity.
    client.application_uri = CLIENT_APPLICATION_URI
        # Request OPC UA username and password.
    username = (await _ainput("Username: ")).strip()

    password = await asyncio.to_thread(
        getpass.getpass,
        "Password: ",
    )

    # Configure session authentication.
    client.set_user(username)
    client.set_password(password)

    # Load the client's trusted server certificates.
    client_trust_store = TrustStore(
        [Path("pki/client_trust/certs")],
        [],
    )
    await client_trust_store.load()

    # Validate the server application certificate.
    client_certificate_validator = CertificateValidator(
        options=(
            CertificateValidatorOptions.TIME_RANGE
            | CertificateValidatorOptions.URI
            | CertificateValidatorOptions.KEY_USAGE
            | CertificateValidatorOptions.EXT_KEY_USAGE
            | CertificateValidatorOptions.TRUSTED
            | CertificateValidatorOptions.REVOKED
            | CertificateValidatorOptions.PEER_SERVER
        ),
        trust_store=client_trust_store,
    )

    client.certificate_validator = client_certificate_validator

    # Configure client certificate, private key and secure channel.
    await client.set_security(
        SecurityPolicyBasic256Sha256,
        certificate="pki/client/client_cert.der",
        private_key="pki/client/client_key.pem",
        server_certificate="pki/server/server_cert.der",
    )

    # Connect after completing security configuration.
    async with client:
        print("Connected securely to OPC UA Server.")

        if args.command == "interactive":
            await interactive(client)

        elif args.command == "browse":
            await browse(client)

        elif args.command == "read":
            await read_all(client)

        elif args.command == "write":
            await write_variable(client, args.name, args.value)

        elif args.command in {"start", "stop"}:
            await call_method(
                client,
                "StartMotor" if args.command == "start" else "StopMotor",
            )

        elif args.command == "subscribe":
            ns = await get_namespace_index(client)
            name = args.name
            node = client.get_node(ua.NodeId(VARIABLES[name], ns))
            await subscribe_node(client, node, name, args.interval)

    print("OPC UA Client disconnected.")


def main() -> None:
    """Parse client commands and run the asynchronous client."""
    parser = argparse.ArgumentParser(description="OPC UA client matching the C explorer")
    parser.add_argument("--url", default=CLIENT_ENDPOINT, help="OPC UA server endpoint")
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("interactive", help="Open interactive address-space explorer")
    sub.add_parser("browse", help="Browse the application address space")
    sub.add_parser("read", help="Read Temperature, Pressure and MotorSpeed")
    write_parser = sub.add_parser("write", help="Write one Double variable")
    write_parser.add_argument("name", choices=tuple(VARIABLES))
    write_parser.add_argument("value", type=float)
    sub.add_parser("start", help="Invoke StartMotor")
    sub.add_parser("stop", help="Invoke StopMotor")
    subscribe_parser = sub.add_parser("subscribe", help="Subscribe to a variable")
    subscribe_parser.add_argument("name", choices=tuple(VARIABLES), nargs="?", default="Temperature")
    subscribe_parser.add_argument("--interval", type=int, default=500)
    args = parser.parse_args()
    try:
        asyncio.run(execute(args))
    except KeyboardInterrupt:
        print("\nClient stopped by user.")
    except (ConnectionError, OSError) as exc:
        parser.exit(1, f"Connection or communication failed: {exc}\n")


if __name__ == "__main__":
    main()
