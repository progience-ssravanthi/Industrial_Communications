#ifndef REGISTER_CONFIG_H
#define REGISTER_CONFIG_H

#include <stdint.h>

#define SERVER_PORT     502
#define UNIT_ID         1
#define REG_COUNT       4

/*
 * Active variant: 405, 705, 1, 1.
 * For the 305/605 server variant, use register_config_305_605.h
 * as the contents of this file.
 */
static uint16_t holding_registers[REG_COUNT] =
{
    405,
    705,
    1,
    1
};

#endif /* REGISTER_CONFIG_H */
