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

/* remind.c — see remind.h */
#include "remind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tz.h"

static const char *zone_of(store_t *st, const item_t *it, daynum_t day)
{
    const place_t *p = it->at ? store_find_place(st, it->at) : NULL;
    if (!p) p = store_place_for_day(st, day);
    return p && p->zone ? p->zone : "UTC";
}

static long long wall(const char *zone, daynum_t d, int minute)
{
    civil_t c = days_to_civil(d);
    long long t;
    if (tz_wall_to_utc(zone, c.y, c.m, c.d, minute / 60, minute % 60, &t) != 0) t = (long long)d * 86400 + minute * 60LL;
    return t;
}

static int cmp_hit(const void *a, const void *b)
{
    const alarm_hit_t *x = a, *y = b;
    return (x->at > y->at) - (x->at < y->at);
}

int remind_between(store_t *st, long long from, long long to, alarm_hit_t *out, int max)
{
    int n = 0;
    if (to <= from || max <= 0) return 0;
    for (int i = 0; i < st->nitems && n < max; i++) {
        const item_t *it = &st->items[i];
        if (it->alarm_kind == ALARM_NONE) continue;
        bool timed = it->kind == ITEM_EVENT && it->start >= 0;
        if (timed != (it->alarm_kind == ALARM_BEFORE)) continue;   /* an alarm that does not fit the item */
        bool rep = item_is_repeating(it);
        /* the days whose alarm can fall in the span: a day of slack for zones, plus the lead time */
        daynum_t d0 = (daynum_t)(from / 86400) - 1, d1 = (daynum_t)(to / 86400) + 1;
        if (timed) d1 += it->alarm_min / 1440 + 1;
        daynum_t anchor = it->kind == ITEM_TODO && !rep && it->due >= 0 ? it->due : it->day;
        if (anchor < 0) continue;
        for (daynum_t d = rep ? d0 : anchor; d <= (rep ? d1 : anchor) && n < max; d++) {
            if (rep && (!item_occurs_on(it, d) || item_skipped(it, d))) continue;
            if (it->kind == ITEM_TODO && todo_done_on(it, d)) continue;
            const char *z = zone_of(st, it, d);
            long long start = timed ? wall(z, d, it->start) : -1;
            long long at = timed ? start - it->alarm_min * 60LL : wall(z, d, it->alarm_min);
            if (at <= from || at > to) continue;
            out[n].idx = i;
            out[n].day = d;
            out[n].at = at;
            out[n].start = start;
            n++;
        }
    }
    qsort(out, (size_t)n, sizeof *out, cmp_hit);
    return n;
}

void remind_describe(store_t *st, const alarm_hit_t *h, long long now, char *title, size_t tn, char *body, size_t bn)
{
    const item_t *it = &st->items[h->idx];
    const char *t = it->title ? it->title : "";
    if (h->start >= 0) {
        snprintf(title, tn, "%02d:%02d %s", it->start / 60, it->start % 60, t);
        long long m = (h->start - now + 59) / 60;
        char when[64];
        if (m <= 0) snprintf(when, sizeof when, "now");
        else if (m < 60) snprintf(when, sizeof when, "in %lld min", m);
        else if (m < 1440) snprintf(when, sizeof when, "in %lld h %02lld min", m / 60, m % 60);
        else snprintf(when, sizeof when, "in %lld days", m / 1440);
        snprintf(body, bn, "%s%s%s", when, it->at ? "  @" : "", it->at ? it->at : "");
    } else {
        snprintf(title, tn, "%s", t);
        if (it->kind == ITEM_TODO) {
            char d[16];
            model_format_date(it->due >= 0 && !item_is_repeating(it) ? it->due : h->day, d, sizeof d);
            snprintf(body, bn, "%s %s%s%s", it->due >= 0 && !item_is_repeating(it) ? "due" : "todo for", d, it->at ? "  @" : "", it->at ? it->at : "");
        } else snprintf(body, bn, "today%s%s", it->at ? "  @" : "", it->at ? it->at : "");
    }
}
