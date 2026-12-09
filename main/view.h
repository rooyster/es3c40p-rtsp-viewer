#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lcd.h"
#include "camview.h"

#define VIEW_H (LCD_H - CAMVIEW_BAR_H)

esp_err_t view_start(void);

void view_status(const char *line1, const char *line2);
void view_bar_tick(bool force);
void view_frame_shown(void);
void view_stream_lost(void);
void view_invalidate(void);
bool view_frame_changed(int w, int h);

bool view_should_stop(void);
bool view_sleep(int ms);
void view_set_socket(int s);

void view_touch_sleep(void);

uint16_t *view_pixels(void);
