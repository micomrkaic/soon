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

/* model.h — items, places, the location timeline, and the store file.
 * File format: see FORMAT.md. Strings are UTF-8, owned by the store.
 */
#ifndef SOON_MODEL_H
#define SOON_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include "civil.h"

typedef enum { ITEM_EVENT = 0, ITEM_TODO = 1 } item_kind_t;
enum { ALARM_NONE = 0, ALARM_BEFORE = 1, ALARM_AT = 2 };

typedef struct {
    char *name;
    double lat, lon;
    char *zone;
} place_t;

typedef struct {
    daynum_t from;
    char *place;
} loc_t;

/* recurrence: the `repeat:` grammar of FORMAT.md */
typedef enum { REP_NONE = 0, REP_DAILY, REP_WEEKLY, REP_MONTHLY, REP_YEARLY } rep_freq_t;

typedef struct {
    rep_freq_t freq;
    int interval;        /* every N days/weeks/months/years; 1 = every */
    int wdays;           /* weekly: bitmask, bit 0 = Monday; 0 = the start's weekday */
    int mday;            /* monthly: day of month; 0 = the start's day */
    int nth, nth_wday;   /* monthly: nth (1..4, -1 = last) weekday (0 = Monday); nth = 0 unused */
    daynum_t until;      /* -1 = open */
    int count;           /* 0 = unlimited */
} repeat_t;

typedef struct {
    item_kind_t kind;
    char id[9];
    daynum_t day;        /* event date, or todo scheduled day; -1 = unscheduled todo */
    int start;           /* minutes after midnight; -1 = all-day / untimed */
    int dur;             /* minutes; 0 for all-day */
    daynum_t until;      /* last day of a multi-day all-day event; -1 otherwise */
    daynum_t due;        /* todo deadline; -1 = none */
    daynum_t done_day;   /* todo completion; -1 = not done */
    int done_min;
    int pri;             /* 1..5, 0 = unset */
    int alarm_kind;      /* ALARM_NONE (0), ALARM_BEFORE: alarm_min before a timed event's start,
                          * ALARM_AT: at minute alarm_min of the day (all-day events, todos) */
    int alarm_min;
    char *title, *at, *tags, *note, *who, *status;
    char *extra;         /* unknown field lines, kept verbatim, '\n'-joined */
    repeat_t rep;
    daynum_t *skips;     /* occurrence days removed from the repeat */
    int nskips;
} item_t;

struct store;

/* Where a store lives when it is not one agenda.soon file (core/vdir.c: a
 * directory of .ics files). Set by the program, never by the core. */
typedef struct store_backend {
    int  (*load)(struct store *st);      /* 0 ok, -1 error */
    int  (*save)(struct store *st);      /* 0 ok, -1 error (errno set) */
    int  (*refresh)(struct store *st);   /* reload what changed on disk; returns the number of changes */
    void (*release)(struct store *st);   /* frees be_state */
} store_backend_t;

typedef struct store {
    place_t *places; int nplaces;
    char *home;
    loc_t *locs; int nlocs;
    item_t *items; int nitems, cap;
    char **raw; int nraw;   /* unparsed header lines, re-emitted on save */
    char *path;
    bool dirty;
    const store_backend_t *be;   /* NULL: the single agenda.soon file */
    void *be_state;
    char notice[256];            /* set by a backend for the user: conflicts, reloads */
} store_t;

void store_init(store_t *st, const char *path);
void store_free(store_t *st);
void store_parse(store_t *st, const char *text);   /* parse FORMAT.md text into the store */
char *store_serialize(store_t *st);                /* malloc'd text; caller frees */
char *store_serialize_meta(store_t *st);           /* places, home, timeline: everything but items */
void  store_clear_meta(store_t *st);               /* drop places, home, timeline, raw lines */
char *item_serialize(const item_t *it);            /* one item's block; malloc'd */
bool  item_parse(const char *text, item_t *out);   /* exactly one block; strings become the caller's */
int  store_load(store_t *st);   /* 0 ok, 1 file missing (empty store), -1 error */
int  store_save(store_t *st);   /* 0 ok, -1 error (errno set); atomic via rename */
void item_blank(item_t *it, item_kind_t kind);     /* zero an item with -1 sentinels */
bool model_parse_place_spec(const char *s, char *name, size_t nn, double *lat, double *lon, char *zone, size_t nz);

int  store_add_item(store_t *st, const item_t *tmpl); /* copies tmpl, assigns id; returns index */
void store_delete_item(store_t *st, int idx);
/* One occurrence of a repeating item as an item of its own: `out` gets a copy of the
 * series on `day` (no repeat, no skips, the done state of that occurrence, a multi-day
 * span moved along) with `series:` and `recurrence-id:` fields naming the series and
 * the day. Nothing in the store changes; the caller edits the copy and commits it with
 * store_add_override. False when the item does not repeat or does not occur on day. */
bool item_occurrence_copy(const item_t *series, daynum_t day, item_t *out);
/* add the copy as the occurrence's replacement: a skip on the series for its original
 * day, and the item. Returns the new item's index, -1 on failure. */
int  store_add_override(store_t *st, int series_idx, const item_t *ov);

/* delete a series and the items that override single occurrences of it (`series:` its uid) */
void store_delete_series(store_t *st, int idx);

/* first unknown field line "  key: value" of the item; false if absent */
bool item_extra_get(const item_t *it, const char *key, char *out, size_t n);
/* the item's iCalendar UID: a kept foreign `uid:`, else "soon-" + id */
void item_uid(const item_t *it, char *out, size_t n);
/* the UID the item travels under: its series' for an override, else its own */
void item_group_uid(const item_t *it, char *out, size_t n);
void store_set_str(char **field, const char *value);   /* strdup helper, NULL clears */

/* Indices of items shown on `day`, ordered: all-day events, timed events by start, todos. */
int  store_day_items(const store_t *st, daynum_t day, int *out, int max);
int  store_day_load(const store_t *st, daynum_t day, int *pending_todos);

place_t *store_find_place(store_t *st, const char *name);
place_t *store_add_place(store_t *st, const char *name, double lat, double lon, const char *zone);
const place_t *store_place_for_day(const store_t *st, daynum_t day);
void store_set_loc(store_t *st, daynum_t from, const char *place);
void store_remove_locs(store_t *st, daynum_t from, daynum_t to);   /* entries with from <= day <= to */
/* Assign `place` to the days from..until (until = -1: from that day onward). Days
 * outside the range keep their location: the one in effect before the range is
 * restored after it, unless a later entry already says otherwise. */
void store_set_loc_range(store_t *st, daynum_t from, daynum_t until, const char *place);
void store_compact_locs(store_t *st);                               /* drop entries that repeat the place in effect */
/* rename a place everywhere it is referenced (timeline, home, items) */
void store_rename_place(store_t *st, const char *from, const char *to);
int  store_place_refs(const store_t *st, const char *name);         /* timeline + home + item references */
void store_delete_place(store_t *st, const char *name);
void store_set_home(store_t *st, const char *place);

/* recurrence */
bool repeat_parse(const char *s, repeat_t *r);                 /* "weekly mon wed every 2 until 2026-12-31" */
void repeat_format(const repeat_t *r, char *out, size_t n);
bool item_occurs_on(const item_t *it, daynum_t day);           /* an occurrence (not an all-day span) starts on day */
bool item_is_repeating(const item_t *it);
bool item_skipped(const item_t *it, daynum_t day);
void item_add_skip(item_t *it, daynum_t day);
daynum_t item_next_occurrence(const item_t *it, daynum_t after);   /* first occurrence > after, or -1 (searches 10 years) */
daynum_t item_prev_occurrence(const item_t *it, daynum_t before);  /* last occurrence < before, or -1 */
/* todos: done state of the occurrence shown on `day` (non-repeating: any done) */
bool todo_done_on(const item_t *it, daynum_t day);
/* open on its occurrence `day` and past its deadline: the due date if it has one, else the day itself
 * (a repeating todo has no single due date; each occurrence's deadline is its own day) */
bool todo_overdue_on(const item_t *it, daynum_t day, daynum_t today);
/* open, with an explicit due date that is today or within `horizon` days; a scheduled day alone
 * is a plan, not a deadline, so it never counts (repeating todos have no due date) */
bool todo_due_soon_on(const item_t *it, daynum_t day, daynum_t today, int horizon);
/* the latest occurrence before today that is still open, or -1; for a repeating todo that is the one to
 * mark done to clear the backlog, since earlier occurrences count as done with it */
daynum_t todo_last_open_before(const item_t *it, daynum_t today);
void todo_toggle_on(item_t *it, daynum_t day, daynum_t today, int now_min);

/* parsing helpers shared with the UI */
bool model_parse_date(const char *s, daynum_t *out);       /* YYYY-MM-DD */
bool model_parse_time(const char *s, int *minutes);        /* H:MM or HH:MM */
bool model_parse_dur(const char *s, int *minutes);         /* 45m 1h 1h30 2d 90 */
void model_format_dur(int minutes, char *out, size_t n);
void model_format_date(daynum_t d, char *out, size_t n);
/* alarms: "15m", "1h30", "1d", "15m before", "at start" -> before; "09:00", "on the day 9:00" -> at;
 * "" or "none" -> none. Returns false for anything else. */
bool model_parse_alarm(const char *s, int *kind, int *min);
void model_format_alarm(int kind, int min, char *out, size_t n);   /* "15m before", "on the day 09:00", "none" */

#endif
