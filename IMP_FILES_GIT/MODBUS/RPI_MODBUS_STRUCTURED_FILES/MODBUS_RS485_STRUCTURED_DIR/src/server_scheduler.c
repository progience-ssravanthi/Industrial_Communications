#include <stddef.h>
#include "device_config.h"
#include "server_scheduler.h"

uint8_t schedule_server(void)
{
    static size_t next_server = 0;
    const uint8_t server_id[SERVER_COUNT] = {
        SERVER1_ADDRESS, SERVER2_ADDRESS, SERVER3_ADDRESS, SERVER4_ADDRESS
    };
    uint8_t selected_server = server_id[next_server];
    next_server = (next_server + 1) % SERVER_COUNT;
    return selected_server;
}
