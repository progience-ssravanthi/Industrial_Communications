#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "driver/uart.h"
#include "driver/gpio.h"

#define UART_PORT      UART_NUM_1

#define UART_TX_PIN    GPIO_NUM_4
#define UART_RX_PIN    GPIO_NUM_5

#define UART2_PORT     UART_NUM_2

#define UART2_TX_PIN   GPIO_NUM_6
#define UART2_RX_PIN   GPIO_NUM_7

#define RS4851_DE_PIN  GPIO_NUM_8
#define RS4851_RE_PIN  GPIO_NUM_9

#define RS4852_DE_PIN  GPIO_NUM_10
#define RS4852_RE_PIN  GPIO_NUM_11

#define BUF_SIZE       256
#define BAUDRATE       115200

//--------------------------------------------
#define PKT_DATA           1
#define PKT_ACK            2
#define PKT_STATUS_REQ     3
#define PKT_STATUS_RESP    4

#define DEV_RPI            0
#define DEV_ESP32S3        1
#define DEV_STM32          2
#define DEV_STM32F407      3

#define HEADER_SIZE        4
#define MAX_PAYLOAD_SIZE   64


/* ======STM32 NUCLEO BUFFER == */

#define STM_BUFFER_INITIAL_CAPACITY   60
#define STM_BUFFER_GROW_STEP          60
#define STM_BUFFER_WINDOW_MS          120000UL   /* 2 minutes */
#define STM_STATUS_TIMEOUT_MS         5000UL


typedef struct
{
    uint8_t type;
    uint8_t src;
    uint8_t dest;
    uint8_t length;
    uint8_t payload[MAX_PAYLOAD_SIZE];

}packet_t;


typedef struct
{
    packet_t packet;
} stm_buffer_entry_t;


typedef struct
{
    stm_buffer_entry_t *entries;

    size_t count;
    size_t capacity;

    bool active;

    TickType_t window_start;

} stm_buffer_t;


/* ===== STM32 F407 / DISCOVERY BUFFER======= */

#define F407_BUFFER_INITIAL_CAPACITY   60
#define F407_BUFFER_GROW_STEP          60
#define F407_BUFFER_WINDOW_MS          120000UL
#define F407_STATUS_TIMEOUT_MS         5000UL


typedef struct
{
    packet_t packet;
} f407_buffer_entry_t;


typedef struct
{
    f407_buffer_entry_t *entries;

    size_t count;
    size_t capacity;

    bool active;

    TickType_t window_start;

} f407_buffer_t;


/* ===BUFFER GLOBALS==== */
static stm_buffer_t stm_buffer = {0};
static f407_buffer_t f407_buffer = {0};
/* Mutex for buffer access */
static SemaphoreHandle_t stm_buffer_mutex = NULL;
static SemaphoreHandle_t f407_buffer_mutex = NULL;
/* Existing UART mutexes */
static SemaphoreHandle_t uart1_mutex = NULL;
static SemaphoreHandle_t uart2_mutex = NULL;
/* ============================================================
 * DEVICE ONLINE STATUS
 * ============================================================ */
static volatile bool stm32_online = false;
static volatile bool f407_online = false;
/* Last time a valid STATUS_RESP was received */
static volatile TickType_t stm32_last_seen = 0;
static volatile TickType_t f407_last_seen = 0;


// in app_main(), before creating tasks:
//static SemaphoreHandle_t uart2_mutex;





/* ========NUCLEO BUFFER FUNCTION DECLARATIONS========= */
static void stm_buffer_init(void);
static bool stm_buffer_grow(size_t required);

static void stm_buffer_clear(void);
static void stm_buffer_clear_locked(void);

static bool stm_buffer_store(const packet_t *pkt);
static bool stm_buffer_has_data(void);
static bool stm_buffer_replay(void);

static void stm_mark_online(void);
static void stm_mark_offline(void);

/* ======== F407 / DISCOVERY BUFFER FUNCTION DECLARATIONS ========= */
static void f407_buffer_init(void);
static bool f407_buffer_grow(size_t required);

static void f407_buffer_clear(void);
static void f407_buffer_clear_locked(void);

static bool f407_buffer_store(const packet_t *pkt);
static bool f407_buffer_has_data(void);
static bool f407_buffer_replay(void);

static void f407_mark_online(void);
static void f407_mark_offline(void);

/*------------------------------------*/
static void rs4851_tx_mode(void)
{
    gpio_set_level(RS4851_DE_PIN,1);
    gpio_set_level(RS4851_RE_PIN,1);
}

static void rs4851_rx_mode(void)
{
    gpio_set_level(RS4851_DE_PIN,0);
    gpio_set_level(RS4851_RE_PIN,0);
}

static void rs4852_tx_mode(void)
{
    gpio_set_level(RS4852_DE_PIN,1);
    gpio_set_level(RS4852_RE_PIN,1);
    printf("RS4852 -> TX mode\n");   // ADD
}

static void rs4852_rx_mode(void)
{
    gpio_set_level(RS4852_DE_PIN,0);
    gpio_set_level(RS4852_RE_PIN,0);
    printf("RS4852 -> RX mode\n");   // ADD
}


static void rs485_gpio_init(void)
{
printf("gpio init started\n");
    gpio_reset_pin(RS4851_DE_PIN);
    gpio_reset_pin(RS4851_RE_PIN);

    gpio_reset_pin(RS4852_DE_PIN);
    gpio_reset_pin(RS4852_RE_PIN);

    gpio_set_direction(RS4851_DE_PIN,GPIO_MODE_OUTPUT);
    gpio_set_direction(RS4851_RE_PIN,GPIO_MODE_OUTPUT);

    gpio_set_direction(RS4852_DE_PIN,GPIO_MODE_OUTPUT);
    gpio_set_direction(RS4852_RE_PIN,GPIO_MODE_OUTPUT);

    rs4851_rx_mode();
    rs4852_rx_mode();
    printf("gpio init end\n");
}

static void uart_init_all(void)
{
    uart_config_t config =
    {
        .baud_rate = BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    uart_driver_install(UART_PORT,BUF_SIZE,BUF_SIZE,0,NULL,0);

    uart_param_config(UART_PORT,&config);

    uart_set_pin(UART_PORT,
                 UART_TX_PIN,
                 UART_RX_PIN,
                 UART_PIN_NO_CHANGE,
                 UART_PIN_NO_CHANGE);
uart_flush(UART_PORT);
    uart_driver_install(UART2_PORT,BUF_SIZE,BUF_SIZE,0,NULL,0);

    uart_param_config(UART2_PORT,&config);

    uart_set_pin(UART2_PORT,
                 UART2_TX_PIN,
                 UART2_RX_PIN,
                 UART_PIN_NO_CHANGE,
                 UART_PIN_NO_CHANGE);
    uart_flush(UART2_PORT);
}



static int read_exact(uart_port_t uart_num,
                      uint8_t *buffer,
                      int length,
                      int timeout_ms)
{
    int received = 0;

    while(received < length)
    {
        int n = uart_read_bytes(uart_num,
                                buffer + received,
                                length - received,
                                pdMS_TO_TICKS(timeout_ms));
//printf("uart_read_bytes() returned %d\n", n);
        if(n <= 0)
        {
            return -1;
        }

printf("RX : ");

for(int i = 0; i < n; i++)
    printf("%02X ", buffer[received + i]);

printf("\n");  		
   		
        received += n;
    }

    return received;
}

//-------------------------------------
static int receive_packet(uart_port_t uart_num, packet_t *pkt)
{
    uint8_t byte;

    while (1)
    {
        memset(pkt, 0, sizeof(packet_t));


        while (1)
        {
            if (read_exact(uart_num, &byte, 1, 20) != 1)
            {
                return -1;
            }

            if (byte == PKT_DATA ||
                byte == PKT_ACK ||
                byte == PKT_STATUS_REQ ||
                byte == PKT_STATUS_RESP)
            {
                pkt->type = byte;
//                printf("TYPE=%d\n", pkt->type);
                break;
            }
        }

        // Read header 
        if (read_exact(uart_num, &pkt->src, 1, 20) != 1)
            return -1;

        if (read_exact(uart_num, &pkt->dest, 1, 20) != 1)
            return -1;

        if (read_exact(uart_num, &pkt->length, 1, 20) != 1)
            return -1;

 //       printf("\nHEADER: T=%d S=%d D=%d L=%d\n",
//               pkt->type,
 //              pkt->src,
//               pkt->dest,
//               pkt->length);
//
        // Validate header 
        if (pkt->src > DEV_STM32F407)
        {
            printf("Invalid SRC\n");
            continue;
        }

        if (pkt->dest > DEV_STM32F407)
        {
            printf("Invalid DEST\n");
            continue;
        }

        if (pkt->length > MAX_PAYLOAD_SIZE)
        {
            printf("Invalid LEN\n");
            continue;
        }

        // Read payload 
        if (pkt->length)
        {
            if (read_exact(uart_num,
                           pkt->payload,
                           pkt->length,
                           20) != pkt->length)
            {
                printf("Payload timeout\n");
                return -1;
            }
        }

        return 0;
    }
}

static void send_uart1(packet_t *pkt)
{
    uint8_t tx[HEADER_SIZE + MAX_PAYLOAD_SIZE];

    tx[0] = pkt->type;
    tx[1] = pkt->src;
    tx[2] = pkt->dest;
    tx[3] = pkt->length;

    memcpy(&tx[4], pkt->payload, pkt->length);

    printf("\n========== UART1 TX ==========\n");

    printf("TYPE : %d\n", pkt->type);
    printf("SRC  : %d\n", pkt->src);
    printf("DEST : %d\n", pkt->dest);
    printf("LEN  : %d\n", pkt->length);

    printf("RAW  : ");
    for(int i=0;i<HEADER_SIZE+pkt->length;i++)
        printf("%02X ", tx[i]);
    printf("\n");

    rs4851_tx_mode();

    int ret = uart_write_bytes(UART_PORT,
                               (char *)tx,
                               HEADER_SIZE + pkt->length);

//    printf("uart_write_bytes() = %d\n", ret);

    esp_err_t err = uart_wait_tx_done(UART_PORT,
                                      pdMS_TO_TICKS(100));

//    printf("uart_wait_tx_done() = %d\n", err);

    rs4851_rx_mode();

    printf("========== UART1 TX DONE ==========\n");
}
//'''''''''''''''''''''''''''''''''''''''''''''''''''''''''''''
static void send_uart2(packet_t *pkt)
{
//printf("send_uart2::RS4852 -> TX\n");
    uint8_t tx[HEADER_SIZE + MAX_PAYLOAD_SIZE];

    tx[0]=pkt->type;
    tx[1]=pkt->src;
    tx[2]=pkt->dest;
    tx[3]=pkt->length;

    memcpy(&tx[4],pkt->payload,pkt->length);

    rs4852_tx_mode();

printf("\n===== UART2 TX RAW =====\n");

for (int i = 0; i < HEADER_SIZE + pkt->length; i++)
{
    printf("%02X ", tx[i]);
}
printf("\n");
for (int i = 0; i < HEADER_SIZE + pkt->length; i++)
{
    printf("%c ", tx[i]);
}

printf("\n");
    uart_write_bytes(UART2_PORT,
                     (char *)tx,
                     HEADER_SIZE + pkt->length);
    uart_wait_tx_done(UART2_PORT,
                      pdMS_TO_TICKS(100));
                      vTaskDelay(pdMS_TO_TICKS(2));
//                      printf("send_uart2::TX COMPLETE\n");
//                      printf("send_uart2::RS4852 -> RX\n");
//vTaskDelay(pdMS_TO_TICKS(2));
    rs4852_rx_mode();

}

/* -------october 5th addons for Temp buffer -------*/

/* =========  STM32 NUCLEO BUFFER IMPLEMENTATION ====== */
static void stm_buffer_init(void)
{
    if (stm_buffer_mutex == NULL)
    {
        stm_buffer_mutex =
            xSemaphoreCreateMutex();
    }

    stm_buffer.entries = NULL;
    stm_buffer.count = 0;
    stm_buffer.capacity = 0;
    stm_buffer.active = false;
    stm_buffer.window_start = 0;

    printf("[STM BUFFER] Initialized\n");
}

/* ----------  Grow buffer-------------- */
static bool stm_buffer_grow(size_t required)
{
    if (required <= stm_buffer.capacity)
        return true;

    size_t new_capacity;

    if (stm_buffer.capacity == 0)
    {
        new_capacity = STM_BUFFER_INITIAL_CAPACITY;
    }
    else
    {
        new_capacity =
            stm_buffer.capacity +
            STM_BUFFER_GROW_STEP;
    }

    while (new_capacity < required)
    {
        new_capacity += STM_BUFFER_GROW_STEP;
    }

    stm_buffer_entry_t *new_entries =
        realloc(stm_buffer.entries,
                new_capacity *
                sizeof(stm_buffer_entry_t));

    if (new_entries == NULL)
    {
        printf("[STM BUFFER] Memory allocation failed\n");
        return false;
    }

    stm_buffer.entries = new_entries;
    stm_buffer.capacity = new_capacity;

    printf("[STM BUFFER] Capacity = %u\n",
           (unsigned)stm_buffer.capacity);

    return true;
}

/* ---------- Clear buffer while mutex is already locked---------- */
static void stm_buffer_clear_locked(void)
{
    stm_buffer.count = 0;
    stm_buffer.active = false;
    stm_buffer.window_start = 0;

    printf("[STM BUFFER] Buffer cleared\n");
}

/* ----------Clear buffer----------------- */
static void stm_buffer_clear(void)
{
    if (stm_buffer_mutex == NULL)
        return;

    if (xSemaphoreTake(stm_buffer_mutex,
                       portMAX_DELAY) == pdTRUE)
    {
        stm_buffer_clear_locked();

        xSemaphoreGive(stm_buffer_mutex);
    }
}

/* ---- Store packet in Nucleo buffer------------ */

static bool stm_buffer_store(const packet_t *pkt)
{
    if (pkt == NULL)
        return false;

    if (stm_buffer_mutex == NULL)
        return false;

    if (xSemaphoreTake(stm_buffer_mutex,
                       portMAX_DELAY) != pdTRUE)
    {
        return false;
    }

    TickType_t now = xTaskGetTickCount();

    /*
     * Existing buffer behavior:
     * If the current 2-minute window expires,
     * clear the old buffer and start a new window.
     */
    if (stm_buffer.active &&
        (now - stm_buffer.window_start) >=
        pdMS_TO_TICKS(STM_BUFFER_WINDOW_MS))
    {
        printf("[STM BUFFER] "
               "2-minute window expired - CLEARING BUFFER\n");

        stm_buffer_clear_locked();
    }


    /*
     * Allocate initial buffer if required.
     */
    if (!stm_buffer_grow(stm_buffer.count + 1))
    {
        xSemaphoreGive(stm_buffer_mutex);
        return false;
    }

    memcpy(&stm_buffer.entries[stm_buffer.count].packet,
           pkt,
           sizeof(packet_t));

    stm_buffer.count++;

    if (!stm_buffer.active)
    {
        stm_buffer.active = true;
        stm_buffer.window_start = now;
    }


    printf("[STM BUFFER] Stored packet\n");
    printf("[STM BUFFER] Count = %u\n",
           (unsigned)stm_buffer.count);


    xSemaphoreGive(stm_buffer_mutex);

    return true;
}

/* -------------- Check whether Nucleo buffer contains packets--------- */
static bool stm_buffer_has_data(void)
{
    bool has_data = false;

    if (stm_buffer_mutex == NULL)
        return false;

    if (xSemaphoreTake(stm_buffer_mutex,
                       portMAX_DELAY) == pdTRUE)
    {
        has_data = (stm_buffer.count > 0);

        xSemaphoreGive(stm_buffer_mutex);
    }

    return has_data;
}


/* ---------- Replay Nucleo buffer------------- */

static bool stm_buffer_replay(void)
{
    if (stm_buffer_mutex == NULL)
        return false;

    if (xSemaphoreTake(stm_buffer_mutex,
                       portMAX_DELAY) != pdTRUE)
    {
        return false;
    }

    printf("\n=====================================\n");
    printf("[STM BUFFER] REPLAY START\n");
    printf("[STM BUFFER] Packets = %u\n",
           (unsigned)stm_buffer.count);
    printf("=====================================\n");


    while (stm_buffer.count > 0)
    {
        packet_t pkt;

        memcpy(&pkt,
               &stm_buffer.entries[0].packet,
               sizeof(packet_t));


        printf("[STM BUFFER] Sending stored packet\n");

        send_uart2(&pkt);


        if (stm_buffer.count > 1)
        {
            memmove(&stm_buffer.entries[0],
                    &stm_buffer.entries[1],
                    (stm_buffer.count - 1) *
                    sizeof(stm_buffer_entry_t));
        }

        stm_buffer.count--;

        printf("[STM BUFFER] Remaining = %u\n",
               (unsigned)stm_buffer.count);
    }

    stm_buffer.active = false;
    stm_buffer.window_start = 0;
    printf("=====================================\n");
    printf("[STM BUFFER] REPLAY COMPLETE\n");
    printf("=====================================\n");


    xSemaphoreGive(stm_buffer_mutex);

    return true;
}
/* --------- Mark Nucleo online------------------- */
static void stm_mark_online(void)
{
    bool was_offline = !stm32_online;

    stm32_online = true;
    stm32_last_seen = xTaskGetTickCount();

    printf("\n[STM STATUS] Nucleo ONLINE\n");
    if (was_offline && stm_buffer_has_data())
    {
        printf("[STM STATUS] "
               "Nucleo returned ONLINE\n");

        printf("[STM STATUS] "
               "Replaying old buffered data first\n");

        stm_buffer_replay();
    }
}


/* ------ Mark Nucleo offline----------- */

static void stm_mark_offline(void)
{
    if (stm32_online)
    {
        printf("\n[STM STATUS] "
               "Nucleo OFFLINE\n");
    }

    stm32_online = false;
}


/* ============================================================
 * STM32 F407 / DISCOVERY BUFFER IMPLEMENTATION
 * ============================================================ */

static void f407_buffer_init(void)
{
    if (f407_buffer_mutex == NULL)
    {
        f407_buffer_mutex = xSemaphoreCreateMutex();
    }

    f407_buffer.entries = NULL;
    f407_buffer.count = 0;
    f407_buffer.capacity = 0;
    f407_buffer.active = false;
    f407_buffer.window_start = 0;

    printf("[F407 BUFFER] Initialized\n");
}


/* ---------- Grow F407 buffer ---------- */

static bool f407_buffer_grow(size_t required)
{
    if (required <= f407_buffer.capacity)
        return true;

    size_t new_capacity;

    if (f407_buffer.capacity == 0)
    {
        new_capacity = F407_BUFFER_INITIAL_CAPACITY;
    }
    else
    {
        new_capacity =
            f407_buffer.capacity +
            F407_BUFFER_GROW_STEP;
    }

    while (new_capacity < required)
    {
        new_capacity += F407_BUFFER_GROW_STEP;
    }

    f407_buffer_entry_t *new_entries =
        realloc(f407_buffer.entries,
                new_capacity *
                sizeof(f407_buffer_entry_t));

    if (new_entries == NULL)
    {
        printf("[F407 BUFFER] Memory allocation failed\n");
        return false;
    }

    f407_buffer.entries = new_entries;
    f407_buffer.capacity = new_capacity;

    printf("[F407 BUFFER] Capacity = %u\n",
           (unsigned)f407_buffer.capacity);

    return true;
}


/* ---------- Clear while mutex is locked ---------- */

static void f407_buffer_clear_locked(void)
{
    f407_buffer.count = 0;
    f407_buffer.active = false;
    f407_buffer.window_start = 0;

    printf("[F407 BUFFER] Buffer cleared\n");
}


/* ---------- Clear F407 buffer ---------- */

static void f407_buffer_clear(void)
{
    if (f407_buffer_mutex == NULL)
        return;

    if (xSemaphoreTake(f407_buffer_mutex,
                       portMAX_DELAY) == pdTRUE)
    {
        f407_buffer_clear_locked();

        xSemaphoreGive(f407_buffer_mutex);
    }
}


/* ---------- Store packet in F407 buffer ---------- */

static bool f407_buffer_store(const packet_t *pkt)
{
    if (pkt == NULL)
        return false;

    if (f407_buffer_mutex == NULL)
        return false;

    if (xSemaphoreTake(f407_buffer_mutex,
                       portMAX_DELAY) != pdTRUE)
    {
        return false;
    }

    TickType_t now = xTaskGetTickCount();

    /*
     * Same existing buffer behavior as Nucleo.
     * If the current 2-minute window expires,
     * clear the old buffer and start a new window.
     */
/*    if (f407_buffer.active &&
        (now - f407_buffer.window_start) >=
        pdMS_TO_TICKS(F407_BUFFER_WINDOW_MS))
    {
        printf("[F407 BUFFER] "
               "2-minute window expired - CLEARING BUFFER\n");

        f407_buffer_clear_locked();
    }
    */

    if (!f407_buffer_grow(f407_buffer.count + 1))
    {
        xSemaphoreGive(f407_buffer_mutex);
        return false;
    }

    memcpy(&f407_buffer.entries[f407_buffer.count].packet,
           pkt,
           sizeof(packet_t));

    f407_buffer.count++;

    if (!f407_buffer.active)
    {
        f407_buffer.active = true;
        f407_buffer.window_start = now;
    }

    printf("[F407 BUFFER] Stored packet\n");
    printf("[F407 BUFFER] Count = %u\n",
           (unsigned)f407_buffer.count);

    xSemaphoreGive(f407_buffer_mutex);

    return true;
}


/* ---------- Check F407 buffer ---------- */

static bool f407_buffer_has_data(void)
{
    bool has_data = false;

    if (f407_buffer_mutex == NULL)
        return false;

    if (xSemaphoreTake(f407_buffer_mutex,
                       portMAX_DELAY) == pdTRUE)
    {
        has_data = (f407_buffer.count > 0);

        xSemaphoreGive(f407_buffer_mutex);
    }

    return has_data;
}


/* ---------- Replay F407 buffer ---------- */

static bool f407_buffer_replay(void)
{
    if (f407_buffer_mutex == NULL)
        return false;

    if (xSemaphoreTake(f407_buffer_mutex,
                       portMAX_DELAY) != pdTRUE)
    {
        return false;
    }

    printf("\n=====================================\n");
    printf("[F407 BUFFER] REPLAY START\n");
    printf("[F407 BUFFER] Packets = %u\n",
           (unsigned)f407_buffer.count);
    printf("=====================================\n");

    while (f407_buffer.count > 0)
    {
        packet_t pkt;

        memcpy(&pkt,
               &f407_buffer.entries[0].packet,
               sizeof(packet_t));

        printf("[F407 BUFFER] Sending stored packet\n");

        send_uart2(&pkt);

        if (f407_buffer.count > 1)
        {
            memmove(&f407_buffer.entries[0],
                    &f407_buffer.entries[1],
                    (f407_buffer.count - 1) *
                    sizeof(f407_buffer_entry_t));
        }

        f407_buffer.count--;

        printf("[F407 BUFFER] Remaining = %u\n",
               (unsigned)f407_buffer.count);
    }

    f407_buffer.active = false;
    f407_buffer.window_start = 0;

    printf("=====================================\n");
    printf("[F407 BUFFER] REPLAY COMPLETE\n");
    printf("=====================================\n");

    xSemaphoreGive(f407_buffer_mutex);

    return true;
}


/* ---------- Mark F407 online ---------- */

static void f407_mark_online(void)
{
    bool was_offline = !f407_online;

    f407_online = true;
    f407_last_seen = xTaskGetTickCount();

    printf("\n[F407 STATUS] Discovery ONLINE\n");

    if (was_offline && f407_buffer_has_data())
    {
        printf("[F407 STATUS] "
               "Discovery returned ONLINE\n");

        printf("[F407 STATUS] "
               "Replaying old buffered data first\n");

        f407_buffer_replay();
    }
}


/* ---------- Mark F407 offline ---------- */

static void f407_mark_offline(void)
{
    if (f407_online)
    {
        printf("\n[F407 STATUS] "
               "Discovery OFFLINE\n");
    }

    f407_online = false;
}
/* -------------------------------------------------------------*/
static void process_rpi_packet(void)
{
    packet_t pkt;
    packet_t reply;


    if(receive_packet(UART_PORT, &pkt) < 0)
    {
        return;
    }

    printf("\n[STATUS/DATA] Packet received from Raspberry Pi\n");

    switch(pkt.dest)
    {
        case DEV_ESP32S3:

            printf("Packet is for ESP32\n");

            switch(pkt.type)
            {
                case PKT_STATUS_REQ:

                    memset(&reply,0,sizeof(reply));

                    reply.type   = PKT_STATUS_RESP;
                    reply.src    = DEV_ESP32S3;
                    reply.dest   = DEV_RPI;
                    reply.length = 1;
                    reply.payload[0] = 1;

                    send_uart1(&reply);

                    printf("[STATUS Request is for ESP32]\n");
		    printf("[Sending ONLINE response to Raspberry Pi]\n");

                    break;

                case PKT_DATA:

                    printf("[DATA Packet is for ESP32]\n");
		//    printf("[DATA] Message : ");

/*                    printf("SRC  : %d\n", pkt.src);
                    printf("DEST : %d\n", pkt.dest);
                    printf("LEN  : %d\n", pkt.length);

                    printf("DATA : ");
*/
                    for(int i = 0; i < pkt.length; i++)
                    {
                        printf("%c", pkt.payload[i]);
                    }

                    printf("\n");

                    break;

                default:

                    printf("Unknown Packet Type\n");

                    break;
            }

            break;

        case DEV_STM32:

	    switch(pkt.type)
	    {
		case PKT_STATUS_REQ:

		    printf("[STATUS Request is  for STM32-NUCLEO]\n");
		    printf("[STATUS Forwarding request to STM32-NUCLEO\n");
		    send_uart2(&pkt);
		    break;

		case PKT_DATA:

		     printf("[DATA Packet is  for STM32-NUCLEO]\n");
		     if (!stm32_online)
			    {
				printf("[STM BUFFER] ""Nucleo OFFLINE - storing DATA packet\n");
				stm_buffer_store(&pkt);

				break;
			    }
			    
		    printf("[STM BUFFER] ""Nucleo ONLINE\n");
		    if (stm_buffer_has_data())
		    {
		        printf("[STM BUFFER] ""Replaying old data before latest data\n");
		        stm_buffer_replay();
		    }
	            printf("[Latest DATA packet Forwarding  to STM32-NUCLEO]\n");
		    send_uart2(&pkt);

		    break;
		 default:

          	  printf("[STM] Unknown packet type\n");

        	  break;
	     }
	   
		break;

       case DEV_STM32F407:
	    switch(pkt.type)
	    {
		case PKT_STATUS_REQ:
		    printf("[STATUS Request is  for DEV_STM32F407]\n");
		    printf("[STATUS Forwarding request to 'STM32-NUCLEO' to forward to DEV_STM32F407]\n");
		    send_uart2(&pkt);
		    break;

		case PKT_DATA:
		     printf("[DATA] Packet is  for DEV_STM32F407\n");
		     if (!f407_online)
			    {
				printf("[F407 BUFFER] "
				       "Discovery OFFLINE - storing DATA packet\n");

				f407_buffer_store(&pkt);

				break;
			    }
		     printf("[F407 BUFFER] ""Discovery ONLINE\n");
		     if (f407_buffer_has_data())
			    {
				printf("[F407 BUFFER] "
				       "Replaying old data before latest data\n");

				f407_buffer_replay();
			    }
	             printf("[Latest DATA Forwarding packet to STM32-NUCLEO to forward to DEV_STM32F407\n");
	              send_uart2(&pkt);
		    break;
		

		default:
			printf("[F407] Unknown packet type\n");
		    break;
	    }

	    break;
    }
}


//---------------------------------------------------------

static void process_stm_packet(void)
{
    packet_t pkt;
    
    size_t len = 0;

//	uart_get_buffered_data_len(UART2_PORT, &len);

//	printf("UART2 buffered = %d\n", len);


     int ret = receive_packet(UART2_PORT, &pkt);
//     printf("ret=%d\n",ret);
    if (ret < 0)
    {
//       printf(" ststus not received , receive packet return value = %d \n",ret);
        return;
    }
  
   
    printf("\n[STATUS/DATA] Packet received from STM32\n");

//    printf("TYPE : %d\n", pkt.type);
//    printf("SRC  : %d\n", pkt.src);
//    printf("DEST : %d\n", pkt.dest);
//    printf("LEN  : %d\n", pkt.length);

    if(pkt.length)
    {
     //   printf("DATA : ");

        for(int i = 0; i < pkt.length; i++)
        {
            printf("%02X ", pkt.payload[i]);
        }

        printf("\n");
    }

    if(pkt.dest == DEV_RPI)
    {
    if(pkt.type == PKT_STATUS_RESP)
    {
        printf("[STATUS] ONLINE response received from STM32[NUCLEO/DISCOVERY]\n");
        if (pkt.src == DEV_STM32)
            {
           	stm_mark_online();
           	printf(" ONLINE  STATUS RESPONSE FROM STM32-NUCLEO\n"); 
           	printf("[STATUS] Forwarding  STM32-NUCLEO'S response to Raspberry Pi\n"); 
            }
            else if (pkt.src == DEV_STM32F407)
            {
            	f407_mark_online();
            	printf(" ONLINE  STATUS RESPONSE FROM STM32-DISCOVERY\n");
            	printf("[STATUS] Forwarding  STM32-DISCOVERY'S response to Raspberry Pi\n");
            }
    }	
        send_uart1(&pkt);
 //       vTaskDelay(pdMS_TO_TICKS(5));
    }
    else
	{
	    printf("Packet not for Raspberry Pi\n");
	}
}


/*static void process_stm_packet(void)
{
    size_t len = 0;

    uart_get_buffered_data_len(UART2_PORT, &len);

    printf("UART2 buffered = %u\n", (unsigned)len);

    uint8_t rx[64];

    int n = uart_read_bytes(UART2_PORT,
                            rx,
                            sizeof(rx),
                            pdMS_TO_TICKS(500));
    printf("uart_read_bytes() = %d\n", n);
    if (n > 0)
    {
        printf("\nSTM RAW (%d): ", n);

        for (int i = 0; i < n; i++)
            printf("%02X ", rx[i]);

        printf("\n");
    }
    else
    {
        printf("No data from STM\n");
    }
}*/
//------------------------------------------------------------------------------
static void send_status_req_to_stm(void)
{
    packet_t pkt;

    memset(&pkt, 0, sizeof(pkt));

    pkt.type   = PKT_STATUS_REQ;
    pkt.src    = DEV_ESP32S3;
    pkt.dest   = DEV_STM32;
    pkt.length = 0;

    printf("\nSending STATUS_REQ to STM32\n");

    send_uart2(&pkt);
}

static void rpi_task(void *arg)
{
    while (1)
    {
//   printf("RPI TASK\n");
        process_rpi_packet();
//        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void stm_task(void *arg)
{
    while (1)
    {
//       printf("STM TASK\n");
        process_stm_packet();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void stm_timeout_task(void *arg)
{
    while (1)
    {
        TickType_t now = xTaskGetTickCount();

        /* Check Nucleo */
        if (stm32_online &&
            (now - stm32_last_seen) >=
            pdMS_TO_TICKS(STM_STATUS_TIMEOUT_MS))
        {
            stm_mark_offline();
        }

        /* Check Discovery / F407 */
        if (f407_online &&
            (now - f407_last_seen) >=
            pdMS_TO_TICKS(F407_STATUS_TIMEOUT_MS))
        {
            f407_mark_offline();
        }

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
/*
static void stm_task(void *arg)
{
    uint8_t buf[64];

    while (1)
    {
        int n = uart_read_bytes(UART2_PORT,
                                buf,
                                sizeof(buf),
                                pdMS_TO_TICKS(1000));

        printf("uart_read_bytes_stmtask() = %d\n", n);

        if (n > 0)
        {
            printf("RAW data from stm: : ");

            for (int i = 0; i < n; i++)
                printf("%02X ", buf[i]);

            printf("\n");
        }
    }
}
*/

void app_main(void)
{
    printf("\n");
    printf("=====================================\n");
    printf(" ESP32 Gateway Started\n");
    printf("=====================================\n");

    rs485_gpio_init();

    uart_init_all();
    /* Initialize temporary buffers */
    stm_buffer_init();
    f407_buffer_init();


static TickType_t last_status = 0;

//while (1)
//{
//    process_stm_packet();
//    process_rpi_packet();
//    process_stm_packet();
//    vTaskDelay(pdMS_TO_TICKS(10));
//}

xTaskCreate(rpi_task,
            "rpi_task",
            6144,
            NULL,
            5,
            NULL);

xTaskCreate(stm_task,
            "stm_task",
            6144,
            NULL,
            5,
            NULL);

xTaskCreate(stm_timeout_task,
            "stm_timeout_task",
            4096,
            NULL,
            4,
            NULL);
while (1)
{
    vTaskDelay(portMAX_DELAY);
}
}


/*
void app_main(void)
{
    uart_init_all();
    rs485_gpio_init();

    rs4852_rx_mode();

    uint8_t rx[64];

    uint8_t buf[64];

while (1)
{
    int len = uart_read_bytes(UART2_PORT,
                              buf,
                              sizeof(buf),
                              pdMS_TO_TICKS(1000));
        printf("uart_read_bytes() = %d\n", len);
    if (len > 0)
    {
        printf("Received %d bytes: ", len);

        for (int i = 0; i < len; i++)
            printf("%02X ", buf[i]);

        printf("\n");
    }
}
}
*/










