"""Control the two LED GPIO lines using libgpiod v2 or a test simulator."""

from __future__ import annotations

import logging
from typing import Any

LOGGER = logging.getLogger(__name__)


class GpioController:
    """Request BCM GPIO17 and GPIO27 as outputs, both initially inactive."""

    def __init__(self, backend: str, chip_path: str, red_led_pin: int, green_led_pin: int) -> None:
        self.backend = backend
        self.chip_path = chip_path
        self.red_led_pin = red_led_pin
        self.green_led_pin = green_led_pin
        self._request: Any = None
        self._value_type: Any = None
        self._initialized = False

    def initialize(self) -> None:
        """Initialize both outputs to OFF; use real gpiod unless simulation selected."""
        if self._initialized:
            return
        if self.backend == "simulation":
            self._initialized = True
            LOGGER.info("GPIO simulation initialized: red=OFF, green=OFF")
            return
        try:
            import gpiod
            from gpiod.line import Direction, Value
        except ImportError as exc:
            raise RuntimeError(
                "libgpiod v2 Python bindings are missing. Install the OS package python3-libgpiod."
            ) from exc
        if not hasattr(gpiod, "request_lines"):
            raise RuntimeError("This project requires the libgpiod v2 Python API")
        settings = gpiod.LineSettings(
            direction=Direction.OUTPUT, output_value=Value.INACTIVE
        )
        self._request = gpiod.request_lines(
            self.chip_path,
            consumer="OPC_UA_LED_Control",
            config={self.red_led_pin: settings, self.green_led_pin: settings},
        )
        self._value_type = Value
        self._initialized = True
        LOGGER.info(
            "GPIO initialized: red BCM GPIO%d OFF, green BCM GPIO%d OFF",
            self.red_led_pin, self.green_led_pin,
        )

    def red_led_on(self) -> None:
        """Set the red LED output active."""
        self._set_led(self.red_led_pin, True, "red")

    def red_led_off(self) -> None:
        """Set the red LED output inactive."""
        self._set_led(self.red_led_pin, False, "red")

    def green_led_on(self) -> None:
        """Set the green LED output active (available like the C helper)."""
        self._set_led(self.green_led_pin, True, "green")

    def green_led_off(self) -> None:
        """Set the green LED output inactive (available like the C helper)."""
        self._set_led(self.green_led_pin, False, "green")

    def _set_led(self, pin: int, enabled: bool, label: str) -> None:
        if not self._initialized:
            raise RuntimeError("GPIO has not been initialized")
        if self.backend == "simulation":
            LOGGER.info("SIMULATION: %s LED %s", label, "ON" if enabled else "OFF")
            return
        assert self._request is not None and self._value_type is not None
        value = self._value_type.ACTIVE if enabled else self._value_type.INACTIVE
        self._request.set_value(pin, value)
        LOGGER.info("%s LED %s", label.capitalize(), "ON" if enabled else "OFF")

    def cleanup(self) -> None:
        """Release requested GPIO resources; safe to call more than once."""
        if self._request is not None:
            self._request.release()
            self._request = None
        self._value_type = None
        self._initialized = False
        LOGGER.info("GPIO resources released")
