
"""DHT22 temperature and humidity sensor interface."""

import board
import adafruit_dht


class TemperatureSensor:
    """Read temperature and humidity from a DHT22 sensor."""

    def __init__(self) -> None:
        # Use the same PulseIn configuration as the successful test.
        self.sensor = adafruit_dht.DHT22(board.D22)

    def read(self) -> dict[str, float] | None:
        """Return the latest valid temperature and humidity readings."""
        try:
            temperature = self.sensor.temperature
            humidity = self.sensor.humidity

            if temperature is None or humidity is None:
                return None

            return {
                "temperature": float(temperature),
                "humidity": float(humidity),
            }

        except RuntimeError as error:
            # DHT22 can occasionally produce transient read errors.
            print(f"DHT22 read error: {error}")
            return None

    def close(self) -> None:
        """Release the DHT22 sensor resources."""
        self.sensor.exit()


class SimulatedTemperatureSensor:
    """Provide simulated readings when hardware is unavailable."""

    def __init__(self, temperature_c: float = 25.0) -> None:
        self.temperature_c = temperature_c

    def read(self) -> dict[str, float]:
        """Return simulated temperature and humidity."""
        return {
            "temperature": self.temperature_c,
            "humidity": 50.0,
        }

    def close(self) -> None:
        """No hardware resources to release."""
