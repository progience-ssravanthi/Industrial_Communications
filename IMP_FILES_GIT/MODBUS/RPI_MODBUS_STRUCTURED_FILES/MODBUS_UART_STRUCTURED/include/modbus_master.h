#ifndef MODBUS_MASTER_H
#define MODBUS_MASTER_H
#include <stdbool.h>
#include <stdint.h>
bool modbus_master_initialize(void);
bool modbus_master_connect(void);
bool modbus_master_read_registers(int slave_id, uint16_t *registers);
bool modbus_master_write_register(int slave_id, uint16_t address, uint16_t value);
void modbus_master_close(void);
#endif
