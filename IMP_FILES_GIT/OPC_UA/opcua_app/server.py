"""Start the OPC UA server with behavior matching the supplied C application."""

from __future__ import annotations

import argparse
import asyncio
import logging
import signal

from asyncua import Server, ua

from opcua_app.address_space import AddressSpaceNodes, build_address_space
from opcua_app.config import load_config
from opcua_app.gpio_controller import GpioController
from opcua_app.temperature_sensor import (
    TemperatureSensor,
    SimulatedTemperatureSensor,
)
from pathlib import Path

from asyncua.crypto.truststore import TrustStore
from asyncua.crypto.validator import (
    CertificateValidator,
    CertificateValidatorOptions,
)
from opcua_app.authentication import PasswordUserManager
#from opcua_app.access_control import ApplicationPermissionRuleset
SERVER_APPLICATION_URI = "urn:raspberrypi:industrial:opcua:server"
LOGGER = logging.getLogger("opcua_app.server")


#async def update_temperature(
#    nodes: AddressSpaceNodes, sensor: IioTemperatureSensor,
#    interval_seconds: float, stop_event: asyncio.Event,
#) -> None:
"""Update Temperature every three seconds; retain the old value on read error."""
#    while not stop_event.is_set():
#        # open62541's repeated callback first runs after its 3000 ms interval.
#        try:
#            await asyncio.wait_for(stop_event.wait(), timeout=interval_seconds)
#            return
#        except TimeoutError:
#            pass
#        try:
#            temperature = await asyncio.to_thread(sensor.read_temperature_c)
#            await nodes.temperature.write_value(
#                ua.Variant(temperature, ua.VariantType.Double)
#            )
#            LOGGER.info("OPC UA Temperature updated: %.2f C", temperature)
#        except (OSError, RuntimeError, ValueError) as exc:
#            LOGGER.warning(
#                "Temperature reading failed. Keeping previous OPC UA value: %s", exc
#            )
async def update_temperature(
    nodes: AddressSpaceNodes,
    sensor: TemperatureSensor | SimulatedTemperatureSensor,
    interval_seconds: float,
    stop_event: asyncio.Event,
) -> None:
    """Read DHT22 and update OPC UA temperature and humidity variables."""

    while not stop_event.is_set():
        try:
            await asyncio.wait_for(
                stop_event.wait(),
                timeout=interval_seconds,
            )
            return
        except TimeoutError:
            pass

        try:
            readings = await asyncio.to_thread(sensor.read)

            if readings is None:
                LOGGER.warning(
                    "DHT22 reading failed. Keeping previous OPC UA values."
                )
                continue

            temperature = readings["temperature"]
            humidity = readings["humidity"]

            await nodes.temperature.write_value(
                ua.Variant(temperature, ua.VariantType.Double)
            )

            await nodes.humidity.write_value(
                ua.Variant(humidity, ua.VariantType.Double)
            )

            LOGGER.info(
                "OPC UA sensor update: Temperature=%.2f C, Humidity=%.2f%%",
                temperature,
                humidity,
            )

        except (OSError, RuntimeError, ValueError, KeyError) as exc:
            LOGGER.warning(
                "Sensor update failed. Keeping previous OPC UA values: %s",
                exc,
            )


async def run_server(config_path: str = "config.json") -> None:
    """Initialize hardware, address space and server; release resources on exit."""
    config = load_config(config_path)
    gpio = GpioController(
        config.gpio_backend, config.gpio_chip,
        config.red_led_bcm_pin, config.green_led_bcm_pin,
    )
    server = Server(user_manager=PasswordUserManager("pki/users.json"))
    stop_event = asyncio.Event()
    temperature_task: asyncio.Task[None] | None = None
    gpio_initialized = False
    sensor = None

    async def start_motor_callback(parent: ua.NodeId) -> list[ua.Variant]:
        """C StartMotor behavior: switch red LED ON; return no output arguments."""
        del parent
        await asyncio.to_thread(gpio.red_led_on)
        LOGGER.info("Motor started - Red LED ON")
        LOGGER.info("StartMotor Method called")
        return []

    async def stop_motor_callback(parent: ua.NodeId) -> list[ua.Variant]:
        """C StopMotor behavior: switch red LED OFF; return no output arguments."""
        del parent
        await asyncio.to_thread(gpio.red_led_off)
        LOGGER.info("Motor stopped - Red LED OFF")
        LOGGER.info("StopMotor Method called")
        return []

    try:
        gpio.initialize()
        gpio_initialized = True
        await server.init()
        # Require username/password authentication for every client session.
        server.set_identity_tokens([
    		ua.UserNameIdentityToken,
        ])

        # Configure server endpoint and application identity.
        server.set_endpoint(config.endpoint)
        server.set_server_name("OPC UA Industrial Machine Monitoring Server")
        await server.set_application_uri(SERVER_APPLICATION_URI)

        # Load the server's own certificate and private key.
        await server.load_certificate("pki/server/server_cert.der")
        await server.load_private_key("pki/server/server_key.pem")

        # Load certificates trusted by the server.
        server_trust_store = TrustStore(
            [Path("pki/server_trust/certs")],
            [],
        )
        await server_trust_store.load()

        # Validate connecting client application certificates.
        server_certificate_validator = CertificateValidator(
            options=(
                CertificateValidatorOptions.TIME_RANGE
                | CertificateValidatorOptions.URI
                | CertificateValidatorOptions.KEY_USAGE
                | CertificateValidatorOptions.EXT_KEY_USAGE
                | CertificateValidatorOptions.TRUSTED
                | CertificateValidatorOptions.REVOKED
                | CertificateValidatorOptions.PEER_CLIENT
            ),
            trust_store=server_trust_store,
        )

        server.set_certificate_validator(server_certificate_validator)

        # Keep NoSecurity temporarily for migration testing.
        # Add Basic256Sha256 SignAndEncrypt for secure clients.
        server.set_security_policy([
            ua.SecurityPolicyType.Basic256Sha256_SignAndEncrypt,
        ])
        namespace_index, nodes = await build_address_space(
            server,
            config.namespace_uri,
            config.initial_temperature_c,
            config.initial_humidity,
            config.initial_pressure,
            config.initial_motor_speed,
            start_motor_callback,
            stop_motor_callback,
        )
        if config.temperature_backend == "simulation":
            sensor = SimulatedTemperatureSensor(config.simulation_temperature_c)
        else:
            sensor = TemperatureSensor()
        loop = asyncio.get_running_loop()
        for sig in (signal.SIGINT, signal.SIGTERM):
            try:
                loop.add_signal_handler(sig, stop_event.set)
            except (NotImplementedError, RuntimeError):
                LOGGER.debug("Signal handler for %s is unavailable", sig)

        async with server:
            LOGGER.info("OPC UA Server started successfully")
            LOGGER.info("Endpoint: %s", config.endpoint)
            LOGGER.info("Namespace URI: %s", config.namespace_uri)
            LOGGER.info("Namespace Index: %d", namespace_index)
            LOGGER.info("Address space: Objects > Plant > Machine1")
            temperature_task = asyncio.create_task(
                update_temperature(
                    nodes, sensor, config.temperature_poll_interval_seconds, stop_event
                ),
                name="opcua-temperature-updater",
            )
            await stop_event.wait()
    finally:
        stop_event.set()
        try:
            if temperature_task is not None:
                temperature_task.cancel()
                try:
                    await temperature_task
                except asyncio.CancelledError:
                    pass
        finally:
            if sensor is not None:
                try:
                    await asyncio.to_thread(sensor.close)
                except Exception:
                    LOGGER.exception("Failed to release DHT22 sensor")
            if gpio_initialized:
                await asyncio.to_thread(gpio.cleanup)
            LOGGER.info("OPC UA Server stopped")


def main() -> None:
    """Parse server options and run the asynchronous server."""
    parser = argparse.ArgumentParser(description="OPC UA server matching the C application")
    parser.add_argument("--config", default="config.json", help="JSON configuration file")
    args = parser.parse_args()
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s %(levelname)s %(name)s: %(message)s",
    )
    # asyncua emits one INFO line per built-in standard node during startup.
    # Suppress that initialization noise while keeping warnings/errors visible.
    logging.getLogger("asyncua.server.address_space").setLevel(logging.WARNING)
    try:
        asyncio.run(run_server(args.config))
    except KeyboardInterrupt:
        LOGGER.info("Interrupted by user")


if __name__ == "__main__":
    main()
