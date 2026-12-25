idf_component_register(
    SRCS
        "main.c"
        "wifi_manager.c"
        "modbus_server.c"
    INCLUDE_DIRS
        "."
    REQUIRES
        nvs_flash
        esp_wifi
        esp_event
        esp_netif
	esp-modbus
)
# Keep/add the ESP-Modbus component dependency required by the exact
# ESP-IDF / ESP-Modbus version used by the existing working project.
