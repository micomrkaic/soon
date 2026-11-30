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

#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "../core/codecs.h"
#include "../core/contacts.h"
#include "../core/text.h"
#include <stdio.h>

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

static int count_of(const char *hay, const char *needle)
{
    int n = 0;
    for (const char *p = hay; (p = strstr(p, needle)) != NULL; p += strlen(needle)) n++;
    return n;
}

static const char *agenda =
    "place Alexandria VA | 38.8048 -77.0469 | America/New_York\n"
    "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\n"
    "home Alexandria VA\n"
    "loc 2026-09-14 Kranj\n"
    "loc 2026-09-28 Alexandria VA\n\n"
    "E 2026-09-15 09:00 1h30 Kava z Aljošo\n  id: aaaa0001\n  at: Kranj\n  tags: friends paper\n  note: Cankarjeva, first floor.\n  note: Ask about the draft.\n  who: Aljoša\n\n"
    "E 2026-08-28 * Duluth weekend\n  id: aaaa0002\n  until: 2026-08-30\n\n"
    "E 2026-08-27 14:00 45m Review; with, commas\\backslash\n  id: aaaa0003\n\n"
    "T 2026-09-20 Renew passport\n  id: aaaa0004\n  due: 2026-10-01\n  pri: 1\n  tags: admin\n\n"
    "T - Read Thain ch. 6\n  id: aaaa0005\n  done: 2026-08-25 22:10\n\n"
    "T 2026-09-16 Cancelled thing\n  id: aaaa0006\n  status: cancelled\n";

static item_t *by_id(store_t *st, const char *id)
{
    for (int i = 0; i < st->nitems; i++) if (!strcmp(st->items[i].id, id)) return &st->items[i];
    return NULL;
}

static void load(store_t *st)
{
    store_init(st, "/nonexistent/a.soon");
    store_parse(st, agenda);
}

int main(void)
{
    /* ---- org ---- */
    {
        store_t st;
        load(&st);
        char *org = org_export(&st);
        CHECK(strstr(org, "* Kava z Aljošo  :friends:paper:\n  <2026-09-15 Tue 09:00-10:30>\n") != NULL);
        CHECK(strstr(org, "* Duluth weekend\n  <2026-08-28 Fri>--<2026-08-30 Sun>\n") != NULL);
        CHECK(strstr(org, "* TODO [#A] Renew passport  :admin:\n  SCHEDULED: <2026-09-20 Sun> DEADLINE: <2026-10-01 Thu>\n") != NULL);
        CHECK(strstr(org, "* DONE Read Thain ch. 6\n  CLOSED: [2026-08-25 Tue 22:10]\n") != NULL);
        CHECK(strstr(org, "* CANCELLED Cancelled thing\n") != NULL);
        CHECK(strstr(org, "  :ID: aaaa0001\n  :LOCATION: Kranj\n  :WHO: Aljoša\n") != NULL);
        CHECK(strstr(org, "  Cankarjeva, first floor.\n  Ask about the draft.\n") != NULL);

        /* re-import into an empty store reproduces the items */
        store_t st2;
        store_init(&st2, "/nonexistent/b.soon");
        import_report_t rep;
        int n = org_import(&st2, org, &rep);
        CHECK_EQ(n, 6);
        CHECK_EQ(rep.added, 6);
        CHECK_EQ(rep.warnings, 0);
        item_t *e = by_id(&st2, "aaaa0001");
        CHECK(e && e->kind == ITEM_EVENT && e->day == civil_to_days(2026, 9, 15) && e->start == 540 && e->dur == 90);
        CHECK(e && !strcmp(e->title, "Kava z Aljošo") && !strcmp(e->at, "Kranj") && !strcmp(e->who, "Aljoša"));
        CHECK(e && !strcmp(e->tags, "friends paper"));
        CHECK(e && !strcmp(e->note, "Cankarjeva, first floor.\nAsk about the draft."));
        item_t *w = by_id(&st2, "aaaa0002");
        CHECK(w && w->start < 0 && w->until == civil_to_days(2026, 8, 30));
        item_t *t = by_id(&st2, "aaaa0004");
        CHECK(t && t->kind == ITEM_TODO && t->day == civil_to_days(2026, 9, 20) && t->due == civil_to_days(2026, 10, 1) && t->pri == 1 && t->done_day < 0);
        item_t *d = by_id(&st2, "aaaa0005");
        CHECK(d && d->day < 0 && d->done_day == civil_to_days(2026, 8, 25) && d->done_min == 22 * 60 + 10);
        item_t *c = by_id(&st2, "aaaa0006");
        CHECK(c && c->status && !strcmp(c->status, "cancelled"));

        /* importing again updates, never duplicates */
        n = org_import(&st2, org, &rep);
        CHECK_EQ(rep.added, 0);
        CHECK_EQ(rep.updated, 6);
        CHECK_EQ(st2.nitems, 6);

        /* the export of the re-import is identical */
        char *org2 = org_export(&st2);
        CHECK(!strcmp(org, org2));

        /* foreign org: keywords, priorities, repeater warning, plain headline skipped, tags */
        const char *foreign =
            "* Notes\nsome text\n"
            "** TODO [#B] Buy milk :home:errand:\n   SCHEDULED: <2026-09-01 Tue +1w>\n"
            "** NEXT Call the bank\n   DEADLINE: <2026-09-03 Thu>\n"
            "* Dentist <2026-09-02 Wed 11:00-13:00>\n"
            "* Conference\n  <2026-10-05 Mon>--<2026-10-07 Wed>\n";
        n = org_import(&st2, foreign, &rep);
        CHECK_EQ(rep.added, 4);
        CHECK_EQ(rep.skipped, 1);
        CHECK_EQ(rep.warnings, 0);
        int found = 0;
        for (int i = 0; i < st2.nitems; i++) {
            item_t *x = &st2.items[i];
            if (x->title && !strcmp(x->title, "Buy milk")) { found++; CHECK(x->kind == ITEM_TODO && x->pri == 2 && !strcmp(x->tags, "home errand") && x->day == civil_to_days(2026, 9, 1)); CHECK(x->rep.freq == REP_WEEKLY && x->rep.interval == 1); }
            if (x->title && !strcmp(x->title, "Call the bank")) { found++; CHECK(x->kind == ITEM_TODO && x->due == civil_to_days(2026, 9, 3)); }
            if (x->title && !strcmp(x->title, "Dentist")) { found++; CHECK(x->kind == ITEM_EVENT && x->start == 660 && x->dur == 120); }
            if (x->title && !strcmp(x->title, "Conference")) { found++; CHECK(x->kind == ITEM_EVENT && x->start < 0 && x->until == civil_to_days(2026, 10, 7)); }
        }
        CHECK_EQ(found, 4);
        free(org); free(org2);
        store_free(&st); store_free(&st2);
    }

    /* ---- ics ---- */
    {
        store_t st;
        load(&st);
        long long now = (long long)civil_to_days(2026, 8, 27) * 86400 + 12 * 3600;
        char *ics = ics_export(&st, now);
        CHECK(strstr(ics, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n") != NULL);
        /* wall clock of the event's zone with a TZID: 09:00 in Kranj, 14:00 in Alexandria */
        CHECK(strstr(ics, "DTSTART;TZID=Europe/Ljubljana:20260915T090000\r\nDTEND;TZID=Europe/Ljubljana:20260915T103000\r\n") != NULL);
        CHECK(strstr(ics, "DTSTART;TZID=America/New_York:20260827T140000\r\nDTEND;TZID=America/New_York:20260827T144500\r\n") != NULL);
        /* each zone used gets a VTIMEZONE, ahead of the components */
        CHECK(strstr(ics, "BEGIN:VTIMEZONE\r\nTZID:Europe/Ljubljana\r\n") != NULL);
        CHECK(strstr(ics, "BEGIN:VTIMEZONE\r\nTZID:America/New_York\r\n") != NULL);
        CHECK(strstr(ics, "END:VTIMEZONE") < strstr(ics, "BEGIN:VEVENT"));
        CHECK(strstr(ics, "DTSTART;VALUE=DATE:20260828\r\nDTEND;VALUE=DATE:20260831\r\n") != NULL);
        CHECK(strstr(ics, "SUMMARY:Review\\; with\\, commas\\\\backslash\r\n") != NULL);
        CHECK(strstr(ics, "DESCRIPTION:Cankarjeva\\, first floor.\\nAsk about the draft.\r\n") != NULL);
        CHECK(strstr(ics, "CATEGORIES:friends,paper\r\n") != NULL);
        CHECK(strstr(ics, "BEGIN:VTODO\r\nUID:soon-aaaa0004\r\n") != NULL);
        CHECK(strstr(ics, "DUE;VALUE=DATE:20261001\r\n") != NULL);
        CHECK(strstr(ics, "PRIORITY:1\r\n") != NULL);
        CHECK(strstr(ics, "STATUS:COMPLETED\r\n") != NULL);
        CHECK(strstr(ics, "STATUS:CANCELLED\r\n") != NULL);
        /* no line longer than 75 octets */
        int longest = 0, cur = 0;
        for (const char *p = ics; *p; p++) { if (*p == '\n') { if (cur > longest) longest = cur; cur = 0; } else if (*p != '\r') cur++; }
        CHECK(longest <= 75);

        store_t st2;
        store_init(&st2, "/nonexistent/c.soon");
        store_parse(&st2, "place Alexandria VA | 38.8048 -77.0469 | America/New_York\nplace Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Alexandria VA\nloc 2026-09-14 Kranj\nloc 2026-09-28 Alexandria VA\n");
        import_report_t rep;
        int n = ics_import(&st2, ics, &rep);
        CHECK_EQ(n, 6);
        CHECK_EQ(rep.added, 6);
        item_t *e = by_id(&st2, "aaaa0001");
        CHECK(e && e->day == civil_to_days(2026, 9, 15) && e->start == 540 && e->dur == 90);   /* back to 09:00 Kranj wall clock */
        CHECK(e && !strcmp(e->note, "Cankarjeva, first floor.\nAsk about the draft.") && !strcmp(e->tags, "friends paper"));
        item_t *r = by_id(&st2, "aaaa0003");
        CHECK(r && r->start == 840 && r->dur == 45 && !strcmp(r->title, "Review; with, commas\\backslash"));
        item_t *w = by_id(&st2, "aaaa0002");
        CHECK(w && w->start < 0 && w->day == civil_to_days(2026, 8, 28) && w->until == civil_to_days(2026, 8, 30));
        item_t *t = by_id(&st2, "aaaa0004");
        CHECK(t && t->kind == ITEM_TODO && t->due == civil_to_days(2026, 10, 1) && t->pri == 1 && t->done_day < 0);
        item_t *d = by_id(&st2, "aaaa0005");
        CHECK(d && d->done_day == civil_to_days(2026, 8, 25) && d->done_min == 22 * 60 + 10);
        n = ics_import(&st2, ics, &rep);
        CHECK_EQ(rep.updated, 6);
        CHECK_EQ(st2.nitems, 6);
        char *ics2 = ics_export(&st2, now);
        CHECK(!strcmp(ics, ics2));

        /* foreign ics: TZID, DURATION, floating, RRULE kept with a warning, long UID preserved for re-import */
        const char *foreign =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:x\r\n"
            "BEGIN:VEVENT\r\nUID:1234567890@google.com\r\nDTSTART;TZID=Europe/Berlin:20260916T100000\r\nDURATION:PT2H\r\n"
            "SUMMARY:Berlin call\r\nRRULE:FREQ=WEEKLY;COUNT=4\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:float@x\r\nDTSTART:20260918T083000\r\nDTEND:20260918T090000\r\nSUMMARY:Floating\r\nEND:VEVENT\r\n"
            "BEGIN:VTODO\r\nUID:todo@x\r\nSUMMARY:Pay tax\r\nDUE;VALUE=DATE:20261015\r\nPRIORITY:5\r\nSTATUS:NEEDS-ACTION\r\nEND:VTODO\r\n"
            "END:VCALENDAR\r\n";
        n = ics_import(&st2, foreign, &rep);
        CHECK_EQ(rep.added, 3);
        CHECK_EQ(rep.warnings, 0);
        int found = 0;
        for (int i = 0; i < st2.nitems; i++) {
            item_t *x = &st2.items[i];
            if (x->title && !strcmp(x->title, "Berlin call")) {
                found++;
                /* 10:00 Berlin (CEST) on a Kranj day = 10:00 Kranj (same zone), 2 h */
                CHECK(x->day == civil_to_days(2026, 9, 16) && x->start == 600 && x->dur == 120);
                CHECK(x->rep.freq == REP_WEEKLY && x->rep.count == 4 && x->rep.interval == 1);
                CHECK(x->extra && strstr(x->extra, "  uid: 1234567890@google.com") && !strstr(x->extra, "rrule"));
            }
            if (x->title && !strcmp(x->title, "Floating")) { found++; CHECK(x->start == 510 && x->dur == 30); }
            if (x->title && !strcmp(x->title, "Pay tax")) { found++; CHECK(x->kind == ITEM_TODO && x->due == civil_to_days(2026, 10, 15) && x->pri == 3); }
        }
        CHECK_EQ(found, 3);
        n = ics_import(&st2, foreign, &rep);
        CHECK_EQ(rep.added, 0);
        CHECK_EQ(rep.updated, 3);
        free(ics); free(ics2);
        store_free(&st); store_free(&st2);
    }

    /* ---- recurrence through both codecs ---- */
    {
        store_t st;
        store_init(&st, "/nonexistent/rr.soon");
        store_parse(&st, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n"
                         "E 2026-09-02 10:00 1h Weekly sync\n  id: rrrr0001\n  repeat: weekly mon wed every 2 until 2026-12-31\n  skip: 2026-09-16\n\n"
                         "E 2026-09-09 * Board\n  id: rrrr0002\n  repeat: monthly 2nd wed count 6\n\n"
                         "T 2026-09-07 Water plants\n  id: rrrr0003\n  repeat: daily every 3\n");
        long long now = (long long)civil_to_days(2026, 8, 27) * 86400;
        char *ics = ics_export(&st, now);
        /* UNTIL is a UTC date-time with a timed DTSTART: 10:00 CET on 31 Dec is 09:00Z */
        CHECK(strstr(ics, "RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE;UNTIL=20261231T090000Z\r\n") != NULL);
        CHECK(strstr(ics, "EXDATE;TZID=Europe/Ljubljana:20260916T100000\r\n") != NULL);
        /* the series keeps 10:00 local across the October change: DTSTART is wall clock, not UTC */
        CHECK(strstr(ics, "DTSTART;TZID=Europe/Ljubljana:20260902T100000\r\n") != NULL);
        /* the VTIMEZONE carries this year's EU rules */
        CHECK(strstr(ics, "BEGIN:DAYLIGHT\r\nDTSTART:20260329T020000\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\r\nTZOFFSETFROM:+0100\r\nTZOFFSETTO:+0200\r\nTZNAME:CEST\r\nEND:DAYLIGHT\r\n") != NULL);
        CHECK(strstr(ics, "BEGIN:STANDARD\r\nDTSTART:20261025T030000\r\nRRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\r\nTZOFFSETFROM:+0200\r\nTZOFFSETTO:+0100\r\nTZNAME:CET\r\nEND:STANDARD\r\n") != NULL);
        /* all-day and todo rules keep a DATE UNTIL */
        CHECK(strstr(ics, "RRULE:FREQ=MONTHLY;BYDAY=2WE;COUNT=6\r\n") != NULL);
        CHECK(strstr(ics, "RRULE:FREQ=MONTHLY;BYDAY=2WE;COUNT=6\r\n") != NULL);
        CHECK(strstr(ics, "RRULE:FREQ=DAILY;INTERVAL=3\r\n") != NULL);
        store_t st2;
        store_init(&st2, "/nonexistent/rr2.soon");
        store_parse(&st2, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        import_report_t rep;
        ics_import(&st2, ics, &rep);
        CHECK_EQ(rep.added, 3);
        item_t *e = by_id(&st2, "rrrr0001");
        CHECK(e && e->rep.freq == REP_WEEKLY && e->rep.interval == 2 && e->rep.wdays == 0x5 && e->rep.until == civil_to_days(2026, 12, 31));
        CHECK(e && e->nskips == 1 && e->skips[0] == civil_to_days(2026, 9, 16));
        item_t *bd = by_id(&st2, "rrrr0002");
        CHECK(bd && bd->rep.freq == REP_MONTHLY && bd->rep.nth == 2 && bd->rep.nth_wday == 2 && bd->rep.count == 6);
        char *ics2 = ics_export(&st2, now);
        CHECK(!strcmp(ics, ics2));
        /* a rule we cannot express is kept as text, with a warning */
        const char *complex = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:c@x\r\nDTSTART:20260901T100000Z\r\nSUMMARY:Complex\r\nRRULE:FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        ics_import(&st2, complex, &rep);
        CHECK_EQ(rep.warnings, 1);
        int found = 0;
        for (int i = 0; i < st2.nitems; i++) if (st2.items[i].title && !strcmp(st2.items[i].title, "Complex")) { found++; CHECK(st2.items[i].rep.freq == REP_NONE && st2.items[i].extra && strstr(st2.items[i].extra, "  rrule: FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1")); }
        CHECK_EQ(found, 1);
        /* org: simple repeaters in the stamp, the full rule as a property; round trip */
        char *org = org_export(&st);
        CHECK(strstr(org, "  <2026-09-09 Wed>\n") != NULL);                          /* nth-weekday rule has no org repeater */
        CHECK(strstr(org, "  :REPEAT: monthly 2nd wed count 6\n") != NULL);
        CHECK(strstr(org, "SCHEDULED: <2026-09-07 Mon +3d>\n") != NULL);
        CHECK(strstr(org, "  :REPEAT: weekly mon wed every 2 until 2026-12-31\n  :SKIP: 2026-09-16 \n") != NULL);
        store_t st3;
        store_init(&st3, "/nonexistent/rr3.soon");
        org_import(&st3, org, &rep);
        CHECK_EQ(rep.added, 3);
        e = by_id(&st3, "rrrr0001");
        CHECK(e && e->rep.freq == REP_WEEKLY && e->rep.interval == 2 && e->rep.wdays == 0x5 && e->nskips == 1);
        item_t *w = by_id(&st3, "rrrr0003");
        CHECK(w && w->rep.freq == REP_DAILY && w->rep.interval == 3);
        char *org2 = org_export(&st3);
        CHECK(!strcmp(org, org2));
        free(ics); free(ics2); free(org); free(org2);
        store_free(&st); store_free(&st2); store_free(&st3);
    }

    /* ---- time zones: UNTIL across the UTC date line, US rules, a zone without DST ---- */
    {
        store_t st;
        store_init(&st, "/nonexistent/tz.soon");
        store_parse(&st, "place Duluth GA | 34.0029 -84.1446 | America/New_York\nplace Tokyo | 35.6762 139.6503 | Asia/Tokyo\nhome Duluth GA\n"
                         "E 2026-10-05 21:00 1h Evening class\n  id: tttt0001\n  repeat: weekly mon until 2026-12-14\n\n"
                         "E 2026-11-10 09:00 30m Tokyo call\n  id: tttt0002\n  at: Tokyo\n");
        long long now = (long long)civil_to_days(2026, 8, 27) * 86400;
        char *ics = ics_export(&st, now);
        CHECK(strstr(ics, "DTSTART;TZID=America/New_York:20261005T210000\r\n") != NULL);
        /* 21:00 EST on 14 Dec is 02:00Z on the 15th */
        CHECK(strstr(ics, "UNTIL=20261215T020000Z\r\n") != NULL);
        CHECK(strstr(ics, "DTSTART:20260308T020000\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\nTZOFFSETFROM:-0500\r\nTZOFFSETTO:-0400\r\n") != NULL);
        CHECK(strstr(ics, "DTSTART:20261101T020000\r\nRRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU\r\nTZOFFSETFROM:-0400\r\nTZOFFSETTO:-0500\r\n") != NULL);
        CHECK(strstr(ics, "TZID:Asia/Tokyo\r\nBEGIN:STANDARD\r\nDTSTART:19700101T000000\r\nTZOFFSETFROM:+0900\r\nTZOFFSETTO:+0900\r\n") != NULL);
        CHECK(strstr(ics, "DTSTART;TZID=Asia/Tokyo:20261110T090000\r\n") != NULL);
        /* back in: the until day is the local 14 Dec, not the UTC 15th */
        store_t st2;
        store_init(&st2, "/nonexistent/tz2.soon");
        store_parse(&st2, "place Duluth GA | 34.0029 -84.1446 | America/New_York\nplace Tokyo | 35.6762 139.6503 | Asia/Tokyo\nhome Duluth GA\n");
        import_report_t rep;
        ics_import(&st2, ics, &rep);
        CHECK_EQ(rep.added, 2);
        CHECK_EQ(rep.warnings, 0);
        item_t *e = by_id(&st2, "tttt0001");
        CHECK(e && e->start == 21 * 60 && e->rep.until == civil_to_days(2026, 12, 14));
        char *ics2 = ics_export(&st2, now);
        CHECK(ics2 && strstr(ics2, "UNTIL=20261215T020000Z\r\n") != NULL);
        item_t *tk = by_id(&st2, "tttt0002");
        CHECK(tk && tk->day == civil_to_days(2026, 11, 10) && tk->start == 9 * 60);   /* stays 09:00 in Tokyo */
        CHECK(ics2 && !strcmp(ics, ics2));
        free(ics); free(ics2);
        store_free(&st); store_free(&st2);
    }

    /* ---- an iPhone calendar: kept properties and alarms, a moved occurrence ---- */
    {
        char *ios = slurp("test/data/ios-series.ics");
        CHECK(ios != NULL);
        store_t st;
        store_init(&st, "/nonexistent/ios.soon");
        store_parse(&st, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        import_report_t rep;
        ics_import(&st, ios ? ios : "", &rep);
        CHECK_EQ(rep.added, 2);
        CHECK_EQ(rep.warnings, 0);
        CHECK_EQ(st.nitems, 2);
        item_t *m = NULL, *o = NULL;
        for (int i = 0; i < st.nitems; i++) {
            if (!strcmp(st.items[i].title, "Weekly sync")) m = &st.items[i];
            if (!strcmp(st.items[i].title, "Weekly sync (moved)")) o = &st.items[i];
        }
        CHECK(m && o);
        if (m && o) {
            /* the alarm's DESCRIPTION is not the event's */
            CHECK(!strcmp(m->note, "Agenda in the shared doc"));
            CHECK(m->start == 570 && m->rep.freq == REP_WEEKLY && m->rep.until == civil_to_days(2026, 11, 30));
            /* the moved occurrence replaces 19 Oct on the series */
            CHECK(item_skipped(m, civil_to_days(2026, 10, 19)));
            CHECK(o->day == civil_to_days(2026, 10, 19) && o->start == 900 && o->dur == 60 && o->rep.freq == REP_NONE);
            CHECK(o->extra && strstr(o->extra, "  series: 5E1B0C2A-7F3D-4C5B-9A61-2D8E4F7A1B3C"));
            CHECK(o->extra && strstr(o->extra, "  recurrence-id: 2026-10-19"));
            CHECK(m->extra && strstr(m->extra, "  ics: X-APPLE-TRAVEL-ADVISORY-BEHAVIOR:AUTOMATIC"));
            /* the phone's alarm, 15 minutes before, is read as soon's alarm field */
            CHECK(m->alarm_kind == ALARM_BEFORE && m->alarm_min == 15);
            CHECK(m->extra && !strstr(m->extra, "VALARM"));
            CHECK(m->extra && !strstr(m->extra, "DTSTAMP") && !strstr(m->extra, "LAST-MODIFIED"));
        }
        /* the store file carries all of it */
        char *text = store_serialize(&st);
        store_t st1;
        store_init(&st1, "/nonexistent/ios1.soon");
        store_parse(&st1, text);
        long long now = (long long)civil_to_days(2026, 9, 20) * 86400;
        char *ics = ics_export(&st1, now);
        CHECK(count_of(ics, "UID:5E1B0C2A-7F3D-4C5B-9A61-2D8E4F7A1B3C\r\n") == 2);
        CHECK(strstr(ics, "RECURRENCE-ID;TZID=Europe/Ljubljana:20261019T093000\r\n") != NULL);
        CHECK(strstr(ics, "EXDATE") == NULL);                 /* replaced, not removed */
        CHECK(strstr(ics, "BEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:Weekly sync\r\nTRIGGER:-PT15M\r\nEND:VALARM\r\n") != NULL);
        CHECK(strstr(ics, "X-APPLE-TRAVEL-ADVISORY-BEHAVIOR:AUTOMATIC\r\n") != NULL);
        CHECK(strstr(ics, "SEQUENCE:1\r\n") != NULL && strstr(ics, "CREATED:20260901T080000Z\r\n") != NULL);
        /* soon's ids are not leaked as UIDs for foreign items */
        CHECK(strstr(ics, "UID:soon-") == NULL);
        /* idempotent: re-import into the same store changes nothing, a fresh store gives the same file */
        ics_import(&st1, ics, &rep);
        CHECK_EQ(rep.added, 0);
        CHECK_EQ(rep.updated, 2);
        CHECK_EQ(st1.nitems, 2);
        char *ics2 = ics_export(&st1, now);
        CHECK(!strcmp(ics, ics2));
        store_t st2;
        store_init(&st2, "/nonexistent/ios2.soon");
        store_parse(&st2, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        ics_import(&st2, ics, &rep);
        CHECK_EQ(st2.nitems, 2);
        char *ics3 = ics_export(&st2, now);
        CHECK(!strcmp(ics, ics3));
        /* deleting the series takes its moved occurrence with it */
        for (int i = 0; i < st2.nitems; i++) if (!strcmp(st2.items[i].title, "Weekly sync")) { store_delete_series(&st2, i); break; }
        CHECK_EQ(st2.nitems, 0);
        free(ios); free(text); free(ics); free(ics2); free(ics3);
        store_free(&st); store_free(&st1); store_free(&st2);
    }

    /* ---- soon-only fields: place coordinates, per-occurrence done, kept complex rules ---- */
    {
        store_t st;
        store_init(&st, "/nonexistent/x.soon");
        store_parse(&st, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nplace Tokyo | 35.6762 139.6503 | Asia/Tokyo\nhome Kranj\n"
                         "E 2026-11-10 09:00 30m Tokyo call\n  id: xxxx0001\n  at: Tokyo\n  pri: 2\n  who: Aljoša\n\n"
                         "T 2026-09-07 Water plants\n  id: xxxx0002\n  repeat: weekly mon thu\n  done: 2026-09-10 08:15\n\n"
                         "E 2026-09-30 10:00 1h Last weekday\n  id: xxxx0003\n  rrule: FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1\n");
        long long now = (long long)civil_to_days(2026, 9, 1) * 86400;
        char *ics = ics_export(&st, now);
        CHECK(strstr(ics, "X-SOON-PLACE:35.6762 139.6503 Asia/Tokyo\r\n") != NULL);
        CHECK(strstr(ics, "PRIORITY:3\r\n") != NULL);               /* events carry priority too */
        CHECK(strstr(ics, "X-SOON-DONE:2026-09-10 08:15\r\nSTATUS:NEEDS-ACTION\r\n") != NULL);
        CHECK(strstr(ics, "COMPLETED:") == NULL);                    /* the series is not complete */
        CHECK(strstr(ics, "RRULE:FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1\r\n") != NULL);
        /* another machine that has never heard of Tokyo */
        store_t st2;
        store_init(&st2, "/nonexistent/x2.soon");
        store_parse(&st2, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        import_report_t rep;
        ics_import(&st2, ics, &rep);
        const place_t *tk = store_find_place(&st2, "Tokyo");
        CHECK(tk && tk->zone && !strcmp(tk->zone, "Asia/Tokyo") && tk->lat > 35.67 && tk->lat < 35.68);
        item_t *c = by_id(&st2, "xxxx0001");
        CHECK(c && c->start == 540 && c->day == civil_to_days(2026, 11, 10) && c->pri == 2 && !strcmp(c->who, "Aljoša"));
        item_t *w = by_id(&st2, "xxxx0002");
        CHECK(w && w->done_day == civil_to_days(2026, 9, 10) && w->done_min == 495 && w->rep.freq == REP_WEEKLY);
        CHECK(w && !todo_done_on(w, civil_to_days(2026, 9, 14)) && todo_done_on(w, civil_to_days(2026, 9, 10)));
        char *ics2 = ics_export(&st2, now);
        CHECK(!strcmp(ics, ics2));
        free(ics); free(ics2);
        store_free(&st); store_free(&st2);
    }

    /* ---- alarms: read into the field where soon can say them, kept verbatim where not ---- */
    {
        store_t st;
        store_init(&st, "/nonexistent/al.soon");
        store_parse(&st, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        const char *in =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
            /* all-day, 08:00 on the day */
            "BEGIN:VEVENT\r\nUID:a1@x\r\nDTSTART;VALUE=DATE:20261208\r\nDTEND;VALUE=DATE:20261209\r\nSUMMARY:Conference\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT8H\r\nDESCRIPTION:x\r\nEND:VALARM\r\nEND:VEVENT\r\n"
            /* all-day, the day before at 09:00: soon cannot say that, so it is kept */
            "BEGIN:VEVENT\r\nUID:a2@x\r\nDTSTART;VALUE=DATE:20261211\r\nSUMMARY:Party\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT15H\r\nDESCRIPTION:x\r\nEND:VALARM\r\nEND:VEVENT\r\n"
            /* a reminder the way iOS writes it: an instant on the due day */
            "BEGIN:VTODO\r\nUID:a3@x\r\nSUMMARY:Renew passport\r\nDUE;VALUE=DATE:20261210\r\nSTATUS:NEEDS-ACTION\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER;VALUE=DATE-TIME:20261210T080000Z\r\nDESCRIPTION:Reminder\r\nEND:VALARM\r\nEND:VTODO\r\n"
            /* two alarms: the first is read, the second kept; an email alarm is never read */
            "BEGIN:VEVENT\r\nUID:a4@x\r\nDTSTART;TZID=Europe/Ljubljana:20261207T143000\r\nDTEND;TZID=Europe/Ljubljana:20261207T151500\r\nSUMMARY:Dentist\r\n"
            "BEGIN:VALARM\r\nACTION:EMAIL\r\nTRIGGER:-P1D\r\nEND:VALARM\r\n"
            "BEGIN:VALARM\r\nACTION:AUDIO\r\nTRIGGER:-PT30M\r\nEND:VALARM\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT5M\r\nDESCRIPTION:x\r\nEND:VALARM\r\nEND:VEVENT\r\n"
            "END:VCALENDAR\r\n";
        import_report_t rep;
        ics_import(&st, in, &rep);
        CHECK_EQ(rep.added, 4);
        item_t *c = NULL, *pa = NULL, *pp = NULL, *de = NULL;
        for (int i = 0; i < st.nitems; i++) {
            const char *t = st.items[i].title;
            if (!strcmp(t, "Conference")) c = &st.items[i];
            if (!strcmp(t, "Party")) pa = &st.items[i];
            if (!strcmp(t, "Renew passport")) pp = &st.items[i];
            if (!strcmp(t, "Dentist")) de = &st.items[i];
        }
        CHECK(c && c->alarm_kind == ALARM_AT && c->alarm_min == 8 * 60 && (!c->extra || !strstr(c->extra, "VALARM")));
        CHECK(pa && pa->alarm_kind == ALARM_NONE && pa->extra && strstr(pa->extra, "  ics: BEGIN:VALARM\n  ics: ACTION:DISPLAY\n  ics: TRIGGER:-PT15H\n"));
        CHECK(pp && pp->alarm_kind == ALARM_AT && pp->alarm_min == 9 * 60);   /* 08:00Z is 09:00 in Kranj */
        CHECK(de && de->alarm_kind == ALARM_BEFORE && de->alarm_min == 30);
        CHECK(de && de->extra && strstr(de->extra, "ACTION:EMAIL") && strstr(de->extra, "TRIGGER:-PT5M") && !strstr(de->extra, "-PT30M"));
        /* out again */
        long long now = (long long)civil_to_days(2026, 12, 1) * 86400;
        char *ics = ics_export(&st, now);
        CHECK(strstr(ics, "SUMMARY:Conference\r\n") && strstr(ics, "DESCRIPTION:Conference\r\nTRIGGER:PT8H0M\r\n"));
        CHECK(strstr(ics, "DESCRIPTION:Renew passport\r\nTRIGGER;VALUE=DATE-TIME:20261210T080000Z\r\n"));
        CHECK(strstr(ics, "DESCRIPTION:Dentist\r\nTRIGGER:-PT30M\r\n") && strstr(ics, "TRIGGER:-PT5M\r\n"));
        CHECK(strstr(ics, "TRIGGER:-PT15H\r\n"));
        /* and a fresh store reads back the same */
        store_t st2;
        store_init(&st2, "/nonexistent/al2.soon");
        store_parse(&st2, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        ics_import(&st2, ics, &rep);
        char *ics2 = ics_export(&st2, now);
        CHECK(!strcmp(ics, ics2));
        /* a repeating todo's alarm is relative to its start date; at start for a timed event */
        store_t st3;
        store_init(&st3, "/nonexistent/al3.soon");
        store_parse(&st3, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n"
                          "T 2026-12-07 Water plants\n  id: aaaa0001\n  repeat: daily\n  alarm: 07:30\n\n"
                          "E 2026-12-07 10:00 1h Call\n  id: aaaa0002\n  alarm: 0m\n");
        char *ics3 = ics_export(&st3, now);
        CHECK(strstr(ics3, "DESCRIPTION:Water plants\r\nTRIGGER:PT7H30M\r\n") && strstr(ics3, "DESCRIPTION:Call\r\nTRIGGER:PT0S\r\n"));
        store_t st4;
        store_init(&st4, "/nonexistent/al4.soon");
        store_parse(&st4, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        ics_import(&st4, ics3, &rep);
        item_t *w = by_id(&st4, "aaaa0001"), *ca = by_id(&st4, "aaaa0002");
        CHECK(w && w->alarm_kind == ALARM_AT && w->alarm_min == 450);
        CHECK(ca && ca->alarm_kind == ALARM_BEFORE && ca->alarm_min == 0);
        free(ics); free(ics2); free(ics3);
        store_free(&st); store_free(&st2); store_free(&st3); store_free(&st4);
    }

    /* ---- contacts and vCard ---- */
    {
        contacts_t cs;
        contacts_init(&cs, "/nonexistent/c.soon");
        contacts_parse(&cs, "C Simon Podnar\n  id: cccc0001\n  phone: +386 41 123 456\n  email: simon@example.si\n  place: Ljubljana\n  tags: friend neurology\n  note: Dentist referral.\n\nC Aljoša\n  phone: +386 31 000 000\n");
        CHECK_EQ(cs.n, 2);
        const contact_t *c = contacts_find(&cs, "simon");
        CHECK(c && !strcmp(c->name, "Simon Podnar") && !strcmp(c->phone, "+386 41 123 456"));
        CHECK(contacts_find(&cs, "ALJ") != NULL);
        CHECK(contacts_find(&cs, "x") == NULL);
        char *txt = contacts_serialize(&cs);
        CHECK(strstr(txt, "C Aljoša\n  id: ") != NULL);       /* sorted, id assigned */
        CHECK(strstr(txt, "C Simon Podnar\n  id: cccc0001\n  phone: +386 41 123 456\n  email: simon@example.si\n  place: Ljubljana\n  tags: friend neurology\n  note: Dentist referral.\n") != NULL);
        char *vcf = vcf_export(&cs);
        CHECK(strstr(vcf, "BEGIN:VCARD\r\nVERSION:3.0\r\n") != NULL);
        CHECK(strstr(vcf, "FN:Simon Podnar\r\nN:Podnar;Simon;;;\r\nTEL;TYPE=CELL:+386 41 123 456\r\nEMAIL:simon@example.si\r\n") != NULL);
        CHECK(strstr(vcf, "UID:soon-cccc0001\r\n") != NULL);
        contacts_t cs2;
        contacts_init(&cs2, "/nonexistent/d.soon");
        CHECK_EQ(vcf_import(&cs2, vcf), 2);
        CHECK_EQ(cs2.n, 2);
        c = contacts_find(&cs2, "Simon Podnar");
        CHECK(c && !strcmp(c->id, "cccc0001") && !strcmp(c->email, "simon@example.si") && !strcmp(c->place, "Ljubljana") && !strcmp(c->tags, "friend neurology"));
        CHECK_EQ(vcf_import(&cs2, vcf), 2);
        CHECK_EQ(cs2.n, 2);                                    /* updated, not duplicated */
        /* a phone-exported card: N only, folded line, escaped comma */
        const char *phone = "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Prosen;Tomaž;;;\r\nTEL;TYPE=CELL,VOICE:+386 1 999\r\nNOTE:Physicist\\, Ljubljana. Long note that will surely get folded by a phone at sev\r\n enty five octets\r\nEND:VCARD\r\n";
        CHECK_EQ(vcf_import(&cs2, phone), 1);
        c = contacts_find(&cs2, "Tomaž Prosen");
        CHECK(c && !strcmp(c->phone, "+386 1 999") && strstr(c->note, "Physicist, Ljubljana. Long note that will surely get folded by a phone at seventy five octets"));
        free(txt); free(vcf);
        contacts_free(&cs); contacts_free(&cs2);
    }

    /* ---- an iPhone card: everything soon does not use comes back as it was ---- */
    {
        sbuf_t photo = { 0, 0, 0 };
        for (int k = 0; k < 12000; k++) sb_put(&photo, &"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[k % 64], 1);
        char *ph = sb_take(&photo);
        sbuf_t card = { 0, 0, 0 };
        sb_puts(&card, "BEGIN:VCARD\r\nVERSION:3.0\r\nPRODID:-//Apple Inc.//iPhone OS 19.1//EN\r\n"
                       "N:Podnar;Simon;Jože;Dr.;\r\nFN:Dr. Simon Podnar\r\nORG:UKC Ljubljana;Neurology\r\n"
                       "item1.EMAIL;type=INTERNET;type=pref:simon@example.si\r\nitem1.X-ABLabel:_$!<Other>!$_\r\n"
                       "EMAIL;type=INTERNET;type=WORK:s.podnar@kclj.si\r\n"
                       "TEL;type=CELL;type=VOICE;type=pref:+386 41 123 456\r\nTEL;type=WORK;type=VOICE:+386 1 522 1500\r\n"
                       "item2.ADR;type=HOME;type=pref:;;Cankarjeva 5;Ljubljana;;1000;Slovenia\r\nitem2.X-ABADR:si\r\n"
                       "BDAY;value=date:1971-04-12\r\nX-SOCIALPROFILE;type=linkedin:http://www.linkedin.com/in/sp\r\n"
                       "NOTE:Dentist referral\\, call mornings.\r\nPHOTO;ENCODING=b;TYPE=JPEG:");
        /* folded the way phones fold: 74 octets and a space */
        for (size_t k = 0; k < strlen(ph); k += 74) { if (k) sb_puts(&card, "\r\n "); sb_put(&card, ph + k, strlen(ph) - k < 74 ? strlen(ph) - k : 74); }
        sb_puts(&card, "\r\nUID:6F3A1E2C-1111-4C5B-9A61-2D8E4F7A1B3C\r\nEND:VCARD\r\n");
        char *in = sb_take(&card);
        contacts_t cs;
        contacts_init(&cs, "/nonexistent/ios.soon");
        CHECK_EQ(vcf_import(&cs, in), 1);
        contact_t *c = &cs.c[0];
        CHECK(!strcmp(c->name, "Dr. Simon Podnar"));
        CHECK(!strcmp(c->phone, "+386 41 123 456") && !strcmp(c->email, "simon@example.si"));
        CHECK(c->place && !strcmp(c->place, "Ljubljana"));
        CHECK(c->note && !strcmp(c->note, "Dentist referral, call mornings."));
        char *out = vcf_export(&cs);
        /* what soon took goes back the way it was written */
        CHECK(strstr(out, "PRODID:-//Apple Inc.//iPhone OS 19.1//EN\r\n") && !strstr(out, "PRODID:-//soon"));
        CHECK(strstr(out, "N:Podnar;Simon;Jože;Dr.;\r\n") != NULL);
        CHECK(strstr(out, "item1.EMAIL;type=INTERNET;type=pref:simon@example.si\r\n") != NULL);
        CHECK(strstr(out, "TEL;type=CELL;type=VOICE;type=pref:+386 41 123 456\r\n") != NULL);
        CHECK(strstr(out, "UID:6F3A1E2C-1111-4C5B-9A61-2D8E4F7A1B3C\r\n") != NULL);
        /* everything else verbatim */
        const char *kept[] = { "ORG:UKC Ljubljana;Neurology\r\n", "item1.X-ABLabel:_$!<Other>!$_\r\n", "EMAIL;type=INTERNET;type=WORK:s.podnar@kclj.si\r\n",
                               "TEL;type=WORK;type=VOICE:+386 1 522 1500\r\n", "item2.ADR;type=HOME;type=pref:;;Cankarjeva 5;Ljubljana;;1000;Slovenia\r\n",
                               "item2.X-ABADR:si\r\n", "BDAY;value=date:1971-04-12\r\n", "X-SOCIALPROFILE;type=linkedin:http://www.linkedin.com/in/sp\r\n" };
        for (size_t k = 0; k < sizeof kept / sizeof kept[0]; k++) { if (!strstr(out, kept[k])) printf("  lost: %s", kept[k]); CHECK(strstr(out, kept[k]) != NULL); }
        CHECK(!strstr(out, "X-SOON-PLACE") && !strstr(out, "ADR;TYPE=HOME:;;;"));   /* the place is the address's city */
        /* the photo, unfolded, is the same bytes */
        contacts_t cs2;
        contacts_init(&cs2, "/nonexistent/ios2.soon");
        vcf_import(&cs2, out);
        char *out2 = vcf_export(&cs2);
        CHECK(!strcmp(out, out2));                                 /* stable */
        CHECK(cs2.c[0].extra && strstr(cs2.c[0].extra, ph) != NULL);
        /* and through contacts.soon, long line and all */
        char *txt = contacts_serialize(&cs2);
        contacts_t cs3;
        contacts_init(&cs3, "/nonexistent/ios3.soon");
        contacts_parse(&cs3, txt);
        char *out3 = vcf_export(&cs3);
        CHECK(!strcmp(out, out3));
        /* an edit changes what it touches */
        contact_set(&cs3.c[0].phone, "+386 40 000 000");
        contact_set(&cs3.c[0].place, "Kranj");
        char *out4 = vcf_export(&cs3);
        CHECK(strstr(out4, "TEL;type=CELL;type=VOICE;type=pref:+386 40 000 000\r\n") && strstr(out4, "TEL;type=WORK;type=VOICE:+386 1 522 1500\r\n"));
        CHECK(strstr(out4, "X-SOON-PLACE:Kranj\r\n") && strstr(out4, "item2.ADR;type=HOME;type=pref:;;Cankarjeva 5;Ljubljana;;1000;Slovenia\r\n"));
        CHECK(strstr(out4, "N:Podnar;Simon;Jože;Dr.;\r\n") != NULL);       /* name unchanged: N as it was */
        contact_set(&cs3.c[0].name, "Simon Podnar");
        char *out5 = vcf_export(&cs3);
        CHECK(strstr(out5, "FN:Simon Podnar\r\nN:Podnar;Simon;;;\r\n") != NULL);
        contacts_t cs4;
        contacts_init(&cs4, "/nonexistent/ios4.soon");
        vcf_import(&cs4, out4);
        CHECK(!strcmp(cs4.c[0].place, "Kranj"));                    /* X-SOON-PLACE wins over the address */
        /* no line is longer than 75 octets */
        int longest = 0, cur = 0;
        for (const char *q = out; *q; q++) { if (*q == '\n') { if (cur > longest) longest = cur; cur = 0; } else if (*q != '\r') cur++; }
        CHECK(longest <= 75);
        free(ph); free(in); free(out); free(out2); free(txt); free(out3); free(out4); free(out5);
        contacts_free(&cs); contacts_free(&cs2); contacts_free(&cs3); contacts_free(&cs4);
    }

    /* ---- importing over contacts: the same card replaces, the same name only fills in ---- */
    {
        contacts_t cs;
        contacts_init(&cs, "/nonexistent/m.soon");
        vcf_import(&cs, "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ana Novak\r\nTEL:+1\r\nBDAY:1980-01-01\r\nUID:ana@x\r\nEND:VCARD\r\n");
        /* a bare card with the same name: phone updated, birthday kept */
        vcf_import(&cs, "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ana Novak\r\nTEL:+2\r\nEND:VCARD\r\n");
        CHECK(cs.n == 1 && !strcmp(cs.c[0].phone, "+2") && strstr(cs.c[0].extra, "BDAY:1980-01-01"));
        /* the same UID, newer: it is the card now */
        vcf_import(&cs, "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ana Novak-Kos\r\nTEL:+3\r\nUID:ana@x\r\nEND:VCARD\r\n");
        CHECK(cs.n == 1 && !strcmp(cs.c[0].name, "Ana Novak-Kos") && !strcmp(cs.c[0].phone, "+3") && !strstr(cs.c[0].extra, "BDAY"));
        contacts_free(&cs);
    }

    /* ---- long lines are never cut: a 20 KB description through ics, the store file and org ---- */
    {
        sbuf_t d = { 0, 0, 0 };
        for (int k = 0; k < 20000; k++) sb_put(&d, &"abcdefghij"[k % 10], 1);
        char *desc = sb_take(&d);
        sbuf_t ic = { 0, 0, 0 };
        sb_puts(&ic, "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:long@x\r\nDTSTART;VALUE=DATE:20261215\r\nSUMMARY:Long\r\nDESCRIPTION:");
        for (size_t k = 0; k < strlen(desc); k += 74) { if (k) sb_puts(&ic, "\r\n "); sb_put(&ic, desc + k, strlen(desc) - k < 74 ? strlen(desc) - k : 74); }
        sb_puts(&ic, "\r\nATTACH;VALUE=BINARY;ENCODING=BASE64:");
        for (size_t k = 0; k < strlen(desc); k += 74) { if (k) sb_puts(&ic, "\r\n "); sb_put(&ic, desc + k, strlen(desc) - k < 74 ? strlen(desc) - k : 74); }
        sb_puts(&ic, "\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        char *ics = sb_take(&ic);
        store_t st;
        store_init(&st, "/nonexistent/long.soon");
        import_report_t rep;
        ics_import(&st, ics, &rep);
        CHECK_EQ(st.nitems, 1);
        CHECK(st.nitems == 1 && st.items[0].note && strlen(st.items[0].note) == 20000);
        CHECK(st.nitems == 1 && st.items[0].extra && strstr(st.items[0].extra, desc) != NULL);   /* the attachment, kept whole */
        char *txt = store_serialize(&st);
        store_t st2;
        store_init(&st2, "/nonexistent/long2.soon");
        store_parse(&st2, txt);
        CHECK(st2.nitems == 1 && st2.items[0].note && strlen(st2.items[0].note) == 20000 && st2.items[0].extra && strstr(st2.items[0].extra, desc));
        char *org = org_export(&st2);
        store_t st3;
        store_init(&st3, "/nonexistent/long3.soon");
        org_import(&st3, org, &rep);
        CHECK(st3.nitems == 1 && st3.items[0].note && strstr(st3.items[0].note, desc) != NULL);
        free(desc); free(ics); free(txt); free(org);
        store_free(&st); store_free(&st2); store_free(&st3);
    }

    CHECK_DONE("codecs");
}
