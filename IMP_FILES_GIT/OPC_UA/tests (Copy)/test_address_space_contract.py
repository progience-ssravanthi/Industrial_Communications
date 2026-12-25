"""Static checks tying Python constants and configuration to the C source."""

import json
from pathlib import Path

from opcua_app.constants import (
    DHT11_DATA_BCM_PIN, GREEN_LED_BCM_PIN, INITIAL_MOTOR_SPEED,
    INITIAL_PRESSURE, INITIAL_TEMPERATURE_C, NAMESPACE_URI,
    RED_LED_BCM_PIN, TEMPERATURE_IIO_PATH, TEMPERATURE_POLL_INTERVAL_SECONDS,
)

ROOT = Path(__file__).resolve().parents[1]


def test_namespace_node_contract_and_initial_values():
    """Check the namespace and initial variable values from C address_space.c."""
    assert NAMESPACE_URI == "urn:industrial:machine:monitoring"
    assert INITIAL_TEMPERATURE_C == 68.5
    assert INITIAL_PRESSURE == 5.2
    assert INITIAL_MOTOR_SPEED == 1200.0


def test_hardware_pins_and_temperature_iio_path_match_c():
    """Check GPIO offsets, IIO path, and DHT11 device-tree data pin."""
    c_gpio = (ROOT / "reference_c/src/hardware/gpio.c").read_text()
    c_main = (ROOT / "reference_c/src/main.c").read_text()
    assert f"#define RED_LED_PIN   {RED_LED_BCM_PIN}" in c_gpio
    assert f"#define GREEN_LED_PIN {GREEN_LED_BCM_PIN}" in c_gpio
    assert TEMPERATURE_IIO_PATH in c_main
    assert DHT11_DATA_BCM_PIN == 22
    assert TEMPERATURE_POLL_INTERVAL_SECONDS == 3.0
