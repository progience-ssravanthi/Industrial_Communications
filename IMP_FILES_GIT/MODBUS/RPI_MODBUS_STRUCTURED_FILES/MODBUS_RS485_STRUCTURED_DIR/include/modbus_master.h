#ifndef MODBUS_MASTER_H
#define MODBUS_MASTER_H
#include <stdint.h>
void modbus_read_register(int fd, uint8_t server_address);
int modbus_write_register(int fd, uint8_t server_address, uint16_t address, uint16_t value);
#endif
