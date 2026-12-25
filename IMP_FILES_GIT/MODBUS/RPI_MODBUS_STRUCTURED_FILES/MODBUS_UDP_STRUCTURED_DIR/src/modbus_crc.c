#include "modbus_crc.h"
uint16_t modbus_crc16(const uint8_t *data, size_t length) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
    }
    return crc;
}
void modbus_append_crc(uint8_t *p, size_t n) {
    uint16_t crc = modbus_crc16(p, n);
    p[n] = (uint8_t)crc;
    p[n + 1] = (uint8_t)(crc >> 8);
}
bool modbus_validate_crc(const uint8_t *p, size_t n) {
    if (n < 3) return false;
    uint16_t got = (uint16_t)p[n-2] | ((uint16_t)p[n-1] << 8);
    return got == modbus_crc16(p, n-2);
}
