#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_log.h"

#include "driver/gpio.h"
#include "driver/uart.h"

#include "modbus_slave.h"
#include "register_config.h"

/* UART configuration */
#define MODBUS_UART       UART_NUM_1
#define UART_TX_PIN       GPIO_NUM_5
#define UART_RX_PIN       GPIO_NUM_4
#define UART_BAUD_RATE    9600

#define UART_RX_TIMEOUT_MS  1000
#define UART_FRAME_TIMEOUT_MS 20
#define UART_TX_TIMEOUT_MS  200

#define MODBUS_FRAME_SIZE  8

static const char *TAG = "MODBUS_SLAVE";

static bool uart_initialized = false;

/* ---------------------------------------------------------
 * Release UART TX pin so other slaves can use the shared bus
 * --------------------------------------------------------- */
static void release_tx_pin(void)
{
    gpio_pullup_en(UART_TX_PIN);
    gpio_output_disable(UART_TX_PIN);
}

/* ---------------------------------------------------------
 * Enable UART TX before sending a Modbus response
 * --------------------------------------------------------- */
/*static void enable_tx_pin(void)
{
    gpio_pullup_dis(UART_TX_PIN);

    uart_set_pin(
        MODBUS_UART,
        UART_TX_PIN,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );
}
*/

/* ---------------------------------------------------------
 * Modbus CRC16 calculation
 * --------------------------------------------------------- */
static uint16_t modbus_crc16(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0xFFFF;

    for (uint16_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for (uint8_t bit = 0; bit < 8; bit++)
        {
            if (crc & 0x0001)
            {
                crc = (crc >> 1) ^ 0xA001;
            }
            else
            {
                crc >>= 1;
            }
        }
    }

    return crc;
}

/* ---------------------------------------------------------
 * Send Modbus response using shared UART TX handoff
 * --------------------------------------------------------- */
static esp_err_t send_response(uint8_t *response, uint16_t length)
{
    /* Disable GPIO pull-up */
    ESP_ERROR_CHECK(gpio_pullup_dis(UART_TX_PIN));

    /* Restore UART TX routing */
    ESP_ERROR_CHECK(uart_set_pin(
        MODBUS_UART,
        UART_TX_PIN,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    ));

    /* Transmit Modbus response */
    int written = uart_write_bytes(
        MODBUS_UART,
        (const char *)response,
        length
    );

    /* Wait until transmission completes */
    esp_err_t tx_result = uart_wait_tx_done(
        MODBUS_UART,
        pdMS_TO_TICKS(200)
    );

    /* Release TX pin */
    release_tx_pin();

    if (written != length || tx_result != ESP_OK)
    {
        ESP_LOGE(TAG, "UART response transmission failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "UART response transmitted successfully");

    return ESP_OK;
}

/* ---------------------------------------------------------
 * Add CRC to response
 * --------------------------------------------------------- */
static void append_crc(uint8_t *frame, uint16_t length_without_crc)
{
    uint16_t crc = modbus_crc16(frame, length_without_crc);

    frame[length_without_crc]     = crc & 0xFF;
    frame[length_without_crc + 1] = (crc >> 8) & 0xFF;
}

/* ---------------------------------------------------------
 * Send Modbus exception response
 * --------------------------------------------------------- */
static void send_exception(uint8_t function_code, uint8_t exception_code)
{
    uint8_t response[5];

    response[0] = DEVICE_ADDRESS;
    response[1] = function_code | 0x80;
    response[2] = exception_code;

    append_crc(response, 3);

    send_response(response, sizeof(response));
}

/* ---------------------------------------------------------
 * Process Read Holding Registers (Function 0x03)
 * --------------------------------------------------------- */
static void process_read_holding_registers(const uint8_t *request)
{
    uint16_t start_address =
        ((uint16_t)request[2] << 8) | request[3];

    uint16_t quantity =
        ((uint16_t)request[4] << 8) | request[5];

    if (quantity == 0 || quantity > HOLDING_REG_COUNT)
    {
        send_exception(0x03, 0x03);
        return;
    }

    if (start_address >= HOLDING_REG_COUNT ||
        quantity > (HOLDING_REG_COUNT - start_address))
    {
        send_exception(0x03, 0x02);
        return;
    }

    uint8_t response[5 + (HOLDING_REG_COUNT * 2)];

    response[0] = DEVICE_ADDRESS;
    response[1] = 0x03;
    response[2] = quantity * 2;

    uint16_t index = 3;

    for (uint16_t i = 0; i < quantity; i++)
    {
        uint16_t value = holding_registers[start_address + i];

        response[index++] = (value >> 8) & 0xFF;
        response[index++] = value & 0xFF;
    }

    append_crc(response, index);

    send_response(response, index + 2);

    ESP_LOGI(TAG, "Read request: start=%u, quantity=%u",
             start_address, quantity);
}

/* ---------------------------------------------------------
 * Process Write Single Register (Function 0x06)
 * --------------------------------------------------------- */
static void process_write_single_register(const uint8_t *request)
{
    uint16_t address =
        ((uint16_t)request[2] << 8) | request[3];

    uint16_t value =
        ((uint16_t)request[4] << 8) | request[5];

    if (address >= HOLDING_REG_COUNT)
    {
        send_exception(0x06, 0x02);
        return;
    }

    holding_registers[address] = value;

    /*
     * Function 0x06 response is an echo of the request.
     */
    uint8_t response[8];

    memcpy(response, request, 6);
    append_crc(response, 6);

    send_response(response, sizeof(response));

    ESP_LOGI(TAG, "Register %u updated to %u", address, value);
}

/* ---------------------------------------------------------
 * Validate and process one Modbus RTU request
 * --------------------------------------------------------- */
static void process_modbus_request(const uint8_t *request)
{
    uint16_t received_crc =
        ((uint16_t)request[7] << 8) | request[6];

    uint16_t calculated_crc =
        modbus_crc16(request, 6);

    if (received_crc != calculated_crc)
    {
        ESP_LOGW(TAG, "CRC error");
        return;
    }

    if (request[0] != DEVICE_ADDRESS)
    {
        /* Request belongs to another slave */
        return;
    }

    switch (request[1])
    {
        case 0x03:
            process_read_holding_registers(request);
            break;

        case 0x06:
            process_write_single_register(request);
            break;

        default:
            send_exception(request[1], 0x01);
            break;
    }
}

/* ---------------------------------------------------------
 * Initialize Modbus UART
 * --------------------------------------------------------- */
esp_err_t modbus_slave_initialize(void)
{
    if (uart_initialized)
    {
        return ESP_OK;
    }

    uart_config_t uart_config = {
        .baud_rate = UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_EVEN,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };

   ESP_ERROR_CHECK(uart_driver_install(
    MODBUS_UART,
    1024,
    1024,
    0,
    NULL,
    0
));

ESP_ERROR_CHECK(uart_param_config(MODBUS_UART, &uart_config));

ESP_ERROR_CHECK(uart_set_pin(
    MODBUS_UART,
    UART_TX_PIN,
    UART_RX_PIN,
    UART_PIN_NO_CHANGE,
    UART_PIN_NO_CHANGE
));

    ESP_ERROR_CHECK(gpio_pullup_en(UART_TX_PIN));
    ESP_ERROR_CHECK(gpio_output_disable(UART_TX_PIN));

    uart_initialized = true;

    ESP_LOGI(TAG, "Modbus UART initialized");
    ESP_LOGI(TAG, "UART1: TX=%d RX=%d Baud=%d 8E1",
             UART_TX_PIN, UART_RX_PIN, UART_BAUD_RATE);

    return ESP_OK;
}

/* ---------------------------------------------------------
 * Initialize holding registers
 * --------------------------------------------------------- */
esp_err_t modbus_slave_registers_initialize(void)
{
    ESP_LOGI(TAG, "Holding registers initialized");

    for (uint16_t i = 0; i < HOLDING_REG_COUNT; i++)
    {
        ESP_LOGI(TAG, "Register[%u] = %u",
                 i, holding_registers[i]);
    }

    return ESP_OK;
}

/* ---------------------------------------------------------
 * Start Modbus slave
 * --------------------------------------------------------- */
esp_err_t modbus_slave_start(void)
{
    if (!uart_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Modbus slave started. Device ID=%d",
             DEVICE_ADDRESS);

    return ESP_OK;
}

/* ---------------------------------------------------------
 * Receive and process Modbus requests
 *
 * FC03 and FC06 requests are both exactly 8 bytes.
 * Read the first byte, then collect the remaining 7 bytes.
 * --------------------------------------------------------- */
void modbus_event_task(void *argument)
{
    uint8_t request[MODBUS_FRAME_SIZE];

    ESP_LOGI(TAG, "Modbus receive task started");

    while (1)
    {
        int received = uart_read_bytes(
            MODBUS_UART,
            &request[0],
            1,
            pdMS_TO_TICKS(UART_RX_TIMEOUT_MS)
        );

        if (received != 1)
        {
            continue;
        }

        received = uart_read_bytes(
            MODBUS_UART,
            &request[1],
            MODBUS_FRAME_SIZE - 1,
            pdMS_TO_TICKS(UART_FRAME_TIMEOUT_MS)
        );

        if (received != (MODBUS_FRAME_SIZE - 1))
        {
            ESP_LOGW(TAG, "Incomplete Modbus request: %d bytes",
                     received);

            uart_flush_input(MODBUS_UART);
            continue;
        }

        process_modbus_request(request);
    }
}
