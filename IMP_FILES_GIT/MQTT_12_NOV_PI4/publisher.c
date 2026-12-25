/*
 * File        : publisher.c
 * Description : MQTT 3.1.1 sensor data publisher
 * Platform    : Raspberry Pi / Linux
 *
 * Functionality:
 *   1. Connect to the Mosquitto MQTT broker using TCP.
 *   2. Establish an MQTT session.
 *   3. Generate temperature and humidity readings.
 *   4. Publish sensor readings using MQTT QoS 0.
 *
 * MQTT packets are constructed manually without an MQTT client library.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MQTT_BROKER_IP          "192.168.168.216"
#define MQTT_BROKER_PORT        1883
#define MQTT_CLIENT_ID          "rpi5_c_publisher"
#define MQTT_TOPIC              "rpi5/sensor/data"
#define MQTT_KEEP_ALIVE_SECONDS 60
#define PUBLISH_INTERVAL_SECONDS 2
#define TEMPERATURE_MIN         18.0
#define TEMPERATURE_MAX         40.0
#define HUMIDITY_MIN            30.0
#define HUMIDITY_MAX            80.0

static volatile sig_atomic_t application_running = 1;
static void handle_signal(int signal_number)
{
    (void)signal_number;
    application_running = 0;
}
static int send_all(int socket_fd,const uint8_t *buffer,size_t buffer_length)
{
    size_t bytes_sent = 0;
    while (bytes_sent < buffer_length)
    {
        ssize_t result = send(socket_fd,buffer + bytes_sent,buffer_length - bytes_sent,MSG_NOSIGNAL);
        if (result < 0) 
        {
            if (errno == EINTR)
                continue;
            perror("TCP send failed");
            return -1;
        }
        if (result == 0)
            return -1;
        bytes_sent += (size_t)result;
    }
    return 0;
}

static int receive_all(int socket_fd,uint8_t *buffer,size_t buffer_length)
{
    size_t bytes_received = 0;
    while (bytes_received < buffer_length) 
    {
        ssize_t result = recv(socket_fd,buffer + bytes_received,buffer_length - bytes_received,0);
        if (result < 0) 
        {
            if (errno == EINTR)
                continue;
            perror("TCP receive failed");
            return -1;
        }
        if (result == 0) 
        {
            fprintf(stderr, "MQTT broker closed the connection.\n");
            return -1;
        }
        bytes_received += (size_t)result;
    }
    return 0;
}

static size_t encode_remaining_length(uint32_t value,uint8_t output[4])
{
    size_t index = 0;
    do {
        uint8_t encoded_byte = (uint8_t)(value % 128U);
        value /= 128U;
        if (value > 0)
            encoded_byte |= 0x80U;
        output[index++] = encoded_byte;
    } while (value > 0 && index < 4);
    return index;
}

static int append_mqtt_string(uint8_t *packet,size_t packet_capacity,size_t *position,const char *string)
{
    size_t string_length = strlen(string);
    if (string_length > 65535U)
        return -1;
    if (*position + 2U + string_length > packet_capacity)
        return -1;
    packet[(*position)++] = (uint8_t)(string_length >> 8);
    packet[(*position)++] = (uint8_t)string_length;
    memcpy(packet + *position, string, string_length);
    *position += string_length;
    return 0;
}

static int connect_to_mqtt_broker(int socket_fd)
{
    uint8_t variable_header[] = {
        0x00, 0x04,       /* Protocol name length */
        'M', 'Q', 'T', 'T',
        0x04,             /* MQTT protocol level 4 */
        0x02,             /* Clean Session */
        0x00, MQTT_KEEP_ALIVE_SECONDS
    };

    uint8_t packet[300];
    uint8_t remaining_length[4];
    uint8_t connack[4];
    size_t position = 0;
    memcpy(packet + position,variable_header,sizeof(variable_header));
    position += sizeof(variable_header);
    if (append_mqtt_string(packet,sizeof(packet),&position,MQTT_CLIENT_ID) < 0) {
        fprintf(stderr, "Failed to construct MQTT CONNECT packet.\n");
        return -1;
    }
    size_t encoded_length = encode_remaining_length((uint32_t)position,remaining_length);
    uint8_t connect_packet[350];
    size_t packet_length = 0;
    connect_packet[packet_length++] = 0x10;
    memcpy(connect_packet + packet_length,remaining_length,encoded_length);
    packet_length += encoded_length;
    memcpy(connect_packet + packet_length,packet,position);
    packet_length += position;
    printf("Sending MQTT CONNECT packet...\n");

    if (send_all(socket_fd,connect_packet,packet_length) < 0)
        return -1;

    /* MQTT CONNACK is a fixed four-byte packet. */
    if (receive_all(socket_fd, connack, sizeof(connack)) < 0)
        return -1;

    if (connack[0] != 0x20 ||
        connack[1] != 0x02 ||
        connack[3] != 0x00) {

        fprintf(stderr,"MQTT connection rejected. Return code: %u\n",connack[3]);
        return -1;
    }
    printf("MQTT connection established successfully.\n");
    return 0;
}

static int publish_sensor_data(int socket_fd,const char *topic,const char *payload)
{
    uint8_t packet[1100];
    uint8_t remaining_length[4];
    size_t position = 0;
    size_t topic_length = strlen(topic);
    size_t payload_length = strlen(payload);

    if (topic_length> 65535U || 2U + topic_length + payload_length > sizeof(packet)) 
    {
        fprintf(stderr, "MQTT PUBLISH packet is too large.\n");
        return -1;
    }

    /* MQTT topic name length. */
    packet[position++] = (uint8_t)(topic_length >> 8);
    packet[position++] = (uint8_t)topic_length;

    /* MQTT topic name. */
    memcpy(packet + position, topic, topic_length);
    position += topic_length;

    /* Application payload. */
    memcpy(packet + position, payload, payload_length);
    position += payload_length;

    size_t encoded_length = encode_remaining_length((uint32_t)position,remaining_length);
    uint8_t publish_packet[1150];
    size_t packet_length = 0;

    /* PUBLISH, DUP=0, QoS=0, RETAIN=0. */
    publish_packet[packet_length++] = 0x30;
    memcpy(publish_packet + packet_length,remaining_length,encoded_length);
    packet_length += encoded_length;
    memcpy(publish_packet + packet_length,packet,position);
    packet_length += position;

    return send_all(socket_fd,publish_packet,packet_length);
}

static void generate_sensor_readings(double *temperature,double *humidity)
{
    double random_value;
    random_value = (double)rand() / (double)RAND_MAX;
    *temperature = TEMPERATURE_MIN + random_value * (TEMPERATURE_MAX - TEMPERATURE_MIN);
    random_value = (double)rand() / (double)RAND_MAX;
    *humidity = HUMIDITY_MIN + random_value * (HUMIDITY_MAX - HUMIDITY_MIN);
}


static int establish_tcp_connection(void)
{
    int socket_fd;
    struct sockaddr_in broker_address;
    socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd < 0) 
    {
        perror("TCP socket creation failed");
        return -1;
    }

    memset(&broker_address, 0, sizeof(broker_address));
    broker_address.sin_family = AF_INET;
    broker_address.sin_port = htons(MQTT_BROKER_PORT);

    if (inet_pton(AF_INET,MQTT_BROKER_IP,&broker_address.sin_addr) != 1) 
    {
        fprintf(stderr, "Invalid MQTT broker IPv4 address.\n");
        close(socket_fd);
        return -1;
    }

    printf("Connecting to MQTT broker %s:%d...\n",MQTT_BROKER_IP,MQTT_BROKER_PORT);

    if (connect(socket_fd,(struct sockaddr *)&broker_address,sizeof(broker_address)) < 0) 
    {
        perror("TCP connection to MQTT broker failed");
        close(socket_fd);
        return -1;
    }
    printf("TCP connection established.\n");
    return socket_fd;
}

int main(void)
{
    int socket_fd;

    unsigned long message_count = 0;

    double temperature;
    double humidity;

    char payload[160];

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);
    signal(SIGPIPE, SIG_IGN);

    srand((unsigned int)time(NULL));

    printf("\n====================================\n");
    printf("     RPI5 MQTT SENSOR PUBLISHER\n");
    printf("====================================\n");

    printf("Broker IP : %s\n", MQTT_BROKER_IP);
    printf("Broker Port : %d\n", MQTT_BROKER_PORT);
    printf("MQTT Topic : %s\n", MQTT_TOPIC);
    printf("Publish Interval : %d seconds\n",PUBLISH_INTERVAL_SECONDS);

    /* Establish TCP connection. */
    socket_fd = establish_tcp_connection();
    if (socket_fd < 0)
        return EXIT_FAILURE;

    /* Establish MQTT session. */
    if (connect_to_mqtt_broker(socket_fd) < 0) 
    {
        close(socket_fd);
        return EXIT_FAILURE;
    }
    printf("\nStarting sensor data publishing...\n\n");
    while (application_running) 
    {
        generate_sensor_readings(&temperature, &humidity);
        snprintf(payload,sizeof(payload),"{\"temperature\":%.1f,\"humidity\":%.1f}",temperature,humidity);
        message_count++;
        printf("[%lu] Temperature: %.1f C | Humidity: %.1f %%\n",message_count,temperature,humidity);
        if (publish_sensor_data(socket_fd,MQTT_TOPIC,payload) < 0) {
            fprintf(stderr, "MQTT message publishing failed.\n");
            break;
        }
        sleep(PUBLISH_INTERVAL_SECONDS);
    }
    /* Send MQTT DISCONNECT packet during normal shutdown. */
    if (application_running == 0) 
    {
        const uint8_t disconnect_packet[] = {0xE0, 0x00};
        send_all(socket_fd,disconnect_packet,sizeof(disconnect_packet));
        printf("\nPublisher shutting down gracefully.\n");
    }
    close(socket_fd);
    return EXIT_SUCCESS;
}
