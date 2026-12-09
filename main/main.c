#include <stdio.h>
#include <inttypes.h>
#include "esp_log.h"
#include "esp_chip_info.h"
#include "esp_psram.h"
#include "esp_flash.h"
#include "driver/gpio.h"
#include "board_pins.h"
#include "lcd.h"
#include "view.h"
#include "sleep.h"

static const char *TAG = "espdisplay";

void app_main(void)
{
    sleep_boot();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);
    ESP_LOGI(TAG, "ESP32-S3 rev %d.%d, %d cores, Flash %" PRIu32 " MB, PSRAM %u MB",
             chip.revision / 100, chip.revision % 100, chip.cores,
             flash_size >> 20, (unsigned)(esp_psram_get_size() >> 20));

    gpio_set_direction(PIN_AUDIO_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AUDIO_EN, 1);

    ESP_ERROR_CHECK(lcd_init());
    view_start();
    sleep_start();
    printf("BOARD_READY\n");
}
