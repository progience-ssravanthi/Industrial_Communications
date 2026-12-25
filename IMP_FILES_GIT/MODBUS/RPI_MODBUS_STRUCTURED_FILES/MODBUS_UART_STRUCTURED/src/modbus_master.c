#include "modbus_master.h"
#include "device_config.h"
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <modbus/modbus.h>

static modbus_t *mb;
static bool connected;

bool modbus_master_initialize(void)
{
    mb = modbus_new_rtu(UART_DEVICE, BAUD_RATE, PARITY, DATA_BITS, STOP_BITS);
    if (!mb) {
        fprintf(stderr, "Modbus context creation failed: %s\n", modbus_strerror(errno));
        return false;
    }
    if (modbus_set_response_timeout(mb, RESPONSE_TIMEOUT_SEC, RESPONSE_TIMEOUT_USEC) == -1 ||
        modbus_set_byte_timeout(mb, BYTE_TIMEOUT_SEC, BYTE_TIMEOUT_USEC) == -1 ||
        modbus_set_error_recovery(mb, MODBUS_ERROR_RECOVERY_LINK |
                                      MODBUS_ERROR_RECOVERY_PROTOCOL) == -1) {
        fprintf(stderr, "Modbus configuration failed: %s\n", modbus_strerror(errno));
        return false;
    }
    return true;
}

bool modbus_master_connect(void)
{
    if (connected) return true;
    if (!mb || modbus_connect(mb) == -1) {
        fprintf(stderr, "UART connection failed: %s\n", modbus_strerror(errno));
        return false;
    }
    connected = true;
    printf("Modbus UART connected: %s\n", UART_DEVICE);
    return true;
}

bool modbus_master_read_registers(int slave_id, uint16_t *registers)
{
    if (!registers || !modbus_master_connect()) return false;
    if (modbus_set_slave(mb, slave_id) == -1) return false;

    for (int attempt = 1; attempt <= MAX_RETRIES; ++attempt) {
        int rc = modbus_read_registers(mb, 0, REGISTER_COUNT, registers);
        if (rc == REGISTER_COUNT) return true;
        fprintf(stderr, "Slave %d: read attempt %d/%d failed: %s\n",
                slave_id, attempt, MAX_RETRIES, modbus_strerror(errno));
        if (attempt < MAX_RETRIES) usleep(RETRY_DELAY_MS * 1000U);
    }
    return false;
}

bool modbus_master_write_register(int slave_id, uint16_t address, uint16_t value)
{
    if (address >= REGISTER_COUNT || !modbus_master_connect()) return false;
    if (modbus_set_slave(mb, slave_id) == -1) return false;

    if (modbus_write_register(mb, address, value) != 1) {
        fprintf(stderr, "Slave %d write failed: %s\n", slave_id, modbus_strerror(errno));
        return false;
    }
    printf("Slave %d: Register %u written with %u\n", slave_id, address, value);

    uint16_t readback = 0;
    if (modbus_read_registers(mb, address, 1, &readback) == 1 && readback == value) {
        printf("Write verification successful\n");
        return true;
    }
    printf("Write verification failed\n");
    return false;
}

void modbus_master_close(void)
{
    if (connected) { modbus_close(mb); connected = false; }
    if (mb) { modbus_free(mb); mb = NULL; }
}
