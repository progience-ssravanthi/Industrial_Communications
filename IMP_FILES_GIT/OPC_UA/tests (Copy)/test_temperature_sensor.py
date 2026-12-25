"""Tests for IIO temperature conversion and error handling."""

import errno

import pytest

from opcua_app.temperature_sensor import IioTemperatureSensor, SimulatedTemperatureSensor


def test_millidegree_value_converts_to_celsius(tmp_path):
    """Convert the C IIO integer scaling expression accurately."""
    path = tmp_path / "in_temp_input"
    path.write_text("25375\n", encoding="utf-8")
    assert IioTemperatureSensor(str(path)).read_temperature_c() == 25.375


def test_sensor_io_error_is_reported(tmp_path):
    """Report an unavailable IIO file without retrying it."""
    sensor = IioTemperatureSensor(str(tmp_path / "missing"))
    with pytest.raises(RuntimeError, match="Temperature reading failed"):
        sensor.read_temperature_c()


def test_invalid_sensor_value_is_reported(tmp_path):
    """Reject non-integer sensor contents just as fscanf failure does."""
    path = tmp_path / "in_temp_input"
    path.write_text("not-a-number", encoding="utf-8")
    with pytest.raises(RuntimeError, match="Temperature reading failed"):
        IioTemperatureSensor(str(path)).read_temperature_c()


def test_iio_eio_fails_one_sample_without_immediate_retry(tmp_path, monkeypatch):
    """Match C behavior: one sysfs read per polling callback."""
    from pathlib import Path

    path = tmp_path / "in_temp_input"
    attempts = {"count": 0}

    def fail_with_eio(self, *args, **kwargs):
        attempts["count"] += 1
        raise OSError(errno.EIO, "Input/output error")

    monkeypatch.setattr(Path, "read_text", fail_with_eio)
    sensor = IioTemperatureSensor(str(path))
    with pytest.raises(RuntimeError, match="Input/output error"):
        sensor.read_temperature_c()
    assert attempts["count"] == 1


def test_simulated_temperature_sensor_returns_configured_value():
    """Return a deterministic value without requiring a physical DHT11."""
    sensor = SimulatedTemperatureSensor(23.75)
    assert sensor.read_temperature_c() == 23.75
