#include "modbus_master.h"
#include "device_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <stdint.h>
#include <stdbool.h>

static const int slave_ids[SLAVE_COUNT] = {1, 2, 3, 4};
static bool slave_online[SLAVE_COUNT];
static volatile sig_atomic_t running = 1;

static void signal_handler(int sig) { (void)sig; running = 0; }

static void update_status(int index, bool online)
{
    if (slave_online[index] != online) {
        slave_online[index] = online;
        printf("[%s] Slave %d %s\n", online ? "ONLINE" : "OFFLINE",
               slave_ids[index], online ? "recovered" : "is not responding");
    }
}

static void polling_scheduler(void)
{
    unsigned int next = 0;
    while (running) {
        int id = slave_ids[next];
        uint16_t regs[REGISTER_COUNT] = {0};
        printf("\n----------------------------------\nPolling slave %d\n", id);
        bool ok = modbus_master_read_registers(id, regs);
        update_status((int)next, ok);
        if (ok) {
            printf("Slave %d register values:\n", id);
            for (int i = 0; i < REGISTER_COUNT; ++i)
                printf("Register[%d] = %u\n", i, regs[i]);
        }
        next = (next + 1U) % SLAVE_COUNT;
        usleep(POLL_INTERVAL_MS * 1000U);
    }
}

int main(void)
{
    bool ok = false;
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    puts("====================================\n       MODBUS RTU MASTER\n====================================");

    if (!modbus_master_initialize()) goto cleanup;
    if (!modbus_master_connect()) goto cleanup;

    printf("UART: %s\nConfiguration: 9600, 8E1\nSlave IDs: 1, 2, 3, 4\n", UART_DEVICE);
    puts("Polling started. Press Ctrl+C to stop.");
    /* Optional FC06 example, intentionally disabled as in supplied source:
       modbus_master_write_register(1, 2, 1200); */
    polling_scheduler();
    ok = true;

cleanup:
    modbus_master_close();
    puts("\nModbus master stopped");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
