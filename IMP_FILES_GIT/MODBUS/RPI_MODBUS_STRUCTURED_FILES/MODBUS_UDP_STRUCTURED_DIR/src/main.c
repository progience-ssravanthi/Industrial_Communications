#include "udp_client.h"
#include "device_config.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
int main(void) {
    int sockfd=socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sockfd<0) { perror("UDP socket creation failed"); return 1; }
    printf("\n====================================\n");
    printf(" Raspberry Pi Multi-Device Modbus\n UDP Client with CRC-16\n");
    printf("====================================\n");
    printf("UDP Port : %d\nUnit ID  : %d\nDevices  : %d\n\n",
           SERVER_PORT, UNIT_ID, DEVICE_COUNT);
    while (1) {
        printf("\n====================================\nStarting Device Polling Cycle\n====================================\n");
        for (int i=0; i<DEVICE_COUNT; ++i) {
            float temperature=0.0f, humidity=0.0f;
            printf("\n------------------------------------\nDevice: %s\nIP    : %s\n",
                   devices[i].name, devices[i].ip);
            int result=udp_client_read_device(sockfd, &devices[i], &temperature, &humidity);
            if (result==1) {
                printf("Temperature : %.1f C\nHumidity    : %.1f %%\nStatus      : ONLINE\n",
                       temperature, humidity);
            } else printf("Status      : OFFLINE / ERROR\n");
            printf("------------------------------------\n");
        }
        printf("\nPolling cycle completed.\n");
        sleep(POLL_INTERVAL_SECONDS);
    }
    close(sockfd);
    return 0;
}
