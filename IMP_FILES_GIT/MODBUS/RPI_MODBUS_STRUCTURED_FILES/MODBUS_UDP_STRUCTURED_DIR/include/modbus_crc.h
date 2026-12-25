#ifndef MODBUS_CRC_H
#define MODBUS_CRC_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
uint16_t modbus_crc16(const uint8_t *data, size_t length);
void modbus_append_crc(uint8_t *packet, size_t length_without_crc);
bool modbus_validate_crc(const uint8_t *packet, size_t packet_length);
#endif
