/*
 * Test host-side della logica pura delle sveglie.
 * Build: make -C test_host && ./test_host/test_alarm_core
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rv_alarm_core.h"
#include "rv_night.h"

static int g_checks;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        g_checks++;                                                                      \
        if (!(cond)) {                                                                   \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
            exit(1);                                                                     \
        }                                                                                \
    } while (0)

static time_t local_epoch(int y, int mo, int d, int h, int mi)
{
    struct tm t = {0};
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = h;
    t.tm_min = mi;
    t.tm_isdst = -1;
    return mktime(&t);
}

static void test_validity(void)
{
    rv_alarm_cfg_t a = {.hour = 6, .minute = 30, .weekday_mask = 0x1F, .enabled = true, .volume = 50, .snooze_minutes = 5};
    CHECK(rv_alarm_cfg_valid(&a));

    /* limite dei toni: le suonerie disponibili sono piu' di 4 (bug reale: un id 4
     * faceva fallire l'intero salvataggio) */
    a.tone_id = 4;
    CHECK(rv_alarm_cfg_valid(&a));
    a.tone_id = 15;
    CHECK(rv_alarm_cfg_valid(&a));
    a.tone_id = 16;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.tone_id = 0;

    a.snooze_minutes = 31;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.snooze_minutes = 5;

    a.repeat_mode = RV_ALARM_REPEAT_ONCE;
    a.weekday_mask = 0;
    CHECK(rv_alarm_cfg_valid(&a));
    a.repeat_mode = RV_ALARM_REPEAT_WEEKLY;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.weekday_mask = 0x1F;

    a.hour = 24;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.hour = 6;

    a.minute = 60;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.minute = 0;

    a.weekday_mask = 0;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.weekday_mask = 0x7F;
    CHECK(rv_alarm_cfg_valid(&a));

    a.snooze_minutes = 0;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.snooze_minutes = 5;

    a.volume = 101;
    CHECK(!rv_alarm_cfg_valid(&a));
}

static void test_weekday_index(void)
{
    struct tm t = {0};
    t.tm_wday = 1; /* lunedì */
    CHECK(rv_alarm_weekday_index(&t) == 0);
    t.tm_wday = 0; /* domenica */
    CHECK(rv_alarm_weekday_index(&t) == 6);
    t.tm_wday = 6; /* sabato */
    CHECK(rv_alarm_weekday_index(&t) == 5);
}

static void test_next_weekdays(void)
{
    rv_alarm_cfg_t a = {.hour = 6, .minute = 30, .weekday_mask = 0x1F, .enabled = true, .volume = 50, .snooze_minutes = 5};

    /* domenica 2026-11-29 23:00 -> lunedì 30 alle 06:30 */
    time_t now = local_epoch(2026, 11, 29, 23, 0);
    time_t next = rv_alarm_next_occurrence(&a, now);
    struct tm nx;
    localtime_r(&next, &nx);
    CHECK(nx.tm_wday == 1);
    CHECK(nx.tm_hour == 6 && nx.tm_min == 30);
    CHECK(next > now);

    /* stesso giorno, ora già passata -> giorno successivo lavorativo */
    now = local_epoch(2026, 12, 1, 7, 0); /* martedì */
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_wday == 3 && nx.tm_hour == 6);

    /* sabato pomeriggio -> lunedì mattina */
    now = local_epoch(2026, 12, 5, 15, 0); /* sabato */
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_wday == 1 && nx.tm_hour == 6);

    /* disabilitata -> 0 */
    a.enabled = false;
    CHECK(rv_alarm_next_occurrence(&a, now) == 0);
    a.enabled = true;

    /* 1 minuto prima dell'occorrenza -> stessa occorrenza */
    now = local_epoch(2026, 12, 1, 6, 29);
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_mday == 1 && nx.tm_hour == 6 && nx.tm_min == 30);
}

static void test_next_all_days(void)
{
    rv_alarm_cfg_t a = {.hour = 7, .minute = 0, .weekday_mask = 0x7F, .enabled = true, .volume = 50, .snooze_minutes = 5};
    /* 2026-12-01 07:00 esatte: occorrenza "strettamente dopo" -> domani */
    time_t now = local_epoch(2026, 12, 1, 7, 0);
    time_t next = rv_alarm_next_occurrence(&a, now);
    struct tm nx;
    localtime_r(&next, &nx);
    CHECK(nx.tm_mday == 2 && nx.tm_hour == 7);
    CHECK(next - now == 24 * 3600);
}

static void test_dst_spring_forward(void)
{
    /* 2026-03-29: ora legale (02:00 -> 03:00 in Europe/Rome).
     * Una sveglia alle 02:30 deve comunque produrre un istante valido e
     * successivo a now: mktime normalizza 02:30 a 03:30 locali. */
    rv_alarm_cfg_t a = {.hour = 2, .minute = 30, .weekday_mask = 0x7F, .enabled = true, .volume = 50, .snooze_minutes = 5};
    time_t now = local_epoch(2026, 3, 29, 0, 30);
    time_t next = rv_alarm_next_occurrence(&a, now);
    CHECK(next > now);
    struct tm nx;
    localtime_r(&next, &nx);
    CHECK(nx.tm_mday == 29);
    CHECK(nx.tm_hour == 3 && nx.tm_min == 30);
}

static void test_dst_fall_back(void)
{
    /* 2026-10-25: ora solare (03:00 -> 02:00). Una sveglia alle 06:00
     * deve cadere correttamente nello stesso giorno locale. */
    rv_alarm_cfg_t a = {.hour = 6, .minute = 0, .weekday_mask = 0x7F, .enabled = true, .volume = 50, .snooze_minutes = 5};
    time_t now = local_epoch(2026, 10, 25, 0, 0);
    time_t next = rv_alarm_next_occurrence(&a, now);
    struct tm nx;
    localtime_r(&next, &nx);
    CHECK(nx.tm_mday == 25 && nx.tm_hour == 6 && nx.tm_min == 0);
}

static void test_days_label(void)
{
    rv_alarm_cfg_t a = {.hour = 6, .minute = 30, .weekday_mask = 0x1F, .enabled = true, .volume = 50, .snooze_minutes = 5};
    char buf[48];

    rv_alarm_days_label(&a, buf, sizeof(buf));
    CHECK(strcmp(buf, "Lun-Ven") == 0);

    a.weekday_mask = 0x7F;
    rv_alarm_days_label(&a, buf, sizeof(buf));
    CHECK(strcmp(buf, "Tutti i giorni") == 0);

    a.weekday_mask = 0x60;
    rv_alarm_days_label(&a, buf, sizeof(buf));
    CHECK(strcmp(buf, "Weekend") == 0);

    a.weekday_mask = (1u << 0) | (1u << 6);
    rv_alarm_days_label(&a, buf, sizeof(buf));
    CHECK(strcmp(buf, "Lun, Dom") == 0);
}

static void test_once_alarm(void)
{
    rv_alarm_cfg_t a = {.hour = 7, .minute = 0, .weekday_mask = 0, .repeat_mode = RV_ALARM_REPEAT_ONCE,
                        .enabled = true, .volume = 50, .snooze_minutes = 5};
    CHECK(rv_alarm_cfg_valid(&a));

    /* martedì 06:00 -> oggi alle 07:00 */
    struct tm t = {0};
    t.tm_year = 2026 - 1900;
    t.tm_mon = 11;
    t.tm_mday = 1;
    t.tm_hour = 6;
    t.tm_isdst = -1;
    time_t now = mktime(&t);
    time_t next = rv_alarm_next_occurrence(&a, now);
    struct tm nx;
    localtime_r(&next, &nx);
    CHECK(nx.tm_mday == 1 && nx.tm_hour == 7);

    /* martedì 08:00 -> domani alle 07:00 */
    t.tm_hour = 8;
    t.tm_isdst = -1;
    now = mktime(&t);
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_mday == 2 && nx.tm_hour == 7);

    /* una tantum disabilitata -> nessuna occorrenza */
    a.enabled = false;
    CHECK(rv_alarm_next_occurrence(&a, now) == 0);
    a.enabled = true;

    /* maschera obbligatoria solo per la ricorrenza settimanale */
    a.repeat_mode = RV_ALARM_REPEAT_WEEKLY;
    CHECK(!rv_alarm_cfg_valid(&a));
    a.weekday_mask = 0x7F;
    CHECK(rv_alarm_cfg_valid(&a));

    a.repeat_mode = RV_ALARM_REPEAT_ONCE;
    char buf[32];
    rv_alarm_days_label(&a, buf, sizeof(buf));
    CHECK(strcmp(buf, "Una tantum") == 0);
}

static void test_night_window(void)
{
    uint16_t start[RV_NIGHT_DAYS], end[RV_NIGHT_DAYS];
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        start[i] = 22 * 60; /* 22:00 */
        end[i] = 8 * 60;    /* 08:00 */
    }

    /* lunedì = 0 */
    CHECK(rv_night_contains(start, end, 0, 23 * 60));       /* lunedì 23:00 -> notte */
    CHECK(rv_night_contains(start, end, 0, 12 * 60) == false); /* lunedì 12:00 -> giorno */
    CHECK(rv_night_contains(start, end, 1, 7 * 60));        /* martedì 07:00, coda di lunedì */
    CHECK(rv_night_contains(start, end, 1, 8 * 60) == false); /* martedì 08:00 */
    CHECK(rv_night_contains(start, end, 1, 21 * 60 + 59) == false);
    CHECK(rv_night_contains(start, end, 1, 22 * 60));

    /* venerdì 23:00-09:00, altri giorni 22:00-08:00 */
    start[4] = 23 * 60;
    end[4] = 9 * 60;
    CHECK(rv_night_contains(start, end, 5, 8 * 60 + 30)); /* sabato 08:30: ancora notte (da venerdì) */
    CHECK(rv_night_contains(start, end, 6, 8 * 60 + 30) == false); /* domenica 08:30: no (sabato finisce 08:00) */
    CHECK(rv_night_contains(start, end, 5, 10 * 60) == false);

    /* finestra nello stesso giorno (01:00-06:00) */
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        start[i] = 1 * 60;
        end[i] = 6 * 60;
    }
    CHECK(rv_night_contains(start, end, 2, 2 * 60));
    CHECK(rv_night_contains(start, end, 2, 7 * 60) == false);
    CHECK(rv_night_contains(start, end, 2, 0) == false);

    /* start == end: nessuna fascia */
    start[3] = end[3] = 5 * 60;
    CHECK(rv_night_contains(start, end, 3, 5 * 60) == false);
    CHECK(rv_night_contains(start, end, 3, 23 * 60) == false);
}

static void test_masks(void)
{
    rv_alarm_cfg_t a = {.hour = 7, .minute = 15, .enabled = true, .volume = 50, .snooze_minutes = 5};
    struct tm nx;
    time_t now = local_epoch(2026, 12, 2, 9, 0); /* mercoledì */

    /* solo domenica -> prossima domenica 06/12 */
    a.weekday_mask = 1u << 6;
    time_t next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_wday == 0 && nx.tm_hour == 7 && nx.tm_min == 15);
    CHECK(next - now > 24 * 3600);

    /* solo mercoledì, ora già passata -> mercoledì prossimo */
    a.weekday_mask = 1u << 2;
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_wday == 3 && next - now > 6 * 24 * 3600);

    /* sabato+ domenica */
    a.weekday_mask = (1u << 5) | (1u << 6);
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_wday == 6); /* sabato 05/12 */

    /* passaggio d'anno: 31/12/2026 (giovedì) 23:00 -> 01/01/2027 07:15 */
    a.weekday_mask = 0x7F;
    now = local_epoch(2026, 12, 31, 23, 0);
    next = rv_alarm_next_occurrence(&a, now);
    localtime_r(&next, &nx);
    CHECK(nx.tm_year == 2027 - 1900 && nx.tm_mon == 0 && nx.tm_mday == 1 && nx.tm_hour == 7);
}

static void test_occurrence_fresh(void)
{
    /* occorrenza esattamente adesso: buona */
    CHECK(rv_alarm_occurrence_fresh(1000000, 1000000, RV_ALARM_STALE_S));
    /* 60 s di ritardo: buona */
    CHECK(rv_alarm_occurrence_fresh(1000000, 1000060, RV_ALARM_STALE_S));
    /* 3 ore di ritardo: scaduta -> non deve suonare (era il bug "suona appena accesa") */
    CHECK(!rv_alarm_occurrence_fresh(1000000, 1000000 + 3 * 3600, RV_ALARM_STALE_S));
    /* occorrenza nel futuro: non è il momento */
    CHECK(!rv_alarm_occurrence_fresh(1000000, 999000, RV_ALARM_STALE_S));
    /* nessuna occorrenza */
    CHECK(!rv_alarm_occurrence_fresh(0, 1000000, RV_ALARM_STALE_S));
    /* now più piccolo della tolleranza: nessun underflow */
    CHECK(rv_alarm_occurrence_fresh(1, 50, RV_ALARM_STALE_S));
}

static void test_dst_with_mask(void)
{
    /* 29/03/2026 è domenica (cambio ora legale). Con mask lun-ven la prossima
     * occorrenza è lunedì 30/03 alle 02:30, quando l'ora legale è già attiva
     * (quindi 02:30 esiste davvero). */
    rv_alarm_cfg_t a = {.hour = 2, .minute = 30, .weekday_mask = 0x1F, .enabled = true, .volume = 50,
                        .snooze_minutes = 5};
    time_t now = local_epoch(2026, 3, 29, 12, 0); /* domenica pomeriggio */
    time_t next = rv_alarm_next_occurrence(&a, now);
    struct tm nx;
    localtime_r(&next, &nx);
    CHECK(next > now);
    CHECK(nx.tm_wday == 1);                    /* lunedì */
    CHECK(nx.tm_mday == 30 && nx.tm_mon == 2); /* 30 marzo */
    CHECK(nx.tm_hour == 2 && nx.tm_min == 30); /* orario esistente, ora legale già attiva */
}

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();

    test_validity();
    test_weekday_index();
    test_next_weekdays();
    test_next_all_days();
    test_dst_spring_forward();
    test_dst_fall_back();
    test_days_label();
    test_once_alarm();
    test_night_window();
    test_masks();
    test_occurrence_fresh();
    test_dst_with_mask();

    printf("OK: %d controlli superati\n", g_checks);
    return 0;
}
