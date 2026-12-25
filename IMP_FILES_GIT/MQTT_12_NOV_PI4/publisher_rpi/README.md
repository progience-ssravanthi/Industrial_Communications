# MQTT Publisher — Raspberry Pi 5

This project runs on the Raspberry Pi that publishes sensor data.

## Dependencies

```bash
sudo apt update
sudo apt install -y build-essential pkg-config libmosquitto-dev
```

## Build

```bash
make
```

## Run

Default broker: `192.168.168.216:1883`  
Default topic: `rpi5/sensor/data`

```bash
./mqtt_publisher
```

Override broker configuration if needed:

```bash
MQTT_BROKER_HOST=192.168.168.216 MQTT_BROKER_PORT=1883 ./mqtt_publisher
```

Optional authentication:

```bash
MQTT_USERNAME='your-user' MQTT_PASSWORD='your-password' ./mqtt_publisher
```

Optional TLS (CA certificate required):

```bash
MQTT_TLS=1 MQTT_CAFILE=/path/to/ca.crt ./mqtt_publisher
```

The current source generates simulated readings. Replace `generate_sensor_readings()` with your real sensor/register acquisition code before deployment.

Clean build output:

```bash
make clean
```
