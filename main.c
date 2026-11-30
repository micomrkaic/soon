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

/* main.c — soon: agenda and todo TUI. See README.md. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "core/cities.h"
#include "core/codecs.h"
#include "core/config.h"
#include "core/contacts.h"
#include "core/datejump.h"
#include "core/quick.h"
#include "core/remind.h"
#include "core/model.h"
#include "core/tz.h"
#include "core/vdir.h"
#include "core/cdir.h"
#include "core/fsutil.h"
#include "ui/app.h"
#include "ui/keys.h"
#include <sys/stat.h>
#include <sys/wait.h>

#ifndef SOON_VERSION
#define SOON_VERSION "dev"
#endif
#ifndef SOON_PREFIX
#define SOON_PREFIX "/usr/local"
#endif

static long long now_utc(void)
{
    return (long long)time(NULL);
}

/* the data directory: $XDG_DATA_HOME/soon or ~/.local/share/soon */
static void data_dir(char *out, size_t n)
{
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (xdg && *xdg) snprintf(out, n, "%s/soon", xdg);
    else snprintf(out, n, "%s/.local/share/soon", home ? home : ".");
}

/* $SOON_FILE; else the calendar directory once `soon migrate` made it; else agenda.soon */
static void default_path(char *out, size_t n)
{
    const char *env = getenv("SOON_FILE");
    if (env && *env) { snprintf(out, n, "%s", env); return; }
    char dir[900];
    data_dir(dir, sizeof dir);
    snprintf(out, n, "%s/calendars", dir);
    if (vdir_is_dir(out)) return;
    snprintf(out, n, "%s/agenda.soon", dir);
}

/* $XDG_STATE_HOME/soon/sync.log or ~/.local/state/soon/sync.log; its directory made if `make` */
static void sync_log_path(char *out, size_t n, bool make)
{
    const char *xdg = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    char dir[900];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/soon", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/state/soon", home ? home : ".");
    if (make) {
        for (char *p = dir + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(dir, 0755); *p = '/'; }
        mkdir(dir, 0755);
    }
    snprintf(out, n, "%s/sync.log", dir);
}

#if defined(__APPLE__)
#define DEFAULT_NOTIFY "osascript -e 'on run argv' -e 'display notification (item 2 of argv) with title (item 1 of argv)' -e 'end run' \"$SOON_TITLE\" \"$SOON_BODY\""
#else
#define DEFAULT_NOTIFY "notify-send -a soon -- \"$SOON_TITLE\" \"$SOON_BODY\""
#endif

/* soon remind: the alarms that came due since the last run, as notifications. Meant for a
 * timer every minute; a run after a long gap (asleep, off) catches up to six hours back. */
static int remind_cli(store_t *st, const config_t *conf, const char *statedir)
{
    char state[1100];
    snprintf(state, sizeof state, "%s/remind.last", statedir);
    long long now = (long long)time(NULL), from = now - 60, last = 0;
    FILE *f = fopen(state, "r");
    if (f) { if (fscanf(f, "%lld", &last) == 1 && last <= now) from = last; fclose(f); }
    if (from < now - 6 * 3600) from = now - 6 * 3600;
    alarm_hit_t h[64];
    int n = remind_between(st, from, now, h, 64);
    const char *cmd = conf->notify[0] ? conf->notify : DEFAULT_NOTIFY;
    bool quiet = !strcmp(cmd, "off");
    int failed = 0;
    for (int i = 0; i < n; i++) {
        char title[256], body[256];
        remind_describe(st, &h[i], now, title, sizeof title, body, sizeof body);
        if (now - h[i].at > 120) strncat(body, "  (late)", sizeof body - strlen(body) - 1);
        printf("%s  \xC2\xB7  %s\n", title, body);
        if (quiet) continue;
        setenv("SOON_TITLE", title, 1);
        setenv("SOON_BODY", body, 1);
        int rc = system(cmd);
        if (rc != 0) failed++;
    }
    if (failed) fprintf(stderr, "soon remind: the notify command failed (%s); set notify: in the config\n", cmd);
    /* remember where this run stopped, so the next one starts there */
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", state);
    f = fopen(tmp, "w");
    if (f) { fprintf(f, "%lld\n", now); if (fclose(f) == 0) rename(tmp, state); }
    return failed ? 1 : 0;
}

/* soon migrate [DIR]: the agenda file becomes a calendar directory */
/* contacts.soon becomes contacts/ (one .vcf per contact) next to it; nothing when already done */
static int migrate_contacts(contacts_t *cs)
{
    if (cs->be) return 0;
    char dir[1100];
    const char *slash = strrchr(cs->path, '/');
    if (slash) snprintf(dir, sizeof dir, "%.*s/contacts", (int)(slash - cs->path), cs->path);
    else snprintf(dir, sizeof dir, "contacts");
    if (fs_is_dir(dir)) { printf("contacts: %s already exists; left as it is.\n", dir); return 0; }
    char from[1024];
    snprintf(from, sizeof from, "%s", cs->path);
    contact_set(&cs->path, dir);
    cdir_attach(cs);
    if (contacts_save(cs) != 0) { perror(dir); return 1; }
    /* the address book directory exists even when empty, for vdirsyncer to pair with */
    char book[1200];
    snprintf(book, sizeof book, "%s/%s", dir, cdir_default_book(cs));
    fs_mkdir_p(book);
    printf("%d contacts%s%s are now in %s/, one .vcf file each.\n", cs->n, cs->n ? " from " : "", cs->n ? from : "", book);
    if (cs->n) printf("%s is left as it was; delete it once you are happy.\n", from);
    if (getenv("SOON_CONTACTS") && *getenv("SOON_CONTACTS")) printf("$SOON_CONTACTS still names %s: point it at %s.\n", from, dir);
    return 0;
}

/* soon migrate [DIR]: the agenda file becomes a calendar directory, contacts.soon a contacts
 * directory. Either part already done is skipped, so it also finishes an earlier migration. */
static int migrate(store_t *st, contacts_t *cs, int argc, char **argv)
{
    if (st->be) {
        printf("agenda: %s is already a calendar directory.\n", st->path);
        return migrate_contacts(cs);
    }
    char dir[1024];
    if (argc > 1) snprintf(dir, sizeof dir, "%s", argv[1]);
    else {
        const char *slash = strrchr(st->path, '/');
        if (slash) snprintf(dir, sizeof dir, "%.*s/calendars", (int)(slash - st->path), st->path);
        else snprintf(dir, sizeof dir, "calendars");
    }
    if (vdir_is_dir(dir)) { fprintf(stderr, "soon migrate: %s already exists; nothing changed\n", dir); return 1; }
    char from[1024];
    snprintf(from, sizeof from, "%s", st->path);
    store_set_str(&st->path, dir);
    vdir_attach(st);
    if (store_save(st) != 0) { perror(dir); return 1; }
    const char *coll = vdir_default_collection(st);
    printf("%d items from %s are now in %s/%s/, one .ics file each,\n"
           "places and the location timeline in %s/%s/soon-meta.ics.\n"
           "%s is left as it was; delete it once you are happy.\n",
           st->nitems, from, dir, coll, dir, coll, from);
    if (getenv("SOON_FILE") && *getenv("SOON_FILE")) printf("$SOON_FILE still names %s: point it at %s.\n", from, dir);
    else if (argc > 1) printf("open it with soon -f %s, or set SOON_FILE.\n", dir);
    else printf("soon opens it from now on.\n");
    return migrate_contacts(cs);
}

/* IANA zone of the machine: $TZ, else the /etc/localtime symlink */
static const char *system_zone(char *buf, size_t n)
{
    const char *tz = getenv("TZ");
    if (tz && *tz) {
        if (*tz == ':') tz++;
        if (tz_zone_exists(tz)) { snprintf(buf, n, "%s", tz); return buf; }
    }
    char link[1024];
    ssize_t k = readlink("/etc/localtime", link, sizeof link - 1);
    if (k > 0) {
        link[k] = 0;
        const char *z = strstr(link, "zoneinfo/");
        if (z && tz_zone_exists(z + 9)) { snprintf(buf, n, "%s", z + 9); return buf; }
    }
    return NULL;
}

/* contacts.soon next to the agenda file unless overridden */
/* $SOON_CONTACTS; else next to the agenda: the contacts directory once soon migrate made it,
 * else contacts.soon */
static void contacts_path(const char *agenda, char *out, size_t n)
{
    const char *env = getenv("SOON_CONTACTS");
    if (env && *env) { snprintf(out, n, "%s", env); return; }
    const char *slash = strrchr(agenda, '/');
    int k = slash ? (int)(slash - agenda) : 0;
    if (slash) snprintf(out, n, "%.*s/contacts", k, agenda); else snprintf(out, n, "contacts");
    if (fs_is_dir(out)) return;
    if (slash) snprintf(out, n, "%.*s/contacts.soon", k, agenda); else snprintf(out, n, "contacts.soon");
}

static char *read_file(const char *path)
{
    FILE *f = strcmp(path, "-") == 0 ? stdin : fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 65536, n = 0;
    char *buf = malloc(cap);
    size_t k;
    while (buf && (k = fread(buf + n, 1, cap - n - 1, f)) > 0) {
        n += k;
        if (n + 1 >= cap) { cap *= 2; char *p = realloc(buf, cap); if (!p) { free(buf); buf = NULL; break; } buf = p; }
    }
    if (buf) buf[n] = 0;
    if (f != stdin) fclose(f);
    return buf;
}

static int write_file(const char *path, const char *text)
{
    FILE *f = strcmp(path, "-") == 0 ? stdout : fopen(path, "wb");
    if (!f) return -1;
    fputs(text, f);
    int rc = (f == stdout ? fflush(f) : fclose(f)) == 0 ? 0 : -1;
    return rc;
}

/* soon export org|ics|vcf [FILE]   /   soon import org|ics|vcf FILE */
static int transfer(store_t *st, contacts_t *cs, int argc, char **argv)
{
    bool ex = !strcmp(argv[0], "export");
    if (argc < 2) { fprintf(stderr, "usage: soon %s org|ics|vcf %s\n", argv[0], ex ? "[FILE]" : "FILE"); return 2; }
    const char *fmt = argv[1];
    const char *path = argc > 2 ? argv[2] : (ex ? "-" : NULL);
    if (!path) { fprintf(stderr, "soon import: a file is needed (- for stdin)\n"); return 2; }
    if (ex) {
        char *text;
        if (!strcmp(fmt, "org")) text = org_export(st);
        else if (!strcmp(fmt, "soon")) text = store_serialize(st);
        else if (!strcmp(fmt, "ics")) text = ics_export(st, now_utc());
        else if (!strcmp(fmt, "vcf")) text = vcf_export(cs);
        else { fprintf(stderr, "soon export: unknown format '%s' (org, ics, vcf, soon)\n", fmt); return 2; }
        int rc = write_file(path, text);
        if (rc) perror(path);
        free(text);
        return rc ? 1 : 0;
    }
    char *text = read_file(path);
    if (!text) { perror(path); return 1; }
    import_report_t rep;
    memset(&rep, 0, sizeof rep);
    int rc = 0;
    if (!strcmp(fmt, "org") || !strcmp(fmt, "ics")) {
        if (!strcmp(fmt, "org")) org_import(st, text, &rep); else ics_import(st, text, &rep);
        fprintf(stderr, "%d added, %d updated, %d skipped\n", rep.added, rep.updated, rep.skipped);
        if (rep.warnings) fprintf(stderr, "%s\n", rep.warn);
        if ((rep.added || rep.updated) && store_save(st) != 0) { perror(st->path); rc = 1; }
    } else if (!strcmp(fmt, "vcf")) {
        int n = vcf_import(cs, text);
        fprintf(stderr, "%d contacts imported\n", n);
        if (n && contacts_save(cs) != 0) { perror(cs->path); rc = 1; }
    } else { fprintf(stderr, "soon import: unknown format '%s' (org, ics, vcf)\n", fmt); rc = 2; }
    free(text);
    return rc;
}

static void config_path(char *out, size_t n)
{
    const char *env = getenv("SOON_CONFIG");
    if (env && *env) { snprintf(out, n, "%s", env); return; }
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) { snprintf(out, n, "%s/soon/config", xdg); return; }
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.config/soon/config", home ? home : ".");
}

static bool locale_is_utf8(void)
{
    const char *vars[] = { "LC_ALL", "LC_CTYPE", "LANG" };
    for (int i = 0; i < 3; i++) {
        const char *v = getenv(vars[i]);
        if (!v || !*v) continue;
        for (const char *p = v; *p; p++)
            if ((p[0] == 'u' || p[0] == 'U') && (p[1] == 't' || p[1] == 'T') && (p[2] == 'f' || p[2] == 'F')) return true;
        return false;
    }
    return false;
}

static void usage(void)
{
    fprintf(stderr,
        "soon " SOON_VERSION " — keyboard-driven agenda and todo TUI (GPL-3.0-or-later)\n"
        "usage: soon [-f FILE] [-s SLOT] [-a] [-m] [-p] [-d DAYS] [DATE]\n"
        "  -f FILE   agenda file or calendar directory (default $SOON_FILE, else\n"
        "            ~/.local/share/soon/calendars if it exists, else .../agenda.soon)\n"
        "  -s SLOT   minutes per slot in week/day views: 5 10 15 30 60 (default 15)\n"
        "  -a        ASCII glyphs only\n"
        "  -m        start without the key menu (M toggles it)\n"
        "  -V        print the version\n"
        "  -p        print what is coming up instead of opening the interface\n"
        "            (automatic when stdout is not a terminal, e.g. soon | head)\n"
        "  -d DAYS   how far ahead -p looks (default 7)\n"
        "  -c FILE   contacts file or directory (default $SOON_CONTACTS, else contacts/ next to the\n"
        "            agenda if it exists, else contacts.soon)\n"
        "  -C FILE   config file (default ~/.config/soon/config, or $SOON_CONFIG)\n"
        "  DATE      open at a date: 2026-09-14, 14.9., sep 14, +3w, next mon, w38 ...\n"
        "  keys      ? inside the app\n"
        "\n"
        "  soon export org|ics|vcf [FILE]   write org-mode, iCalendar or vCard (default stdout)\n"
        "  soon export soon [FILE]          the whole agenda as one agenda.soon text file\n"
        "  soon migrate [DIR]               turn the agenda file into a calendar directory and\n"
        "                                   contacts.soon into a contacts directory\n"
        "  soon sync                        run the config's sync command now (see SYNC.md)\n"
        "  soon remind                      notify the alarms due since the last run (for a timer)\n"
        "                                   (default: calendars/ next to it), for CalDAV sync\n"
        "  soon import org|ics|vcf FILE     merge from a file (- for stdin); nothing is deleted\n"
        "  soon config                      print a commented default config file\n"
        "  soon manual                      open the manual page (installed or not)\n"
        "  soon quick TEXT... | FILE | -    add items from a line, a file, or stdin\n"
        "                                   (soon quick Dentist thu 14:30 #medical)\n");
}

/* plain-text summary for pipes and shell prompts */
static void print_soon(store_t *st, daynum_t from, daynum_t today, int days)
{
    int idx[64];
    for (daynum_t d = from; d <= from + days; d++) {
        int n = store_day_items(st, d, idx, 64);
        int shown = 0;
        for (int k = 0; k < n; k++) if (!(st->items[idx[k]].kind == ITEM_EVENT && !item_occurs_on(&st->items[idx[k]], d))) shown++;
        if (shown == 0 && d != from) continue;
        civil_t c = days_to_civil(d);
        const place_t *p = store_place_for_day(st, d);
        printf("%s%s %d %s %d%s%s\n", d == today ? "today, " : "", civil_weekday_names[civil_weekday(d)], c.d,
               civil_month_names[c.m], c.y, p ? "  @ " : "", p ? p->name : "");
        if (shown == 0) printf("  nothing\n");
        for (int k = 0; k < n; k++) {
            const item_t *it = &st->items[idx[k]];
            if (it->kind == ITEM_EVENT && !item_occurs_on(it, d)) continue;     /* multi-day: once */
            if (it->kind == ITEM_TODO) {
                char due[32] = "";
                if (it->due >= 0) { civil_t dc = days_to_civil(it->due); snprintf(due, sizeof due, "  due %d %.3s", dc.d, civil_month_names[dc.m]); }
                printf("  [%c] %s%s\n", todo_done_on(it, d) ? 'x' : ' ', it->title ? it->title : "", due);
            } else if (it->start < 0) {
                char until[32] = "";
                if (it->until >= 0 && it->until != it->day) { civil_t uc = days_to_civil(it->until); snprintf(until, sizeof until, "  (until %d %.3s)", uc.d, civil_month_names[uc.m]); }
                printf("  all day      %s%s\n", it->title ? it->title : "", until);
            } else {
                int end = it->start + it->dur;
                printf("  %02d:%02d-%02d:%02d  %s%s%s\n", it->start / 60, it->start % 60, (end / 60) % 24, end % 60,
                       it->title ? it->title : "", it->at ? "  @ " : "", it->at ? it->at : "");
            }
        }
    }
    bool header = false;
    for (int i = 0; i < st->nitems; i++) {
        const item_t *it = &st->items[i];
        if (it->kind != ITEM_TODO) continue;
        daynum_t day = it->day >= 0 ? it->day : it->due;
        bool overdue;
        if (item_is_repeating(it)) {
            day = todo_last_open_before(it, today);
            if (day < 0) continue;
            overdue = true;
        } else {
            if (it->done_day >= 0) continue;
            bool open = (it->day >= 0 && it->day < today) || (it->due >= 0 && it->due < today);
            if (!open && day >= 0) continue;
            overdue = todo_overdue_on(it, day, today);
        }
        if (!header) { printf("open todos\n"); header = true; }
        printf("  [ ] %s%s\n", it->title ? it->title : "", overdue ? "  (overdue)" : "");
    }
}

/* directory of the running executable: /proc/self/exe, else argv[0], else a PATH search */
static bool exe_dir(const char *argv0, char *out, size_t n)
{
    char link[1024];
    ssize_t k = readlink("/proc/self/exe", link, sizeof link - 1);
    if (k > 0) { link[k] = 0; }
    else if (strchr(argv0, '/')) snprintf(link, sizeof link, "%s", argv0);
    else {
        const char *path = getenv("PATH");
        link[0] = 0;
        while (path && *path) {
            const char *colon = strchr(path, ':');
            size_t len = colon ? (size_t)(colon - path) : strlen(path);
            char cand[1024];
            snprintf(cand, sizeof cand, "%.*s/%s", (int)len, path, argv0);
            if (access(cand, X_OK) == 0) { snprintf(link, sizeof link, "%s", cand); break; }
            path = colon ? colon + 1 : NULL;
        }
        if (!link[0]) return false;
    }
    char *slash = strrchr(link, '/');
    if (!slash) return false;
    *slash = 0;
    snprintf(out, n, "%s", link[0] ? link : "/");
    return true;
}

/* soon manual: open the man page from a checkout (build/soon or ./soon) or an install */
static int show_manual(const char *argv0)
{
    char dir[1024], path[1200];
    const char *rel[] = { "../doc/soon.1", "doc/soon.1", "../share/man/man1/soon.1" };
    bool found = false;
    if (exe_dir(argv0, dir, sizeof dir)) {
        for (size_t i = 0; i < sizeof rel / sizeof rel[0] && !found; i++) {
            snprintf(path, sizeof path, "%s/%s", dir, rel[i]);
            if (access(path, R_OK) == 0) found = true;
        }
    }
    if (!found) {
        snprintf(path, sizeof path, "%s/share/man/man1/soon.1", SOON_PREFIX);
        found = access(path, R_OK) == 0;
    }
    if (!found) { fprintf(stderr, "soon: cannot find soon.1 next to the executable or under %s; see README.md\n", SOON_PREFIX); return 1; }
    execlp("man", "man", path, (char *)NULL);
    fprintf(stderr, "soon: cannot run man; the page is at %s\n", path);
    return 1;
}

/* soon quick "Pay HOA due:eom #financial"   one line from the arguments
 * soon quick FILE | -                       one item per line from a file or stdin */
static int quick_cli(store_t *st, daynum_t today, int argc, char **argv)
{
    if (argc == 0) {
        fprintf(stderr, "usage: soon quick TEXT... | FILE | -\n%s", quick_cheatsheet());
        return 2;
    }
    FILE *f = NULL;
    char line[1024] = "";
    if (argc == 1 && !strcmp(argv[0], "-")) f = stdin;
    else if (argc == 1 && strchr(argv[0], ' ') == NULL) {
        f = fopen(argv[0], "r");                     /* a file if one exists, else a one-word item */
    }
    int added = 0, failed = 0;
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\n")] = 0;
            char *q = line;
            while (*q == ' ' || *q == '\t') q++;
            if (!*q || (q[0] == '#' && (q[1] == ' ' || !q[1]))) continue;
            item_t it;
            char msg[160], desc[600];
            if (quick_parse(q, today, &it, msg, sizeof msg) != 0) {
                fprintf(stderr, "soon: cannot read '%s': %s\n", q, msg);
                failed++;
                continue;
            }
            store_add_item(st, &it);
            quick_describe(&it, desc, sizeof desc);
            quick_item_free(&it);
            printf("added  %s%s%s\n", desc, msg[0] ? "  -- " : "", msg);
            added++;
        }
        if (f != stdin) fclose(f);
    } else {
        for (int i = 0; i < argc; i++) {
            if (line[0]) strncat(line, " ", sizeof line - strlen(line) - 1);
            strncat(line, argv[i], sizeof line - strlen(line) - 1);
        }
        item_t it;
        char msg[160], desc[600];
        if (quick_parse(line, today, &it, msg, sizeof msg) != 0) {
            fprintf(stderr, "soon: cannot read '%s': %s\n", line, msg);
            return 1;
        }
        store_add_item(st, &it);
        quick_describe(&it, desc, sizeof desc);
        quick_item_free(&it);
        printf("added  %s%s%s\n", desc, msg[0] ? "  -- " : "", msg);
        added++;
    }
    if (added && store_save(st) != 0) { perror(st->path); return 1; }
    return failed ? 1 : 0;
}

int main(int argc, char **argv)
{
    char path[1024];
    default_path(path, sizeof path);
    char cpath[1024] = "", confpath[1024] = "";
    int slot = 0, days = 7;
    bool ascii = false, nomenu = false, print = !isatty(STDOUT_FILENO);
    int opt;
    while ((opt = getopt(argc, argv, "f:c:C:s:apd:mhV")) != -1) {
        switch (opt) {
        case 'f': snprintf(path, sizeof path, "%s", optarg); break;
        case 'c': snprintf(cpath, sizeof cpath, "%s", optarg); break;
        case 'C': snprintf(confpath, sizeof confpath, "%s", optarg); break;
        case 's': slot = atoi(optarg); if (slot != 5 && slot != 10 && slot != 15 && slot != 30 && slot != 60) { usage(); return 2; } break;
        case 'a': ascii = true; break;
        case 'm': nomenu = true; break;
        case 'V': printf("soon %s\n", SOON_VERSION); return 0;
        case 'p': print = true; break;
        case 'd': days = atoi(optarg); if (days < 0 || days > 3650) { usage(); return 2; } break;
        default: usage(); return opt == 'h' ? 0 : 2;
        }
    }

    if (optind < argc && !strcmp(argv[optind], "config")) { fputs(config_template(), stdout); return 0; }
    if (optind < argc && !strcmp(argv[optind], "manual")) return show_manual(argv[0]);

    config_t conf;
    config_defaults(&conf);
    if (!confpath[0]) config_path(confpath, sizeof confpath);
    {
        char err[512];
        int crc = config_load(&conf, confpath, err, sizeof err);
        if (crc < 0) { perror(confpath); return 1; }
        if (crc == 0 && err[0]) fprintf(stderr, "soon: %s: %s\n", confpath, err);
    }
    if (slot == 0) slot = conf.slot;
    if (conf.menu == 0) nomenu = true;

    store_t st;
    store_init(&st, path);
    if (vdir_is_dir(path)) vdir_attach(&st);
    int rc = store_load(&st);
    if (rc < 0) { perror(path); return 1; }
    if (!cpath[0]) contacts_path(path, cpath, sizeof cpath);
    contacts_t cs;
    contacts_init(&cs, cpath);
    if (fs_is_dir(cpath)) cdir_attach(&cs);
    if (contacts_load(&cs) < 0) { perror(cpath); return 1; }

    char synclog[1024];
    bool remind = optind < argc && !strcmp(argv[optind], "remind");
    sync_log_path(synclog, sizeof synclog, conf.sync[0] != 0 || remind);
    if (remind) {
        char statedir[1024];
        snprintf(statedir, sizeof statedir, "%s", synclog);
        *strrchr(statedir, '/') = 0;
        rc = remind_cli(&st, &conf, statedir);
        contacts_free(&cs);
        store_free(&st);
        return rc;
    }
    if (optind < argc && !strcmp(argv[optind], "sync")) {
        /* in the foreground, output to the terminal */
        if (!conf.sync[0]) { fprintf(stderr, "soon sync: no sync command; add 'sync: vdirsyncer sync' to %s (see SYNC.md)\n", confpath); rc = 2; }
        else { int s = system(conf.sync); rc = s == -1 ? 1 : WIFEXITED(s) ? WEXITSTATUS(s) : 1; }
        contacts_free(&cs);
        store_free(&st);
        return rc;
    }
    if (optind < argc && !strcmp(argv[optind], "migrate")) {
        rc = migrate(&st, &cs, argc - optind, argv + optind);
        contacts_free(&cs);
        store_free(&st);
        return rc;
    }
    if (optind < argc && (!strcmp(argv[optind], "export") || !strcmp(argv[optind], "import"))) {
        rc = transfer(&st, &cs, argc - optind, argv + optind);
        contacts_free(&cs);
        store_free(&st);
        return rc;
    }

    /* first run: invent a home from the system zone so sun times work immediately */
    if (!st.home) {
        char zone[128];
        const char *z = system_zone(zone, sizeof zone);
        const city_t *c = z ? city_for_zone(z) : NULL;
        if (c) { store_add_place(&st, c->name, c->lat, c->lon, c->zone); store_set_home(&st, c->name); }
        else if (z) { store_add_place(&st, "Home", 0, 0, z); store_set_home(&st, "Home"); }
    }

    /* today in the home zone */
    daynum_t today;
    {
        const place_t *home = st.home ? store_find_place(&st, st.home) : NULL;
        int y, m, d, hh, mm, off;
        if (tz_utc_to_wall(home && home->zone ? home->zone : "UTC", now_utc(), &y, &m, &d, &hh, &mm, &off) == 0)
            today = civil_to_days(y, m, d);
        else today = (daynum_t)(now_utc() / 86400);
    }
    if (optind < argc && !strcmp(argv[optind], "quick")) {
        int before = st.nitems;
        rc = quick_cli(&st, today, argc - optind - 1, argv + optind + 1);
        /* captured from the shell: on its way to the other devices without waiting for it */
        if (st.nitems > before && st.be && conf.sync[0]) proc_start(conf.sync, synclog);
        contacts_free(&cs);
        store_free(&st);
        return rc;
    }

    daynum_t start = -1;
    if (optind < argc) {
        char expr[256] = "";
        for (int i = optind; i < argc; i++) { if (expr[0]) strncat(expr, " ", sizeof expr - strlen(expr) - 1); strncat(expr, argv[i], sizeof expr - strlen(expr) - 1); }
        char err[64];
        if (datejump_parse(expr, today, &start, err, sizeof err) != 0) { fprintf(stderr, "soon: %s: %s\n", expr, err); return 2; }
    }

    if (print) {
        print_soon(&st, start >= 0 ? start : today, today, days);
        contacts_free(&cs);
        store_free(&st);
        return 0;
    }
    bool uni = conf.unicode < 0 ? locale_is_utf8() : conf.unicode == 1;
    app_config_t cfg = { &st, &cs, &conf, now_utc, slot, conf.work_start, !ascii && uni, !nomenu, synclog };
    rc = app_run(&cfg, start);
    contacts_free(&cs);
    store_free(&st);
    return rc;
}
