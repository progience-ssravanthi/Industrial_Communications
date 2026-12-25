#include "wifi_manager.h"
#include "wifi_credentials.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_log.h"
#define WIFI_CONNECTED_BIT BIT0
static const char *TAG="WIFI_MANAGER";
static EventGroupHandle_t wifi_event_group;
static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data) {
    if (base==WIFI_EVENT && id==WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG,"Connecting to Wi-Fi..."); esp_wifi_connect();
    } else if (base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(wifi_event_group,WIFI_CONNECTED_BIT);
        ESP_LOGW(TAG,"Wi-Fi disconnected. Reconnecting..."); esp_wifi_connect();
    } else if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event=(ip_event_got_ip_t *)data;
        ESP_LOGI(TAG,"Wi-Fi connected");
        ESP_LOGI(TAG,"IP address: " IPSTR,IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(wifi_event_group,WIFI_CONNECTED_BIT);
    }
}
void wifi_manager_init(void) {
    wifi_event_group=xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event_handler,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event_handler,NULL));
    wifi_config_t wifi_config={0};
    strncpy((char *)wifi_config.sta.ssid,WIFI_SSID,sizeof(wifi_config.sta.ssid)-1);
    strncpy((char *)wifi_config.sta.password,WIFI_PASSWORD,sizeof(wifi_config.sta.password)-1);
    wifi_config.sta.threshold.authmode=WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    xEventGroupWaitBits(wifi_event_group,WIFI_CONNECTED_BIT,pdFALSE,pdTRUE,portMAX_DELAY);
}
