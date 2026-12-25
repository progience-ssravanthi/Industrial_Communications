idf_component_register(
    SRCS "main.c" "modbus_slave.c"
    INCLUDE_DIRS "."
    REQUIRES  esp_driver_gpio esp_driver_uart
)
