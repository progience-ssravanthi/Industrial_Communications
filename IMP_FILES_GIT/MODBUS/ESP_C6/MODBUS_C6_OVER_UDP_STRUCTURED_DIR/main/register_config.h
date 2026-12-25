#ifndef REGISTER_CONFIG_H
#define REGISTER_CONFIG_H
#include <stdint.h>
/* Register 0: temperature x10; Register 1: humidity x10. */
static uint16_t holding_registers[2] = {405, 705};
#endif
