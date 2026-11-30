/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* test_remind.c — alarms: the field, and which ones fire when */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "../core/remind.h"
#include "../core/tz.h"

static int ix(store_t *st, const char *id)
{
    for (int i = 0; i < st->nitems; i++) if (!strcmp(st->items[i].id, id)) return i;
    return -1;
}

static long long at(const char *zone, int y, int m, int d, int hh, int mm)
{
    long long t = 0;
    tz_wall_to_utc(zone, y, m, d, hh, mm, &t);
    return t;
}

int main(void)
{
    /* ---- the field ---- */
    int k, m;
    CHECK(model_parse_alarm("15m", &k, &m) && k == ALARM_BEFORE && m == 15);
    CHECK(model_parse_alarm("1h30 before", &k, &m) && k == ALARM_BEFORE && m == 90);
    CHECK(model_parse_alarm("1d", &k, &m) && k == ALARM_BEFORE && m == 1440);
    CHECK(model_parse_alarm("at start", &k, &m) && k == ALARM_BEFORE && m == 0);
    CHECK(model_parse_alarm("09:00", &k, &m) && k == ALARM_AT && m == 540);
    CHECK(model_parse_alarm("On the day 8:30", &k, &m) && k == ALARM_AT && m == 510);
    CHECK(model_parse_alarm("none", &k, &m) && k == ALARM_NONE);
    CHECK(model_parse_alarm("", &k, &m) && k == ALARM_NONE);
    CHECK(!model_parse_alarm("soonish", &k, &m));
    CHECK(!model_parse_alarm("25:00", &k, &m));
    char b[64];
    model_format_alarm(ALARM_BEFORE, 15, b, sizeof b); CHECK(!strcmp(b, "15m before"));
    model_format_alarm(ALARM_BEFORE, 0, b, sizeof b);  CHECK(!strcmp(b, "at start"));
    model_format_alarm(ALARM_AT, 540, b, sizeof b);    CHECK(!strcmp(b, "on the day 09:00"));
    model_format_alarm(ALARM_NONE, 0, b, sizeof b);    CHECK(!strcmp(b, "none"));

    store_t st;
    store_init(&st, "/nonexistent/r.soon");
    store_parse(&st,
        "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\n"
        "place Duluth GA | 34.0029 -84.1446 | America/New_York\n"
        "home Kranj\n"
        "E 2026-12-07 14:30 45m Dentist\n  id: rrrr0001\n  at: Kranj\n  alarm: 15m\n\n"
        "E 2026-12-07 09:30 1h Standup\n  id: rrrr0002\n  repeat: weekly mon wed\n  skip: 2026-12-09\n  alarm: 5m\n\n"
        "E 2026-12-08 * Conference\n  id: rrrr0003\n  until: 2026-12-10\n  alarm: 08:00\n\n"
        "T 2026-12-01 Renew passport\n  id: rrrr0004\n  due: 2026-12-10\n  alarm: 09:00\n\n"
        "T 2026-12-07 Water plants\n  id: rrrr0005\n  repeat: daily\n  done: 2026-12-07 07:00\n  alarm: 07:30\n\n"
        "E 2026-12-08 10:00 1h Call with Atlanta\n  id: rrrr0006\n  at: Duluth GA\n  alarm: 1h\n\n"
        "E 2026-12-07 16:00 1h No alarm\n  id: rrrr0007\n");
    /* the store file keeps the field */
    char *txt = store_serialize(&st);
    CHECK(strstr(txt, "Dentist\n  id: rrrr0001\n  at: Kranj\n  alarm: 15m\n") && strstr(txt, "  alarm: 08:00\n"));
    free(txt);
    /* serializing sorts the items: find them by id from here on */
    int dentist = ix(&st, "rrrr0001"), standup = ix(&st, "rrrr0002"), conf = ix(&st, "rrrr0003"),
        passport = ix(&st, "rrrr0004"), plants = ix(&st, "rrrr0005"), atlanta = ix(&st, "rrrr0006");

    alarm_hit_t h[32];
    const char *L = "Europe/Ljubljana";
    /* Monday 7 Dec: standup at 09:25, dentist at 14:15 */
    int n = remind_between(&st, at(L, 2026, 12, 7, 0, 0), at(L, 2026, 12, 7, 23, 59), h, 32);
    CHECK_EQ(n, 2);
    CHECK(n == 2 && h[0].idx == standup && h[0].at == at(L, 2026, 12, 7, 9, 25) && h[0].start == at(L, 2026, 12, 7, 9, 30));
    CHECK(n == 2 && h[1].idx == dentist && h[1].at == at(L, 2026, 12, 7, 14, 15));
    /* the window is (from, to]: an alarm exactly at `from` has already gone */
    CHECK_EQ(remind_between(&st, at(L, 2026, 12, 7, 14, 15), at(L, 2026, 12, 7, 14, 16), h, 32), 0);
    CHECK_EQ(remind_between(&st, at(L, 2026, 12, 7, 14, 14), at(L, 2026, 12, 7, 14, 15), h, 32), 1);
    /* Tuesday 8 Dec: the plants (not done that day) at 07:30, the conference at 08:00 on its first
     * day only; the Atlanta call at 10:00 New York time, so 15:00 here, alarm an hour before */
    n = remind_between(&st, at(L, 2026, 12, 8, 0, 0), at(L, 2026, 12, 8, 23, 59), h, 32);
    CHECK_EQ(n, 3);
    CHECK(n == 3 && h[0].idx == plants && h[0].at == at(L, 2026, 12, 8, 7, 30));
    CHECK(n == 3 && h[1].idx == conf && h[1].at == at(L, 2026, 12, 8, 8, 0) && h[1].start == -1);
    CHECK(n == 3 && h[2].idx == atlanta && h[2].at == at("America/New_York", 2026, 12, 8, 9, 0));
    /* Wednesday 9 Dec: the standup is skipped */
    n = remind_between(&st, at(L, 2026, 12, 9, 0, 0), at(L, 2026, 12, 9, 23, 59), h, 32);
    for (int i = 0; i < n; i++) CHECK(h[i].idx != standup);
    /* Thursday 10 Dec: the passport todo fires on its due date */
    n = remind_between(&st, at(L, 2026, 12, 10, 8, 0), at(L, 2026, 12, 10, 10, 0), h, 32);
    CHECK(n >= 1 && h[0].idx == passport && h[0].at == at(L, 2026, 12, 10, 9, 0));
    /* the plants were done on the 7th: no alarm that day */
    n = remind_between(&st, at(L, 2026, 12, 7, 7, 0), at(L, 2026, 12, 7, 8, 0), h, 32);
    CHECK_EQ(n, 0);
    /* done todos are quiet */
    st.items[passport].done_day = civil_to_days(2026, 12, 5);
    CHECK_EQ(remind_between(&st, at(L, 2026, 12, 10, 8, 0), at(L, 2026, 12, 10, 10, 0), h, 32), 0);
    st.items[passport].done_day = -1;
    /* a moved occurrence carries the alarm and fires at its new time; the series is quiet that day */
    item_t ov;
    CHECK(item_occurrence_copy(&st.items[standup], civil_to_days(2026, 12, 14), &ov));
    ov.start = 15 * 60;
    store_add_override(&st, standup, &ov);
    free(ov.title); free(ov.extra);
    n = remind_between(&st, at(L, 2026, 12, 14, 0, 0), at(L, 2026, 12, 14, 23, 59), h, 32);
    int moved = 0, series = 0;
    for (int i = 0; i < n; i++) { if (h[i].at == at(L, 2026, 12, 14, 14, 55)) moved++; if (h[i].at == at(L, 2026, 12, 14, 9, 25)) series++; }
    CHECK(moved == 1 && series == 0);

    /* what a notification says */
    n = remind_between(&st, at(L, 2026, 12, 7, 14, 0), at(L, 2026, 12, 7, 14, 30), h, 32);
    char t[128], bd[128];
    remind_describe(&st, &h[0], h[0].at, t, sizeof t, bd, sizeof bd);
    CHECK(!strcmp(t, "14:30 Dentist") && !strcmp(bd, "in 15 min  @Kranj"));
    n = remind_between(&st, at(L, 2026, 12, 10, 8, 0), at(L, 2026, 12, 10, 10, 0), h, 32);
    remind_describe(&st, &h[0], h[0].at, t, sizeof t, bd, sizeof bd);
    CHECK(!strcmp(t, "Renew passport") && !strcmp(bd, "due 2026-12-10"));
    store_free(&st);
    CHECK_DONE("remind");
}
