"""Build the exact OPC UA address-space contract defined by the C source."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Awaitable, Callable

from asyncua import Server, ua
from asyncua.common.node import Node

from opcua_app.constants import (
    MACHINE_NODE_ID, MOTOR_SPEED_NODE_ID, PLANT_NODE_ID, PRESSURE_NODE_ID,
    START_MOTOR_NODE_ID, STOP_MOTOR_NODE_ID, TEMPERATURE_NODE_ID,HUMIDITY_NODE_ID
)

MethodCallback = Callable[[ua.NodeId], Awaitable[list[ua.Variant] | None]]


@dataclass(frozen=True)
class AddressSpaceNodes:
    """Handles to every application node created by the address-space builder."""

    plant: Node
    machine: Node
    temperature: Node
    humidity: Node
    pressure: Node
    motor_speed: Node
    start_motor: Node
    stop_motor: Node



def _localized(text: str) -> ua.LocalizedText:
    """Create an en-US LocalizedText, matching UA_LOCALIZEDTEXT in C."""
    return ua.LocalizedText(Locale="en-US", Text=text)


async def _add_object(parent: Node, namespace_index: int, identifier: str, name: str) -> Node:
    """Add an Object node with an explicit string NodeId and Organizes reference."""
    item = ua.AddNodesItem()
    item.RequestedNewNodeId = ua.NodeId(identifier, namespace_index)
    item.BrowseName = ua.QualifiedName(name, namespace_index)
    item.NodeClass = ua.NodeClass.Object
    item.ParentNodeId = parent.nodeid
    item.ReferenceTypeId = ua.NodeId(ua.ObjectIds.Organizes)
    item.TypeDefinition = ua.NodeId(ua.ObjectIds.BaseObjectType)
    attributes = ua.ObjectAttributes()
    attributes.DisplayName = _localized(name)
    item.NodeAttributes = attributes
    result = (await parent.session.add_nodes([item]))[0]
    result.StatusCode.check()
    return Node(parent.session, result.AddedNodeId)


async def _add_double_variable(
    parent: Node, namespace_index: int, identifier: str, name: str,
    description: str, initial_value: float,
) -> Node:
    """Add a writable scalar Double variable with the C attributes."""
    item = ua.AddNodesItem()
    item.RequestedNewNodeId = ua.NodeId(identifier, namespace_index)
    item.BrowseName = ua.QualifiedName(name, namespace_index)
    item.NodeClass = ua.NodeClass.Variable
    item.ParentNodeId = parent.nodeid
    item.ReferenceTypeId = ua.NodeId(ua.ObjectIds.HasComponent)
    item.TypeDefinition = ua.NodeId(ua.ObjectIds.BaseDataVariableType)
    attributes = ua.VariableAttributes()
    attributes.Value = ua.Variant(float(initial_value), ua.VariantType.Double)
    attributes.DataType = ua.NodeId(ua.ObjectIds.Double)
    attributes.ValueRank = ua.ValueRank.Scalar
    attributes.AccessLevel = ua.AccessLevel.CurrentRead.mask | ua.AccessLevel.CurrentWrite.mask
    attributes.UserAccessLevel = attributes.AccessLevel
    attributes.DisplayName = _localized(name)
    attributes.Description = _localized(description)
    item.NodeAttributes = attributes
    result = (await parent.session.add_nodes([item]))[0]
    result.StatusCode.check()
    return Node(parent.session, result.AddedNodeId)


async def _add_method(
    parent: Node, namespace_index: int, identifier: str, name: str, callback: MethodCallback,
) -> Node:
    """Add a HasComponent method with true executable flags and no arguments."""
    item = ua.AddNodesItem()
    node_id = ua.NodeId(identifier, namespace_index)
    item.RequestedNewNodeId = node_id
    item.BrowseName = ua.QualifiedName(name, namespace_index)
    item.NodeClass = ua.NodeClass.Method
    item.ParentNodeId = parent.nodeid
    item.ReferenceTypeId = ua.NodeId(ua.ObjectIds.HasComponent)
    attributes = ua.MethodAttributes()
    attributes.DisplayName = _localized(name)
    attributes.Executable = True
    attributes.UserExecutable = True
    item.NodeAttributes = attributes
    result = (await parent.session.add_nodes([item]))[0]
    result.StatusCode.check()
    parent.session.add_method_callback(node_id, callback)
    return Node(parent.session, result.AddedNodeId)


async def build_address_space(
    server: Server, namespace_uri: str, initial_temperature: float,initial_humidity: float,
    initial_pressure: float, initial_motor_speed: float,
    start_motor_callback: MethodCallback, stop_motor_callback: MethodCallback,
) -> tuple[int, AddressSpaceNodes]:
    """Create Objects/Plant/Machine1 and all five children using the C NodeIds."""
    namespace_index = await server.register_namespace(namespace_uri)
    plant = await _add_object(server.nodes.objects, namespace_index, PLANT_NODE_ID, "Plant")
    machine = await _add_object(plant, namespace_index, MACHINE_NODE_ID, "Machine1")
    temperature = await _add_double_variable(
        machine, namespace_index, TEMPERATURE_NODE_ID, "Temperature",
        "Machine1 Temperature", initial_temperature,
    )
    humidity = await _add_double_variable(
        machine,
        namespace_index,
        HUMIDITY_NODE_ID,
        "Humidity",
        "Machine1 Relative Humidity",
        initial_humidity,
    )
    pressure = await _add_double_variable(
        machine, namespace_index, PRESSURE_NODE_ID, "Pressure",
        "Machine1 Pressure", initial_pressure,
    )
    motor_speed = await _add_double_variable(
        machine, namespace_index, MOTOR_SPEED_NODE_ID, "MotorSpeed",
        "Machine1 Motor Speed", initial_motor_speed,
    )
    start_motor = await _add_method(
        machine, namespace_index, START_MOTOR_NODE_ID, "StartMotor", start_motor_callback,
    )
    stop_motor = await _add_method(
        machine, namespace_index, STOP_MOTOR_NODE_ID, "StopMotor", stop_motor_callback,
    )
    return namespace_index, AddressSpaceNodes(
        plant, machine, temperature, humidity, pressure, motor_speed, start_motor, stop_motor,
    )
