#include <stdio.h>
#include "battery.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    CHECK(battery_mv_from_adc_mv(2100) == 4200);
    CHECK(battery_percent(4300) == 100);
    CHECK(battery_percent(4200) == 100);
    CHECK(battery_percent(3800) == 50);
    CHECK(battery_percent(3850) == 57);
    CHECK(battery_percent(3300) == 0);
    CHECK(battery_percent(2000) == 0);
    for (unsigned mv = 3000, last = 0; mv <= 4300; mv += 10) {
        unsigned p = battery_percent(mv);
        CHECK(p >= last);
        last = p;
    }
    if (!fails) printf("test_battery OK\n");
    return fails ? 1 : 0;
}
