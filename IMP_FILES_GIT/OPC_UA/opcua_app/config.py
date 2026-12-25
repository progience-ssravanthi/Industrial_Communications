"""Load and validate runtime configuration."""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from opcua_app import constants as defaults


@dataclass(frozen=True)
class AppConfig:
    """Runtime settings for the OPC UA server and Raspberry Pi hardware."""

    endpoint: str = defaults.SERVER_ENDPOINT
    namespace_uri: str = defaults.NAMESPACE_URI
#    temperature_iio_path: str = defaults.TEMPERATURE_IIO_PATH
#    temperature_backend: str = "iio"
#    simulation_temperature_c: float = 25.0
#    temperature_scale: float = defaults.TEMPERATURE_SCALE
    temperature_backend: str = "dht22"
    simulation_temperature_c: float = 25.0
    initial_humidity: float = defaults.INITIAL_HUMIDITY
    temperature_poll_interval_seconds: float = defaults.TEMPERATURE_POLL_INTERVAL_SECONDS
    initial_temperature_c: float = defaults.INITIAL_TEMPERATURE_C
    initial_pressure: float = defaults.INITIAL_PRESSURE
    initial_motor_speed: float = defaults.INITIAL_MOTOR_SPEED
    gpio_backend: str = "gpiod"
    gpio_chip: str = defaults.GPIO_CHIP
    red_led_bcm_pin: int = defaults.RED_LED_BCM_PIN
    green_led_bcm_pin: int = defaults.GREEN_LED_BCM_PIN


def load_config(path: str | Path = "config.json") -> AppConfig:
    """Read JSON configuration; use C-project defaults if the file is absent."""
    config_path = Path(path)
    if not config_path.exists():
        return AppConfig()
    raw: dict[str, Any] = json.loads(config_path.read_text(encoding="utf-8"))
    allowed = set(AppConfig.__dataclass_fields__)
    unknown = set(raw) - allowed
    if unknown:
        raise ValueError(f"Unknown configuration keys: {', '.join(sorted(unknown))}")
    config = AppConfig(**raw)
    if not config.endpoint.startswith("opc.tcp://"):
        raise ValueError("endpoint must start with opc.tcp://")
    if not config.namespace_uri.strip():
        raise ValueError("namespace_uri cannot be empty")
    if config.temperature_poll_interval_seconds <= 0:
        raise ValueError("temperature_poll_interval_seconds must be positive")
    if config.temperature_backend not in {"dht22", "simulation"}:
        raise ValueError("temperature_backend must be dht22 or simulation")
    if config.gpio_backend not in {"gpiod", "simulation"}:
        raise ValueError("gpio_backend must be 'gpiod' or 'simulation'")
    if config.red_led_bcm_pin == config.green_led_bcm_pin:
        raise ValueError("red and green LED pins must be different")
    return config
