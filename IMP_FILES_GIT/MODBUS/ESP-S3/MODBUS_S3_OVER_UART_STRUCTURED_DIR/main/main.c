#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "modbus_slave.h"
static const char *TAG = "MODBUS_S3";
void app_main(void)
{
    ESP_LOGI(TAG, "Initializing Modbus RTU slave");
    ESP_ERROR_CHECK(modbus_slave_initialize());
    ESP_ERROR_CHECK(modbus_slave_registers_initialize());
    ESP_ERROR_CHECK(modbus_slave_start());
    BaseType_t status = xTaskCreate(modbus_event_task, "modbus_event_task",
                                    4096, NULL, 5, NULL);
    if (status != pdPASS) {
        ESP_LOGE(TAG, "Failed to create Modbus event task");
        ESP_ERROR_CHECK(ESP_FAIL);
    }
    ESP_LOGI(TAG, "Waiting for Modbus master requests");
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}
