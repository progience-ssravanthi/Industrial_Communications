#ifndef MODBUS_SLAVE_H
#define MODBUS_SLAVE_H

#include "esp_err.h"

esp_err_t modbus_slave_initialize(void);
esp_err_t modbus_slave_registers_initialize(void);
esp_err_t modbus_slave_start(void);

void modbus_event_task(void *argument);

#endif
