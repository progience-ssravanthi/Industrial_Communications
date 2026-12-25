#ifndef REGISTER_CONFIG_405_705_H
#define REGISTER_CONFIG_405_705_H

#include <stdint.h>

#define SERVER_PORT     502
#define UNIT_ID         1
#define REG_COUNT       4

static uint16_t holding_registers[REG_COUNT] =
{
    405,
    705,
    1,
    1
};

#endif /* REGISTER_CONFIG_405_705_H */
