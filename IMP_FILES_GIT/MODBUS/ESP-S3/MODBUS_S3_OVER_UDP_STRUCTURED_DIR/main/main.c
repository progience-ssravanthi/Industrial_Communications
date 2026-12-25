#include "wifi_manager.h"
#include "udp_server.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
static const char *TAG="MODBUS_UDP_APP";
void app_main(void) {
    esp_err_t ret=nvs_flash_init();
    if(ret==ESP_ERR_NVS_NO_FREE_PAGES||ret==ESP_ERR_NVS_NEW_VERSION_FOUND){
        ESP_ERROR_CHECK(nvs_flash_erase());ret=nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_LOGI(TAG,"Starting ESP32 Modbus UDP Server");
    wifi_manager_init();
    udp_server_start();
}
