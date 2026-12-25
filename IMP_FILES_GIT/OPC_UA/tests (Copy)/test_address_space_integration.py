"""Live OPC UA integration tests for address-space and method parity."""

import asyncio
import socket

from asyncua import Client, Server, ua

from opcua_app.address_space import build_address_space
from opcua_app.constants import NAMESPACE_URI


def test_live_opcua_address_space_and_methods():
    """Verify namespace, nodes, metadata, references, values and methods."""

    async def run_test():
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        endpoint = f"opc.tcp://127.0.0.1:{port}/test/"

        server = Server()
        await server.init()
        server.set_endpoint(endpoint)
        server.set_security_policy([ua.SecurityPolicyType.NoSecurity])
        callback_calls = []

        async def start_callback(parent):
            callback_calls.append(("StartMotor", parent))
            return []

        async def stop_callback(parent):
            callback_calls.append(("StopMotor", parent))
            return []

        namespace_index, nodes = await build_address_space(
            server, NAMESPACE_URI, 68.5, 5.2, 1200.0,
            start_callback, stop_callback,
        )

        async with server:
            async with Client(url=endpoint) as client:
                assert await client.get_namespace_index(NAMESPACE_URI) == namespace_index
                plant = client.get_node(ua.NodeId("Plant", namespace_index))
                machine = client.get_node(ua.NodeId("Machine1", namespace_index))

                assert (await plant.read_display_name()).Text == "Plant"
                assert (await machine.read_display_name()).Text == "Machine1"

                plant_refs = await plant.get_references(
                    refs=ua.ObjectIds.Organizes,
                    direction=ua.BrowseDirection.Forward,
                )
                assert machine.nodeid in [ref.NodeId for ref in plant_refs]

                expected_children = {
                    "Temperature", "Pressure", "MotorSpeed",
                    "StartMotor", "StopMotor",
                }
                children = await machine.get_children()
                assert {child.nodeid.Identifier for child in children} == expected_children

                component_refs = await machine.get_references(
                    refs=ua.ObjectIds.HasComponent,
                    direction=ua.BrowseDirection.Forward,
                )
                assert {ref.NodeId.Identifier for ref in component_refs} == expected_children

                expected_values = {"Temperature": 68.5, "Pressure": 5.2, "MotorSpeed": 1200.0}
                expected_descriptions = {
                    "Temperature": "Machine1 Temperature",
                    "Pressure": "Machine1 Pressure",
                    "MotorSpeed": "Machine1 Motor Speed",
                }
                for name, expected in expected_values.items():
                    node = client.get_node(ua.NodeId(name, namespace_index))
                    assert await node.read_value() == expected
                    assert (await node.read_display_name()).Text == name
                    assert (await node.read_description()).Text == expected_descriptions[name]
                    assert await node.read_data_type_as_variant_type() == ua.VariantType.Double
                    assert await node.read_value_rank() == ua.ValueRank.Scalar
                    access = await node.read_attribute(ua.AttributeIds.AccessLevel)
                    expected_access = ua.AccessLevel.CurrentRead.mask | ua.AccessLevel.CurrentWrite.mask
                    assert access.Value.Value == expected_access

                for name, value in {"Temperature": 25.5, "Pressure": 6.4, "MotorSpeed": 1500.0}.items():
                    node = client.get_node(ua.NodeId(name, namespace_index))
                    await node.write_value(ua.Variant(value, ua.VariantType.Double))
                    assert await node.read_value() == value

                # Method metadata and argument definitions. C defines no arguments.
                for method_name, method_node in (
                    ("StartMotor", nodes.start_motor),
                    ("StopMotor", nodes.stop_motor),
                ):
                    assert (await method_node.read_display_name()).Text == method_name
                    executable = await method_node.read_attribute(ua.AttributeIds.Executable)
                    user_executable = await method_node.read_attribute(ua.AttributeIds.UserExecutable)
                    assert executable.Value.Value is True
                    assert user_executable.Value.Value is True
                    properties = await method_node.get_properties()
                    argument_properties = {}
                    for prop in properties:
                        prop_name = (await prop.read_browse_name()).Name
                        if prop_name in {"InputArguments", "OutputArguments"}:
                            argument_properties[prop_name] = await prop.read_value()
                    assert all(value == [] for value in argument_properties.values())

                await machine.call_method(nodes.start_motor)
                await machine.call_method(nodes.stop_motor)
                assert callback_calls == [
                    ("StartMotor", ua.NodeId("Machine1", namespace_index)),
                    ("StopMotor", ua.NodeId("Machine1", namespace_index)),
                ]

    asyncio.run(run_test())
