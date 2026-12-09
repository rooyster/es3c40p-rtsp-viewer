#pragma once
#include <stdbool.h>
#include "esp_err.h"

esp_err_t net_start(void);
void net_use(const char *ssid, const char *pass);
bool net_has_ip(void);
bool net_wait_ip(int ms);
bool net_rssi(int *rssi);
const char *net_ssid(void);
