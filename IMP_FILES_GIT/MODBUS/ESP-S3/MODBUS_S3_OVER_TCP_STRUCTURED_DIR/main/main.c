#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_err.h"

#include "wifi_manager.h"
#include "modbus_server.h"

static const char *TAG = "MODBUS_SERVER";

void app_main(void)
{
    esp_err_t err;

    /* Initialize NVS */
    err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }

    ESP_ERROR_CHECK(err);

    /* Initialize Wi-Fi */
    err = wifi_init();

    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Wi-Fi initialization failed");
        return;
    }

    /* Start Modbus TCP server */
    modbus_server(wifi_get_netif());
}
