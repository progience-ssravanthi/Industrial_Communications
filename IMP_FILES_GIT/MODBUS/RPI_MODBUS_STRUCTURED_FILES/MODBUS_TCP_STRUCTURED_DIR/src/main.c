#include <stdio.h>
#include <unistd.h>

#include "device_config.h"
#include "modbus_client.h"

int main(void)
{
    printf("Modbus TCP Client Started\n");

    while (1)
    {
        printf("\n========== Request Started ==========\n");

        for (int i = 0; i < device_count; i++)
        {
            printf("\nChecking %s...\n", devices[i].name);

            if (read_device(&devices[i]) == 0)
                printf("%s: ONLINE\n", devices[i].name);
            else
                printf("%s: No data received\n", devices[i].name);
        }

        printf("\n========== Request Completed ==========\n");

        sleep(POLL_DELAY);
    }

    return 0;
}
