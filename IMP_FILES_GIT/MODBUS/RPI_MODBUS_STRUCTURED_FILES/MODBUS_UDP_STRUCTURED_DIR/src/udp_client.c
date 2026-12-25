#define _POSIX_C_SOURCE 200809L
#include "udp_client.h"
#include "modbus_crc.h"
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <poll.h>
#include <stdbool.h>
#include <arpa/inet.h>
#include <sys/socket.h>

static uint16_t transaction_id = 1;

static int remaining_ms(const struct timespec *deadline) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return 0;
    long ms = (deadline->tv_sec-now.tv_sec)*1000L +
              (deadline->tv_nsec-now.tv_nsec)/1000000L;
    if (ms <= 0) return 0;
    return ms > 2147483647L ? 2147483647 : (int)ms;
}

int udp_client_read_device(int sockfd, const ModbusDevice *device,
                           float *temperature, float *humidity) {
    struct sockaddr_in server = {0};
    server.sin_family = AF_INET;
    server.sin_port = htons(SERVER_PORT);
    if (inet_pton(AF_INET, device->ip, &server.sin_addr) != 1) {
        printf("[%s] Invalid IP address\n", device->name);
        return -1;
    }

    uint16_t tid = transaction_id++;
    if (transaction_id == 0) transaction_id = 1;
    uint8_t request[REQUEST_SIZE] = {
        tid >> 8, tid & 0xff, 0, 0, 0, 8, UNIT_ID, 0x03,
        0, 0, 0, 2, 0, 0
    };
    modbus_append_crc(request, REQUEST_SIZE-2);

    for (int attempt=1; attempt<=MAX_RETRIES; ++attempt) {
        ssize_t sent = sendto(sockfd, request, sizeof(request), 0,
                              (struct sockaddr *)&server, sizeof(server));
        if (sent != REQUEST_SIZE) {
            if (sent < 0) perror("UDP sendto");
            else printf("[%s] Unexpected send length\n", device->name);
            continue;
        }
        printf("[%s] TID=%u Request sent (%d/%d)\n",
               device->name, tid, attempt, MAX_RETRIES);

        struct timespec deadline;
        if (clock_gettime(CLOCK_MONOTONIC, &deadline) < 0) {
            perror("clock_gettime"); return -1;
        }
        deadline.tv_sec += RESPONSE_TIMEOUT_MS/1000;
        deadline.tv_nsec += (RESPONSE_TIMEOUT_MS%1000)*1000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            ++deadline.tv_sec; deadline.tv_nsec -= 1000000000L;
        }

        bool crc_failed = false;
        while (1) {
            int wait = remaining_ms(&deadline);
            if (wait <= 0) break;
            struct pollfd pfd = {.fd=sockfd, .events=POLLIN};
            int ready = poll(&pfd, 1, wait);
            if (ready < 0) {
                if (errno == EINTR) continue;
                perror("UDP poll"); break;
            }
            if (ready == 0) break;
            if (pfd.revents & (POLLERR|POLLHUP|POLLNVAL)) {
                printf("[%s] UDP socket error\n", device->name); break;
            }
            if (!(pfd.revents & POLLIN)) continue;

            uint8_t response[RESPONSE_SIZE];
            struct sockaddr_in source;
            socklen_t slen = sizeof(source);
            ssize_t n = recvfrom(sockfd, response, sizeof(response), 0,
                                 (struct sockaddr *)&source, &slen);
            if (n < 0) {
                if (errno == EINTR) continue;
                perror("UDP recvfrom"); break;
            }
            if (source.sin_addr.s_addr != server.sin_addr.s_addr ||
                source.sin_port != server.sin_port) continue;
            if (n < 9) continue;

            uint16_t rx_tid = ((uint16_t)response[0]<<8)|response[1];
            if (rx_tid != tid) continue;
            if (!modbus_validate_crc(response, (size_t)n)) {
                printf("[%s] CRC ERROR! Invalid response CRC.\n", device->name);
                crc_failed = true; break;
            }
            printf("[%s] CRC validation successful\n", device->name);

            uint16_t pid=((uint16_t)response[2]<<8)|response[3];
            uint16_t len=((uint16_t)response[4]<<8)|response[5];
            if (pid != 0 || len != n-6 || response[6] != UNIT_ID) continue;
            if (response[7] == 0x83) {
                if (n == 11 && len == 5) {
                    printf("[%s] Modbus exception: 0x%02X\n",
                           device->name, response[8]);
                    return -1;
                }
                continue;
            }
            if (response[7] != 0x03 || response[8] != 4 ||
                n != 15 || len != 9) {
                printf("[%s] Invalid FC03 response\n", device->name);
                continue;
            }
            uint16_t t=((uint16_t)response[9]<<8)|response[10];
            uint16_t h=((uint16_t)response[11]<<8)|response[12];
            *temperature=t/10.0f;
            *humidity=h/10.0f;
            return 1;
        }
        if (crc_failed) printf("[%s] CRC failure. Retransmitting...\n", device->name);
        else printf("[%s] Response timeout. Retransmitting...\n", device->name);
    }
    printf("[%s] Communication failed after %d attempts\n", device->name, MAX_RETRIES);
    return 0;
}
