/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* remind.h — which alarms go off in a span of time.
 *
 * An item's alarm (alarm_kind/alarm_min, see model.h) fires for every
 * occurrence: for a timed event alarm_min before its start; for an all-day
 * event or a todo at minute alarm_min of its day (a todo's day is its due
 * date if it has one and does not repeat, else its scheduled day). Skipped
 * occurrences and done todos do not fire. Times are in the wall clock of the
 * item's place, or of the day's location.
 */
#ifndef SOON_REMIND_H
#define SOON_REMIND_H

#include "model.h"

typedef struct {
    int idx;              /* item index in the store */
    daynum_t day;         /* the occurrence */
    long long at;         /* when the alarm fires, UTC seconds */
    long long start;      /* when the occurrence starts, UTC seconds; -1 for an all-day event or todo */
} alarm_hit_t;

/* alarms firing in (from, to], ordered by time; returns how many (at most max) */
int remind_between(store_t *st, long long from, long long to, alarm_hit_t *out, int max);

/* "14:30 Dentist (in 15 min) @Clinic" style title and body for a notification */
void remind_describe(store_t *st, const alarm_hit_t *h, long long now, char *title, size_t tn, char *body, size_t bn);

#endif
