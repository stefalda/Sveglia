#include "rv_night.h"

uint16_t rv_night_clamp_minute(int minute_of_day)
{
    if (minute_of_day < 0) return 0;
    if (minute_of_day > 24 * 60 - 1) return 24 * 60 - 1;
    return (uint16_t)minute_of_day;
}

bool rv_night_contains(const uint16_t *start, const uint16_t *end, int weekday, uint16_t minute_of_day)
{
    if (!start || !end) return false;
    if (weekday < 0 || weekday >= RV_NIGHT_DAYS) return false;
    if (minute_of_day > 24 * 60) return false;

    const uint16_t s = start[weekday];
    const uint16_t e = end[weekday];

    if (s != e) {
        if (e > s) {
            /* finestra nello stesso giorno (es. 01:00-06:00) */
            if (minute_of_day >= s && minute_of_day < e) return true;
        } else {
            /* sera: la finestra si chiude il giorno dopo */
            if (minute_of_day >= s) return true;
        }
    }

    /* coda mattutina della notte iniziata ieri */
    const int prev = (weekday + RV_NIGHT_DAYS - 1) % RV_NIGHT_DAYS;
    const uint16_t ps = start[prev];
    const uint16_t pe = end[prev];
    if (ps != pe && pe <= ps && minute_of_day < pe) return true;

    return false;
}
