#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>

#include "device_config.h"
#include "modbus_client.h"

ModbusDevice devices[] =
{
    {"ESP32-S3",   "192.168.168.47",  1, NULL, false, false, 0},
    {"ESP32-C6-1", "192.168.168.233", 1, NULL, false, false, 0},
    {"ESP32-C6-2", "192.168.168.49",  1, NULL, false, false, 0}
};

const int device_count = sizeof(devices) / sizeof(devices[0]);

/* Close connection */
void close_device(ModbusDevice *device)
{
    if (device->cli != NULL)
    {
        if (device->connected)
            modbus_close(device->cli);

        modbus_free(device->cli);
        device->cli = NULL;
    }

    device->connected = false;
}

/* Establish connection */
int connect_device(ModbusDevice *device)
{
    device->cli = modbus_new_tcp(device->ip, SERVER_PORT);

    if (device->cli == NULL)
    {
        printf("%s: Context creation failed\n", device->name);
        return -1;
    }

    if (modbus_set_response_timeout(
            device->cli, RESPONSE_TIMEOUT, 0) == -1)
    {
        printf("%s: Timeout configuration failed\n", device->name);
        close_device(device);
        return -1;
    }

    if (modbus_set_slave(device->cli, device->unit_id) == -1)
    {
        printf("%s: Unit ID configuration failed\n", device->name);
        close_device(device);
        return -1;
    }

    if (modbus_connect(device->cli) == -1)
    {
        printf("%s: Connection failed: %s\n",
               device->name, modbus_strerror(errno));

        close_device(device);
        return -1;
    }

    device->connected = true;

    printf("%s: Connection established\n", device->name);

    return 0;
}

/* Read holding registers */
int read_device(ModbusDevice *device)
{
    uint16_t registers[REG_COUNT] = {0};
    int ret;

    for (int attempt = 1; attempt <= MAX_RETRIES; attempt++)
    {
        /* Connect if not already connected */
        if (!device->connected)
        {
            if (connect_device(device) == -1)
            {
                sleep(1);
                continue;
            }
        }

        /* Read four holding registers */
        ret = modbus_read_registers(
            device->cli, 0, REG_COUNT, registers);

        if (ret == REG_COUNT)
        {
            device->failed_count = 0;

            if (!device->online)
                printf("%s: ONLINE\n", device->name);

            device->online = true;

            printf("\n%s Register Values:\n", device->name);

            float temperature = registers[0] / 10.0f;
            float humidity = registers[1] / 10.0f;

            printf("\n========== %s SENSOR DATA ==========\n",
                   device->name);

            printf("Temperature : %.1f C\n", temperature);
            printf("Humidity    : %.1f %%\n", humidity);

            printf("Sensor Status : %s\n",
                   registers[2] == 1 ? "OK" : "ERROR");

            printf("Device Status : %s\n",
                   registers[3] == 1 ? "ONLINE" : "OFFLINE");

            /*
             * The original source contained a commented-out loop
             * that printed each register individually. It is omitted
             * here because it was inactive and did not affect behaviour.
             */

            return 0;
        }

        if (ret == -1)
        {
            printf("%s: Read failed: %s\n",
                   device->name, modbus_strerror(errno));
        }
        else
        {
            printf("%s: Unexpected register count: %d\n",
                   device->name, ret);
        }

        /* Close failed connection and try again */
        close_device(device);

        printf("%s: Retrying (%d/%d)\n",
               device->name, attempt, MAX_RETRIES);

        sleep(1);
    }

    device->failed_count++;

    if (device->failed_count >= OFFLINE_LIMIT)
    {
        if (device->online)
            printf("%s: OFFLINE\n", device->name);

        device->online = false;
    }
    else
    {
        printf("%s: Communication failed (%d/%d)\n",
               device->name,
               device->failed_count,
               OFFLINE_LIMIT);
    }

    return -1;
}
