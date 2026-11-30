#include "rv_alarm_core.h"

#include <stdio.h>
#include <string.h>

bool rv_alarm_cfg_valid(const rv_alarm_cfg_t *a)
{
    if (!a) return false;
    if (a->hour > 23) return false;
    if (a->minute > 59) return false;
    if (a->repeat_mode > RV_ALARM_REPEAT_ONCE) return false;
    if (a->repeat_mode == RV_ALARM_REPEAT_WEEKLY && (a->weekday_mask & 0x7F) == 0) return false;
    if (a->weekday_mask & 0x80) return false;
    if (a->volume > 100) return false;
    if (a->snooze_minutes < 1 || a->snooze_minutes > 30) return false;
    /* il numero di suonerie dipende dagli asset: qui solo un limite di sicurezza,
     * l'audio ricade sul bip se l'id non esiste */
    if (a->tone_id > 15) return false;
    return true;
}

int rv_alarm_weekday_index(const struct tm *local)
{
    if (!local) return 0;
    /* tm_wday: 0 = domenica. Conversione a 0 = lunedì. */
    return (local->tm_wday + 6) % 7;
}

bool rv_alarm_weekday_selected(const rv_alarm_cfg_t *a, int idx)
{
    if (!a || idx < 0 || idx >= RV_ALARM_DAYS) return false;
    return (a->weekday_mask & (1u << idx)) != 0;
}

time_t rv_alarm_next_occurrence(const rv_alarm_cfg_t *a, time_t now)
{
    if (!a || !a->enabled || !rv_alarm_cfg_valid(a)) return 0;

    struct tm base;
    if (!localtime_r(&now, &base)) return 0;

    const bool once = a->repeat_mode == RV_ALARM_REPEAT_ONCE;

    for (int d = 0; d <= 7; d++) {
        struct tm probe = base;
        probe.tm_mday = base.tm_mday + d;
        probe.tm_hour = a->hour;
        probe.tm_min = a->minute;
        probe.tm_sec = 0;
        probe.tm_isdst = -1; /* lascia decidere a mktime (ora legale) */

        time_t t = mktime(&probe);
        if (t == (time_t)-1) continue;
        if (t <= now) continue;
        if (once) return t; /* una tantum: la prima occorrenza utile */
        if (rv_alarm_weekday_selected(a, rv_alarm_weekday_index(&probe))) return t;
    }
    return 0;
}

bool rv_alarm_occurrence_fresh(time_t next, time_t now, uint32_t tolerance_s)
{
    if (next <= 0) return false;
    if (now < next) return false;                 /* non è ancora il momento */
    if ((time_t)tolerance_s > now) return true;   /* niente underflow */
    return (now - next) <= (time_t)tolerance_s;
}

void rv_alarm_days_label(const rv_alarm_cfg_t *a, char *buf, size_t len)
{
    static const char *short_days[RV_ALARM_DAYS] = {"Lun", "Mar", "Mer", "Gio", "Ven", "Sab", "Dom"};
    if (!buf || len == 0) return;
    buf[0] = '\0';
    if (!a) return;

    if (a->repeat_mode == RV_ALARM_REPEAT_ONCE) {
        snprintf(buf, len, "Una tantum");
        return;
    }

    if ((a->weekday_mask & 0x7F) == 0x7F) {
        snprintf(buf, len, "Tutti i giorni");
        return;
    }
    if ((a->weekday_mask & 0x7F) == 0x1F) {
        snprintf(buf, len, "Lun-Ven");
        return;
    }
    if ((a->weekday_mask & 0x7F) == 0x60) {
        snprintf(buf, len, "Weekend");
        return;
    }

    size_t used = 0;
    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        if (!rv_alarm_weekday_selected(a, i)) continue;
        int n = snprintf(buf + used, (used < len) ? len - used : 0, "%s%s", used ? ", " : "", short_days[i]);
        if (n < 0) break;
        used += (size_t)n;
        if (used >= len) return;
    }
}
