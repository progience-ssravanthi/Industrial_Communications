#ifndef DEVICE_CONFIG_H
#define DEVICE_CONFIG_H
#define SERVER_PORT 502
#define UNIT_ID 1
#define RESPONSE_TIMEOUT_MS 1000
#define MAX_RETRIES 3
#define POLL_INTERVAL_SECONDS 1
#define REQUEST_SIZE 14
#define RESPONSE_SIZE 260
#define DEVICE_COUNT 2
typedef struct { const char *name; const char *ip; } ModbusDevice;
static const ModbusDevice devices[DEVICE_COUNT] = {
    {"ESP32-S3", "192.168.168.47"},
    {"ESP32-C6-1", "192.168.168.233"}
};
#endif
