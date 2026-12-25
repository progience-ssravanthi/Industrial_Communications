#include "udp_server.h"
#include "modbus_handler.h"
#include <errno.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#define MODBUS_UDP_PORT 502
#define MODBUS_UNIT_ID 1
#define MAX_MODBUS_ADU 256
static const char *TAG="MODBUS_UDP_SERVER";
static void udp_task(void *arg) {
    int sock=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(sock<0){ESP_LOGE(TAG,"Socket creation failed: errno=%d",errno);vTaskDelete(NULL);return;}
    struct sockaddr_in server={0};
    server.sin_family=AF_INET;server.sin_port=htons(MODBUS_UDP_PORT);
    server.sin_addr.s_addr=htonl(INADDR_ANY);
    if(bind(sock,(struct sockaddr *)&server,sizeof(server))<0){
        ESP_LOGE(TAG,"Socket bind failed: errno=%d",errno);close(sock);vTaskDelete(NULL);return;
    }
    ESP_LOGI(TAG,"Modbus UDP server started");
    ESP_LOGI(TAG,"Listening on UDP port %d",MODBUS_UDP_PORT);
    ESP_LOGI(TAG,"Unit ID: %d",MODBUS_UNIT_ID);
    ESP_LOGI(TAG,"CRC-16 validation enabled");
    while(1){
        uint8_t request[MAX_MODBUS_ADU];
        struct sockaddr_in client;socklen_t alen=sizeof(client);
        int n=recvfrom(sock,request,sizeof(request),0,(struct sockaddr *)&client,&alen);
        if(n<0){
            ESP_LOGE(TAG,"UDP receive failed: errno=%d",errno);
            if(errno==EINTR)continue;
            vTaskDelay(pdMS_TO_TICKS(100));continue;
        }
        ESP_LOGI(TAG,"Received %d bytes from %s:%u",n,inet_ntoa(client.sin_addr),ntohs(client.sin_port));
        modbus_process_request(sock,request,n,&client,alen);
    }
}
void udp_server_start(void){xTaskCreate(udp_task,"modbus_udp_server",4096,NULL,5,NULL);}
