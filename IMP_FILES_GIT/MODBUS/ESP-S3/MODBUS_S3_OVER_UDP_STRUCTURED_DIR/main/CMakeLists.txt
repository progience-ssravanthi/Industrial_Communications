idf_component_register(
    SRCS "main.c" "wifi_manager.c" "udp_server.c" "modbus_handler.c" "modbus_crc.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_wifi esp_event esp_netif
)
