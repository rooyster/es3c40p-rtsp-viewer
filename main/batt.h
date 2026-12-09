#pragma once
#include <stdint.h>
#include "esp_err.h"

esp_err_t batt_init(void);
uint32_t batt_read_mv(void);
