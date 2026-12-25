#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "mbcontroller.h"
#include "esp_log.h"
#include "esp_err.h"

#include "freertos/FreeRTOS.h"

#include "modbus_server.h"
#include "register_config.h"

#define MB_READ_WRITE_MASK \
    (MB_EVENT_HOLDING_REG_RD | MB_EVENT_HOLDING_REG_WR)

static const char *TAG = "MODBUS_SERVER";
static void *slave_handle = NULL;

/* ---------------- Modbus CRC-16 Helpers ----------------
 * Retained from the supplied source. These helpers are not called
 * by the Modbus TCP server flow.
 */

static uint16_t modbus_crc16(
    const uint8_t *data,
    size_t length)
{
    uint16_t crc = 0xFFFF;

    for (size_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for (int bit = 0; bit < 8; bit++)
        {
            if (crc & 0x0001)
                crc = (crc >> 1) ^ 0xA001;
            else
                crc >>= 1;
        }
    }

    return crc;
}

/* ---------------- Append CRC ---------------- */

static void append_crc(
    uint8_t *packet,
    size_t length_without_crc)
{
    uint16_t crc = modbus_crc16(
        packet,
        length_without_crc
    );

    packet[length_without_crc] =
        (uint8_t)(crc & 0xFF);

    packet[length_without_crc + 1] =
        (uint8_t)(crc >> 8);
}

/* ---------------- Validate CRC ---------------- */

static bool validate_crc(
    const uint8_t *packet,
    size_t packet_length)
{
    if (packet_length < 3)
        return false;

    uint16_t received_crc =
        (uint16_t)packet[packet_length - 2] |
        ((uint16_t)packet[packet_length - 1] << 8);

    uint16_t calculated_crc = modbus_crc16(
        packet,
        packet_length - 2
    );

    return received_crc == calculated_crc;
}

/* ---------------- Modbus TCP Server ---------------- */

void modbus_server(esp_netif_t *wifi_netif)
{
    esp_err_t err;

    mb_communication_info_t config =
    {
        .tcp_opts.port = SERVER_PORT,
        .tcp_opts.mode = MB_TCP,
        .tcp_opts.addr_type = MB_IPV4,
        .tcp_opts.ip_addr_table = NULL,
        .tcp_opts.ip_netif_ptr = (void *)wifi_netif,
        .tcp_opts.uid = UNIT_ID
    };

    err = mbc_slave_create_tcp(&config, &slave_handle);

    if (err != ESP_OK || slave_handle == NULL)
    {
        ESP_LOGE(TAG, "Modbus server creation failed: %s",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "Modbus TCP instance created successfully");

    mb_register_area_descriptor_t reg_area = {0};
    reg_area.type = MB_PARAM_HOLDING;
    reg_area.start_offset = 0;
    reg_area.address = (void *)holding_registers;
    reg_area.size = sizeof(holding_registers);

    err = mbc_slave_set_descriptor(slave_handle, reg_area);

    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to configure holding registers: %s",
                 esp_err_to_name(err));
        mbc_slave_delete(slave_handle);
        slave_handle = NULL;
        return;
    }

    ESP_LOGI(TAG, "Holding register descriptor configured successfully");

    err = mbc_slave_start(slave_handle);

    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to start Modbus TCP server: %s",
                 esp_err_to_name(err));
        mbc_slave_delete(slave_handle);
        slave_handle = NULL;
        return;
    }

    ESP_LOGI(TAG, "Modbus TCP server started successfully");
    ESP_LOGI(TAG, "Listening on TCP port %d", SERVER_PORT);

    mb_param_info_t reg_info = {0};

    while (1)
    {
        mb_event_group_t event =
            mbc_slave_check_event(slave_handle, MB_READ_WRITE_MASK);

        if (event & MB_READ_WRITE_MASK)
        {
            err = mbc_slave_get_param_info(slave_handle, &reg_info, 1000);

            if (err == ESP_OK)
            {
                if (reg_info.type & MB_EVENT_HOLDING_REG_RD)
                {
                    ESP_LOGI(
                        TAG,
                        "Holding Register READ: Address=%u, Size=%u",
                        reg_info.mb_offset,
                        (unsigned int)reg_info.size
                    );

                    ESP_LOGI(TAG, "Current Holding Register Values:");

                    for (int i = 0; i < REG_COUNT; i++)
                    {
                        ESP_LOGI(TAG, "Register[%d] = %u",
                                 i, holding_registers[i]);
                    }

                    /* ESP-Modbus has already sent the Modbus TCP response. */
                }

                if (reg_info.type & MB_EVENT_HOLDING_REG_WR)
                {
                    ESP_LOGI(
                        TAG,
                        "Holding Register WRITE: Address=%u, Size=%u",
                        reg_info.mb_offset,
                        (unsigned int)reg_info.size
                    );
                }
            }
            else
            {
                ESP_LOGE(
                    TAG,
                    "Failed to retrieve register information: %s",
                    esp_err_to_name(err)
                );
            }
        }
    }
}
