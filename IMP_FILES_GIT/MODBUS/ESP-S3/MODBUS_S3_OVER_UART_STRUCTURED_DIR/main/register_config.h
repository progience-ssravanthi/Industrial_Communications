#ifndef REGISTER_CONFIG_H
#define REGISTER_CONFIG_H
#include <stdint.h>
#define HOLDING_REG_COUNT 4
#define DEVICE_ADDRESS 1
static uint16_t holding_registers[HOLDING_REG_COUNT] = {100, 250, 1200, 500};
#endif
