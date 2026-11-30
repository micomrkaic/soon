/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* test_vdir.c — the calendar directory store: migration, writing only what
 * changed, changes from outside (sync, another soon), conflicts. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "check.h"
#include "../core/codecs.h"
#include "../core/vdir.h"

static char root[512];

static const char *agenda =
    "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\n"
    "home Kranj\n"
    "E 2026-10-12 09:30 1h Weekly sync\n  id: aaaa0001\n  repeat: weekly mon until 2026-11-30\n\n"
    "E 2026-10-14 * Conference\n  id: aaaa0002\n  until: 2026-10-16\n\n"
    "T 2026-10-20 Renew passport\n  id: aaaa0003\n  due: 2026-11-01\n  pri: 1\n  tags: admin\n\n"
    "T - Read Thain ch. 5\n  id: aaaa0004\n";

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

/* how another program writes: a new file renamed over the old one */
static void put(const char *path, const char *text)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    fputs(text, f);
    fclose(f);
    rename(tmp, path);
}

static int count_ics(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        size_t L = strlen(e->d_name);
        if (e->d_name[0] != '.' && L > 4 && !strcmp(e->d_name + L - 4, ".ics")) n++;
    }
    closedir(d);
    return n;
}

/* the one file in the collection that contains `needle` */
static int find_file(const char *needle, char *out, size_t n)
{
    char dir[600];
    snprintf(dir, sizeof dir, "%s/agenda", root);
    DIR *d = opendir(dir);
    if (!d) return -1;
    int found = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char p[1100];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        char *t = slurp(p);
        if (t && strstr(t, needle)) { snprintf(out, n, "%s", p); found++; }
        free(t);
    }
    closedir(d);
    return found;
}

static ino_t ino_of(const char *p)
{
    struct stat sb;
    return stat(p, &sb) == 0 ? sb.st_ino : 0;
}

static item_t *by_title(store_t *st, const char *t)
{
    for (int i = 0; i < st->nitems; i++) if (st->items[i].title && !strcmp(st->items[i].title, t)) return &st->items[i];
    return NULL;
}

static int store_refresh_count(store_t *st) { return st->be->refresh(st); }

static void open_dir(store_t *st)
{
    store_init(st, root);
    vdir_attach(st);
    CHECK_EQ(store_load(st), 0);
}

int main(void)
{
    snprintf(root, sizeof root, "build/vdirtest.XXXXXX");
    if (!mkdtemp(root)) { perror(root); return 1; }
    strncat(root, "/calendars", sizeof root - strlen(root) - 1);
    char coll[600], p[1100], q[1100];
    snprintf(coll, sizeof coll, "%s/agenda", root);

    /* ---- migrate: one file per item, places in soon.meta, full UIDs ---- */
    {
        store_t st;
        store_init(&st, "/nonexistent/agenda.soon");
        store_parse(&st, agenda);
        store_set_str(&st.path, root);
        vdir_attach(&st);
        CHECK_EQ(store_save(&st), 0);
        CHECK_EQ(count_ics(coll), 5);           /* four items and the journal with places and timeline */
        snprintf(p, sizeof p, "%s/soon-meta.ics", coll);
        char *meta = slurp(p);
        CHECK(meta && strstr(meta, "BEGIN:VJOURNAL\r\nUID:soon-meta\r\n"));
        char *mt = meta ? ics_journal_text(meta) : NULL;
        CHECK(mt && strstr(mt, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n") && !strstr(mt, "Weekly"));
        snprintf(q, sizeof q, "%s/soon.meta", root);
        CHECK(access(q, F_OK) != 0);            /* nothing outside the calendar */
        free(meta); free(mt);
        char u[512];
        CHECK(item_extra_get(&st.items[0], "uid", u, sizeof u) && strlen(u) == 36);
        CHECK_EQ(find_file("SUMMARY:Weekly sync\r\n", p, sizeof p), 1);
        char *t = slurp(p);
        CHECK(t && strstr(t, "DTSTART;TZID=Europe/Ljubljana:20261012T093000\r\n") && strstr(t, "RRULE:FREQ=WEEKLY"));
        free(t);
        store_free(&st);
    }

    /* ---- load it back; saving without a change writes nothing ---- */
    {
        store_t st;
        open_dir(&st);
        CHECK_EQ(st.nitems, 4);
        CHECK(st.home && !strcmp(st.home, "Kranj"));
        item_t *w = by_title(&st, "Weekly sync");
        CHECK(w && w->start == 570 && w->rep.freq == REP_WEEKLY && w->rep.until == civil_to_days(2026, 11, 30));
        item_t *r = by_title(&st, "Renew passport");
        CHECK(r && r->due == civil_to_days(2026, 11, 1) && r->pri == 1 && r->tags && !strcmp(r->tags, "admin"));
        item_t *c = by_title(&st, "Conference");
        CHECK(c && c->start < 0 && c->until == civil_to_days(2026, 10, 16));
        item_t *th = by_title(&st, "Read Thain ch. 5");
        CHECK(th && th->day < 0);

        find_file("SUMMARY:Weekly sync\r\n", p, sizeof p);
        find_file("SUMMARY:Renew passport\r\n", q, sizeof q);
        ino_t i1 = ino_of(p), i2 = ino_of(q);
        CHECK_EQ(store_save(&st), 0);
        CHECK(ino_of(p) == i1 && ino_of(q) == i2);

        /* one change: one file rewritten */
        r = by_title(&st, "Renew passport");
        store_set_str(&r->title, "Renew passport and ID");
        CHECK_EQ(store_save(&st), 0);
        CHECK(ino_of(p) == i1);
        CHECK(ino_of(q) != i2);
        char *t = slurp(q);
        CHECK(t && strstr(t, "SUMMARY:Renew passport and ID\r\n"));
        free(t);

        /* a deleted item takes its file with it */
        for (int i = 0; i < st.nitems; i++) if (!strcmp(st.items[i].title, "Read Thain ch. 5")) { store_delete_item(&st, i); break; }
        CHECK_EQ(store_save(&st), 0);
        CHECK_EQ(count_ics(coll), 4);
        CHECK_EQ(st.notice[0], 0);
        store_free(&st);
    }

    /* ---- an iPhone's file arrives through sync: read, and left byte for byte as written ---- */
    {
        store_t st;
        open_dir(&st);
        char *ios = slurp("test/data/ios-series.ics");
        CHECK(ios != NULL);
        snprintf(p, sizeof p, "%s/5E1B0C2A-7F3D-4C5B-9A61-2D8E4F7A1B3C.ics", coll);
        put(p, ios ? ios : "");
        CHECK_EQ(store_refresh_count(&st), 1);
        CHECK_EQ(st.nitems, 5);
        item_t *o = by_title(&st, "Weekly sync (moved)");
        CHECK(o && o->start == 900);
        CHECK_EQ(store_save(&st), 0);
        char *now = slurp(p);
        CHECK(now && ios && !strcmp(now, ios));
        free(now);

        /* changed here: the series and its moved occurrence go back as one object */
        o = by_title(&st, "Weekly sync (moved)");
        store_set_str(&o->title, "Weekly sync (moved again)");
        CHECK_EQ(store_save(&st), 0);
        now = slurp(p);
        CHECK(now && strstr(now, "SUMMARY:Weekly sync (moved again)\r\n") && strstr(now, "RECURRENCE-ID;TZID=Europe/Ljubljana:20261019T093000\r\n"));
        CHECK(now && strstr(now, "BEGIN:VALARM\r\n") && strstr(now, "X-APPLE-TRAVEL-ADVISORY-BEHAVIOR:AUTOMATIC\r\n"));
        CHECK(now && strstr(now, "UID:5E1B0C2A-7F3D-4C5B-9A61-2D8E4F7A1B3C\r\n"));
        CHECK_EQ(count_ics(coll), 5);   /* the same file, not a new one */
        free(now);

        /* edited on the phone: reloaded */
        now = slurp(p);
        char *ed = now ? malloc(strlen(now) + 64) : NULL;
        if (ed) {
            char *at = strstr(now, "SUMMARY:Weekly sync\r\n");
            CHECK(at != NULL);
            if (at) { sprintf(ed, "%.*sSUMMARY:Weekly team sync\r\n%s", (int)(at - now), now, at + strlen("SUMMARY:Weekly sync\r\n")); put(p, ed); }
        }
        free(now); free(ed);
        CHECK_EQ(store_refresh_count(&st), 1);
        CHECK(by_title(&st, "Weekly team sync") != NULL && by_title(&st, "Weekly sync (moved again)") != NULL);
        CHECK_EQ(st.nitems, 5);

        /* deleted on the phone: gone here, moved occurrence and all */
        unlink(p);
        CHECK_EQ(store_refresh_count(&st), 1);
        CHECK_EQ(st.nitems, 3);
        CHECK(by_title(&st, "Weekly team sync") == NULL && by_title(&st, "Weekly sync (moved again)") == NULL);
        CHECK_EQ(store_refresh_count(&st), 0);
        free(ios);
        store_free(&st);
    }

    /* ---- two soon processes on one directory: neither loses the other's item ---- */
    {
        store_t a, b;
        open_dir(&a);
        open_dir(&b);
        item_t it;
        item_blank(&it, ITEM_TODO);
        it.day = civil_to_days(2026, 12, 1);
        store_set_str(&it.title, "Call the bank");
        store_add_item(&a, &it);
        free(it.title);
        CHECK_EQ(store_save(&a), 0);           /* soon quick, say */
        CHECK_EQ(count_ics(coll), 5);
        item_t *c = by_title(&b, "Conference");
        store_set_str(&c->title, "Conference in Bled");
        CHECK_EQ(store_save(&b), 0);           /* the open TUI saves without having seen it */
        CHECK_EQ(count_ics(coll), 5);
        CHECK_EQ(find_file("SUMMARY:Call the bank\r\n", p, sizeof p), 1);
        CHECK_EQ(store_refresh_count(&b), 1);
        CHECK(by_title(&b, "Call the bank") != NULL);
        CHECK_EQ(store_refresh_count(&a), 1);
        CHECK(by_title(&a, "Conference in Bled") != NULL);
        store_free(&a);
        store_free(&b);
    }

    /* ---- conflict: changed on disk and here before a refresh; the disk wins, ours is kept aside ---- */
    {
        store_t st;
        open_dir(&st);
        CHECK_EQ(find_file("SUMMARY:Call the bank\r\n", p, sizeof p), 1);
        char *t = slurp(p);
        char *at = t ? strstr(t, "SUMMARY:Call the bank\r\n") : NULL;
        char *ed = t ? malloc(strlen(t) + 64) : NULL;
        if (at && ed) { sprintf(ed, "%.*sSUMMARY:Call the bank about the loan\r\n%s", (int)(at - t), t, at + strlen("SUMMARY:Call the bank\r\n")); put(p, ed); }
        free(t); free(ed);
        item_t *c = by_title(&st, "Call the bank");
        store_set_str(&c->title, "Call the bank at 9");
        CHECK_EQ(store_save(&st), 0);
        CHECK(strstr(st.notice, "changed on disk meanwhile") != NULL);
        CHECK(by_title(&st, "Call the bank about the loan") != NULL && by_title(&st, "Call the bank at 9") == NULL);
        t = slurp(p);
        CHECK(t && strstr(t, "SUMMARY:Call the bank about the loan\r\n"));
        free(t);
        snprintf(q, sizeof q, "%s.conflicts", root);
        DIR *d = opendir(q);
        int kept = 0;
        struct dirent *e;
        while (d && (e = readdir(d)) != NULL) {
            if (e->d_name[0] == '.') continue;
            char cp[1400];
            snprintf(cp, sizeof cp, "%s/%s", q, e->d_name);
            char *x = slurp(cp);
            if (x && strstr(x, "SUMMARY:Call the bank at 9\r\n")) kept++;
            free(x);
        }
        if (d) closedir(d);
        CHECK_EQ(kept, 1);
        st.notice[0] = 0;

        /* deleted here, changed there: kept */
        t = slurp(p);
        put(p, t ? t : "");                    /* touched (a new inode) by sync */
        free(t);
        for (int i = 0; i < st.nitems; i++) if (!strcmp(st.items[i].title, "Call the bank about the loan")) { store_delete_item(&st, i); break; }
        CHECK_EQ(store_save(&st), 0);
        CHECK(strstr(st.notice, "after you deleted it") != NULL);
        CHECK(by_title(&st, "Call the bank about the loan") != NULL);
        CHECK(access(p, F_OK) == 0);
        st.notice[0] = 0;
        store_free(&st);
    }

    /* ---- undo restores a snapshot: the files stay where they are ---- */
    {
        store_t st;
        open_dir(&st);
        char *snap = store_serialize(&st);
        find_file("SUMMARY:Weekly sync\r\n", p, sizeof p);
        ino_t i1 = ino_of(p);
        const store_backend_t *be = st.be;
        void *bs = st.be_state;
        st.be = NULL;
        store_free(&st);
        store_init(&st, root);
        st.be = be; st.be_state = bs;
        store_parse(&st, snap);
        CHECK_EQ(store_save(&st), 0);
        CHECK(ino_of(p) == i1);
        CHECK_EQ(count_ics(coll), 5);
        free(snap);

        /* the timeline changed on another machine and came through sync */
        snprintf(q, sizeof q, "%s/soon-meta.ics", coll);
        char *j = ics_journal("soon-meta", "x", "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nplace Bled | 46.3683 14.1146 | Europe/Ljubljana\nhome Kranj\nloc 2026-12-20 Bled\n", 0);
        put(q, j);
        free(j);
        CHECK_EQ(store_refresh_count(&st), 1);
        CHECK(store_find_place(&st, "Bled") != NULL && st.nlocs == 1);
        CHECK_EQ(st.nitems, 4);
        /* and a change here goes back the same way, in the same file */
        store_set_loc(&st, civil_to_days(2027, 1, 5), "Kranj");
        ino_t ij = ino_of(q);
        CHECK_EQ(store_save(&st), 0);
        CHECK(ino_of(q) != ij);
        char *jt = slurp(q);
        char *mt = jt ? ics_journal_text(jt) : NULL;
        CHECK(mt && strstr(mt, "loc 2026-12-20 Bled\nloc 2027-01-05 Kranj\n"));
        free(jt); free(mt);
        CHECK_EQ(store_refresh_count(&st), 0);   /* our own write is not news */

        /* a second file with a UID already read is ignored, not merged */
        find_file("SUMMARY:Conference in Bled\r\n", p, sizeof p);
        char *t = slurp(p);
        snprintf(q, sizeof q, "%s/zz-copy.ics", coll);
        put(q, t ? t : "");
        free(t);
        CHECK_EQ(store_refresh_count(&st), 1);
        CHECK_EQ(st.nitems, 4);
        CHECK(strstr(st.notice, "already read") != NULL);
        CHECK_EQ(store_save(&st), 0);
        CHECK(access(q, F_OK) == 0);           /* and never deleted */
        store_free(&st);
    }

    /* ---- a directory from before the journal: soon.meta is read, then moves into the calendar ---- */
    {
        char old[600], oc[700];
        snprintf(old, sizeof old, "%s.old", root);
        snprintf(oc, sizeof oc, "%s/agenda", old);
        mkdir(old, 0755);
        mkdir(oc, 0755);
        snprintf(p, sizeof p, "%s/soon.meta", old);
        put(p, "place Kranj | 46.2389 14.3556 | Europe/Ljubljana\nhome Kranj\n");
        snprintf(q, sizeof q, "%s/e.ics", oc);
        put(q, "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:e@x\r\nDTSTART;TZID=Europe/Ljubljana:20261201T090000\r\nDTEND;TZID=Europe/Ljubljana:20261201T100000\r\nSUMMARY:Old layout\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        store_t st;
        store_init(&st, old);
        vdir_attach(&st);
        CHECK_EQ(store_load(&st), 0);
        item_t *e = by_title(&st, "Old layout");
        CHECK(st.home && e && e->start == 540);
        store_set_loc(&st, civil_to_days(2026, 12, 24), "Kranj");
        CHECK_EQ(store_save(&st), 0);
        CHECK(access(p, F_OK) != 0);
        snprintf(q, sizeof q, "%s/soon-meta.ics", oc);
        CHECK(access(q, F_OK) == 0);
        store_free(&st);
        store_t st2;
        store_init(&st2, old);
        vdir_attach(&st2);
        CHECK_EQ(store_load(&st2), 0);
        CHECK(st2.home && !strcmp(st2.home, "Kranj") && st2.nlocs == 1);
        store_free(&st2);
    }

    char cmd[1200];
    *strrchr(root, '/') = 0;   /* the mkdtemp directory holds calendars/ and calendars.conflicts/ */
    snprintf(cmd, sizeof cmd, "rm -rf '%.500s'", root);
    if (system(cmd) != 0) fprintf(stderr, "could not remove %s\n", root);
    CHECK_DONE("vdir");
}
