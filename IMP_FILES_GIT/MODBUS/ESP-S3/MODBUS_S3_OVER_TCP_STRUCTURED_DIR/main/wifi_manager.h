#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include "esp_err.h"
#include "esp_netif.h"

esp_err_t wifi_init(void);
esp_netif_t *wifi_get_netif(void);

#endif /* WIFI_MANAGER_H */
