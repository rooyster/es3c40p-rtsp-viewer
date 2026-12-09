#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

esp_err_t audio_init(i2c_master_bus_handle_t bus);
bool audio_open(int sample_rate);
void audio_close(void);
bool audio_is_open(void);
void audio_push(const int16_t *pcm, size_t n);
void audio_set_muted(bool muted);
bool audio_muted(void);
