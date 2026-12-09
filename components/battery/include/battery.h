#pragma once
#include <stdint.h>

uint32_t battery_mv_from_adc_mv(uint32_t adc_mv);

uint8_t battery_percent(uint32_t bat_mv);
