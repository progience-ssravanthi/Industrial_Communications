# Raspberry Pi installation and operation

## 1. OS packages

```bash
sudo apt update
sudo apt install -y python3-venv python3-dev python3-libgpiod gpiod
```

The application uses the libgpiod **v2** Python API. On Raspberry Pi OS, use the OS package `python3-libgpiod`; the project intentionally does not install a pip `gpiod` package over the OS binding.

## 2. Create a virtual environment

From the extracted project directory:

```bash
python3 -m venv .venv --system-site-packages
source .venv/bin/activate
python -m pip install --upgrade pip
python -m pip install -r requirements.txt
```

If your existing environment is at `../.venv`, you can activate that instead, provided it contains `asyncua==1.1.8` and pytest. Do not copy a virtual environment between computers or architectures.

## 3. Check DHT11 device-tree overlay

The C project uses the Linux IIO path `/sys/bus/iio/devices/iio:device0/in_temp_input`. The DHT11 DATA line is BCM GPIO22 (physical pin 15). The Raspberry Pi OS configuration used by the source project includes:

```ini
dtoverlay=dht11,gpiopin=22
```

Reboot after changing `/boot/firmware/config.txt`, then check the IIO file exists and can be read. The Python application does not configure the overlay.

## 4. Configure the GPIO mode

`config.json` uses real GPIO and the real IIO temperature sensor by default (`"gpio_backend": "gpiod"`, `"temperature_backend": "iio"`). For software-only testing, use `config.simulation.json`; it simulates both LEDs and temperature and does not require GPIO or DHT11 hardware:

```bash
python -m opcua_app.server --config config.simulation.json
```

Simulation mode logs LED changes but does not access physical pins. For actual hardware operation, start with the normal `config.json`.

## 5. Start server

```bash
source .venv/bin/activate
python -m opcua_app.server --config config.json
```

The endpoint listens on TCP port 4840. The address `0.0.0.0` means listen on all network interfaces. The client default is localhost; use `--url opc.tcp://PI_IP:4840` from another computer.

## 6. Start client in another terminal

```bash
source .venv/bin/activate
python -m opcua_app.client interactive
```

Menu journey: `1. Explore Address Space` → Objects → Plant → Machine1. Select a Variable for Read/Write/Subscribe, or select StartMotor/StopMotor to invoke the method. Press Ctrl+C to stop a subscription.

## 7. Direct client commands

```bash
python -m opcua_app.client browse
python -m opcua_app.client read
python -m opcua_app.client write Temperature 24.5
python -m opcua_app.client write Pressure 6.4
python -m opcua_app.client write MotorSpeed 1500.0
python -m opcua_app.client start
python -m opcua_app.client stop
python -m opcua_app.client subscribe Temperature --interval 500
```

For another host:

```bash
python -m opcua_app.client --url opc.tcp://192.168.1.50:4840 browse
```

Replace the example IP with the Raspberry Pi's actual LAN IP. Ensure firewall/network access to TCP 4840.

## 8. Run tests

```bash
python -m compileall -q opcua_app tests
python -m pytest -v
```

Tests use an ephemeral localhost port and simulation/mocked files where possible. They do not test real GPIO wiring or DHT11 electrical signaling.

## Wiring notes

- Red LED: BCM GPIO17, physical pin 11 (use a current-limiting resistor).
- Green LED: BCM GPIO27, physical pin 13 (use a current-limiting resistor).
- DHT11 DATA: BCM GPIO22, physical pin 15.
- DHT11 VCC: 3.3 V, physical pin 1.
- DHT11 GND: physical pin 6 or another Pi ground.

Disconnect power before changing wiring. Verify module pin order from its markings/datasheet.
