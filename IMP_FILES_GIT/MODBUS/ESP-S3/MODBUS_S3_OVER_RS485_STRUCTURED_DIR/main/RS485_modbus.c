#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "esp_err.h"
#include "driver/gpio.h"

/* UART configuration */
#define MODBUS_UART UART_NUM_1
#define UART_TX_PIN GPIO_NUM_5
#define UART_RX_PIN GPIO_NUM_4
#define BAUD_RATE   9600

#define RS485_DIR_PIN GPIO_NUM_6

/* Modbus configuration */
#define DEVICE_ADDRESS 1
//#define HOLDING_REG_0  100
#define HOLDING_REG_COUNT 4
uint16_t holding_registers[HOLDING_REG_COUNT] = {1,22,333,4444};

/* Calculate Modbus RTU CRC16 */
uint16_t modbus_crc16(const uint8_t *data, int length)
{
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < length; i++) {
        crc ^= data[i];

        for (int j = 0; j < 8; j++) {
            if (crc & 1) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

/* Initialize RS-485 direction control */
static void rs485_init(void)
{
    gpio_config_t dir_config = {
        .pin_bit_mask = 1ULL << RS485_DIR_PIN,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&dir_config));
    /* Start in receive mode */
    ESP_ERROR_CHECK(gpio_set_level(RS485_DIR_PIN, 0));
    printf("RS-485 direction control initialized\n");
}

/* Enable RS-485 transmission */
static void rs485_transmit_mode(void)
{
    ESP_ERROR_CHECK(gpio_set_level(RS485_DIR_PIN, 1));
}

/* Enable RS-485 reception */
static void rs485_receive_mode(void)
{
    ESP_ERROR_CHECK(gpio_set_level(RS485_DIR_PIN, 0));
}


//* Release TX so this server does not drive the shared Pi RX line. */
static void release_tx_pin(void)
{
    ESP_ERROR_CHECK(gpio_pullup_en(UART_TX_PIN));
    ESP_ERROR_CHECK(gpio_output_disable(UART_TX_PIN));
    printf("TX pin released\n");
}
/* Restore UART TX routing, send the response, and release TX. */
static bool send_modbus_response(const uint8_t *data, size_t length)
{
 if (data == NULL || length == 0)
    {
        printf("Invalid Modbus response buffer\n");
        return false;
    }
/*    ESP_ERROR_CHECK(gpio_pullup_dis(UART_TX_PIN));
    esp_err_t err = uart_set_pin(
        MODBUS_UART,
        UART_TX_PIN,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );
    
    if (err != ESP_OK) 
    {
        printf("Failed to restore UART TX routing: %s\n",esp_err_to_name(err));
//        release_tx_pin();
        return false;
    }*/
    
    int written = uart_write_bytes(MODBUS_UART,(const char *)data,length);
//    release_tx_pin();
    if (written != (int)length) 
    {
        printf("UART response transmission failed\n");
        return false;
    }
    esp_err_t tx_result = uart_wait_tx_done(
        MODBUS_UART,
        pdMS_TO_TICKS(1000)
    );
    if (tx_result != ESP_OK)
    {
        printf("RS-485 transmission timeout: %s\n",
               esp_err_to_name(tx_result));
        return false;
    }
    printf("UART response transmitted successfully\n");
    return true;
}


/* Initialize UART */
void uart_init(void)
{
    uart_config_t uart_config = {
        .baud_rate = BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_EVEN,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };

    ESP_ERROR_CHECK(uart_driver_install(MODBUS_UART, 1024, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(MODBUS_UART, &uart_config));   ESP_ERROR_CHECK(uart_set_pin(MODBUS_UART,UART_TX_PIN,UART_RX_PIN,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
    printf("UART initialized successfully\n");
//    release_tx_pin();
}

/* Process one Modbus request */
/*
void process_request(const uint8_t *request)
{
    if (request[0] != DEVICE_ADDRESS) {
        printf("Request for another device\n");
        return;
    }
    uint16_t received_crc =request[6] | ((uint16_t)request[7] << 8);
    uint16_t calculated_crc = modbus_crc16(request, 6);
    if (received_crc != calculated_crc) {
        printf("Invalid request CRC\n");
        return;
    }
    if (request[1] != 0x03 ||
        request[2] != 0x00 ||
        request[3] != 0x00 ||
        request[4] != 0x00 ||
        request[5] != 0x01) {
        printf("Unsupported Modbus request\n");
        return;
    }
    printf("Valid Modbus request received\n");

    // Build response //
    uint8_t response[7];
    response[0] = DEVICE_ADDRESS;
    response[1] = 0x03;
    response[2] = 0x02;
    // Register value: 100 (0x0064) //
    response[3] = (HOLDING_REG_0 >> 8) & 0xFF;
    response[4] = HOLDING_REG_0 & 0xFF;
    // Calculate response CRC //
    uint16_t crc = modbus_crc16(response, 5);
    response[5] = crc & 0xFF;
    response[6] = (crc >> 8) & 0xFF;
    // Transmit response //
    int written = uart_write_bytes(
        MODBUS_UART,
        (const char *)response,
        sizeof(response)
    );
    if (written == sizeof(response)) {
        uart_wait_tx_done(MODBUS_UART, pdMS_TO_TICKS(100));
        printf("Response sent successfully\n");
        printf("Register 0 value = %d\n", HOLDING_REG_0);
    } else {
        printf("UART response transmission failed\n");
    }
}
*/

/* Process one Modbus read-holding-register request */
void process_request(const uint8_t *request)
{
    /* Check server address */
    if (request[0] != DEVICE_ADDRESS) {
        printf("Request for another device\n");
        return;
    }

    /* Validate request CRC */
    uint16_t received_crc =request[6] | ((uint16_t)request[7] << 8);
    uint16_t calculated_crc = modbus_crc16(request, 6);
    if (received_crc != calculated_crc) {
        printf("Invalid request CRC\n");
        return;
    }

    /*  Check function code */
    if (request[1] == 0x06)
    {
	    	uint16_t address = ((uint16_t)request[2] << 8) | request[3];
	    	uint16_t value   = ((uint16_t)request[4] << 8) | request[5];
	    	
	    	if(address < HOLDING_REG_COUNT)
	    	{	    		
	    		holding_registers[address] = value;
	    		printf("Rgister %u  updatees to %u\n",address,value);
	    		rs485_transmit_mode();
	    		if (send_modbus_response(request, 8)) 
	    		{
    				printf("Write response sent successfully\n");
			} 
			else 
			{
				printf("Write response transmission failed\n");
			}
			rs485_receive_mode();
//	    		int written = uart_write_bytes(MODBUS_UART, (const char *)request, 8);
/*	    		if(written == sizeof(request))
	    		{
				uart_wait_tx_done(MODBUS_UART, pdMS_TO_TICKS(1000));
				printf("Response after updatation sent\n");
			}
			else{
				printf("Failed sending Response after updatation");
	    		}
*/	    		
	    	}
	    	else
	    	{
	    		printf("Invalid register address : %u \n", address);
	    	}
    }	
    else if (request[1] == 0x03)
    {
	    uint16_t start_address =((uint16_t)request[2] << 8) | request[3];
	    uint16_t quantity =((uint16_t)request[4] << 8) | request[5];
	    printf("Starting address = %u\n", start_address);
	    printf("Quantity = %u\n", quantity);

	    /* Validate register range */
	    if (quantity == 0 ||quantity > HOLDING_REG_COUNT ||
		start_address >= HOLDING_REG_COUNT ||
		start_address + quantity > HOLDING_REG_COUNT) {

		printf("Invalid register address or quantity\n");
		return;
	    }

	    printf("Valid Modbus request received\n");

	    /* Build response */
	    uint8_t response[3 + (HOLDING_REG_COUNT * 2) + 2];

	    response[0] = DEVICE_ADDRESS;
	    response[1] = 0x03;
	    response[2] = quantity * 2;

	    for (int i = 0; i < quantity; i++) {
		uint16_t value = holding_registers[start_address + i];

		response[3 + (i * 2)] = (value >> 8) & 0xFF;
		response[4 + (i * 2)] = value & 0xFF;

		printf("Register %u = %u\n",
		       start_address + i, value);
	    }

	    int response_length = 3 + (quantity * 2) + 2;

	    uint16_t crc = modbus_crc16(response, response_length - 2);

	    response[response_length - 2] = crc & 0xFF;
	    response[response_length - 1] = (crc >> 8) & 0xFF;

/*	    int written = uart_write_bytes(MODBUS_UART,(const char *)response,response_length);
	    if (written == response_length) 
	    {
		uart_wait_tx_done(MODBUS_UART, pdMS_TO_TICKS(100));
		printf("Response sent successfully\n\n");
	    } 
	    else 
	    {
		printf("UART response transmission failed\n");
	    }
*/
	    rs485_transmit_mode();
	    if (send_modbus_response(response, (size_t)response_length))
	    {
		    printf("Read response sent successfully\n\n");
	    }
	    else
	    {
		    printf("Read response transmission failed\n");
	    }   
	    rs485_receive_mode();
	}
	else
	{
		printf("Unsupported function code: 0x%02X\n",request[1]);
		return;
	}
}

/* Main application */
void app_main(void)
{
    rs485_init();
    uart_init();

    printf("Modbus RTU server started\n");
    printf("Device address = %d\n", DEVICE_ADDRESS);
    printf("Waiting for Modbus requests...\n");

    uint8_t request[8];
    size_t received = 0;
    printf("Holding registers initialized:\n");
    for (int i = 0; i < HOLDING_REG_COUNT; i++)
     {
   	 printf("Register %d = %u\n",i, holding_registers[i]);
     }
    while (1) {
        /* A Modbus read-holding-register request contains 8 bytes */
        int len = uart_read_bytes(MODBUS_UART,request + received,sizeof(request) - received,pdMS_TO_TICKS(200));
        if (len > 0) {
            received += (size_t)len;

            if (received == sizeof(request)) {
                process_request(request);
                received = 0;
            }
        } else if (received > 0) {
            printf("Incomplete request discarded\n");
            received = 0;
        }
    }
}
/*****************************************************************************************/

/*#include <stdio.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#define UART_PORT   UART_NUM_1
#define UART_TX_PIN 5
#define UART_RX_PIN 4
#define BAUD_RATE   9600
static const char *TAG = "UART_RX";
void uart_init(void)
{
    uart_config_t uart_config = {
        .baud_rate = BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_EVEN,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };
    ESP_ERROR_CHECK(uart_driver_install(UART_PORT, 1024, 0, 0, NULL, 0));

    ESP_ERROR_CHECK(uart_param_config(UART_PORT, &uart_config));

    ESP_ERROR_CHECK(uart_set_pin(UART_PORT,UART_TX_PIN,UART_RX_PIN,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
    ESP_LOGI(TAG, "UART receiver initialized");
}

void uart_receive_char(void)
{
    uint8_t data;
    while (1) {
        int len = uart_read_bytes(UART_PORT,&data,1,portMAX_DELAY);
        if (len == 1) {
            printf("Received character: %c\n", data);
            printf("Received hex: 0x%02X\n", data);
        }
    }
}
void app_main(void)
{
    uart_init();
    ESP_LOGI(TAG, "Waiting for Raspberry Pi data...");
    uart_receive_char();
}
*/