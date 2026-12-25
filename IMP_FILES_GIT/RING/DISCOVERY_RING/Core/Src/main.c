/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "usb_host.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* Existing forward RS485 interface: USART2 */
#define RS485_DE_PORT       GPIOD
#define RS485_DE_PIN        GPIO_PIN_0

#define RS485_RE_PORT       GPIOD
#define RS485_RE_PIN        GPIO_PIN_1

#define RS485_REV_DE_PORT    GPIOD
#define RS485_REV_DE_PIN     GPIO_PIN_2

#define RS485_REV_RE_PORT    GPIOD
#define RS485_REV_RE_PIN     GPIO_PIN_3

/* Packet types */
#define PKT_DATA         1
#define PKT_ACK          2
#define PKT_STATUS_REQ   3
#define PKT_STATUS_RESP  4

/* Device IDs */
#define DEV_RPI          0x00
#define DEV_ESP32S3      0x01
#define DEV_STM32        0x02
#define DEV_STM32F407    0x03

/* Packet indexes */
#define IDX_TYPE         0
#define IDX_SRC          1
#define IDX_DEST         2
#define IDX_LENGTH       3
#define IDX_PAYLOAD      4

#define HEADER_SIZE      4
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

I2S_HandleTypeDef hi2s3;

SPI_HandleTypeDef hspi1;

UART_HandleTypeDef huart2;
UART_HandleTypeDef huart3;
UART_HandleTypeDef huart6;

/* USER CODE BEGIN PV */
uint8_t rx_data[128];

volatile uint8_t uart2_rx_byte;
volatile uint8_t uart2_packet[128];
volatile uint8_t uart2_packet_index = 0;
volatile uint8_t uart2_expected_length = 0;
volatile uint8_t uart2_packet_ready = 0;
volatile uint8_t uart2_receiving = 0;


/* Reverse routing: USART3 */
volatile uint8_t uart3_rx_byte;
volatile uint8_t uart3_packet[128];
volatile uint16_t uart3_packet_index = 0;
volatile uint8_t uart3_expected_length = 0;
volatile uint8_t uart3_packet_ready = 0;

volatile uint8_t uart3_tx_complete = 0;
uint8_t uart3_tx_buffer[128];
/* UART2 TX */

volatile uint8_t uart2_tx_busy = 0;
volatile uint8_t uart2_tx_complete = 0;
uint8_t uart2_tx_buffer[128];
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_I2S3_Init(void);
static void MX_SPI1_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_USART3_UART_Init(void);
static void MX_USART6_UART_Init(void);
void MX_USB_HOST_Process(void);

/* USER CODE BEGIN PFP */
void handle_status_request(uint8_t *rx_data);
void send_status_response(void);
void handle_data_packet(uint8_t *rx_data);
void UART2_StartReceiveIT(void);
void RS485_RX_Mode(void);
void RS485_TX_Mode(void);


void UART3_StartReverseReceiveIT(void);
void UART3_HandleReversePacket(uint8_t *packet);
void UART3_SendReverseStatusResponse(void);
/* Reverse RS485 mode-control prototypes */
static void UART3_RS485_RX_Mode(void);
static void UART3_RS485_TX_Mode(void);

static HAL_StatusTypeDef UART2_SendRawPacket(const uint8_t *packet,uint16_t length);
static int UART2_WaitForNucleoStatusResponse(uint8_t *response,uint16_t *response_length,uint32_t timeout_ms);
static HAL_StatusTypeDef UART3_SendReversePacket(const uint8_t *packet,uint16_t length);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

void RS485_RX_Mode(void)
{
    HAL_GPIO_WritePin(
        RS485_DE_PORT,
        RS485_DE_PIN,
        GPIO_PIN_RESET
    );

    HAL_GPIO_WritePin(
        RS485_RE_PORT,
        RS485_RE_PIN,
        GPIO_PIN_RESET
    );
}


void RS485_TX_Mode(void)
{
    HAL_GPIO_WritePin(
        RS485_DE_PORT,
        RS485_DE_PIN,
        GPIO_PIN_SET
    );

    HAL_GPIO_WritePin(
        RS485_RE_PORT,
        RS485_RE_PIN,
        GPIO_PIN_SET
    );
}



static void UART6_Print(const char *s)
{
    HAL_UART_Transmit(&huart6,
                      (uint8_t *)s,
                      strlen(s),
                      200);
}


static void UART6_Printf(const char *fmt, ...)
{
    char buf[160];

    va_list args;

    va_start(args, fmt);

    vsnprintf(buf, sizeof(buf), fmt, args);

    va_end(args);

    HAL_UART_Transmit(&huart6,
                      (uint8_t *)buf,
                      strlen(buf),
                      200);
}

void UART3_StartReverseReceiveIT(void)
{
    uart3_rx_byte = 0U;
    uart3_packet_index = 0U;
    uart3_expected_length = 0U;
    uart3_packet_ready = 0U;

    UART3_RS485_RX_Mode();

    if (HAL_UART_Receive_IT(
            &huart3,
            (uint8_t *)&uart3_rx_byte,
            1U
        ) != HAL_OK)
    {
        UART6_Print(
            "ERROR: USART3 reverse RX start failed\r\n"
        );
    }
}

void UART3_SendReverseStatusResponse(void)
{
    /*
     * TYPE  = PKT_STATUS_RESP
     * SRC   = DEV_STM32F407
     * DEST  = DEV_RPI
     * LEN   = 1
     * DATA  = 1 (status OK)
     */
    uint8_t tx_packet[5] =
    {
        PKT_STATUS_RESP,
        DEV_STM32F407,
        DEV_RPI,
        1U,
        1U
    };

    UART6_Print(
        "\r\n===== USART3 REVERSE STATUS RESPONSE =====\r\n"
    );

    UART6_Print("TX: ");

    for (uint8_t i = 0U; i < sizeof(tx_packet); i++)
    {
        UART6_Printf("%02X ", tx_packet[i]);
    }

    UART6_Print("\r\n");
    HAL_StatusTypeDef abort_status = HAL_UART_AbortReceive(&huart3);

    if (abort_status != HAL_OK)
    {
        UART6_Print(
            "ERROR: Failed to abort USART3 reception\r\n"
        );

        UART3_RS485_RX_Mode();
        return;
    }

    /* Reset reverse parser state before transmitting */
    uart3_packet_index = 0U;
    uart3_expected_length = 0U;
    uart3_packet_ready = 0U;
    /* Enable the reverse RS485 transmitter */
    UART3_RS485_TX_Mode();

    HAL_Delay(1U);

    HAL_StatusTypeDef status = HAL_UART_Transmit(
        &huart3,
        tx_packet,
        sizeof(tx_packet),
        1000U
    );

    /*
     * Ensure transmission has completed before
     * returning the transceiver to receive mode.
     */
    if (status == HAL_OK)
    {
        while (__HAL_UART_GET_FLAG(
                   &huart3,
                   UART_FLAG_TC
               ) == RESET)
        {
        }
    }

    HAL_Delay(1U);

    /* Return reverse interface to receive mode */
    UART3_RS485_RX_Mode();
    if (HAL_UART_Receive_IT(
            &huart3,
            (uint8_t *)&uart3_rx_byte,
            1U
        ) != HAL_OK)
    {
        UART6_Print(
            "ERROR: USART3 reverse RX re-arm failed\r\n"
        );
    }

    if (status == HAL_OK)
    {
        UART6_Print(
            "USART3 reverse status response sent\r\n"
        );
    }
    else
    {
        UART6_Printf(
            "ERROR: USART3 reverse TX failed, status=%d\r\n",
            (int)status
        );
    }
}


/* ============================================================
 * SEND A PACKET FROM DISCOVERY TO NUCLEO THROUGH USART2
 *
 * USART2 = existing forward RS485 interface
 * ============================================================ */

/*static HAL_StatusTypeDef UART2_SendRawPacket(
    const uint8_t *packet,
    uint16_t length)
{
    HAL_StatusTypeDef status;
    if (packet == NULL ||
        length < HEADER_SIZE ||
        length > sizeof(uart2_packet))
    {
        UART6_Print("UART2: Invalid packet for Nucleo\r\n");
        return HAL_ERROR;
    }
    if (HAL_UART_AbortReceive(&huart2) != HAL_OK)
    {
        UART6_Print("UART2: Failed to abort RX\r\n");
        return HAL_ERROR;
    }
    uart2_packet_ready = 0U;
    uart2_packet_index = 0U;
    uart2_expected_length = 0U;
    uart2_receiving = 0U;

    UART6_Print("\r\nDISCOVERY -> NUCLEO TX: ");

    for (uint16_t i = 0U; i < length; i++)
    {
        UART6_Printf("%02X ", packet[i]);
    }
    UART6_Print("\r\n");
    RS485_TX_Mode();
    HAL_Delay(1U);
    status = HAL_UART_Transmit(&huart2,(uint8_t *)packet,length,1000U);
    if (status == HAL_OK)
    {
        while (__HAL_UART_GET_FLAG(&huart2,UART_FLAG_TC) == RESET)
        {
        }
    }
    HAL_Delay(1U);
    RS485_RX_Mode();
    if (HAL_UART_Receive_IT( &huart2,(uint8_t *)&uart2_rx_byte,1U) != HAL_OK)
    {
        UART6_Print("UART2: RX re-arm failed\r\n");
        return HAL_ERROR;
    }
    if (status == HAL_OK)
    {
        UART6_Print("DISCOVERY -> NUCLEO TRANSMISSION COMPLETE\r\n");
    }
    else
    {
        UART6_Printf( "DISCOVERY -> NUCLEO TRANSMISSION FAILED: %d\r\n",(int)status);
    }

    return status;
}
*/

static HAL_StatusTypeDef UART2_SendRawPacket(const uint8_t *packet,
                                             uint16_t length)
{
    HAL_StatusTypeDef tx_status;
    HAL_StatusTypeDef rx_status;

    if (packet == NULL ||
        length < HEADER_SIZE ||
        length > sizeof(uart2_packet))
    {
        UART6_Print("UART2: Invalid packet for Nucleo\r\n");
        return HAL_ERROR;
    }

    /* Stop byte reception while the half-duplex bus is transmitting. */
    if (HAL_UART_AbortReceive(&huart2) != HAL_OK)
    {
        UART6_Print("UART2: Failed to abort RX\r\n");
        return HAL_ERROR;
    }

    /* Reset the parser before sending a new request. */
    uart2_packet_ready = 0U;
    uart2_packet_index = 0U;
    uart2_expected_length = 0U;
    uart2_receiving = 0U;

    UART6_Print("\r\nDISCOVERY -> NUCLEO TX: ");
    for (uint16_t i = 0U; i < length; i++)
    {
        UART6_Printf("%02X ", packet[i]);
    }
    UART6_Print("\r\n");

    RS485_TX_Mode();
    HAL_Delay(1U);  /* Allow the RS485 driver to enable before TX. */

    tx_status = HAL_UART_Transmit(&huart2,
                                  (uint8_t *)packet,
                                  length,
                                  1000U);

    if (tx_status == HAL_OK)
    {
        /* Do not change direction until the final stop bit is sent. */
        while (__HAL_UART_GET_FLAG(&huart2, UART_FLAG_TC) == RESET)
        {
        }
    }

    /* CRITICAL FIX: return to RX immediately; no post-TX delay here. */
    RS485_RX_Mode();

    /* Re-arm byte reception as soon as the transceiver is in RX mode. */
    rx_status = HAL_UART_Receive_IT(&huart2,
                                    (uint8_t *)&uart2_rx_byte,
                                    1U);
    if (rx_status != HAL_OK)
    {
        UART6_Printf("UART2: RX re-arm failed (%d)\r\n", (int)rx_status);
        return HAL_ERROR;
    }

    if (tx_status != HAL_OK)
    {
        UART6_Printf("DISCOVERY -> NUCLEO TX FAILED (%d)\r\n",
                     (int)tx_status);
        return tx_status;
    }

    UART6_Print("DISCOVERY -> NUCLEO TRANSMISSION COMPLETE; RX ARMED\r\n");
    return HAL_OK;
}

/* ============================================================
 * WAIT FOR NUCLEO STATUS RESPONSE THROUGH USART2
 *
 * Expected:
 * 04 02 00 01 01
 * ============================================================ */

static int UART2_WaitForNucleoStatusResponse(
    uint8_t *response,
    uint16_t *response_length,
    uint32_t timeout_ms)
{
    uint32_t start_time = HAL_GetTick();

    if (response == NULL || response_length == NULL)
    {
        return -1;
    }

    *response_length = 0U;

    UART6_Print(
        "Waiting for Nucleo status response on USART2...\r\n"
    );

    while ((HAL_GetTick() - start_time) < timeout_ms)
    {
        if (uart2_packet_ready != 0U)
        {
            uint16_t received_length =
                HEADER_SIZE +
                (uint16_t)uart2_packet[IDX_LENGTH];

            if (received_length >= HEADER_SIZE &&
                received_length <= sizeof(uart2_packet) &&
                received_length <= 128U)
            {
                /*
                 * Copy the completed packet before clearing
                 * the receive parser state.
                 */
                for (uint16_t i = 0U;
                     i < received_length;
                     i++)
                {
                    response[i] = uart2_packet[i];
                }

                uart2_packet_ready = 0U;
                uart2_packet_index = 0U;
                uart2_expected_length = 0U;
                uart2_receiving = 0U;

                UART6_Print("NUCLEO RESPONSE RX: ");

                for (uint16_t i = 0U;
                     i < received_length;
                     i++)
                {
                    UART6_Printf("%02X ", response[i]);
                }

                UART6_Print("\r\n");

                /*
                 * Accept only Nucleo's valid online response.
                 */
                if (received_length == 5U &&
                    response[IDX_TYPE] == PKT_STATUS_RESP &&
                    response[IDX_SRC] == DEV_STM32 &&
                    response[IDX_DEST] == DEV_RPI &&
                    response[IDX_LENGTH] == 1U &&
                    response[IDX_PAYLOAD] == 1U)
                {
                    *response_length = received_length;

                    UART6_Print(
                        "NUCLEO STATUS RESPONSE VALID\r\n"
                    );

                    return 0;
                }

                UART6_Print(
                    "Ignoring unexpected USART2 packet\r\n"
                );
            }
            else
            {
                uart2_packet_ready = 0U;
                uart2_packet_index = 0U;
                uart2_expected_length = 0U;
                uart2_receiving = 0U;
            }
        }
    }

    UART6_Print(
        "TIMEOUT: NUCLEO STATUS RESPONSE NOT RECEIVED\r\n"
    );

    return -1;
}


/* ============================================================
 * RELAY A PACKET FROM DISCOVERY TO RPI THROUGH USART3
 *
 * The packet is sent unchanged.
 * This allows the RPi to see Nucleo's SRC = 0x02.
 * ============================================================ */

static HAL_StatusTypeDef UART3_SendReversePacket(
    const uint8_t *packet,
    uint16_t length)
{
    HAL_StatusTypeDef status;

    if (packet == NULL ||
        length < HEADER_SIZE ||
        length > sizeof(uart3_packet))
    {
        UART6_Print("USART3: Invalid relay packet\r\n");
        return HAL_ERROR;
    }

    if (HAL_UART_AbortReceive(&huart3) != HAL_OK)
    {
        UART6_Print(
            "USART3: Failed to abort receive before relay\r\n"
        );

        return HAL_ERROR;
    }

    /* Reset USART3 reverse-parser state. */
    uart3_packet_index = 0U;
    uart3_expected_length = 0U;
    uart3_packet_ready = 0U;

    UART6_Print("\r\nDISCOVERY -> RPI RELAY TX: ");

    for (uint16_t i = 0U; i < length; i++)
    {
        UART6_Printf("%02X ", packet[i]);
    }

    UART6_Print("\r\n");

    UART3_RS485_TX_Mode();
    HAL_Delay(1U);

    status = HAL_UART_Transmit(
        &huart3,
        (uint8_t *)packet,
        length,
        1000U
    );

    if (status == HAL_OK)
    {
        while (__HAL_UART_GET_FLAG(
                   &huart3,
                   UART_FLAG_TC) == RESET)
        {
        }
    }

    HAL_Delay(1U);

    /* Restore the reverse RS485 receiver. */
    UART3_RS485_RX_Mode();

    if (HAL_UART_Receive_IT(
            &huart3,
            (uint8_t *)&uart3_rx_byte,
            1U) != HAL_OK)
    {
        UART6_Print(
            "USART3: Reverse RX re-arm failed\r\n"
        );

        return HAL_ERROR;
    }

    if (status == HAL_OK)
    {
        UART6_Print(
            "DISCOVERY -> RPI RELAY COMPLETE\r\n"
        );
    }
    else
    {
        UART6_Printf(
            "DISCOVERY -> RPI RELAY FAILED: %d\r\n",
            (int)status
        );
    }

    return status;
}

void UART3_HandleReversePacket(uint8_t *packet)
{
    UART6_Print(
        "\r\n===== REVERSE ROUTE: USART3 PACKET =====\r\n"
    );

    UART6_Print("RX: ");

    uint16_t packet_length =
        HEADER_SIZE + packet[IDX_LENGTH];

    for (uint16_t i = 0U; i < packet_length; i++)
    {
        UART6_Printf("%02X ", packet[i]);
    }

    UART6_Print("\r\n");

    UART6_Printf(
        "TYPE=%u SRC=%u DEST=%u LEN=%u\r\n",
        packet[IDX_TYPE],
        packet[IDX_SRC],
        packet[IDX_DEST],
        packet[IDX_LENGTH]
    );

    /*
     * Process packets intended for this STM32 node.
     */
    if (packet[IDX_DEST] == DEV_STM32)
    {
        if (packet[IDX_TYPE] == PKT_STATUS_REQ)
        {
            UART6_Print("\r\nSTATUS REQUEST FOR NUCLEO RECEIVED\r\n");
            if (UART2_SendRawPacket(packet,packet_length) != HAL_OK)
            {
                UART6_Print("Failed to forward Nucleo STATUS request\r\n");

                return;
            }

            uint8_t nucleo_response[128];
            uint16_t nucleo_response_length = 0U;

            if (UART2_WaitForNucleoStatusResponse(nucleo_response,&nucleo_response_length,1500U) != 0)
            {
                UART6_Print("Nucleo response unavailable; not relaying\r\n");

                return;
            }
            if (UART3_SendReversePacket(nucleo_response, nucleo_response_length) != HAL_OK)
            {
                UART6_Print("Failed to relay Nucleo STATUS response to RPi\r\n");
            }
        }
        else if (packet[IDX_TYPE] == PKT_DATA)
        {
            UART6_Print("\r\nDATA PACKET FOR NUCLEO RECEIVED\r\n");
            if (UART2_SendRawPacket(packet,packet_length) == HAL_OK)
            {
                UART6_Print("NUCLEO DATA FORWARDED THROUGH USART2\r\n");
            }
            else
            {
                UART6_Print("NUCLEO DATA FORWARDING FAILED\r\n");
            }
        }
        else
        {
            UART6_Print("Unsupported packet type for Nucleo\r\n");
        }
        return;
    }
    if (packet[IDX_DEST] != DEV_STM32F407)
    {
        UART6_Print("Reverse packet destination is not handled here\r\n" );

        return;
    }

    switch (packet[IDX_TYPE])
    {
        case PKT_STATUS_REQ:
        {
            UART6_Print(
                "Reverse status request received from RPi\r\n"
            );

            UART3_SendReverseStatusResponse();
            break;
        }

        case PKT_DATA:
        {
            UART6_Print(
                "Reverse DATA packet received\r\n"
            );

            /*
             * Reuse the existing data-processing handler.
             * Do not modify that handler or the forward path.
             */
            handle_data_packet(packet);
            break;
        }

        case PKT_ACK:
        {
            UART6_Print(
                "Reverse ACK received\r\n"
            );
            break;
        }

        case PKT_STATUS_RESP:
        {
            UART6_Print(
                "Reverse status response received\r\n"
            );
            break;
        }

        default:
        {
            UART6_Print(
                "Unknown reverse packet type\r\n"
            );
            break;
        }
    }

    UART6_Print(
        "==========================================\r\n"
    );
}


void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        uint8_t byte = uart2_rx_byte;

        if (uart2_packet_ready == 0)
        {
            /* BYTE 0 : Packet type */

            if (uart2_packet_index == 0)
            {
                uart2_packet[0] = byte;

                uart2_packet_index = 1;

                uart2_receiving = 1;
            }

            /* HEADER */

            else if (uart2_packet_index < HEADER_SIZE)
            {
                uart2_packet[uart2_packet_index++] = byte;

                if (uart2_packet_index == HEADER_SIZE)
                {
                    uart2_expected_length =
                        uart2_packet[IDX_LENGTH];

                    /* No payload */

                    if (uart2_expected_length == 0)
                    {
                        uart2_packet_ready = 1;

                        uart2_receiving = 0;
                    }
                }
            }

            /* PAYLOAD */

            else
            {
                uart2_packet[uart2_packet_index++] = byte;

                if (uart2_packet_index >=
                    (HEADER_SIZE + uart2_expected_length))
                {
                    uart2_packet_ready = 1;

                    uart2_receiving = 0;
                }
            }
        }

        /* Always re-arm UART2 RX */

        HAL_UART_Receive_IT(
            &huart2,
            (uint8_t *)&uart2_rx_byte,
            1
        );
    }

    else if (huart->Instance == USART3)
    {
        uint8_t byte = uart3_rx_byte;

        /*
         * Parse reverse-route packets independently of USART2.
         * Packet format:
         * TYPE | SRC | DEST | LENGTH | PAYLOAD
         */
        if (uart3_packet_ready == 0U)
        {
            /* First byte: packet type */
            if (uart3_packet_index == 0U)
            {
                if ((byte >= PKT_DATA) &&
                    (byte <= PKT_STATUS_RESP))
                {
                    uart3_packet[0] = byte;
                    uart3_packet_index = 1U;
                }
            }

            /* Receive remaining header bytes */
            else if (uart3_packet_index < HEADER_SIZE)
            {
                uart3_packet[uart3_packet_index] = byte;
                uart3_packet_index++;

                if (uart3_packet_index == HEADER_SIZE)
                {
                    uart3_expected_length =
                        uart3_packet[IDX_LENGTH];

                    /* Protect the packet buffer from overflow */
                    if (uart3_expected_length >
                        (sizeof(uart3_packet) - HEADER_SIZE))
                    {
                        uart3_packet_index = 0U;
                        uart3_expected_length = 0U;
                    }
                    else if (uart3_expected_length == 0U)
                    {
                        /* Header-only packet */
                        uart3_packet_ready = 1U;
                    }
                }
            }

            /* Receive payload */
            else
            {
                uint16_t expected_total =
                    HEADER_SIZE + uart3_expected_length;

                if (uart3_packet_index < sizeof(uart3_packet))
                {
                    uart3_packet[uart3_packet_index] = byte;
                    uart3_packet_index++;

                    if (uart3_packet_index >= expected_total)
                    {
                        uart3_packet_ready = 1U;
                    }
                }
                else
                {
                    /* Reset parser if the buffer is exceeded */
                    uart3_packet_index = 0U;
                    uart3_expected_length = 0U;
                }
            }
        }

        /* Re-arm USART3 reception for the next byte */
        if (HAL_UART_Receive_IT(
                &huart3,
                (uint8_t *)&uart3_rx_byte,
                1U
            ) != HAL_OK)
        {
            uart3_packet_index = 0U;
            uart3_expected_length = 0U;
            uart3_packet_ready = 0U;
        }
    }
}


void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2)
    {
        uart2_tx_complete = 1;

        uart2_tx_busy = 0;
    }
}

void UART2_StartReceiveIT(void)
{
    uart2_rx_byte = 0;

    uart2_packet_index = 0;

    uart2_expected_length = 0;

    uart2_packet_ready = 0;

    uart2_receiving = 0;

    HAL_UART_Receive_IT(
        &huart2,
        (uint8_t *)&uart2_rx_byte,
        1
    );
}


void send_status_response(void)
{
    uint8_t tx_len = 5;

    uint32_t start;

    uart2_tx_buffer[IDX_TYPE] =
        PKT_STATUS_RESP;

    uart2_tx_buffer[IDX_SRC] =
        DEV_STM32F407;

    uart2_tx_buffer[IDX_DEST] =
        DEV_RPI;

    uart2_tx_buffer[IDX_LENGTH] =
        1;

    uart2_tx_buffer[IDX_PAYLOAD] =
        1;


    UART6_Print("\r\n===== F407 STATUS RESPONSE TO PI=====\r\n");
//    UART6_Print("F407: Preparing response\r\n");
//    UART6_Print("F407: Response = 04 03 00 01 01\r\n");

    UART6_Print("TX: ");
    for (uint8_t i = 0; i < tx_len; i++)
    {
        UART6_Printf("%02X ",uart2_tx_buffer[i]);
    }

    UART6_Print("\r\n");
/*    UART6_Print("F407: RS485 -> TX mode\r\n");
    UART6_Printf(
        "F407: DE=%d RE=%d\r\n",
        HAL_GPIO_ReadPin(RS485_DE_PORT, RS485_DE_PIN),
        HAL_GPIO_ReadPin(RS485_RE_PORT, RS485_RE_PIN)
    );
*/
    /* RS485 transmit */

    RS485_TX_Mode();

//    UART6_Printf("RS485 TX: DE=%d RE=%d\r\n",HAL_GPIO_ReadPin( RS485_DE_PORT,RS485_DE_PIN),HAL_GPIO_ReadPin(RS485_RE_PORT,RS485_RE_PIN));


    uart2_tx_complete = 0;

    uart2_tx_busy = 1;


    HAL_StatusTypeDef ret =
        HAL_UART_Transmit_IT(
            &huart2,
            (uint8_t *)uart2_tx_buffer,
            tx_len
        );

//    UART6_Print("F407: USART2 TX started\r\n");
//    UART6_Printf("HAL_UART_Transmit_IT = %d\r\n",ret);


    if (ret != HAL_OK)
    {
        UART6_Print(
            "ERROR: UART2 TX IT failed\r\n"
        );

        uart2_tx_busy = 0;

        RS485_RX_Mode();

        return;
    }


    /* Wait for interrupt TX completion */

    start = HAL_GetTick();

    while (uart2_tx_complete == 0)
    {
        if ((HAL_GetTick() - start) > 1000)
        {
            UART6_Print(
                "ERROR: USART2 TX interrupt timeout\r\n"
            );

            uart2_tx_busy = 0;

            RS485_RX_Mode();

            return;
        }
    }

//    UART6_Print("F407: USART2 TX interrupt complete\r\n");
    /* Wait for final stop bit */

    while (__HAL_UART_GET_FLAG(
               &huart2,
               UART_FLAG_TC
           ) == RESET)
    {
    }

//    UART6_Print("F407: USART2 physical TX complete\r\n");
//    UART6_Print("USART2 TX COMPLETE\r\n" );

//   UART6_Print("USART2 TC = SET\r\n");


    /* Return to receive mode */
//    UART6_Print("F407: Switching RS485 -> RX\r\n");
    RS485_RX_Mode();

//    UART6_Printf("RS485 RX: DE=%d RE=%d\r\n",HAL_GPIO_ReadPin(RS485_DE_PORT,RS485_DE_PIN),HAL_GPIO_ReadPin(RS485_RE_PORT,RS485_RE_PIN));


    UART6_Print("STATUS RESPONSE SENT\r\n");
    UART6_Print("============================================\r\n");
}



void handle_status_request(uint8_t *rx_data)
{
    UART6_Print(
        "\r\n===== F407 STATUS REQUEST FROM PI=====\r\n"
    );

    UART6_Printf(
        "TYPE : %d\r\n",
        rx_data[IDX_TYPE]
    );

    UART6_Printf(
        "SRC  : %d\r\n",
        rx_data[IDX_SRC]
    );

    UART6_Printf(
        "DEST : %d\r\n",
        rx_data[IDX_DEST]
    );

    UART6_Printf(
        "LEN  : %d\r\n",
        rx_data[IDX_LENGTH]
    );


    if (rx_data[IDX_DEST] != DEV_STM32F407)
    {
        UART6_Print(
            "STATUS REQUEST NOT FOR F407\r\n"
        );

        return;
    }


    send_status_response();
}

void handle_data_packet(uint8_t *rx_data)
{
    if (rx_data[IDX_DEST] != DEV_STM32F407)
    {
        return;
    }


    UART6_Print(
        "\r\n===== F407 DATA PACKET FROM PI=====\r\n"
    );

    UART6_Printf(
        "TYPE : %d\r\n",
        rx_data[IDX_TYPE]
    );

    UART6_Printf(
        "SRC  : %d\r\n",
        rx_data[IDX_SRC]
    );

    UART6_Printf(
        "DEST : %d\r\n",
        rx_data[IDX_DEST]
    );

    UART6_Printf(
        "LEN  : %d\r\n",
        rx_data[IDX_LENGTH]
    );


    UART6_Print(
        "PAYLOAD : "
    );

    for (int i = 0;
         i < rx_data[IDX_LENGTH];
         i++)
    {
        UART6_Printf(
            "%c ",
            rx_data[IDX_PAYLOAD + i]
        );
    }

    UART6_Print(
        "\r\n"
    );

    UART6_Print(
        "F407: DATA RECEIVED\r\n"
    );

    UART6_Print(
        "Ready for next packet\r\n"
    );
}

/* Reverse RS485 mode control: USART3 */

static void UART3_RS485_RX_Mode(void)
{
    /* Disable transmitter */
    HAL_GPIO_WritePin(
        RS485_REV_DE_PORT,
        RS485_REV_DE_PIN,
        GPIO_PIN_RESET
    );

    /* Enable receiver: active-low /RE */
    HAL_GPIO_WritePin(
        RS485_REV_RE_PORT,
        RS485_REV_RE_PIN,
        GPIO_PIN_RESET
    );
}


static void UART3_RS485_TX_Mode(void)
{
    /* Disable receiver during transmission */
    HAL_GPIO_WritePin(
        RS485_REV_RE_PORT,
        RS485_REV_RE_PIN,
        GPIO_PIN_SET
    );

    /* Enable transmitter */
    HAL_GPIO_WritePin(
        RS485_REV_DE_PORT,
        RS485_REV_DE_PIN,
        GPIO_PIN_SET
    );
}



/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_I2C1_Init();
  MX_I2S3_Init();
  MX_SPI1_Init();
  MX_USB_HOST_Init();
  MX_USART2_UART_Init();
  MX_USART3_UART_Init();
  MX_USART6_UART_Init();
  /* USER CODE BEGIN 2 */
  HAL_HalfDuplex_EnableTransmitter(&huart6);
  UART6_Print("\r\n================================\r\n");
  UART6_Print("STM32F407 RS485 NODE STARTED\r\n");
  UART6_Print("\r\n================================\r\n");
  RS485_RX_Mode();

  UART2_StartReceiveIT();
  UART3_StartReverseReceiveIT();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    MX_USB_HOST_Process();

    /* USER CODE BEGIN 3 */
    if (uart2_packet_ready)
        {
            uint8_t packet_length;
            packet_length =
                HEADER_SIZE +
                uart2_packet[IDX_LENGTH];
            if (packet_length <= sizeof(rx_data))
            {
                memcpy(
                    rx_data,
                    (const void *)uart2_packet,
                    packet_length
                );
                uart2_packet_ready = 0;
                uart2_packet_index = 0;
                uart2_expected_length = 0;
                uart2_receiving = 0;
                UART6_Print(
                    "\r\n===== PACKET RECEIVED =====\r\n"
                );

                UART6_Print(
                    "RX: "
                );
                for (uint8_t i = 0;
                     i < packet_length;
                     i++)
                {
                    UART6_Printf(
                        "%02X ",
                        rx_data[i]
                    );
                }
                UART6_Print(
                    "\r\n"
                );
                switch (rx_data[IDX_TYPE])
                {
                    case PKT_STATUS_REQ:
                        handle_status_request(
                            rx_data
                        );
                        break;
                    case PKT_DATA:
                        handle_data_packet(
                            rx_data);
                        break;
                    default:
                        UART6_Printf("Unknown packet type: %d\r\n", rx_data[IDX_TYPE]
                        );
                        break;
                }
            }
            else
            {
                UART6_Print("ERROR: Packet too large\r\n");
                uart2_packet_ready = 0;
                uart2_packet_index = 0;
                uart2_expected_length = 0;
                uart2_receiving = 0;
            }
        }
    if (uart3_packet_ready != 0U)
    {
        uint8_t reverse_packet[128];

        uint16_t packet_length =
            HEADER_SIZE + uart3_packet[IDX_LENGTH];

        if (packet_length >= HEADER_SIZE &&
            packet_length <= sizeof(uart3_packet))
        {
            /*
             * Copy the completed packet while the callback
             * holds uart3_packet_ready high.
             */
            for (uint16_t i = 0U; i < packet_length; i++)
            {
                reverse_packet[i] = uart3_packet[i];
            }

            /*
             * Reset the reverse parser before processing.
             * Clear ready last so the callback does not
             * modify the packet while it is being copied.
             */
            uart3_packet_index = 0U;
            uart3_expected_length = 0U;
            uart3_packet_ready = 0U;

            UART3_HandleReversePacket(reverse_packet);
        }
        else
        {
            UART6_Print(
                "ERROR: Invalid USART3 reverse packet length\r\n"
            );

            uart3_packet_index = 0U;
            uart3_expected_length = 0U;
            uart3_packet_ready = 0U;
        }
    }
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief I2S3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2S3_Init(void)
{

  /* USER CODE BEGIN I2S3_Init 0 */

  /* USER CODE END I2S3_Init 0 */

  /* USER CODE BEGIN I2S3_Init 1 */

  /* USER CODE END I2S3_Init 1 */
  hi2s3.Instance = SPI3;
  hi2s3.Init.Mode = I2S_MODE_MASTER_TX;
  hi2s3.Init.Standard = I2S_STANDARD_PHILIPS;
  hi2s3.Init.DataFormat = I2S_DATAFORMAT_16B;
  hi2s3.Init.MCLKOutput = I2S_MCLKOUTPUT_ENABLE;
  hi2s3.Init.AudioFreq = I2S_AUDIOFREQ_96K;
  hi2s3.Init.CPOL = I2S_CPOL_LOW;
  hi2s3.Init.ClockSource = I2S_CLOCK_PLL;
  hi2s3.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_DISABLE;
  if (HAL_I2S_Init(&hi2s3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2S3_Init 2 */

  /* USER CODE END I2S3_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief USART3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART3_UART_Init(void)
{

  /* USER CODE BEGIN USART3_Init 0 */

  /* USER CODE END USART3_Init 0 */

  /* USER CODE BEGIN USART3_Init 1 */

  /* USER CODE END USART3_Init 1 */
  huart3.Instance = USART3;
  huart3.Init.BaudRate = 115200;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART3_Init 2 */

  /* USER CODE END USART3_Init 2 */

}

/**
  * @brief USART6 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART6_UART_Init(void)
{

  /* USER CODE BEGIN USART6_Init 0 */

  /* USER CODE END USART6_Init 0 */

  /* USER CODE BEGIN USART6_Init 1 */

  /* USER CODE END USART6_Init 1 */
  huart6.Instance = USART6;
  huart6.Init.BaudRate = 115200;
  huart6.Init.WordLength = UART_WORDLENGTH_8B;
  huart6.Init.StopBits = UART_STOPBITS_1;
  huart6.Init.Parity = UART_PARITY_NONE;
  huart6.Init.Mode = UART_MODE_TX_RX;
  huart6.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart6.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_HalfDuplex_Init(&huart6) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART6_Init 2 */

  /* USER CODE END USART6_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(CS_I2C_SPI_GPIO_Port, CS_I2C_SPI_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(OTG_FS_PowerSwitchOn_GPIO_Port, OTG_FS_PowerSwitchOn_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, LD4_Pin|LD3_Pin|LD5_Pin|LD6_Pin
                          |DE_Pin|RE_Pin|Audio_RST_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : CS_I2C_SPI_Pin */
  GPIO_InitStruct.Pin = CS_I2C_SPI_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(CS_I2C_SPI_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : OTG_FS_PowerSwitchOn_Pin */
  GPIO_InitStruct.Pin = OTG_FS_PowerSwitchOn_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(OTG_FS_PowerSwitchOn_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : PDM_OUT_Pin */
  GPIO_InitStruct.Pin = PDM_OUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Alternate = GPIO_AF5_SPI2;
  HAL_GPIO_Init(PDM_OUT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : B1_Pin */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_EVT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : BOOT1_Pin */
  GPIO_InitStruct.Pin = BOOT1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(BOOT1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : CLK_IN_Pin */
  GPIO_InitStruct.Pin = CLK_IN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Alternate = GPIO_AF5_SPI2;
  HAL_GPIO_Init(CLK_IN_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : LD4_Pin LD3_Pin LD5_Pin LD6_Pin
                           DE_Pin RE_Pin Audio_RST_Pin */
  GPIO_InitStruct.Pin = LD4_Pin|LD3_Pin|LD5_Pin|LD6_Pin
                          |DE_Pin|RE_Pin|Audio_RST_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pin : OTG_FS_OverCurrent_Pin */
  GPIO_InitStruct.Pin = OTG_FS_OverCurrent_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(OTG_FS_OverCurrent_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : MEMS_INT2_Pin */
  GPIO_InitStruct.Pin = MEMS_INT2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_EVT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(MEMS_INT2_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* Initialize reverse RS485 control pins */
  HAL_GPIO_WritePin(
      RS485_REV_DE_PORT,
      RS485_REV_DE_PIN | RS485_REV_RE_PIN,
      GPIO_PIN_RESET
  );

  GPIO_InitStruct.Pin =
      RS485_REV_DE_PIN | RS485_REV_RE_PIN;

  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

  HAL_GPIO_Init(
      RS485_REV_DE_PORT,
      &GPIO_InitStruct
  );

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
