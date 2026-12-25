#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <termios.h>
#include <poll.h>
#include <errno.h>
#include "device_config.h"
#include "modbus_crc.h"
#include "modbus_master.h"

void modbus_read_register(int fd, uint8_t server_address)
{
    uint8_t request[8] = {server_address, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00};
    size_t received = 0;
    uint8_t response[3 + (REG_COUNT * 2) + 2];
    uint16_t crc = modbus_crc16(request, 6);
    request[6] = crc & 0xFF;
    request[7] = (crc >> 8) & 0xFF;
    tcflush(fd, TCIFLUSH);
    write(fd, request, sizeof(request));
    tcdrain(fd);
    printf("\nSending Modbus request...\n");
    while (received < sizeof(response)) {
        struct pollfd pfd = {fd, POLLIN, 0};
        int ready = poll(&pfd, 1, 1000);
        if (ready < 0) { perror("poll failed"); return; }
        if (ready == 0) { printf("Response timeout: received %zu of %zu bytes\n", received, sizeof(response)); return; }
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) { printf("UART poll event error: 0x%x\n", pfd.revents); return; }
        int n = read(fd, response + received, sizeof(response) - received);
        if (n > 0) received += n;
    }
    uint16_t received_crc = response[11] | ((uint16_t)response[12] << 8);
    if (modbus_crc16(response, 11) != received_crc) { printf("Invalid CRC\n"); return; }
    if (response[0] != server_address || response[1] != 3 || response[2] != 8) { printf("Invalid response\n"); return; }
    printf("Received data from server...\n");
    for (int i = 0; i < REG_COUNT; i++) {
        uint16_t value = ((uint16_t)response[3 + (i * 2)] << 8) | response[4 + (i * 2)];
        printf("Register %d = value = %u\n", i, value);
    }
}

int modbus_write_register(int fd, uint8_t server_address, uint16_t address, uint16_t value)
{
    uint8_t request[8];
    request[0] = server_address; request[1] = 0x06;
    request[2] = (address >> 8) & 0xFF; request[3] = address & 0xFF;
    request[4] = (value >> 8) & 0xFF; request[5] = value & 0xFF;
    uint16_t crc = modbus_crc16(request, 6);
    request[6] = crc & 0xFF; request[7] = (crc >> 8) & 0xFF;
    tcflush(fd, TCIFLUSH);
    int written = write(fd, request, sizeof(request));
    if (written != sizeof(request)) { perror("Failed to send the Modbus Write request"); return -1; }
    tcdrain(fd);
    printf("write request sent : Register %u = %u\n", address, value);
    return 0;
}
