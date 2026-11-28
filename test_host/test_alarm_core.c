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

    printf("OK: %d controlli superati\n", g_checks);
    return 0;
}
