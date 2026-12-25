"""Tests for GPIO simulation behavior without touching physical pins."""

from opcua_app.gpio_controller import GpioController


def test_simulation_gpio_lifecycle_and_led_methods(caplog):
    """Initialize, toggle both simulated outputs and release safely."""
    caplog.set_level("INFO")
    gpio = GpioController("simulation", "/dev/gpiochip0", 17, 27)
    gpio.initialize()
    gpio.red_led_on()
    gpio.red_led_off()
    gpio.green_led_on()
    gpio.green_led_off()
    gpio.cleanup()
    gpio.cleanup()
    assert "SIMULATION: red LED ON" in caplog.text
    assert "SIMULATION: green LED OFF" in caplog.text
