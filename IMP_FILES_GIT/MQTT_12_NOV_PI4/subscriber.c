#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <signal.h>
#include <string.h>
#include <time.h>

#include <mosquitto.h>
#include <mongoc/mongoc.h>

#define BROKER_HOST        "192.168.1.26"
#define BROKER_PORT        1883
#define MQTT_TOPIC         "rpi5/sensor/data"
#define MQTT_CLIENT_ID     "ubuntu_mongodb_subscriber"
#define MQTT_KEEPALIVE     60
#define MQTT_QOS           1

#define MONGODB_URI        "mongodb://localhost:27019/?directConnection=true"
#define MONGODB_DATABASE   "SURESH_DB1"
#define MONGODB_COLLECTION "sensor_readings"

static volatile sig_atomic_t running = 1;

static mongoc_collection_t *collection = NULL;


static void handle_signal(int signal_number)
{
    (void)signal_number;
    running = 0;
}


static bool insert_into_mongodb(
    const char *device_id,
    long long sequence,
    double temperature,
    double humidity,
    long long timestamp)
{
    bson_t document;
    bson_error_t error;

    char document_id[128];

    snprintf(document_id, sizeof(document_id),
             "%s-%lld", device_id, sequence);

    bson_init(&document);

    BSON_APPEND_UTF8(&document, "_id", document_id);
    BSON_APPEND_UTF8(&document, "device_id", device_id);
    BSON_APPEND_INT64(&document, "sequence", sequence);

    BSON_APPEND_DOUBLE(&document, "temperature", temperature);
    BSON_APPEND_DOUBLE(&document, "humidity", humidity);

    BSON_APPEND_DATE_TIME(
        &document, "sensor_time", timestamp * 1000);

    BSON_APPEND_DATE_TIME(
        &document, "received_at", (int64_t)time(NULL) * 1000);

    while (running) {

        if (mongoc_collection_insert_one(
                collection, &document, NULL, NULL, &error)) {

            printf("[DB] Data inserted. Sequence: %lld\n", sequence);

            bson_destroy(&document);
            return true;
        }

        /* QoS 1 can redeliver messages. Avoid inserting the same
           device/sequence combination more than once. */
        if (error.code == 11000) {
            printf("[DB] Duplicate message ignored: %s\n", document_id);

            bson_destroy(&document);
            return true;
        }

        fprintf(stderr, "[DB] Insert failed: %s\n", error.message);

        struct timespec delay = {
            .tv_sec = 2,
            .tv_nsec = 0
        };

        nanosleep(&delay, NULL);
    }

    bson_destroy(&document);
    return false;
}


static void on_connect(struct mosquitto *mosq,
                       void *userdata, int result)
{
    (void)userdata;

    if (result == 0) {

        printf("[MQTT] Connected to broker.\n");

        result = mosquitto_subscribe(
            mosq, NULL, MQTT_TOPIC, MQTT_QOS);

        if (result != MOSQ_ERR_SUCCESS)
            fprintf(stderr, "Subscribe failed: %s\n",
                    mosquitto_strerror(result));

    } else {
        fprintf(stderr, "[MQTT] Connection failed.\n");
    }
}


static void on_message(struct mosquitto *mosq,
                       void *userdata,
                       const struct mosquitto_message *message)
{
    (void)mosq;
    (void)userdata;

    if (message == NULL || message->payload == NULL ||
        message->payloadlen <= 0)
        return;

    bson_error_t error;

    /* Parse the received JSON using the MongoDB BSON library. */
    bson_t *json = bson_new_from_json(
        (const uint8_t *)message->payload,
        message->payloadlen,
        &error
    );

    if (json == NULL) {
        fprintf(stderr, "[JSON] Invalid message: %s\n", error.message);
        return;
    }

    bson_iter_t iter;

    char device_id[64] = {0};

    long long sequence = 0;
    long long timestamp = 0;

    double temperature = 0;
    double humidity = 0;

    bool has_device = false;
    bool has_sequence = false;
    bool has_timestamp = false;
    bool has_temperature = false;
    bool has_humidity = false;

    if (bson_iter_init_find(&iter, json, "device_id") &&
        BSON_ITER_HOLDS_UTF8(&iter)) {

        const char *value = bson_iter_utf8(&iter, NULL);

        if (value != NULL && strlen(value) < sizeof(device_id)) {
            strcpy(device_id, value);
            has_device = true;
        }
    }

    if (bson_iter_init_find(&iter, json, "sequence") &&
        (BSON_ITER_HOLDS_INT32(&iter) || BSON_ITER_HOLDS_INT64(&iter))) {

        sequence = bson_iter_as_int64(&iter);
        has_sequence = true;
    }

    if (bson_iter_init_find(&iter, json, "timestamp") &&
        (BSON_ITER_HOLDS_INT32(&iter) || BSON_ITER_HOLDS_INT64(&iter))) {

        timestamp = bson_iter_as_int64(&iter);
        has_timestamp = true;
    }

    if (bson_iter_init_find(&iter, json, "temperature")) {

        if (BSON_ITER_HOLDS_DOUBLE(&iter)) {
            temperature = bson_iter_double(&iter);
            has_temperature = true;
        } else if (BSON_ITER_HOLDS_INT32(&iter) ||
                   BSON_ITER_HOLDS_INT64(&iter)) {
            temperature = (double)bson_iter_as_int64(&iter);
            has_temperature = true;
        }
    }

    if (bson_iter_init_find(&iter, json, "humidity")) {

        if (BSON_ITER_HOLDS_DOUBLE(&iter)) {
            humidity = bson_iter_double(&iter);
            has_humidity = true;
        } else if (BSON_ITER_HOLDS_INT32(&iter) ||
                   BSON_ITER_HOLDS_INT64(&iter)) {
            humidity = (double)bson_iter_as_int64(&iter);
            has_humidity = true;
        }
    }

    if (!has_device || !has_sequence || !has_timestamp ||
        !has_temperature || !has_humidity) {

        fprintf(stderr, "[JSON] Required sensor fields are missing.\n");

        bson_destroy(json);
        return;
    }

    printf("[MQTT] Received: Temp=%.2f Humidity=%.2f\n",
           temperature, humidity);

    insert_into_mongodb(
        device_id,
        sequence,
        temperature,
        humidity,
        timestamp
    );

    bson_destroy(json);
}


int main(void)
{
    mongoc_client_t *mongo_client;
    struct mosquitto *mosq;

    bson_error_t mongo_error;

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    mongoc_init();

    mongo_client = mongoc_client_new(MONGODB_URI);

    if (mongo_client == NULL) {
        fprintf(stderr, "MongoDB client creation failed.\n");
        mongoc_cleanup();
        return EXIT_FAILURE;
    }

    collection = mongoc_client_get_collection(
        mongo_client,
        MONGODB_DATABASE,
        MONGODB_COLLECTION
    );
/*
    if (!mongoc_client_ping(mongo_client, NULL, &mongo_error)) {

        fprintf(stderr, "MongoDB connection failed: %s\n",
                mongo_error.message);

        mongoc_collection_destroy(collection);
        mongoc_client_destroy(mongo_client);
        mongoc_cleanup();

        return EXIT_FAILURE;
    }
*/

    bson_t command;
bson_t reply;

bson_init(&command);
BSON_APPEND_INT32(&command, "ping", 1);

bool ping_result = mongoc_client_command_simple(
    mongo_client,
    "admin",
    &command,
    NULL,
    &reply,
    &mongo_error
);

bson_destroy(&command);

if (!ping_result) {

    fprintf(stderr, "MongoDB connection failed: %s\n",
            mongo_error.message);

    mongoc_collection_destroy(collection);
    mongoc_client_destroy(mongo_client);
    mongoc_cleanup();

    return EXIT_FAILURE;
}

bson_destroy(&reply);

printf("[DB] Connected to MongoDB.\n");
    printf("[DB] Connected to MongoDB.\n");

    mosquitto_lib_init();

    mosq = mosquitto_new(MQTT_CLIENT_ID, false, NULL);

    if (mosq == NULL) {
        fprintf(stderr, "MQTT client creation failed.\n");

        mosquitto_lib_cleanup();
        mongoc_collection_destroy(collection);
        mongoc_client_destroy(mongo_client);
        mongoc_cleanup();

        return EXIT_FAILURE;
    }

    mosquitto_connect_callback_set(mosq, on_connect);
    mosquitto_message_callback_set(mosq, on_message);

    mosquitto_reconnect_delay_set(mosq, 1, 30, true);

    int result = mosquitto_connect_async(
        mosq, BROKER_HOST, BROKER_PORT, MQTT_KEEPALIVE);

    if (result == MOSQ_ERR_SUCCESS)
        result = mosquitto_loop_start(mosq);

    if (result != MOSQ_ERR_SUCCESS) {

        fprintf(stderr, "MQTT startup failed: %s\n",
                mosquitto_strerror(result));

        mosquitto_destroy(mosq);
        mosquitto_lib_cleanup();
        mongoc_collection_destroy(collection);
        mongoc_client_destroy(mongo_client);
        mongoc_cleanup();

        return EXIT_FAILURE;
    }

    printf("[MQTT] Subscriber running. Press Ctrl+C to stop.\n");

    while (running)
        sleep(1);

    mosquitto_disconnect(mosq);
    mosquitto_loop_stop(mosq, false);
    mosquitto_destroy(mosq);
    mosquitto_lib_cleanup();

    mongoc_collection_destroy(collection);
    mongoc_client_destroy(mongo_client);
    mongoc_cleanup();

    printf("Subscriber stopped.\n");

    return EXIT_SUCCESS;
}
