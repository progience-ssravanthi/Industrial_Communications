#ifndef MODBUS_CLIENT_H
#define MODBUS_CLIENT_H

#include <stdbool.h>
#include <modbus/modbus.h>

typedef struct
{
    const char *name;
    const char *ip;
    int unit_id;

    modbus_t *cli;
    bool connected;
    bool online;
    int failed_count;

} ModbusDevice;

extern ModbusDevice devices[];
extern const int device_count;

void close_device(ModbusDevice *device);
int connect_device(ModbusDevice *device);
int read_device(ModbusDevice *device);

#endif /* MODBUS_CLIENT_H */
