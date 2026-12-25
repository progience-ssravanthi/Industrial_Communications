#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <termios.h>
#include <errno.h>
#include <time.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <poll.h>
#include <linux/gpio.h>
#include <stdlib.h>

/*
 * ============================================================
 * Raspberry Pi 5 RS485 Ring Network
 * ============================================================
 *
 * FORWARD ROUTE
 *
 *     RPi (/dev/serial0)
 *          |
 *          v
 *      ESP32-S3
 *          |
 *          v
 *        STM32
 *
 *
 * REVERSE ROUTE
 *
 *     RPi (/dev/ttyAMA2)
 *          |
 *          v
 *      RS485 direct
 *          |
 *          v
 *      STM32 UART5
 *
 *
 * Forward route is used while ESP32-S3 is online.
 *
 * When ESP32-S3 is not reachable:
 *
 *     FORWARD -> REVERSE
 *
 * Reverse route directly checks STM32 and sends DATA.
 *
 * While on reverse route, the RPi periodically checks the
 * forward ESP32-S3 path. When ESP32-S3 becomes reachable:
 *
 *     REVERSE -> FORWARD
 *
 *
 * Packet format:
 *
 *     [TYPE][SRC][DEST][LENGTH][PAYLOAD...]
 *
 * STATUS REQUEST:
 *
 *     03 00 02 00
 *
 * STATUS RESPONSE:
 *
 *     04 02 00 01 01
 *
 * DATA:
 *
 *     01 00 02 09
 *     48 45 4C 4C 4F 20 53 54 4D
 *     "HELLO STM"
 *
 * Reverse RS485 direction:
 *
 *     TX = DE=1 RE=1
 *     RX = DE=0 RE=0
 * ============================================================
 */


/* ============================================================
 * UART DEVICES
 * ============================================================ */

#define UART_DEVICE          "/dev/serial0"
#define UART_REVERSE         "/dev/ttyAMA2"

#define GPIO_CHIP            "/dev/gpiochip0"


/* ============================================================
 * REVERSE RS485 GPIO
 * ============================================================ */

#define RS485_DE_GPIO        17
#define RS485_RE_GPIO        27


/* ============================================================
 * UART CONFIGURATION
 * ============================================================ */

#define BAUDRATE             B115200


/* ============================================================
 * PACKET TYPES
 * ============================================================ */

#define PKT_DATA             1
#define PKT_ACK              2
#define PKT_STATUS_REQ       3
#define PKT_STATUS_RESP      4


/* ============================================================
 * DEVICE IDs
 * ============================================================ */

#define DEV_RPI              0x00
#define DEV_ESP32S3          0x01
#define DEV_STM32            0x02


/* ============================================================
 * PACKET INDEX
 * ============================================================ */

#define IDX_TYPE             0
#define IDX_SRC              1
#define IDX_DEST             2
#define IDX_LENGTH           3
#define IDX_PAYLOAD          4

#define HEADER_SIZE          4
#define MAX_PAYLOAD_SIZE     64


/* ============================================================
 * TIMING
 * ============================================================ */

#define RESPONSE_TIMEOUT_MS      1000

/*
 * Delay between a successful reverse STATUS response and
 * reverse DATA transmission.
 */
#define STATUS_TO_DATA_DELAY_MS  20

/*
 * Delay between complete route cycles.
 */
#define LOOP_DELAY_MS            1000

/*
 * Reverse RS485 direction settling.
 */
#define RS485_DIR_SETTLE_US      1000

/*
 * Guard after tcdrain() before switching TX -> RX.
 */
#define TX_TO_RX_GUARD_US        1000

// Temp storage defines

#define BUFFER_DURATION_SEC       120
#define BUFFER_INTERVAL_SEC       2
#define INITIAL_BUFFER_CAPACITY   60

/* ============================================================
 * GPIO GLOBALS
 * ============================================================ */

static int gpio_chip_fd = -1;
static int gpio_line_fd = -1;

// Temp storage var
static uint32_t esp_data_counter = 0;
static uint32_t stm_data_counter = 0;

/* ============================================================
 * APPLICATION STATE
 * ============================================================ */

typedef enum
{
    ROUTE_FORWARD = 0,
    ROUTE_REVERSE
} route_mode_t;


typedef struct
{
    bool online;
    time_t last_seen;
} device_status_t;


static device_status_t esp32 =
{
    false,
    0
};


static device_status_t stm32 =
{
    false,
    0
};

/* ============================================================
 * PACKET STRUCTURE
 * ============================================================ */

typedef struct
{
    uint8_t type;
    uint8_t src;
    uint8_t dest;
    uint8_t length;
    uint8_t payload[MAX_PAYLOAD_SIZE];

} packet_t;

/* ============================================================
 * TEMPORARY RING BUFFER STRUCTURES
 * ============================================================ */

typedef struct
{
    packet_t packet;
    time_t timestamp;
    bool valid;
} buffered_packet_t;


typedef struct
{
    buffered_packet_t *queue;

    size_t capacity;
    size_t head;
    size_t tail;
    size_t count;

    time_t failure_start;
    time_t last_store;

    bool active;

} temporary_buffer_t;
/*----------------------------------------------------*/

/* ============================================================
 * DEVICE TEMPORARY RING BUFFERS
 * ============================================================ */

static temporary_buffer_t esp_buffer = {0};
static temporary_buffer_t stm_buffer = {0};
/*------------------------------------------------------------------*/


static route_mode_t current_route = ROUTE_FORWARD;

static volatile sig_atomic_t stop_requested = 0;




/* ============================================================
 * FUNCTION PROTOTYPES
 * ============================================================ */

/* GPIO */
static int  rs485_gpio_init(void);
static void rs485_tx_mode(void);
static void rs485_rx_mode(void);
static void rs485_gpio_cleanup(void);

/* UART */
static int uart_init(void);
static int uart_init_reverse(void);

/* Forward */
static int  read_exact(int fd,
                       uint8_t *buffer,
                       size_t size,
                       int timeout_ms);

static int  receive_packet(int fd,
                           packet_t *pkt);

static void send_status_request(int fd,
                                uint8_t destination);

static void update_status(packet_t *pkt);
static void print_status_table(void);
static void monitor_esp(int fd);
static void monitor_stm(int fd);
static void monitor_devices(int fd);

static void send_data_packet(int fd,
                             uint8_t destination,
                             const char *message);

static void monitor_data(int fd);

/* Reverse */
static void print_bytes(const char *label,
                        const uint8_t *data,
                        size_t len);

static int forward_send_packet(int fd,
                               const uint8_t *packet,
                               size_t length);
static void build_data_packet(packet_t *pkt,
                              uint8_t destination,
                              const char *message);

static int64_t monotonic_ms(void);

static void reverse_flush_rx(int fd);

static int reverse_write_all(int fd,
                            const uint8_t *data,
                            size_t length);

static int reverse_wait_for_rx_until(int fd,
                                    int64_t deadline_ms);

static int reverse_receive_status_response(
                        int fd,
                        uint8_t *response,
                        int timeout_ms);

static int reverse_send_packet(
                        int fd,
                        const uint8_t *packet,
                        size_t length);

static int reverse_status_check(int fd);

static int reverse_send_data(int fd);

static void reverse_route_step(int fd_forward,
                               int fd_reverse);

static void cleanup(int fd_forward,
                    int fd_reverse);

static void signal_handler(int sig);

static bool buffer_allocate(temporary_buffer_t *buffer,
                            size_t capacity);
static void buffer_clear(temporary_buffer_t *buffer);

/*------------------TEMP RING BUFFER -----------------------*/

static bool buffer_allocate(temporary_buffer_t *buffer,
                            size_t capacity)
{
    if (buffer == NULL || capacity == 0)
        return false;

    buffer->queue =
        calloc(capacity, sizeof(buffered_packet_t));

    if (buffer->queue == NULL)
    {
        perror("calloc ring buffer");
        return false;
    }

    buffer->capacity = capacity;
    buffer->head = 0;
    buffer->tail = 0;
    buffer->count = 0;

    buffer->failure_start = 0;
    buffer->last_store = 0;

    buffer->active = false;

    return true;
}


static bool buffer_grow(temporary_buffer_t *buffer)
{
    if (buffer == NULL || buffer->queue == NULL || buffer->capacity == 0)
        return false;

    size_t new_capacity = buffer->capacity * 2;
    if (new_capacity < buffer->capacity)
        return false;

    buffered_packet_t *new_queue =
        calloc(new_capacity, sizeof(buffered_packet_t));

    if (new_queue == NULL)
    {
        perror("calloc ring buffer grow");
        return false;
    }

    for (size_t i = 0; i < buffer->count; i++)
    {
        size_t old_index = (buffer->head + i) % buffer->capacity;
        new_queue[i] = buffer->queue[old_index];
    }

    free(buffer->queue);
    buffer->queue = new_queue;
    buffer->capacity = new_capacity;
    buffer->head = 0;
    buffer->tail = buffer->count;

    printf("RING BUFFER GROW\n");
    printf("New Capacity : %zu\n", buffer->capacity);
    return true;
}

static void buffer_clear(temporary_buffer_t *buffer)
{
    if (buffer == NULL)
        return;

    if (buffer->queue != NULL && buffer->capacity > 0)
    {
        memset(buffer->queue,
               0,
               buffer->capacity * sizeof(buffered_packet_t));
    }

    buffer->head = 0;
    buffer->tail = 0;
    buffer->count = 0;
}


static void buffer_start(temporary_buffer_t *buffer)
{
    if (buffer == NULL)
        return;

    /*
     * Start a completely new temporary buffering window.
     */
    buffer_clear(buffer);

    buffer->failure_start = time(NULL);
    buffer->last_store = 0;
    buffer->active = true;

    printf("\n");
    printf("=============================================\n");
    printf("       RING BUFFER START\n");
    printf("=============================================\n");
    printf("Duration : %d seconds\n", BUFFER_DURATION_SEC);
    printf("Interval : %d seconds\n", BUFFER_INTERVAL_SEC);
    printf("Capacity : %zu\n", buffer->capacity);
}

/* ============================================================
 * STORE PACKET INTO TEMPORARY RING BUFFER
 * ============================================================ */

static void buffer_store(temporary_buffer_t *buffer,
                          const packet_t *packet,
                          const char *device_name)
{
    if (buffer == NULL || packet == NULL)
        return;

    time_t now = time(NULL);

    if (!buffer->active ||
        difftime(now, buffer->failure_start) >= BUFFER_DURATION_SEC)
    {
        buffer_start(buffer);
    }

    /* Dynamic FIFO: never overwrite the oldest packet. */
    if (buffer->count == buffer->capacity)
    {
        if (!buffer_grow(buffer))
        {
            printf("RING BUFFER STORE FAILED : dynamic grow failed\n");
            return;
        }
    }

    buffered_packet_t *entry = &buffer->queue[buffer->tail];

    /* Clear the exact slot before writing new data. */
    memset(entry, 0, sizeof(*entry));
    memcpy(&entry->packet, packet, sizeof(packet_t));
    entry->timestamp = now;
    entry->valid = true;

    printf("\n---------------------------------------------\n");
    printf("RING BUFFER STORE\n");
    printf("---------------------------------------------\n");
    printf("Device : %s\n", device_name);
    printf("Index  : %zu\n", buffer->tail);
    if (packet->length > 0)
        printf("Data   : %.*s\n", packet->length, packet->payload);

    buffer->tail = (buffer->tail + 1) % buffer->capacity;
    buffer->count++;
    buffer->last_store = now;

    printf("Count  : %zu/%zu\n", buffer->count, buffer->capacity);
}


/* ============================================================
 * STORE DATA EVERY 2 SECONDS
 * ============================================================ */

static void buffer_store_if_due(temporary_buffer_t *buffer,
                                const packet_t *packet,
                                const char *device_name)
{
    if (buffer == NULL || packet == NULL)
        return;

    time_t now = time(NULL);

    /*
     * Start buffering if it has not started yet.
     */
    if (!buffer->active)
    {
        buffer_start(buffer);
        buffer_store(buffer, packet, device_name);
        return;
    }

    /*
     * If the 2-minute buffering window expired,
     * start a completely new window.
     */
    if (difftime(now, buffer->failure_start) >= BUFFER_DURATION_SEC)
    {
        buffer_start(buffer);
        buffer_store(buffer, packet, device_name);
        return;
    }

    /*
     * Store only once every 2 seconds.
     */
    if (difftime(now, buffer->last_store) >= BUFFER_INTERVAL_SEC)
    {
        buffer_store(buffer, packet, device_name);
    }
}

/* ============================================================
 * REPLAY TEMPORARY RING BUFFER
 * ============================================================ */

static bool buffer_replay(temporary_buffer_t *buffer,
                          const char *device_name,
                          bool reverse_route,
                          int fd_forward,
                          int fd_reverse)
{
    if (buffer == NULL)
        return false;
    if (buffer->count == 0)
        return true;

    printf("\n=============================================\n");
    printf("       RING BUFFER REPLAY\n");
    printf("=============================================\n");
    printf("Device : %s\n", device_name);
    printf("Count  : %zu\n", buffer->count);

    while (buffer->count > 0)
    {
        buffered_packet_t *entry = &buffer->queue[buffer->head];

        if (!entry->valid)
        {
            memset(entry, 0, sizeof(*entry));
            buffer->head = (buffer->head + 1) % buffer->capacity;
            buffer->count--;
            continue;
        }

        printf("\n---------------------------------------------\n");
        printf("RING BUFFER DATA SEND\n");
        printf("---------------------------------------------\n");
        printf("Route  : %s\n", reverse_route ? "REVERSE" : "FORWARD");
        printf("Device : %s\n", device_name);
        printf("Index  : %zu\n", buffer->head);
        printf("Data   : %.*s\n", entry->packet.length, entry->packet.payload);

        uint8_t tx[HEADER_SIZE + MAX_PAYLOAD_SIZE];
        size_t total = HEADER_SIZE + entry->packet.length;
        tx[IDX_TYPE] = entry->packet.type;
        tx[IDX_SRC] = entry->packet.src;
        tx[IDX_DEST] = entry->packet.dest;
        tx[IDX_LENGTH] = entry->packet.length;
        if (entry->packet.length > 0)
            memcpy(&tx[IDX_PAYLOAD], entry->packet.payload, entry->packet.length);

        print_bytes("RAW TX : ", tx, total);
        printf("TX LENGTH : %zu\n", total);

        int result = -1;
        if (reverse_route)
        {
            if (fd_reverse >= 0)
                result = reverse_send_packet(fd_reverse, tx, total);
        }
        else
        {
            if (fd_forward >= 0)
                result = forward_send_packet(fd_forward, tx, total);
        }

        if (result < 0)
        {
            printf("RING BUFFER DATA SEND FAILED\n");
            printf("Stored packet retained for retry.\n");
            return false;
        }

        memset(entry, 0, sizeof(*entry));
        buffer->head = (buffer->head + 1) % buffer->capacity;
        buffer->count--;

        printf("RING BUFFER DATA SEND SUCCESS\n");
        printf("Remaining : %zu\n", buffer->count);
    }

    buffer->active = false;
    buffer->failure_start = 0;
    buffer->last_store = 0;

    printf("\n=============================================\n");
    printf("       RING BUFFER REPLAY COMPLETE\n");
    printf("       ALL STORED %s DATA SENT\n", device_name);
    printf("=============================================\n");
    return true;
}


/* ============================================================
 * CHECK RING BUFFER STATUS
 * ============================================================ */

static bool buffer_is_active(temporary_buffer_t *buffer)
{
    if (buffer == NULL)
        return false;

    if (!buffer->active)
        return false;

    if (buffer->count == 0)
        return false;

    return true;
}

/*-----------------------------------------------------------*/

/* ============================================================
 * SIGNAL HANDLER
 * ============================================================ */

static void signal_handler(int sig)
{
    (void)sig;
    stop_requested = 1;
}


/* ============================================================
 * REVERSE GPIO INITIALIZATION
 * ============================================================ */

static int rs485_gpio_init(void)
{
    struct gpio_v2_line_request req;

    gpio_chip_fd = open(GPIO_CHIP, O_RDONLY | O_CLOEXEC);

    if (gpio_chip_fd < 0)
    {
        perror("open gpiochip");
        return -1;
    }

    memset(&req, 0, sizeof(req));

    /*
     * line 0 = GPIO17 = DE
     * line 1 = GPIO27 = RE
     */
    req.offsets[0] = RS485_DE_GPIO;
    req.offsets[1] = RS485_RE_GPIO;

    req.num_lines = 2;

    req.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;

    snprintf(req.consumer,
             sizeof(req.consumer),
             "rs485_reverse");

    if (ioctl(gpio_chip_fd,
              GPIO_V2_GET_LINE_IOCTL,
              &req) < 0)
    {
        perror("GPIO_V2_GET_LINE_IOCTL");

        close(gpio_chip_fd);
        gpio_chip_fd = -1;

        return -1;
    }

    gpio_line_fd = req.fd;

    /*
     * Always start the reverse transceiver in RX.
     */
    rs485_rx_mode();

    return 0;
}


/* ============================================================
 * REVERSE RS485 TX MODE
 *
 * DE = 1
 * RE = 1
 * ============================================================ */

static void rs485_tx_mode(void)
{
    struct gpio_v2_line_values values;

    printf("GPIO -> TX (DE=1 RE=1)\n");
    fflush(stdout);

    memset(&values, 0, sizeof(values));

    values.mask = 0x03;
    values.bits = 0x03;

    if (ioctl(gpio_line_fd,
              GPIO_V2_LINE_SET_VALUES_IOCTL,
              &values) < 0)
    {
        perror("GPIO TX mode");
    }
}


/* ============================================================
 * REVERSE RS485 RX MODE
 *
 * DE = 0
 * RE = 0
 * ============================================================ */

static void rs485_rx_mode(void)
{
    struct gpio_v2_line_values values;

    printf("GPIO -> RX (DE=0 RE=0)\n");
    fflush(stdout);

    memset(&values, 0, sizeof(values));

    values.mask = 0x03;
    values.bits = 0x00;

    if (ioctl(gpio_line_fd,
              GPIO_V2_LINE_SET_VALUES_IOCTL,
              &values) < 0)
    {
        perror("GPIO RX mode");
    }
}


/* ============================================================
 * GPIO CLEANUP
 * ============================================================ */

static void rs485_gpio_cleanup(void)
{
    if (gpio_line_fd >= 0)
    {
        /*
         * Leave transceiver in RX before releasing GPIOs.
         */
        rs485_rx_mode();

        close(gpio_line_fd);
        gpio_line_fd = -1;
    }

    if (gpio_chip_fd >= 0)
    {
        close(gpio_chip_fd);
        gpio_chip_fd = -1;
    }
}


/* ============================================================
 * FORWARD UART INITIALIZATION
 * ============================================================ */

static int uart_init(void)
{
    int fd;
    struct termios tty;

    fd = open(UART_DEVICE,
              O_RDWR | O_NOCTTY | O_CLOEXEC);

    if (fd < 0)
    {
        perror("open forward UART");
        return -1;
    }

    if (tcgetattr(fd, &tty) != 0)
    {
        perror("tcgetattr forward");

        close(fd);
        return -1;
    }

    cfmakeraw(&tty);

    cfsetispeed(&tty, BAUDRATE);
    cfsetospeed(&tty, BAUDRATE);

    /*
     * 8N1.
     */
    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;

    /*
     * No hardware flow control.
     */
    tty.c_cflag &= ~CRTSCTS;

    tty.c_cflag |= CREAD;
    tty.c_cflag |= CLOCAL;

    tty.c_iflag = 0;
    tty.c_oflag = 0;
    tty.c_lflag = 0;

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if (tcsetattr(fd, TCSANOW, &tty) != 0)
    {
        perror("tcsetattr forward");

        close(fd);
        return -1;
    }

    tcflush(fd, TCIOFLUSH);

    printf("Forward UART initialized (%s)\n",
           UART_DEVICE);

    return fd;
}


/* ============================================================
 * REVERSE UART INITIALIZATION
 * ============================================================ */

static int uart_init_reverse(void)
{
    int fd;
    struct termios tty;

    fd = open(UART_REVERSE,
              O_RDWR | O_NOCTTY | O_CLOEXEC);

    if (fd < 0)
    {
        perror("open reverse UART");
        return -1;
    }

    if (tcgetattr(fd, &tty) != 0)
    {
        perror("tcgetattr reverse");

        close(fd);
        return -1;
    }

    cfmakeraw(&tty);

    cfsetispeed(&tty, BAUDRATE);
    cfsetospeed(&tty, BAUDRATE);

    /*
     * 8N1.
     */
    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;

    /*
     * No hardware flow control.
     */
    tty.c_cflag &= ~CRTSCTS;

    tty.c_cflag |= CREAD;
    tty.c_cflag |= CLOCAL;

    tty.c_iflag = 0;
    tty.c_oflag = 0;
    tty.c_lflag = 0;

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if (tcsetattr(fd, TCSANOW, &tty) != 0)
    {
        perror("tcsetattr reverse");

        close(fd);
        return -1;
    }

    tcflush(fd, TCIOFLUSH);

    printf("Reverse UART initialized (%s)\n",
           UART_REVERSE);

    return fd;
}


/* ============================================================
 * FORWARD RECEIVE EXACT BYTES
 *
 * This is retained for the existing forward-route protocol.
 * ============================================================ */

static int read_exact(int fd,
                      uint8_t *buffer,
                      size_t size,
                      int timeout_ms)
{
    size_t received = 0;

    while (received < size && !stop_requested)
    {
        fd_set rfds;
        struct timeval tv;

        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);

        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;

        int ret = select(fd + 1,
                         &rfds,
                         NULL,
                         NULL,
                         &tv);

        if (ret == 0)
        {
            printf("Timeout waiting for %zu bytes\n",
                   size - received);
            return -1;
        }

        if (ret < 0)
        {
            if (errno == EINTR)
                continue;

            perror("select");
            return -1;
        }

        ssize_t n = read(fd,
                         buffer + received,
                         size - received);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            perror("read");
            return -1;
        }

        if (n == 0)
            continue;

        received += (size_t)n;
    }

    return (received == size) ? (int)received : -1;
}


/* ============================================================
 * FORWARD PACKET RECEIVE
 * ============================================================ */

static int receive_packet(int fd,
                          packet_t *pkt)
{
    uint8_t header[HEADER_SIZE];

    memset(pkt, 0, sizeof(*pkt));

    printf("\nWaiting for HEADER...\n");

    if (read_exact(fd,
                   header,
                   HEADER_SIZE,
                   RESPONSE_TIMEOUT_MS) != HEADER_SIZE)
    {
        return -1;
    }

    printf("HEADER RECEIVED : ");

    for (int i = 0; i < HEADER_SIZE; i++)
        printf("%02X ", header[i]);

    printf("\n");

    pkt->type   = header[IDX_TYPE];
    pkt->src    = header[IDX_SRC];
    pkt->dest   = header[IDX_DEST];
    pkt->length = header[IDX_LENGTH];

    if (pkt->length > MAX_PAYLOAD_SIZE)
    {
        printf("Invalid Payload Length: %u\n",
               pkt->length);
        return -1;
    }

    if (pkt->length > 0)
    {
        if (read_exact(fd,
                       pkt->payload,
                       pkt->length,
                       RESPONSE_TIMEOUT_MS) != pkt->length)
        {
            return -1;
        }
    }

    printf("\n===== RX Packet =====\n");
    printf("TYPE : %u\n", pkt->type);
    printf("SRC  : %u\n", pkt->src);
    printf("DEST : %u\n", pkt->dest);
    printf("LEN  : %u\n", pkt->length);

    if (pkt->length > 0)
    {
        printf("DATA : ");

        for (int i = 0; i < pkt->length; i++)
            printf("%02X ", pkt->payload[i]);

        printf("\n");
    }

    return 0;
}


/* ============================================================
 * FORWARD STATUS REQUEST
 *
 * Hardware on /dev/serial0 does not use the reverse manual
 * DE/RE GPIO sequence.
 * ============================================================ */

static void send_status_request(int fd,
                                uint8_t destination)
{
    uint8_t tx[HEADER_SIZE];

    tx[IDX_TYPE]   = PKT_STATUS_REQ;
    tx[IDX_SRC]    = DEV_RPI;
    tx[IDX_DEST]   = destination;
    tx[IDX_LENGTH] = 0;

    printf("\nTX RAW : ");

    for (int i = 0; i < HEADER_SIZE; i++)
        printf("%02X ", tx[i]);

    printf("\n");

    int ret = write(fd,
                    tx,
                    HEADER_SIZE);

    if (ret != HEADER_SIZE)
    {
        perror("forward status write");
        return;
    }

    tcdrain(fd);

    printf("\n---------------------------------\n");
    printf("STATUS REQUEST\n");
    printf("---------------------------------\n");
    printf("SRC  : %d\n", DEV_RPI);
    printf("DEST : %d\n", destination);
}


/* ============================================================
 * STATUS UPDATE
 * ============================================================ */

static void update_status(packet_t *pkt)
{
    if (pkt->type != PKT_STATUS_RESP)
        return;

    if (pkt->length != 1)
        return;

    if (pkt->payload[0] != 1)
        return;

    if (pkt->src == DEV_ESP32S3)
    {
        esp32.online = true;
        esp32.last_seen = time(NULL);
    }
    else if (pkt->src == DEV_STM32)
    {
        stm32.online = true;
        stm32.last_seen = time(NULL);
    }
}


/* ============================================================
 * STATUS TABLE
 * ============================================================ */

static void print_status_table(void)
{
    printf("\n");
    printf("=====================================================\n");
    printf("               NETWORK STATUS\n");
    printf("=====================================================\n");

    printf("+------------+-----------+\n");
    printf("| Device     | Status    |\n");
    printf("+------------+-----------+\n");

    printf("| ESP32-S3   | %-9s |\n",
           esp32.online ? "ONLINE" : "OFFLINE");

    printf("| STM32      | %-9s |\n",
           stm32.online ? "ONLINE" : "OFFLINE");

    printf("+------------+-----------+\n");

    printf("\n");

    if (esp32.online)
        printf("ESP Last Seen : %s",
               ctime(&esp32.last_seen));

    if (stm32.online)
        printf("STM Last Seen : %s",
               ctime(&stm32.last_seen));

    printf("\nCurrent Route : %s\n",
           (current_route == ROUTE_FORWARD) ?
           "FORWARD" : "REVERSE");

    fflush(stdout);
}


/* ============================================================
 * MONITOR ESP32-S3 THROUGH FORWARD ROUTE
 * ============================================================ */

static void monitor_esp(int fd)
{
    packet_t pkt;

    esp32.online = false;

    /*
     * Clear stale bytes before this STATUS transaction.
     */
    tcflush(fd, TCIFLUSH);

    send_status_request(fd,
                        DEV_ESP32S3);

    if (receive_packet(fd, &pkt) < 0)
    {
        printf("ESP Timeout\n");
        return;
    }

    if (pkt.type != PKT_STATUS_RESP)
    {
        printf("Invalid ESP Packet\n");
        return;
    }

    if (pkt.src != DEV_ESP32S3)
    {
        printf("Unexpected ESP Source\n");
        return;
    }

    if (pkt.dest != DEV_RPI)
    {
        printf("ESP Packet not for RPi\n");
        return;
    }

    esp32.online = true;

    update_status(&pkt);
}


/* ============================================================
 * MONITOR STM32 THROUGH FORWARD ROUTE
 * ============================================================ */

static void monitor_stm(int fd)
{
    packet_t pkt;

    stm32.online = false;

    tcflush(fd, TCIFLUSH);

    send_status_request(fd,
                        DEV_STM32);

    if (receive_packet(fd, &pkt) < 0)
    {
        stm32.online = false;

        printf("STM Timeout\n");
        return;
    }

    if (pkt.type != PKT_STATUS_RESP)
    {
        printf("Invalid STM Packet\n");
        return;
    }

    if (pkt.src != DEV_STM32)
    {
        printf("Unexpected STM Source\n");
        return;
    }

    if (pkt.dest != DEV_RPI)
    {
        printf("STM Packet not for RPi\n");
        return;
    }

    stm32.online = true;

    update_status(&pkt);
}


/* ============================================================
 * MONITOR BOTH FORWARD DEVICES
 * ============================================================ */

static void monitor_devices(int fd)
{
    monitor_esp(fd);

    usleep(50000);

    /*
     * Only use the forward STM status request if ESP is
     * actually available. If the gateway is down, this
     * transaction is not useful.
     */
    if (esp32.online)
    {
        monitor_stm(fd);
    }
    else
    {
        stm32.online = false;

        printf("ESP32-S3 is offline - forward STM status skipped\n");
    }

    print_status_table();
}


/* ============================================================
 * FORWARD DATA
 * ============================================================ */

static int forward_send_packet(int fd,
                               const uint8_t *packet,
                               size_t length)
{
    if (fd < 0 || packet == NULL || length == 0)
        return -1;

    ssize_t written = write(fd, packet, length);
    if (written != (ssize_t)length)
    {
        if (written < 0)
            perror("forward data write");
        else
            printf("forward write partial: %zd/%zu\n", written, length);
        return -1;
    }

    if (tcdrain(fd) != 0)
    {
        perror("forward tcdrain");
        return -1;
    }

    printf("UART TX physically complete\n");
    return 0;
}

static void build_data_packet(packet_t *pkt,
                              uint8_t destination,
                              const char *message)
{
    if (pkt == NULL || message == NULL)
        return;

    memset(pkt, 0, sizeof(*pkt));
    pkt->type = PKT_DATA;
    pkt->src = DEV_RPI;
    pkt->dest = destination;

    size_t len = strlen(message);
    if (len > MAX_PAYLOAD_SIZE)
        len = MAX_PAYLOAD_SIZE;

    pkt->length = (uint8_t)len;
    memcpy(pkt->payload, message, len);
}

static void send_data_packet(int fd,
                             uint8_t destination,
                             const char *message)
{
    packet_t pkt;
    build_data_packet(&pkt, destination, message);

    uint8_t tx[HEADER_SIZE + MAX_PAYLOAD_SIZE];
    size_t total = HEADER_SIZE + pkt.length;
    tx[IDX_TYPE] = pkt.type;
    tx[IDX_SRC] = pkt.src;
    tx[IDX_DEST] = pkt.dest;
    tx[IDX_LENGTH] = pkt.length;
    memcpy(&tx[IDX_PAYLOAD], pkt.payload, pkt.length);

    print_bytes("TX RAW : ", tx, total);
    if (forward_send_packet(fd, tx, total) < 0)
        return;

    printf("\n---------------------------------\n");
    printf("DATA PACKET SENT\n");
    printf("---------------------------------\n");
    printf("SRC  : %d\n", DEV_RPI);
    printf("DEST : %d\n", destination);
    printf("DATA : %.*s\n", pkt.length, pkt.payload);
}



/* ============================================================
 * FORWARD DATA TEST
 * ============================================================ */

static void monitor_data(int fd)
{
    char esp_message[32];
    char stm_message[32];

    /* Always generate NEW live data after any buffered data. */
    snprintf(esp_message, sizeof(esp_message),
             "HELLO ESP%u", ++esp_data_counter);

    send_data_packet(fd,
                     DEV_ESP32S3,
                     esp_message);

    usleep(500000);

    snprintf(stm_message, sizeof(stm_message),
             "HELLO STM%u", ++stm_data_counter);

    send_data_packet(fd,
                     DEV_STM32,
                     stm_message);
}


/* ============================================================
 * REVERSE TIME
 * ============================================================ */

static int64_t monotonic_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;

    return ((int64_t)ts.tv_sec * 1000LL) +
           ((int64_t)ts.tv_nsec / 1000000LL);
}


/* ============================================================
 * REVERSE BYTE PRINT
 * ============================================================ */

static void print_bytes(const char *label,
                        const uint8_t *data,
                        size_t len)
{
    printf("%s", label);

    for (size_t i = 0; i < len; i++)
        printf("%02X ", data[i]);

    printf("\n");
    fflush(stdout);
}


/* ============================================================
 * REVERSE RX FLUSH
 * ============================================================ */

static void reverse_flush_rx(int fd)
{
    if (tcflush(fd, TCIFLUSH) != 0)
    {
        perror("reverse tcflush");
    }
}


/* ============================================================
 * REVERSE WAIT FOR RX
 *
 * Total timeout is controlled by deadline_ms.
 * ============================================================ */

static int reverse_wait_for_rx_until(int fd,
                                     int64_t deadline_ms)
{
    while (!stop_requested)
    {
        int64_t now = monotonic_ms();
        int64_t remaining = deadline_ms - now;

        if (remaining <= 0)
            return 0;

        if (remaining > 1000)
            remaining = 1000;

        struct pollfd pfd;

        memset(&pfd, 0, sizeof(pfd));

        pfd.fd = fd;
        pfd.events = POLLIN;

        int ret = poll(&pfd,
                       1,
                       (int)remaining);

        if (ret < 0)
        {
            if (errno == EINTR)
                continue;

            perror("reverse poll");
            return -1;
        }

        if (ret == 0)
            continue;

        if (pfd.revents & POLLIN)
            return 1;

        if (pfd.revents & (POLLERR |
                           POLLHUP |
                           POLLNVAL))
        {
            fprintf(stderr,
                    "Reverse UART poll error: revents=0x%X\n",
                    pfd.revents);

            return -1;
        }
    }

    return -2;
}


/* ============================================================
 * REVERSE WRITE ALL
 *
 * Handles partial write() results correctly.
 * ============================================================ */

static int reverse_write_all(int fd,
                             const uint8_t *data,
                             size_t length)
{
    size_t total = 0;

    while (total < length && !stop_requested)
    {
        ssize_t n = write(fd,
                          data + total,
                          length - total);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            perror("reverse write");
            return -1;
        }

        if (n == 0)
        {
            printf("reverse write() returned 0\n");
            return -1;
        }

        printf("write() returned %zd\n", n);

        total += (size_t)n;
    }

    return (total == length) ? 0 : -1;
}


/* ============================================================
 * REVERSE SEND PACKET
 *
 * This is the working standalone RS485 TX/RX sequence:
 *
 *      TX mode
 *      settle
 *      write all
 *      tcdrain
 *      guard
 *      RX mode
 *      settle
 *
 * The reverse route uses this function for BOTH STATUS and DATA.
 * ============================================================ */

static int reverse_send_packet(int fd,
                               const uint8_t *packet,
                               size_t length)
{
    /*
     * 1. TX mode.
     */
    rs485_tx_mode();

    /*
     * 2. Direction settling.
     */
    usleep(RS485_DIR_SETTLE_US);

    /*
     * 3. Write complete packet.
     */
    if (reverse_write_all(fd,
                          packet,
                          length) < 0)
    {
        printf("Reverse packet write FAILED\n");

        rs485_rx_mode();
        return -1;
    }

    /*
     * 4. Wait until UART physically shifts out all bytes.
     */
    if (tcdrain(fd) != 0)
    {
        perror("reverse tcdrain");

        rs485_rx_mode();
        return -1;
    }

    printf("UART TX physically complete\n");

    /*
     * 5. Small guard before direction change.
     */
    usleep(TX_TO_RX_GUARD_US);

    /*
     * 6. Return RS485 transceiver to RX.
     */
    rs485_rx_mode();

    /*
     * 7. Receiver settling.
     */
    usleep(RS485_DIR_SETTLE_US);

    return 0;
}


/* ============================================================
 * REVERSE STATUS RESPONSE
 *
 * Expected:
 *
 *      04 02 00 01 01
 *
 * Instead of assuming the first 5 bytes are the response,
 * scan the incoming stream for the exact valid response.
 *
 * This protects the ring application from intermittent garbage
 * bytes that were observed in the original reverse code.
 * ============================================================ */

static int reverse_receive_status_response(
                            int fd,
                            uint8_t *response,
                            int timeout_ms)
{
    static const uint8_t expected_response[5] =
    {
        PKT_STATUS_RESP,
        DEV_STM32,
        DEV_RPI,
        0x01,
        0x01
    };

    uint8_t window[5];
    size_t window_len = 0;

    int64_t deadline =
        monotonic_ms() + timeout_ms;

    while (!stop_requested)
    {
        int ret = reverse_wait_for_rx_until(
                        fd,
                        deadline);

        if (ret < 0)
            return ret;

        if (ret == 0)
            return -2;

        uint8_t byte;

        ssize_t n = read(fd,
                         &byte,
                         1);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            perror("reverse read");
            return -1;
        }

        if (n == 0)
            continue;

        /*
         * Build rolling 5-byte window.
         */
        if (window_len < sizeof(window))
        {
            window[window_len++] = byte;
        }
        else
        {
            memmove(window,
                    window + 1,
                    sizeof(window) - 1);

            window[sizeof(window) - 1] = byte;
        }

        /*
         * Compare when 5 bytes are available.
         */
        if (window_len == sizeof(window))
        {
            if (memcmp(window,
                       expected_response,
                       sizeof(expected_response)) == 0)
            {
                memcpy(response,
                       window,
                       sizeof(window));

                return 0;
            }

            /*
             * Diagnostic only.
             *
             * The invalid bytes are NOT treated as the STM
             * response. We continue listening.
             */
            print_bytes("IGNORED RX : ",
                        window,
                        sizeof(window));

            /*
             * Preserve the last 4 bytes for possible alignment
             * with the next valid response.
             */
            memmove(window,
                    window + 1,
                    sizeof(window) - 1);

            window_len = sizeof(window) - 1;
        }
    }

    return -2;
}


/* ============================================================
 * REVERSE STATUS CHECK
 *
 * Exactly ONE request is sent per call.
 *
 * RPi:
 *
 *      03 00 02 00
 *
 * STM32:
 *
 *      04 02 00 01 01
 * ============================================================ */

static int reverse_status_check(int fd)
{
    static const uint8_t status_request[HEADER_SIZE] =
    {
        PKT_STATUS_REQ,
        DEV_RPI,
        DEV_STM32,
        0x00
    };

    uint8_t response[5];

    printf("\n");
    printf("=============================================\n");
    printf("        REVERSE STATUS REQUEST\n");
    printf("=============================================\n");

    /*
     * Remove stale RX bytes from the previous reverse
     * transaction before creating the next request.
     */
    reverse_flush_rx(fd);

    print_bytes("STATUS TX : ",
                status_request,
                sizeof(status_request));

    /*
     * Send STATUS.
     */
    if (reverse_send_packet(fd,
                            status_request,
                            sizeof(status_request)) < 0)
    {
        printf("STATUS TX FAILED\n");

        stm32.online = false;
        return -1;
    }

    printf("Waiting for STM32 status response...\n");

    /*
     * Wait for exact valid response.
     */
    int ret = reverse_receive_status_response(
                    fd,
                    response,
                    RESPONSE_TIMEOUT_MS);

    if (ret == -2)
    {
        printf("STATUS RX TIMEOUT\n");

        stm32.online = false;
        return -1;
    }

    if (ret < 0)
    {
        printf("STATUS RX ERROR\n");

        stm32.online = false;
        return -1;
    }

    print_bytes("STATUS RX : ",
                response,
                sizeof(response));

    /*
     * Final explicit validation.
     */
    if (response[IDX_TYPE] != PKT_STATUS_RESP ||
        response[IDX_SRC] != DEV_STM32 ||
        response[IDX_DEST] != DEV_RPI ||
        response[IDX_LENGTH] != 1 ||
        response[IDX_PAYLOAD] != 1)
    {
        printf("STM32 STATUS RESPONSE INVALID\n");

        stm32.online = false;
        return -1;
    }

    stm32.online = true;
    stm32.last_seen = time(NULL);

    printf("\n");
    printf("*********************************************\n");
    printf("       STM32 STATUS RESPONSE VALID\n");
    printf("       STM32 ONLINE THROUGH REVERSE\n");
    printf("*********************************************\n");

    return 0;
}


/* ============================================================
 * REVERSE DATA
 *
 *      01 00 02 09
 *      HELLO STM
 * ============================================================ */

static int reverse_send_data(int fd)
{
    char message[32];
    snprintf(message, sizeof(message), "HELLO STM%u", ++stm_data_counter);

    packet_t pkt;
    build_data_packet(&pkt, DEV_STM32, message);

    uint8_t tx[HEADER_SIZE + MAX_PAYLOAD_SIZE];
    size_t total = HEADER_SIZE + pkt.length;
    tx[IDX_TYPE] = pkt.type;
    tx[IDX_SRC] = pkt.src;
    tx[IDX_DEST] = pkt.dest;
    tx[IDX_LENGTH] = pkt.length;
    memcpy(&tx[IDX_PAYLOAD], pkt.payload, pkt.length);

    printf("\n=============================================\n");
    printf("           REVERSE DATA SEND\n");
    printf("=============================================\n");
    print_bytes("DATA TX : ", tx, total);
    printf("DATA ASCII  : %s\n", message);

    if (reverse_send_packet(fd, tx, total) < 0)
    {
        printf("DATA TX FAILED\n");
        return -1;
    }

    printf("DATA TRANSMISSION COMPLETE\n");
    printf("RPi -> STM32 UART5\n");
    return 0;
}



/* ============================================================
 * REVERSE ROUTE STEP
 *
 * Reverse mode sequence:
 *
 *      1. STATUS request to STM32
 *      2. Wait for valid STATUS response
 *      3. 20 ms application delay
 *      4. DATA to STM32
 *      5. Check ESP32-S3 through forward UART
 *      6. If ESP is back -> FORWARD
 *
 * Crucially:
 *
 *      There is NO STATUS retry here.
 *
 * This keeps one STATUS request per reverse transaction.
 * ============================================================ */

static void reverse_route_step(int fd_forward,
                               int fd_reverse)
{
    printf("\n#############################################\n");
    printf("             CURRENT ROUTE : REVERSE\n");
    printf("#############################################\n");

    if (reverse_status_check(fd_reverse) == 0)
    {
        /* Old STM32 data always goes first. */
        if (buffer_is_active(&stm_buffer))
        {
            if (!buffer_replay(&stm_buffer, "STM32", true, fd_forward, fd_reverse))
            {
                printf("STM32 ring buffer replay failed; live STM data held back.\n");
                goto check_esp;
            }
        }

        packet_t stm_packet;
        char message[32];
        snprintf(message, sizeof(message), "HELLO STM%u", ++stm_data_counter);
        build_data_packet(&stm_packet, DEV_STM32, message);

        usleep(STATUS_TO_DATA_DELAY_MS * 1000);

        uint8_t tx[HEADER_SIZE + MAX_PAYLOAD_SIZE];
        size_t total = HEADER_SIZE + stm_packet.length;
        tx[IDX_TYPE] = stm_packet.type;
        tx[IDX_SRC] = stm_packet.src;
        tx[IDX_DEST] = stm_packet.dest;
        tx[IDX_LENGTH] = stm_packet.length;
        memcpy(&tx[IDX_PAYLOAD], stm_packet.payload, stm_packet.length);

        print_bytes("DATA TX : ", tx, total);
        if (reverse_send_packet(fd_reverse, tx, total) < 0)
            printf("STM32 live DATA TX FAILED\n");
        else
            printf("DATA TRANSMISSION COMPLETE\n");
    }
    else
    {
        printf("\nSTM32 OFFLINE THROUGH REVERSE ROUTE\n");

        packet_t stm_packet;
        char message[32];
        snprintf(message, sizeof(message), "HELLO STM%u", ++stm_data_counter);
        build_data_packet(&stm_packet, DEV_STM32, message);
        buffer_store_if_due(&stm_buffer, &stm_packet, "STM32");
    }

check_esp:
    monitor_esp(fd_forward);

    if (esp32.online)
    {
        bool replay_ok = true;
        if (buffer_is_active(&esp_buffer))
            replay_ok = buffer_replay(&esp_buffer, "ESP32-S3", false, fd_forward, fd_reverse);

        if (replay_ok)
        {
            printf("\n=============================================\n");
            printf("          ESP32-S3 ONLINE AGAIN\n");
            printf("          SWITCHING TO FORWARD\n");
            printf("=============================================\n");
            current_route = ROUTE_FORWARD;
        }
        else
        {
            printf("ESP32-S3 is online, but buffered data replay failed. Staying REVERSE.\n");
            current_route = ROUTE_REVERSE;
        }
    }
    else
    {
        current_route = ROUTE_REVERSE;

        packet_t esp_packet;
        char message[32];
        snprintf(message, sizeof(message), "HELLO ESP%u", ++esp_data_counter);
        build_data_packet(&esp_packet, DEV_ESP32S3, message);
        buffer_store_if_due(&esp_buffer, &esp_packet, "ESP32-S3");
    }

    print_status_table();
}



/* ============================================================
 * CLEANUP
 * ============================================================ */

static void cleanup(int fd_forward,
                    int fd_reverse)
{
    /*
     * Close forward UART.
     */
    if (fd_forward >= 0)
    {
        tcflush(fd_forward, TCIOFLUSH);
        close(fd_forward);
    }

    /*
     * Reverse UART.
     */
    if (fd_reverse >= 0)
    {
        tcflush(fd_reverse, TCIOFLUSH);
        close(fd_reverse);
    }

    /*
     * Release dynamically allocated ring buffers.
     */
    free(esp_buffer.queue);
    esp_buffer.queue = NULL;
    esp_buffer.capacity = 0;

    free(stm_buffer.queue);
    stm_buffer.queue = NULL;
    stm_buffer.capacity = 0;

    /*
     * Release GPIO.
     */
    rs485_gpio_cleanup();
}


/* ============================================================
 * MAIN
 * ============================================================ */

int main(void)
{
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    int fd_forward = -1;
    int fd_reverse = -1;

    printf("\n");
    printf("=====================================================\n");
    printf("       RPI5 RS485 RING NETWORK STARTING\n");
    printf("=====================================================\n");

    printf("FORWARD UART    : %s\n",
           UART_DEVICE);

    printf("REVERSE UART    : %s\n",
           UART_REVERSE);

    printf("REVERSE DE      : GPIO %d\n",
           RS485_DE_GPIO);

    printf("REVERSE RE      : GPIO %d\n",
           RS485_RE_GPIO);

    printf("BAUDRATE        : 115200 8N1\n");

    printf("=====================================================\n");

    /*
     * --------------------------------------------------------
     * 1. Initialize forward UART
     * --------------------------------------------------------
     */
    fd_forward = uart_init();

    if (fd_forward < 0)
    {
        return 1;
    }

    /*
     * --------------------------------------------------------
     * 2. Initialize reverse UART
     * --------------------------------------------------------
     */
    fd_reverse = uart_init_reverse();

    if (fd_reverse < 0)
    {
        close(fd_forward);
        return 1;
    }

    /*
     * --------------------------------------------------------
     * 3. Initialize reverse RS485 GPIO
     * --------------------------------------------------------
     */
    if (rs485_gpio_init() < 0)
    {
        close(fd_forward);
        close(fd_reverse);
        return 1;
    }

    /*
     * --------------------------------------------------------
     * 4. Initial route
     * --------------------------------------------------------
     */
     if (!buffer_allocate(&esp_buffer,
                     INITIAL_BUFFER_CAPACITY))
{
    close(fd_forward);
    close(fd_reverse);
    rs485_gpio_cleanup();
    return 1;
}

if (!buffer_allocate(&stm_buffer,
                     INITIAL_BUFFER_CAPACITY))
{
    free(esp_buffer.queue);
    esp_buffer.queue = NULL;

    close(fd_forward);
    close(fd_reverse);
    rs485_gpio_cleanup();
    return 1;
}

    current_route = ROUTE_FORWARD;

    print_status_table();

    printf("\n");
    printf("Raspberry Pi Ring Network Monitor Started\n");

    /*
     * ========================================================
     * MAIN ROUTING LOOP
     * ========================================================
     */

    while (!stop_requested)
    {
        /*
         * ====================================================
         * FORWARD ROUTE
         * ====================================================
         */
        if (current_route == ROUTE_FORWARD)
        {
            printf("\n");
            printf("#############################################\n");
            printf("             CURRENT ROUTE : FORWARD\n");
            printf("#############################################\n");

            /*
             * Check devices through normal forward path.
             */
            monitor_devices(fd_forward);

            /*
             * If ESP32-S3 is lost, bypass it using the
             * working direct reverse path to STM32.
             */
            if (!esp32.online)
            {
                printf("\n");
                printf("=============================================\n");
                printf("            ESP32-S3 OFFLINE\n");
                printf("            SWITCHING TO REVERSE\n");
                printf("=============================================\n");

                current_route = ROUTE_REVERSE;

                /*
                 * Do not send forward DATA after declaring
                 * the gateway offline.
                 */
                sleep(1);

                continue;
            }

            /*
             * Buffered packets are always sent before new/live packets.
             */
            if (buffer_is_active(&esp_buffer))
            {
                if (!buffer_replay(&esp_buffer, "ESP32-S3", false, fd_forward, fd_reverse))
                {
                    printf("ESP32-S3 ring buffer replay failed; live ESP data held back.\n");
                    continue;
                }
            }

            if (buffer_is_active(&stm_buffer))
            {
                if (!buffer_replay(&stm_buffer, "STM32", false, fd_forward, fd_reverse))
                {
                    printf("STM32 ring buffer replay failed; live STM data held back.\n");
                    continue;
                }
            }

            /* Normal forward data path. */
            usleep(500000);
            monitor_data(fd_forward);
        }


        /*
         * ====================================================
         * REVERSE ROUTE
         * ====================================================
         */
        else
        {
            reverse_route_step(fd_forward,
                               fd_reverse);
        }


        /*
         * Small pause between route cycles.
         *
         * This is outside the STATUS transaction itself.
         */
        if (!stop_requested)
        {
            printf("\nNext route cycle in %d ms...\n",
                   LOOP_DELAY_MS);

            usleep(LOOP_DELAY_MS * 1000);
        }
    }

    printf("\n");
    printf("Stopping Raspberry Pi ring network...\n");

    cleanup(fd_forward,
            fd_reverse);

    printf("Ring network application stopped.\n");

    return 0;
}

