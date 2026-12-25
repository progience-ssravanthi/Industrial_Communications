# OPC UA Python project — functional counterpart of the supplied C project

This is a complete Python implementation of the OPC UA server and interactive client in the supplied `OPC_UA.zip` C/open62541 project. It is intended to preserve the same OPC UA-visible address space and application behavior while using Python `asyncua`. The original C source snapshot is included under `reference_c/` and is not modified.

## What is included

```text
opcua_python_c_parity_complete/
├── opcua_app/
│   ├── address_space.py       # Plant/Machine1/variables/methods
│   ├── client.py              # interactive browser + CLI read/write/subscribe/call
│   ├── config.py              # validated JSON configuration
│   ├── constants.py           # C namespace, NodeIds, values and pin map
│   ├── gpio_controller.py     # libgpiod v2 and simulation backend
│   ├── server.py               # server lifecycle and 3-second temperature polling
│   └── temperature_sensor.py  # Linux IIO temperature reader
├── tests/                     # unit and live OPC UA integration tests
├── docs/                      # parity map and Raspberry Pi instructions
├── reference_c/               # supplied C src/ and client/ snapshot
├── config.json                # real GPIO backend
├── config.simulation.json     # no-hardware software testing
├── requirements.txt
└── pyproject.toml
```

## Exact OPC UA address space

```text
Objects
  └── Organizes → Plant (ns=N;s=Plant)
        └── Organizes → Machine1 (ns=N;s=Machine1)
              ├── HasComponent → Temperature (Double, scalar, 68.5)
              ├── HasComponent → Pressure (Double, scalar, 5.2)
              ├── HasComponent → MotorSpeed (Double, scalar, 1200.0)
              ├── HasComponent → StartMotor (Method, no arguments)
              └── HasComponent → StopMotor (Method, no arguments)
```

Namespace URI: `urn:industrial:machine:monitoring`. `N` is assigned at runtime; resolve the namespace index using the URI. Variable access is read/write. Descriptions and method flags match the C source.

## Actual hardware behavior preserved

- `/dev/gpiochip0`, BCM GPIO17 red LED, BCM GPIO27 green LED, both output and OFF at initialization.
- `StartMotor` switches only the red LED ON. `StopMotor` switches only the red LED OFF. Green helper methods exist but are not called by the current C method callbacks, so Python does not turn the green LED on/off during these methods.
- Hardware mode reads DHT11 through `/sys/bus/iio/devices/iio:device0/in_temp_input`; the raw integer is multiplied by 0.001 and polled every 3 seconds. Read failures retain the previous value.
- Simulation mode uses a configurable fixed temperature (25.0 °C by default), so it does not require the DHT11 overlay or produce missing-IIO-file warnings.

## Quick start (Raspberry Pi)

See [docs/INSTALL_RASPBERRY_PI.md](docs/INSTALL_RASPBERRY_PI.md) for complete installation, wiring, and run instructions. Short version:

```bash
sudo apt update
sudo apt install -y python3-venv python3-dev python3-libgpiod gpiod
python3 -m venv .venv --system-site-packages
source .venv/bin/activate
python -m pip install -r requirements.txt
python -m opcua_app.server
```

In another terminal:

```bash
source .venv/bin/activate
python -m opcua_app.client interactive
```

For a no-hardware smoke test, use `python -m opcua_app.server --config config.simulation.json`.

## Verification

```bash
python -m compileall -q opcua_app tests
python -m pytest -v
```

The integration test starts a real local asyncua server on a temporary port and uses a client to verify the namespace, NodeIds, hierarchy, references, variable attributes and values, read/write, method flags, no-argument contract and method callbacks. Hardware tests are separate; automated tests cannot prove that the physical LEDs or DHT11 wiring work.

## Security note

The source application uses a simple default development configuration. This parity implementation enables `NoSecurity` to keep local interoperability straightforward. Do not expose it to untrusted networks or the public internet. Production deployment should configure certificates, encryption, authentication and access control.
