#include "audio.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "es8311_codec.h"
#include "board_pins.h"
#include "rtspc.h"

static const char *TAG = "audio";

#define RING_MS   1000
#define PREBUF_MS 250
#define CHUNK_MS  20
#define MAX_RATE  16000
#define VOLUME    80

static esp_codec_dev_handle_t s_dev;
static SemaphoreHandle_t s_io;
static portMUX_TYPE s_ring_mux = portMUX_INITIALIZER_UNLOCKED;
static rtsp_pcmring_t s_ring;
static int16_t *s_ring_buf;
static volatile bool s_open, s_muted;
static int s_rate;

static void save_muted(bool m)
{
    nvs_handle_t h;
    if (nvs_open("camview", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "mute", m);
    nvs_commit(h);
    nvs_close(h);
}

static bool load_muted(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("camview", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "mute", &v);
        nvs_close(h);
    }
    return v != 0;
}

static void audio_task(void *arg)
{
    static int16_t chunk[MAX_RATE * CHUNK_MS / 1000];
    uint32_t last_under = 0;
    for (;;) {
        xSemaphoreTake(s_io, portMAX_DELAY);
        if (!s_open) {
            xSemaphoreGive(s_io);
            vTaskDelay(pdMS_TO_TICKS(CHUNK_MS));
            continue;
        }
        const size_t n = (size_t)s_rate * CHUNK_MS / 1000;
        portENTER_CRITICAL(&s_ring_mux);
        rtsp_pcmring_pop(&s_ring, chunk, n);
        const uint32_t under = s_ring.underruns;
        portEXIT_CRITICAL(&s_ring_mux);
        esp_codec_dev_write(s_dev, chunk, (int)(n * 2));
        xSemaphoreGive(s_io);
        if (under != last_under && under % 50 == 1) ESP_LOGI(TAG, "underruns: %lu", (unsigned long)under);
        last_under = under;
    }
}

esp_err_t audio_init(i2c_master_bus_handle_t bus)
{
    s_muted = load_muted();
    s_ring_buf = heap_caps_malloc(MAX_RATE * RING_MS / 1000 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    s_io = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_ring_buf && s_io, ESP_ERR_NO_MEM, TAG, "memory");

    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&cc, &tx, NULL), TAG, "i2s channel");
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(8000),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = { .mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_WS,
                      .dout = PIN_I2S_DOUT, .din = I2S_GPIO_UNUSED },
    };
    sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &sc), TAG, "i2s tx");

    audio_codec_i2s_cfg_t i2s_cfg = { .port = I2S_NUM_0, .tx_handle = tx };
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);
    audio_codec_i2c_cfg_t i2c_cfg = { .port = I2C_NUM_0, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = bus };
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();
    ESP_RETURN_ON_FALSE(data_if && ctrl_if && gpio_if, ESP_FAIL, TAG, "codec if");
    es8311_codec_cfg_t ec = {
        .ctrl_if = ctrl_if, .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = PIN_AUDIO_EN, .pa_reverted = true,
        .master_mode = false, .use_mclk = true,
        .hw_gain = { .pa_voltage = 5.0, .codec_dac_voltage = 3.3 },
    };
    const audio_codec_if_t *codec_if = es8311_codec_new(&ec);
    ESP_RETURN_ON_FALSE(codec_if, ESP_FAIL, TAG, "es8311 not reachable (I2C 0x18?)");
    esp_codec_dev_cfg_t dc = { .dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = codec_if, .data_if = data_if };
    s_dev = esp_codec_dev_new(&dc);
    ESP_RETURN_ON_FALSE(s_dev, ESP_FAIL, TAG, "codec dev");
    xTaskCreatePinnedToCore(audio_task, "audio", 3072, NULL, 6, NULL, 0);
    printf("AUDIO_OK muted=%d\n", s_muted);
    return ESP_OK;
}

bool audio_open(int rate)
{
    if (!s_dev || rate <= 0 || rate > MAX_RATE) return false;
    xSemaphoreTake(s_io, portMAX_DELAY);
    esp_codec_dev_sample_info_t fs = { .bits_per_sample = 16, .channel = 1, .sample_rate = (uint32_t)rate };
    const bool ok = esp_codec_dev_open(s_dev, &fs) == ESP_CODEC_DEV_OK;
    if (ok) {
        esp_codec_dev_set_out_vol(s_dev, VOLUME);
        portENTER_CRITICAL(&s_ring_mux);
        rtsp_pcmring_init(&s_ring, s_ring_buf, (size_t)rate * RING_MS / 1000, (size_t)rate * PREBUF_MS / 1000);
        portEXIT_CRITICAL(&s_ring_mux);
        s_rate = rate;
        s_open = true;
    }
    xSemaphoreGive(s_io);
    ESP_LOGI(TAG, "output %d Hz %s", rate, ok ? "open" : "FAILED");
    return ok;
}

void audio_close(void)
{
    if (!s_dev) return;
    const bool was_open = s_open;
    s_open = false;
    xSemaphoreTake(s_io, portMAX_DELAY);
    if (was_open) {
        esp_codec_dev_close(s_dev);
        ESP_LOGI(TAG, "output closed, %lu underruns, %lu dropped", (unsigned long)s_ring.underruns,
                 (unsigned long)s_ring.dropped);
    }
    xSemaphoreGive(s_io);
}

bool audio_is_open(void) { return s_open; }

void audio_push(const int16_t *pcm, size_t n)
{
    if (!s_open || s_muted) return;
    portENTER_CRITICAL(&s_ring_mux);
    rtsp_pcmring_push(&s_ring, pcm, n);
    portEXIT_CRITICAL(&s_ring_mux);
}

void audio_set_muted(bool m)
{
    s_muted = m;
    if (m) {
        portENTER_CRITICAL(&s_ring_mux);
        s_ring.fill = 0;
        s_ring.primed = false;
        portEXIT_CRITICAL(&s_ring_mux);
    }
    save_muted(m);
    printf("AUDIO_MUTE=%d\n", m);
}

bool audio_muted(void) { return s_muted; }
