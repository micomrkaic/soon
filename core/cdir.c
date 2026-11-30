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

/* cdir.c — contacts as a directory of vCards, see cdir.h. The same scheme
 * as vdir.c: a table of files with their UID, signature on disk and our own
 * export of their contact as last read or written; a save writes a file only
 * when that export changed, so a card another client wrote stays byte for
 * byte as it is until its contact is edited here. */
#define _POSIX_C_SOURCE 200809L
#include "cdir.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "fsutil.h"
#include "text.h"

typedef struct {
    char *uid, *book, *name;
    fsig_t sig;
    char *known;
    bool seen;
} cfile_t;

typedef struct {
    cfile_t *f;
    int nf, cap;
} cdir_t;

static cdir_t *CD(contacts_t *cs) { return (cdir_t *)cs->be_state; }

static void path_in(const contacts_t *cs, const char *book, const char *name, char *out, size_t n)
{
    if (name) snprintf(out, n, "%s/%s/%s", cs->path, book, name);
    else snprintf(out, n, "%s/%s", cs->path, book);
}

static cfile_t *by_uid(cdir_t *cd, const char *uid)
{
    for (int i = 0; i < cd->nf; i++) if (cd->f[i].uid[0] && !strcmp(cd->f[i].uid, uid)) return &cd->f[i];
    return NULL;
}

static cfile_t *by_name(cdir_t *cd, const char *book, const char *name)
{
    for (int i = 0; i < cd->nf; i++) if (!strcmp(cd->f[i].book, book) && !strcmp(cd->f[i].name, name)) return &cd->f[i];
    return NULL;
}

static cfile_t *file_add(cdir_t *cd, const char *book, const char *name)
{
    if (cd->nf == cd->cap) {
        int nc = cd->cap ? cd->cap * 2 : 64;
        cfile_t *p = realloc(cd->f, (size_t)nc * sizeof *p);
        if (!p) return NULL;
        cd->f = p; cd->cap = nc;
    }
    cfile_t *f = &cd->f[cd->nf++];
    memset(f, 0, sizeof *f);
    f->uid = xstrdup("");
    f->book = xstrdup(book);
    f->name = xstrdup(name);
    return f;
}

static void file_drop(cdir_t *cd, cfile_t *f)
{
    free(f->uid); free(f->book); free(f->name); free(f->known);
    int i = (int)(f - cd->f);
    memmove(&cd->f[i], &cd->f[i + 1], (size_t)(cd->nf - i - 1) * sizeof *f);
    cd->nf--;
}

static int contact_by_uid(contacts_t *cs, const char *uid)
{
    char u[512];
    for (int i = 0; i < cs->n; i++) { contact_uid(&cs->c[i], u, sizeof u); if (!strcmp(u, uid)) return i; }
    return -1;
}

static void notice(contacts_t *cs, ...)
{
    if (cs->notice[0]) return;
    size_t len = 0, cap = sizeof cs->notice;
    va_list ap;
    va_start(ap, cs);
    for (const char *s; (s = va_arg(ap, const char *)) != NULL;) {
        size_t k = strlen(s);
        if (k > 100) k = 100;
        if (k > cap - 1 - len) k = cap - 1 - len;
        memcpy(cs->notice + len, s, k);
        len += k;
    }
    va_end(ap);
    cs->notice[len] = 0;
}

static char *known_of(const contact_t *c) { return vcf_export_one(c); }

/* read one card file into the contacts and the table (f: its entry, reused) */
static void load_file(contacts_t *cs, cdir_t *cd, const char *book, const char *name, cfile_t *f)
{
    char path[2048];
    path_in(cs, book, name, path, sizeof path);
    fsig_t sig = fs_sig(path);
    char *text = fs_slurp(path);
    if (!f) f = file_add(cd, book, name);
    if (!f) { free(text); return; }
    free(f->known); f->known = NULL;
    free(f->uid); f->uid = xstrdup("");
    f->sig = sig;
    f->seen = true;
    if (!text) return;
    contacts_t one;
    memset(&one, 0, sizeof one);
    int n = vcf_import_ex(&one, text, VCF_EXACT);
    free(text);
    if (n != 1) {   /* none, or several cards in one file: shown nowhere, never touched */
        if (n > 1) notice(cs, name, " holds several cards; left alone", (char *)NULL);
        contacts_free(&one);
        return;
    }
    char u[512];
    contact_uid(&one.c[0], u, sizeof u);
    cfile_t *other = by_uid(cd, u);
    if (other && other != f) {
        notice(cs, name, " has a UID already read from ", other->name, "; ignored", (char *)NULL);
        contacts_free(&one);
        return;
    }
    /* an id this list already uses: the UID stays a field, the id is made new */
    for (int i = 0; i < cs->n; i++) if (!strcmp(cs->c[i].id, one.c[0].id)) {
        if (!strncmp(u, "soon-", 5)) { char line[600]; snprintf(line, sizeof line, "  uid: %s", u); str_append_line(&one.c[0].extra, line); }
        one.c[0].id[0] = 0;
        break;
    }
    int k = contacts_add(cs, &one.c[0]);
    contacts_free(&one);
    if (k < 0) return;
    free(f->uid);
    f->uid = xstrdup(u);
    f->known = known_of(&cs->c[k]);
}

const char *cdir_default_book(const contacts_t *cs)
{
    static char name[256];
    char **v;
    int n = fs_list(cs->path, true, ".vcf", &v);
    snprintf(name, sizeof name, "%s", n ? v[0] : "contacts");
    fs_free_list(v, n);
    return name;
}

static int be_load(contacts_t *cs)
{
    cdir_t *cd = CD(cs);
    char **books;
    int nb = fs_list(cs->path, true, ".vcf", &books);
    for (int b = 0; b < nb; b++) {
        char dir[2048], **files;
        path_in(cs, books[b], NULL, dir, sizeof dir);
        int nf = fs_list(dir, false, ".vcf", &files);
        for (int i = 0; i < nf; i++) load_file(cs, cd, books[b], files[i], NULL);
        fs_free_list(files, nf);
    }
    fs_free_list(books, nb);
    cs->dirty = false;
    return 0;
}

static bool name_taken(void *ctx, const char *name)
{
    void **c = ctx;
    return by_name((cdir_t *)c[0], (const char *)c[1], name) != NULL;
}

static void conflict(contacts_t *cs, cfile_t *f, const char *ours)
{
    char dir[2048], p[2600];
    snprintf(dir, sizeof dir, "%s.conflicts", cs->path);
    fs_mkdir_p(dir);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    char ts[32];
    strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", &tm);
    snprintf(p, sizeof p, "%s/%s-%s", dir, ts, f->name);
    fs_write_atomic(p, ours);
    notice(cs, f->name, " changed on disk meanwhile: kept that, yours is in ", p, (char *)NULL);
}

static void reload(contacts_t *cs, cdir_t *cd, cfile_t *f)
{
    char book[256], name[256];
    snprintf(book, sizeof book, "%s", f->book);
    snprintf(name, sizeof name, "%s", f->name);
    if (f->uid[0]) { int k = contact_by_uid(cs, f->uid); if (k >= 0) contacts_delete(cs, k); }
    load_file(cs, cd, book, name, f);
}

static int be_save(contacts_t *cs)
{
    cdir_t *cd = CD(cs);
    int rc = 0, err = 0;
    fs_mkdir_p(cs->path);
    /* a new contact gets a UID of its own */
    for (int i = 0; i < cs->n; i++) {
        char u[512];
        contact_uid(&cs->c[i], u, sizeof u);
        if (by_uid(cd, u) || strncmp(u, "soon-", 5) != 0) continue;
        char fresh[64], line[80];
        fs_new_uuid(fresh, sizeof fresh);
        snprintf(line, sizeof line, "  uid: %s", fresh);
        str_append_line(&cs->c[i].extra, line);
    }
    for (int i = 0; i < cd->nf; i++) cd->f[i].seen = cd->f[i].uid[0] == 0;
    char **again = NULL;
    int nagain = 0;
    char book[256] = "";
    for (int i = 0; i < cs->n; i++) {
        const contact_t *c = &cs->c[i];
        char u[512], path[2048];
        contact_uid(c, u, sizeof u);
        char *text = vcf_export_one(c);
        cfile_t *f = by_uid(cd, u);
        if (!f) {
            if (!book[0]) snprintf(book, sizeof book, "%s", cdir_default_book(cs));
            char dir[2048], name[256];
            path_in(cs, book, NULL, dir, sizeof dir);
            fs_mkdir_p(dir);
            void *ctx[2] = { cd, book };
            fs_name_for(dir, u, ".vcf", name_taken, ctx, name, sizeof name);
            path_in(cs, book, name, path, sizeof path);
            if (fs_write_atomic(path, text) != 0) { rc = -1; err = errno; free(text); continue; }
            f = file_add(cd, book, name);
            if (f) { free(f->uid); f->uid = xstrdup(u); f->known = text; text = NULL; f->sig = fs_sig(path); f->seen = true; }
            free(text);
            continue;
        }
        f->seen = true;
        if (f->known && !strcmp(text, f->known)) { free(text); continue; }
        path_in(cs, f->book, f->name, path, sizeof path);
        if (!fs_sig_eq(fs_sig(path), f->sig)) {
            conflict(cs, f, text);
            again = realloc(again, (size_t)(nagain + 1) * sizeof *again);
            if (again) again[nagain++] = xstrdup(f->uid);
            free(text);
            continue;
        }
        if (fs_write_atomic(path, text) != 0) { rc = -1; err = errno; free(text); continue; }
        free(f->known);
        f->known = text;
        f->sig = fs_sig(path);
    }
    for (int i = cd->nf - 1; i >= 0; i--) {
        cfile_t *f = &cd->f[i];
        if (f->seen) continue;
        char path[2048];
        path_in(cs, f->book, f->name, path, sizeof path);
        fsig_t cur = fs_sig(path);
        if (!cur.exists) { file_drop(cd, f); continue; }
        if (fs_sig_eq(cur, f->sig)) { if (unlink(path) == 0 || errno == ENOENT) file_drop(cd, f); else { rc = -1; err = errno; } continue; }
        notice(cs, f->name, " changed on disk after you deleted it here: kept it", (char *)NULL);
        again = realloc(again, (size_t)(nagain + 1) * sizeof *again);
        if (again) again[nagain++] = xstrdup(f->uid);
    }
    for (int i = 0; i < nagain; i++) {
        cfile_t *f = by_uid(cd, again[i]);
        if (f) reload(cs, cd, f);
        free(again[i]);
    }
    free(again);
    if (rc == 0) cs->dirty = false; else errno = err;
    return rc;
}

static int be_refresh(contacts_t *cs)
{
    cdir_t *cd = CD(cs);
    int changes = 0;
    for (int i = 0; i < cd->nf; i++) cd->f[i].seen = false;
    char **books;
    int nb = fs_list(cs->path, true, ".vcf", &books);
    for (int b = 0; b < nb; b++) {
        char dir[2048], **files;
        path_in(cs, books[b], NULL, dir, sizeof dir);
        int nf = fs_list(dir, false, ".vcf", &files);
        for (int i = 0; i < nf; i++) {
            cfile_t *f = by_name(cd, books[b], files[i]);
            char path[2048];
            path_in(cs, books[b], files[i], path, sizeof path);
            if (!f) { load_file(cs, cd, books[b], files[i], NULL); changes++; continue; }
            f->seen = true;
            if (fs_sig_eq(fs_sig(path), f->sig)) continue;
            reload(cs, cd, f);
            changes++;
        }
        fs_free_list(files, nf);
    }
    fs_free_list(books, nb);
    for (int i = cd->nf - 1; i >= 0; i--) {
        if (cd->f[i].seen) continue;
        if (cd->f[i].uid[0]) { int k = contact_by_uid(cs, cd->f[i].uid); if (k >= 0) contacts_delete(cs, k); }
        file_drop(cd, &cd->f[i]);
        changes++;
    }
    if (changes) cs->dirty = false;
    return changes;
}

static void be_release(contacts_t *cs)
{
    cdir_t *cd = CD(cs);
    if (!cd) return;
    for (int i = 0; i < cd->nf; i++) { free(cd->f[i].uid); free(cd->f[i].book); free(cd->f[i].name); free(cd->f[i].known); }
    free(cd->f);
    free(cd);
    cs->be_state = NULL;
}

static const contacts_backend_t cdir_backend = { be_load, be_save, be_refresh, be_release };

void cdir_attach(contacts_t *cs)
{
    size_t n = strlen(cs->path);
    while (n > 1 && cs->path[n - 1] == '/') cs->path[--n] = 0;
    cs->be_state = calloc(1, sizeof(cdir_t));
    cs->be = cs->be_state ? &cdir_backend : NULL;
}
