idf_component_register(SRCS "main.c" "lcd.c" "batt.c" "net.c" "view.c" "rtsplink.c" "sleep.c" "audio.c" INCLUDE_DIRS "."
                       REQUIRES board_pins battery camview rtspc h264dec esp_adc esp_driver_i2c esp_driver_i2s esp_driver_gpio esp_driver_ledc esp_driver_spi esp_lcd
                                esp_psram spi_flash nvs_flash esp_wifi esp_netif esp_event esp_timer)
