#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <signal.h>
#include <stdatomic.h>
#include <time.h>
#include <mosquitto.h>

#define BROKER_HOST       "192.168.1.26"
#define BROKER_PORT       1883
#define MQTT_TOPIC        "rpi5/sensor/data"
#define MQTT_CLIENT_ID    "rpi5_sensor_publisher"
#define MQTT_KEEPALIVE    60
#define MQTT_QOS          1
#define PUBLISH_INTERVAL  2

static volatile sig_atomic_t running = 1;
static atomic_bool connected = false;


/* Replace simulated values with actual sensor readings. */
static bool read_sensor_data(double *temperature, double *humidity)
{
    static double temp = 25.0;
    static double hum = 60.0;

    temp += 0.1;
    hum += 0.2;

    *temperature = temp;
    *humidity = hum;

    return true;
}


static void on_connect(struct mosquitto *mosq,
                       void *userdata, int result)
{
    (void)mosq;
    (void)userdata;

    if (result == 0) {
        atomic_store(&connected, true);
        printf("[MQTT] Connected to broker.\n");
    } else {
        atomic_store(&connected, false);
        printf("[MQTT] Connection failed.\n");
    }
}


static void on_disconnect(struct mosquitto *mosq,
                          void *userdata, int result)
{
    (void)mosq;
    (void)userdata;

    atomic_store(&connected, false);

    if (result != 0)
        printf("[MQTT] Disconnected unexpectedly.\n");
    else
        printf("[MQTT] Disconnected.\n");
}


static void on_publish(struct mosquitto *mosq,
                       void *userdata, int message_id)
{
    (void)mosq;
    (void)userdata;

    printf("[MQTT] PUBACK received. Message ID: %d\n", message_id);
}


static void handle_signal(int signal_number)
{
    (void)signal_number;
    running = 0;
}


int main(void)
{
    struct mosquitto *mosq;
    unsigned long long sequence = 0;
    int result;

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    result = mosquitto_lib_init();

    if (result != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "MQTT initialization failed.\n");
        return EXIT_FAILURE;
    }

    mosq = mosquitto_new(MQTT_CLIENT_ID, false, NULL);

    if (mosq == NULL) {
        fprintf(stderr, "MQTT client creation failed.\n");
        mosquitto_lib_cleanup();
        return EXIT_FAILURE;
    }

    mosquitto_connect_callback_set(mosq, on_connect);
    mosquitto_disconnect_callback_set(mosq, on_disconnect);
    mosquitto_publish_callback_set(mosq, on_publish);

    mosquitto_reconnect_delay_set(mosq, 1, 30, true);

    result = mosquitto_connect_async(
        mosq, BROKER_HOST, BROKER_PORT, MQTT_KEEPALIVE);

    if (result != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "Connection setup failed: %s\n",
                mosquitto_strerror(result));

        mosquitto_destroy(mosq);
        mosquitto_lib_cleanup();
        return EXIT_FAILURE;
    }

    result = mosquitto_loop_start(mosq);

    if (result != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "MQTT loop failed: %s\n",
                mosquitto_strerror(result));

        mosquitto_destroy(mosq);
        mosquitto_lib_cleanup();
        return EXIT_FAILURE;
    }

    while (running) {

        double temperature;
        double humidity;

        if (atomic_load(&connected)) {

            if (read_sensor_data(&temperature, &humidity)) {

                char payload[256];

                int length = snprintf(
                    payload, sizeof(payload),
                    "{\"device_id\":\"raspberrypi5\","
                    "\"sequence\":%llu,"
                    "\"temperature\":%.2f,"
                    "\"humidity\":%.2f,"
                    "\"timestamp\":%lld}",

                    ++sequence,
                    temperature,
                    humidity,
                    (long long)time(NULL)
                );

                if (length > 0 && (size_t)length < sizeof(payload)) {

                    int message_id;

                    result = mosquitto_publish(
                        mosq,
                        &message_id,
                        MQTT_TOPIC,
                        length,
                        payload,
                        MQTT_QOS,
                        false
                    );

                    if (result == MOSQ_ERR_SUCCESS)
                        printf("[PUBLISH] %s\n", payload);
                    else
                        fprintf(stderr, "Publish failed: %s\n",
                                mosquitto_strerror(result));
                }
            }
        } else {
            printf("[MQTT] Waiting for broker...\n");
        }

        struct timespec delay = {
            .tv_sec = PUBLISH_INTERVAL,
            .tv_nsec = 0
        };

        nanosleep(&delay, NULL);
    }

    mosquitto_disconnect(mosq);
    mosquitto_loop_stop(mosq, false);
    mosquitto_destroy(mosq);
    mosquitto_lib_cleanup();

    printf("Publisher stopped.\n");

    return EXIT_SUCCESS;
}
