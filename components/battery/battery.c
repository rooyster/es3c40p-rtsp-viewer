#include "battery.h"

#define DIVIDER_RATIO 2u

uint32_t battery_mv_from_adc_mv(uint32_t adc_mv)
{
    return adc_mv * DIVIDER_RATIO;
}

static const struct { uint16_t mv; uint8_t pct; } curve[] = {
    {4200, 100}, {4100, 90}, {4000, 80}, {3900, 65}, {3800, 50},
    {3750, 40},  {3700, 30}, {3650, 20}, {3600, 10}, {3500, 5}, {3300, 0},
};

uint8_t battery_percent(uint32_t bat_mv)
{
    const unsigned n = sizeof curve / sizeof curve[0];
    if (bat_mv >= curve[0].mv) return 100;
    if (bat_mv <= curve[n - 1].mv) return 0;
    for (unsigned i = 1; i < n; i++) {
        if (bat_mv >= curve[i].mv) {
            uint32_t hi_mv = curve[i - 1].mv, lo_mv = curve[i].mv;
            uint32_t hi_p = curve[i - 1].pct, lo_p = curve[i].pct;
            return (uint8_t)(lo_p + (bat_mv - lo_mv) * (hi_p - lo_p) / (hi_mv - lo_mv));
        }
    }
    return 0;
}
