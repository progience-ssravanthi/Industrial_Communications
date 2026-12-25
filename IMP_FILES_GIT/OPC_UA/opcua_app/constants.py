"""Constants copied from the C reference implementation."""

NAMESPACE_URI = "urn:industrial:machine:monitoring"
SERVER_ENDPOINT = "opc.tcp://0.0.0.0:4840"
CLIENT_ENDPOINT = "opc.tcp://127.0.0.1:4840"

PLANT_NODE_ID = "Plant"
MACHINE_NODE_ID = "Machine1"
TEMPERATURE_NODE_ID = "Temperature"
PRESSURE_NODE_ID = "Pressure"
MOTOR_SPEED_NODE_ID = "MotorSpeed"
START_MOTOR_NODE_ID = "StartMotor"
STOP_MOTOR_NODE_ID = "StopMotor"

INITIAL_TEMPERATURE_C = 68.5
HUMIDITY_NODE_ID = "Humidity"
INITIAL_HUMIDITY = 50.0
INITIAL_PRESSURE = 5.2
INITIAL_MOTOR_SPEED = 1200.0
TEMPERATURE_IIO_PATH = "/sys/bus/iio/devices/iio:device0/in_temp_input"
TEMPERATURE_SCALE = 0.001
TEMPERATURE_POLL_INTERVAL_SECONDS = 3.0

GPIO_CHIP = "/dev/gpiochip0"
RED_LED_BCM_PIN = 17
GREEN_LED_BCM_PIN = 27
DHT11_DATA_BCM_PIN = 22  # Linux IIO driver owns this line via the dht11 overlay.
