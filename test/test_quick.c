/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/* test_quick.c — the freeform capture grammar */

#include <stdio.h>
#include <string.h>
#include "check.h"
#include "../core/quick.h"

/* Mon 26 Oct 2026 */
static daynum_t today;

static int parse(const char *line, item_t *it, char *msg, size_t n)
{
    return quick_parse(line, today, it, msg, n);
}

static void test_events(void)
{
    item_t it;
    char msg[128];

    CHECK_EQ(parse("Dentist cleaning thu 14:30 +45m @Clinic #medical", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_EVENT);
    CHECK(!strcmp(it.title, "Dentist cleaning"));
    CHECK_EQ(it.day, civil_to_days(2026, 10, 29));      /* Thursday of this ISO week */
    CHECK_EQ(it.start, 14 * 60 + 30);
    CHECK_EQ(it.dur, 45);
    CHECK(!strcmp(it.at, "Clinic"));
    CHECK(!strcmp(it.tags, "medical"));
    CHECK_EQ(msg[0], 0);
    quick_item_free(&it);

    CHECK_EQ(parse("Blood work tomorrow 8:15 #medical", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_EVENT);
    CHECK_EQ(it.day, civil_to_days(2026, 10, 27));
    CHECK_EQ(it.start, 8 * 60 + 15);
    CHECK_EQ(it.dur, 60);                               /* default */
    quick_item_free(&it);

    /* a time with no date: today */
    CHECK_EQ(parse("Standup 9:30-9:45", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, today);
    CHECK_EQ(it.start, 9 * 60 + 30);
    CHECK_EQ(it.dur, 15);
    quick_item_free(&it);

    /* multi-word date, place and who with quotes */
    CHECK_EQ(parse("Review dec 14 10:00 @\"Duluth GA\" &\"Simon Podnar\"", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 12, 14));
    CHECK(!strcmp(it.at, "Duluth GA"));
    CHECK(!strcmp(it.who, "Simon Podnar"));
    CHECK(!strcmp(it.title, "Review"));
    quick_item_free(&it);

    /* * makes an all-day event */
    CHECK_EQ(parse("Conference * 2.11", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_EVENT);
    CHECK_EQ(it.day, civil_to_days(2026, 11, 2));
    CHECK_EQ(it.start, -1);
    quick_item_free(&it);
}

static void test_todos(void)
{
    item_t it;
    char msg[128];

    CHECK_EQ(parse("Renew car insurance due:5.11 !2 #financial #car", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_TODO);
    CHECK(!strcmp(it.title, "Renew car insurance"));
    CHECK_EQ(it.day, -1);
    CHECK_EQ(it.due, civil_to_days(2026, 11, 5));
    CHECK_EQ(it.pri, 2);
    CHECK(!strcmp(it.tags, "financial car"));
    quick_item_free(&it);

    CHECK_EQ(parse("Call Simon #family", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_TODO);
    CHECK_EQ(it.day, -1);
    CHECK_EQ(it.due, -1);
    CHECK(!strcmp(it.title, "Call Simon"));
    quick_item_free(&it);

    /* a bare weekday schedules the todo */
    CHECK_EQ(parse("Pack for Ljubljana fri", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 10, 30));
    quick_item_free(&it);

    /* due:eom */
    CHECK_EQ(parse("Pay HOA due:eom #financial", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.due, civil_to_days(2026, 10, 31));
    quick_item_free(&it);
}

static void test_repeats(void)
{
    item_t it;
    char msg[128];

    CHECK_EQ(parse("Standup mon 9:30-9:45 every weekdays", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_EVENT);
    CHECK_EQ(it.day, civil_to_days(2026, 10, 26));
    CHECK_EQ(it.rep.freq, REP_WEEKLY);
    CHECK_EQ(it.rep.wdays, 0x1f);
    quick_item_free(&it);

    /* weekday list implies weekly; no date -> starts today */
    CHECK_EQ(parse("Trash out every mon", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_TODO);
    CHECK_EQ(it.day, today);
    CHECK_EQ(it.rep.freq, REP_WEEKLY);
    CHECK_EQ(it.rep.wdays, 1);
    quick_item_free(&it);

    CHECK_EQ(parse("Pay HOA due:eom every monthly #financial", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.rep.freq, REP_MONTHLY);
    CHECK_EQ(it.day, today);
    CHECK_EQ(it.due, civil_to_days(2026, 10, 31));
    quick_item_free(&it);

    /* "2 weeks" and a rewritten until date */
    CHECK_EQ(parse("Water plants every 2 weeks until 20.12", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.rep.freq, REP_WEEKLY);
    CHECK_EQ(it.rep.interval, 2);
    CHECK_EQ(it.rep.until, civil_to_days(2026, 12, 20));
    quick_item_free(&it);

    CHECK_EQ(parse("Backup every day", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.rep.freq, REP_DAILY);
    quick_item_free(&it);
}

static void test_ambiguity(void)
{
    item_t it;
    char msg[128];

    /* lone integers are never dates */
    CHECK_EQ(parse("Chapter 14 notes", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, -1);
    CHECK(!strcmp(it.title, "Chapter 14 notes"));
    quick_item_free(&it);

    /* quoting protects a date-looking word */
    CHECK_EQ(parse("\"Fish fri\" sat", &it, msg, sizeof msg), 0);
    CHECK(!strcmp(it.title, "Fish fri"));
    CHECK_EQ(it.day, civil_to_days(2026, 10, 31));      /* Saturday of this week */
    quick_item_free(&it);

    /* the first date wins; the line keeps only one */
    CHECK_EQ(parse("Flights dec 14 #family &wife", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 12, 14));
    CHECK(!strcmp(it.who, "wife"));
    quick_item_free(&it);

    /* durations need units; +2 is a relative date, +45m a duration */
    CHECK_EQ(parse("Dentist +2 15:00", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, today + 2);
    CHECK_EQ(it.dur, 60);
    quick_item_free(&it);

    /* warnings, not errors: due on an event */
    CHECK_EQ(parse("Dinner 19:00 due:eom", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_EVENT);
    CHECK_EQ(it.due, -1);
    CHECK(msg[0] != 0);
    quick_item_free(&it);
}

static void test_ranges(void)
{
    item_t it;
    char msg[128];

    CHECK_EQ(parse("Conference dec 14-16 @Vienna", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.kind, ITEM_EVENT);
    CHECK_EQ(it.start, -1);
    CHECK_EQ(it.day, civil_to_days(2026, 12, 14));
    CHECK_EQ(it.until, civil_to_days(2026, 12, 16));
    CHECK(!strcmp(it.title, "Conference"));
    quick_item_free(&it);

    CHECK_EQ(parse("Kranj 14.12.-20.12. #family", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 12, 14));
    CHECK_EQ(it.until, civil_to_days(2026, 12, 20));
    quick_item_free(&it);

    CHECK_EQ(parse("Offsite mon-wed", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 10, 26));
    CHECK_EQ(it.until, civil_to_days(2026, 10, 28));
    quick_item_free(&it);

    /* ISO dates are not spans; a bad or backward span is not a date at all */
    CHECK_EQ(parse("Dentist 2026-11-05 9:00", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 11, 5));
    CHECK_EQ(it.until, -1);
    quick_item_free(&it);
    CHECK_EQ(parse("Thing dec 16-14", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.day, civil_to_days(2026, 12, 16));       /* "dec 16" wins, "-14" is warned about */
    CHECK_EQ(it.until, -1);
    CHECK(msg[0] != 0);
    quick_item_free(&it);
}

/* capture means the future: a date without its year, month or week that has passed this
 * time round is the next one (today is Mon 26 Oct 2026) */
static void test_ahead(void)
{
    item_t it;
    char msg[128];
    struct { const char *line; int y, m, d; } cases[] = {
        { "Gym mon", 2026, 10, 26 },              /* today stays today */
        { "Gym sun", 2026, 11, 1 },               /* still this week */
        { "Dentist fri 14:30", 2026, 10, 30 },
        { "Dentist sat", 2026, 10, 31 },
        { "Flights sep 14", 2027, 9, 14 },        /* September is over: next year's */
        { "Flights 14 sep", 2027, 9, 14 },
        { "Flights 14.9.", 2027, 9, 14 },
        { "Flights 9/14", 2027, 9, 14 },
        { "Taxes apr", 2027, 4, 1 },
        { "Party oct 26", 2026, 10, 26 },         /* today */
        { "Flights 2026-09-14", 2026, 9, 14 },    /* said in full: as given */
        { "Flights sep 14 2026", 2026, 9, 14 },
        { "Report yesterday", 2026, 10, 25 },
        { "Report last fri", 2026, 10, 23 },
        { "Report -3d", 2026, 10, 23 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        CHECK_EQ(parse(cases[i].line, &it, msg, sizeof msg), 0);
        if (it.day != civil_to_days(cases[i].y, cases[i].m, cases[i].d)) printf("  ahead: %s\n", cases[i].line);
        CHECK_EQ(it.day, civil_to_days(cases[i].y, cases[i].m, cases[i].d));
        quick_item_free(&it);
    }

    /* a span that has passed moves as a whole; one across the new year works */
    CHECK_EQ(parse("Kranj 14.9.-20.9.", &it, msg, sizeof msg), 0);
    CHECK(it.day == civil_to_days(2027, 9, 14) && it.until == civil_to_days(2027, 9, 20));
    quick_item_free(&it);
    CHECK_EQ(parse("Skiing 28.12.-3.1.", &it, msg, sizeof msg), 0);
    CHECK(it.kind == ITEM_EVENT && it.day == civil_to_days(2026, 12, 28) && it.until == civil_to_days(2027, 1, 3));
    quick_item_free(&it);
    CHECK_EQ(parse("Offsite fri-mon", &it, msg, sizeof msg), 0);
    CHECK(it.day == civil_to_days(2026, 10, 30) && it.until == civil_to_days(2026, 11, 2));
    quick_item_free(&it);

    /* due: and until take dates of several words, and look ahead too */
    CHECK_EQ(parse("Renew passport due:dec 10 !1", &it, msg, sizeof msg), 0);
    CHECK(!strcmp(it.title, "Renew passport"));
    CHECK_EQ(it.due, civil_to_days(2026, 12, 10));
    CHECK_EQ(it.pri, 1);
    quick_item_free(&it);
    CHECK_EQ(parse("Pay rent due:10 dec", &it, msg, sizeof msg), 0);
    CHECK(!strcmp(it.title, "Pay rent") && it.due == civil_to_days(2026, 12, 10));
    quick_item_free(&it);
    CHECK_EQ(parse("Tax return due:apr 30 2027 #admin", &it, msg, sizeof msg), 0);
    CHECK(!strcmp(it.title, "Tax return") && it.due == civil_to_days(2027, 4, 30));
    quick_item_free(&it);
    CHECK_EQ(parse("Tax return due:apr 30", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.due, civil_to_days(2027, 4, 30));        /* April is over */
    quick_item_free(&it);
    CHECK_EQ(parse("Invoice due:fri", &it, msg, sizeof msg), 0);
    CHECK_EQ(it.due, civil_to_days(2026, 10, 30));
    quick_item_free(&it);
    CHECK_EQ(parse("Invoice due:dec 10 2", &it, msg, sizeof msg), 0);   /* a lone 2 is no year */
    CHECK(!strcmp(it.title, "Invoice 2") && it.due == civil_to_days(2026, 12, 10));
    quick_item_free(&it);
    CHECK_EQ(parse("Call bank due:fri Simon", &it, msg, sizeof msg), 0);
    CHECK(!strcmp(it.title, "Call bank Simon") && it.due == civil_to_days(2026, 10, 30));
    quick_item_free(&it);
    CHECK_EQ(parse("Water plants every mon until dec 20", &it, msg, sizeof msg), 0);
    CHECK(it.rep.freq == REP_WEEKLY && it.rep.until == civil_to_days(2026, 12, 20));
    CHECK(!strcmp(it.title, "Water plants"));
    quick_item_free(&it);
    CHECK_EQ(parse("Course every wed until 15.1. #study", &it, msg, sizeof msg), 0);
    CHECK(it.rep.until == civil_to_days(2027, 1, 15) && !strcmp(it.tags, "study"));
    quick_item_free(&it);
}

static void test_alarms(void)
{
    item_t it;
    char msg[128];
    CHECK_EQ(parse("Dentist fri 14:30 alarm:15m", &it, msg, sizeof msg), 0);
    CHECK(it.alarm_kind == ALARM_BEFORE && it.alarm_min == 15 && !strcmp(it.title, "Dentist"));
    quick_item_free(&it);
    CHECK_EQ(parse("Dentist fri 14:30 alarm:14:00", &it, msg, sizeof msg), 0);   /* a time: so many minutes before */
    CHECK(it.alarm_kind == ALARM_BEFORE && it.alarm_min == 30);
    quick_item_free(&it);
    CHECK_EQ(parse("Pay rent due:dec 10 alarm:9:00", &it, msg, sizeof msg), 0);
    CHECK(it.kind == ITEM_TODO && it.alarm_kind == ALARM_AT && it.alarm_min == 540 && !strcmp(it.title, "Pay rent"));
    quick_item_free(&it);
    CHECK_EQ(parse("Conference * dec 14 alarm:8:00", &it, msg, sizeof msg), 0);
    CHECK(it.alarm_kind == ALARM_AT && it.alarm_min == 480);
    quick_item_free(&it);
    /* what does not fit is dropped with a word, not an error */
    CHECK_EQ(parse("Pay rent due:dec 10 alarm:15m", &it, msg, sizeof msg), 0);
    CHECK(it.alarm_kind == ALARM_NONE && msg[0]);
    quick_item_free(&it);
    CHECK_EQ(parse("Read Thain alarm:9:00", &it, msg, sizeof msg), 0);
    CHECK(it.alarm_kind == ALARM_NONE && msg[0]);
    quick_item_free(&it);
    CHECK_EQ(parse("Dentist fri 14:30 alarm:16:00", &it, msg, sizeof msg), 0);
    CHECK(it.alarm_kind == ALARM_NONE && msg[0]);
    quick_item_free(&it);
    CHECK(parse("Dentist fri 14:30 alarm:soonish", &it, msg, sizeof msg) != 0);
}

static void test_errors(void)
{
    item_t it;
    char msg[128];

    CHECK_EQ(parse("", &it, msg, sizeof msg), -1);
    CHECK_EQ(parse("   ", &it, msg, sizeof msg), -1);
    CHECK_EQ(parse("#medical", &it, msg, sizeof msg), -1);          /* no title */
    CHECK_EQ(parse("due:nonsense thing", &it, msg, sizeof msg), -1);
    CHECK_EQ(parse("Gym every blurgh", &it, msg, sizeof msg), -1);
    CHECK_EQ(parse("every mon", &it, msg, sizeof msg), -1);         /* rule, no item */
}

int main(void)
{
    today = civil_to_days(2026, 10, 26);
    test_events();
    test_todos();
    test_repeats();
    test_ambiguity();
    test_ranges();
    test_ahead();
    test_alarms();
    test_errors();
    CHECK_DONE("quick");
}
