# C-to-Python functional parity map

This Python project is based on the supplied `OPC_UA.zip` C/open62541 source. The `reference_c/` directory is a byte-for-byte source snapshot of the supplied C `src/` and `client/` trees; it is included for comparison and is not modified by the Python application.

## Server mapping

| Supplied C source | Python module | Preserved behavior |
|---|---|---|
| `src/opcua/server.c` | `opcua_app/server.py` | Default server lifecycle, TCP OPC UA endpoint on port 4840, graceful stop |
| `src/opcua/address_space.c` | `opcua_app/address_space.py` | Namespace URI, explicit string NodeIds, object hierarchy, reference types, Double variable attributes and metadata |
| `src/opcua/methods.c` | `opcua_app/address_space.py`, `opcua_app/server.py` | StartMotor and StopMotor methods, zero inputs/outputs, executable flags and callbacks |
| `src/hardware/gpio.c` | `opcua_app/gpio_controller.py` | libgpiod v2, `/dev/gpiochip0`, BCM GPIO17/27 outputs initially inactive, consumer string and helper operations |
| `src/main.c` | `opcua_app/server.py`, `opcua_app/temperature_sensor.py` | IIO temperature read, integer-to-Celsius conversion, 3000 ms periodic update, retain previous value on read failure, startup/shutdown order |
| `client/main.c` | `opcua_app/client.py` | Interactive browser, variable read/write/subscribe, method call, disconnect and direct CLI commands |

## Exact address-space contract

```text
Objects (ns=0;i=85)
  -- Organizes --> Plant (ns=N;s=Plant)
        -- Organizes --> Machine1 (ns=N;s=Machine1)
              -- HasComponent --> Temperature (Double, scalar, 68.5)
              -- HasComponent --> Pressure (Double, scalar, 5.2)
              -- HasComponent --> MotorSpeed (Double, scalar, 1200.0)
              -- HasComponent --> StartMotor (Method)
              -- HasComponent --> StopMotor (Method)
```

`N` is the namespace index assigned by the running server. The stable identity is the namespace URI `urn:industrial:machine:monitoring` plus each string identifier. Never assume a namespace index is globally fixed.

All three variables are read/write scalar `Double` nodes. Their descriptions are `Machine1 Temperature`, `Machine1 Pressure`, and `Machine1 Motor Speed`. Both methods have `Executable=True`, `UserExecutable=True`, and no input or output arguments.

## Hardware behavior (actual C behavior, not comments)

- GPIO chip: `/dev/gpiochip0`.
- BCM GPIO17 (physical header pin 11): red LED.
- BCM GPIO27 (physical header pin 13): green LED.
- Both outputs are requested together and initialized inactive/OFF.
- `StartMotor` calls `redLedOn()` only.
- `StopMotor` calls `redLedOff()` only.
- Green LED helper functions exist, but the current C method callbacks do not call them. The Python implementation intentionally preserves that behavior.
- DHT11 DATA is BCM GPIO22 (physical pin 15), configured by Linux using `dtoverlay=dht11,gpiopin=22`. The kernel IIO driver owns this pin; the Python GPIO controller does not request it.

## Temperature behavior

The C code reads `/sys/bus/iio/devices/iio:device0/in_temp_input` as an integer and divides by `1000.0`. The callback is registered with a 3000 ms interval. A failed read leaves the last OPC UA Temperature value unchanged and the server continues running. The Python task waits for the first 3-second interval before the first read, matching the repeated-callback schedule.

## Deliberate non-equivalences / source observations

- The C server's default configuration is retained as the security/configuration model; the Python configuration exposes a NoSecurity endpoint to match the supplied development setup. This is not suitable for an untrusted network.
- The C source declares `startTemperatureMonitoring()` in `temperature_monitor.h`, but `temperature_monitor.c` is empty and the active implementation is in `src/main.c`. The Python project implements the active `main.c` behavior.
- The C `src/main.c` contains a large commented-out duplicate address-space implementation. The active code calls `createAddressSpace()` and `createMotorMethods()`; Python follows the active path.
- C and Python use different implementation libraries (`open62541` and `asyncua`), so internal scheduling, transport details and diagnostic messages are library-specific. The goal is matching OPC UA-visible contract and application behavior, not identical internal code.
