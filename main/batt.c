#include "batt.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "board_pins.h"
#include "battery.h"

#define BAT_CHANNEL ADC_CHANNEL_8

static adc_oneshot_unit_handle_t s_unit;
static adc_cali_handle_t s_cali;

esp_err_t batt_init(void)
{
    adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = ADC_UNIT_1 };
    esp_err_t err = adc_oneshot_new_unit(&ucfg, &s_unit);
    if (err != ESP_OK) return err;
    adc_oneshot_chan_cfg_t ccfg = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    err = adc_oneshot_config_channel(s_unit, BAT_CHANNEL, &ccfg);
    if (err != ESP_OK) return err;
    adc_cali_curve_fitting_config_t kcfg = { .unit_id = ADC_UNIT_1, .chan = BAT_CHANNEL,
                                             .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    if (adc_cali_create_scheme_curve_fitting(&kcfg, &s_cali) != ESP_OK) s_cali = NULL;
    return ESP_OK;
}

uint32_t batt_read_mv(void)
{
    if (!s_unit) return 0;
    int sum = 0, n = 0;
    for (int i = 0; i < 16; i++) {
        int raw = 0, mv = 0;
        if (adc_oneshot_read(s_unit, BAT_CHANNEL, &raw) != ESP_OK) continue;
        if (s_cali) adc_cali_raw_to_voltage(s_cali, raw, &mv); else mv = raw * 3100 / 4095;
        sum += mv;
        n++;
    }
    return n ? battery_mv_from_adc_mv((uint32_t)(sum / n)) : 0;
}
