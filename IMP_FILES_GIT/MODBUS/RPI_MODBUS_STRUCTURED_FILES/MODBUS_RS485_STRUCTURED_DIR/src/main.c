#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <termios.h>
#include "device_config.h"
#include "rs485_uart.h"
#include "server_scheduler.h"
#include "modbus_master.h"

int main(void)
{
    int fd = uart_init();
    if (fd < 0) return 1;
    printf("Modbus RTU client started\n");
    uint8_t selected_server;
    while (1) {
        selected_server = schedule_server();
        printf("\nScheduler selected server: %u\n", selected_server);
        modbus_read_register(fd, selected_server);
        usleep(SCHEDULER_SLOT_MS * 10000U);
    }
    close(fd);
    return 0;
}
