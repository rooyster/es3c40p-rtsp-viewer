#include "sleep.h"
#include <stdatomic.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "board_pins.h"
#include "camview.h"
#include "lcd.h"
#include "view.h"

static const char *TAG = "sleep";
static atomic_bool s_going;

void sleep_boot(void)
{
    gpio_hold_dis(PIN_LCD_BL);
    gpio_hold_dis(PIN_AUDIO_EN);
    const esp_sleep_wakeup_cause_t c = esp_sleep_get_wakeup_cause();
    printf("WAKE=%s\n", c == ESP_SLEEP_WAKEUP_EXT1 ? "button" : c == ESP_SLEEP_WAKEUP_UNDEFINED ? "power_on" : "other");
}

void sleep_now(void)
{
    if (atomic_exchange(&s_going, true)) {
        for (;;) vTaskDelay(portMAX_DELAY);
    }
    printf("SLEEP_START\n");
    view_status("SLEEP MODE", "PRESS BOOT TO WAKE");
    lcd_sleep(1500);
    view_touch_sleep();
    esp_wifi_stop();

    gpio_set_direction(PIN_LCD_BL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_LCD_BL, 0);
    gpio_hold_en(PIN_LCD_BL);
    gpio_set_direction(PIN_AUDIO_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AUDIO_EN, 1);
    gpio_hold_en(PIN_AUDIO_EN);

    while (gpio_get_level(PIN_BOOT_KEY) == 0) vTaskDelay(pdMS_TO_TICKS(10));
    rtc_gpio_pullup_en(PIN_BOOT_KEY);
    rtc_gpio_pulldown_dis(PIN_BOOT_KEY);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_sleep_enable_ext1_wakeup_io(1ULL << PIN_BOOT_KEY, ESP_EXT1_WAKEUP_ANY_LOW);
    ESP_LOGI(TAG, "good night");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_deep_sleep_start();
}

static void key_task(void *arg)
{
    camview_key_t k = { 0 };
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        const bool pressed = gpio_get_level(PIN_BOOT_KEY) == 0;
        if (camview_key_feed(&k, pressed, (uint32_t)(esp_timer_get_time() / 1000))) {
            printf("BOOT_KEY=short\n");
            sleep_now();
        }
    }
}

void sleep_start(void)
{
    const gpio_config_t c = {
        .pin_bit_mask = 1ULL << PIN_BOOT_KEY, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&c);
    xTaskCreatePinnedToCore(key_task, "sleepkey", 3072, NULL, 4, NULL, 0);
}
