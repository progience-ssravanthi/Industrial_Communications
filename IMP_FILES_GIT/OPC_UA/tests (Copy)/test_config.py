"""Tests for application configuration loading and validation."""

import json

import pytest

from opcua_app.config import load_config


def test_default_config_when_file_is_missing(tmp_path):
    """Use source-compatible defaults when no config file exists."""
    config = load_config(tmp_path / "missing.json")
    assert config.namespace_uri == "urn:industrial:machine:monitoring"
    assert config.temperature_poll_interval_seconds == 3.0


def test_reject_non_positive_temperature_interval(tmp_path):
    """Reject an invalid periodic callback interval."""
    path = tmp_path / "config.json"
    path.write_text(json.dumps({"temperature_poll_interval_seconds": 0}))
    with pytest.raises(ValueError, match="must be positive"):
        load_config(path)


def test_reject_unknown_configuration_key(tmp_path):
    """Catch misspelled config keys instead of silently ignoring them."""
    path = tmp_path / "config.json"
    path.write_text(json.dumps({"gpio_bakend": "gpiod"}))
    with pytest.raises(ValueError, match="Unknown configuration keys"):
        load_config(path)



def test_reject_unknown_temperature_backend(tmp_path):
    """Reject unsupported temperature sensor backends."""
    path = tmp_path / "config.json"
    path.write_text(json.dumps({"temperature_backend": "fake"}))
    with pytest.raises(ValueError, match="temperature_backend"):
        load_config(path)
