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

/* vdir.c — the store as a calendar directory, see vdir.h
 *
 * The store keeps the items in memory as always; this backend keeps a table
 * of the files they came from. For each file: the UID it holds, its
 * collection and name, what the file looked like on disk when we last read
 * or wrote it (inode, size, mtime), and our own export of its items at that
 * moment. A save exports every UID again and writes a file only when that
 * export differs from the remembered one, so a file another client wrote is
 * left byte for byte as it is until its item is actually changed here.
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "vdir.h"

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "codecs.h"
#include "text.h"

#if defined(__APPLE__)
#define MTIME_NS(s) ((long long)(s).st_mtimespec.tv_sec * 1000000000LL + (s).st_mtimespec.tv_nsec)
#else
#define MTIME_NS(s) ((long long)(s).st_mtim.tv_sec * 1000000000LL + (s).st_mtim.tv_nsec)
#endif

typedef struct {
    bool exists;
    long long ino, size, mtime;
} fsig_t;

typedef struct {
    char *uid;        /* "" for a file holding no event or todo: never touched */
    char *coll, *name;
    fsig_t sig;
    char *known;      /* our export of the file's items as last read or written, DTSTAMP removed */
    bool seen;
} vfile_t;

typedef struct {
    vfile_t *f;
    int nf, cap;
    fsig_t meta_sig;     /* soon.meta (older layout, read until the journal exists) */
    char *meta_known;    /* places, home, timeline as last read or written */
    char *jcoll, *jname; /* where the journal carrying them lives; NULL: not written yet */
} vdir_t;

/* places, home and the location timeline travel as a VJOURNAL with this UID,
 * which phones ignore and CalDAV servers keep */
#define META_UID "soon-meta"
#define META_NAME "soon-meta.ics"

static vdir_t *VD(store_t *st) { return (vdir_t *)st->be_state; }

bool vdir_is_dir(const char *path)
{
    struct stat sb;
    return stat(path, &sb) == 0 && S_ISDIR(sb.st_mode);
}

/* ---------- files ---------- */

static fsig_t sig_of(const char *path)
{
    fsig_t s = { false, 0, 0, 0 };
    struct stat sb;
    if (stat(path, &sb) == 0) { s.exists = true; s.ino = (long long)sb.st_ino; s.size = (long long)sb.st_size; s.mtime = MTIME_NS(sb); }
    return s;
}

static bool sig_eq(fsig_t a, fsig_t b)
{
    return a.exists == b.exists && (!a.exists || (a.ino == b.ino && a.size == b.size && a.mtime == b.mtime));
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    sbuf_t b = { 0, 0, 0 };
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) sb_put(&b, chunk, n);
    bool err = ferror(f) != 0;
    fclose(f);
    if (err) { free(b.s); return NULL; }
    return b.s ? b.s : xstrdup("");
}

/* write next to the target under a dot name (ignored by readers), fsync, rename over it */
static int write_atomic(const char *path, const char *text)
{
    char tmp[2200];
    const char *slash = strrchr(path, '/');
    int tl = slash ? snprintf(tmp, sizeof tmp, "%.*s/.%s.%ld.tmp", (int)(slash - path), path, slash + 1, (long)getpid())
                  : snprintf(tmp, sizeof tmp, ".%s.%ld.tmp", path, (long)getpid());
    if (tl < 0 || (size_t)tl >= sizeof tmp) { errno = ENAMETOOLONG; return -1; }   /* never a cut-short name */
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    size_t len = strlen(text), off = 0;
    while (off < len) {
        ssize_t k = write(fd, text + off, len - off);
        if (k < 0) { if (errno == EINTR) continue; close(fd); unlink(tmp); return -1; }
        off += (size_t)k;
    }
    if (fsync(fd) != 0) { close(fd); unlink(tmp); return -1; }
    if (close(fd) != 0) { unlink(tmp); return -1; }
    if (rename(tmp, path) != 0) { int e = errno; unlink(tmp); errno = e; return -1; }
    return 0;
}

static void mkdir_p(const char *path)
{
    char buf[2048];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(buf, 0755); *p = '/'; }
    mkdir(buf, 0755);
}

static void path_in(const store_t *st, const char *coll, const char *name, char *out, size_t n)
{
    if (name) snprintf(out, n, "%s/%s/%s", st->path, coll, name);
    else snprintf(out, n, "%s/%s", st->path, coll);
}

/* the comparable part of an export: everything but DTSTAMP, which changes on every export */
static char *normalize(const char *ics)
{
    sbuf_t b = { 0, 0, 0 };
    for (const char *p = ics; *p;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p + 1) : strlen(p);
        if (strncmp(p, "DTSTAMP:", 8) != 0) sb_put(&b, p, len);
        p += len;
    }
    return b.s ? b.s : xstrdup("");
}

static char *known_of(store_t *st, const int *idx, int n)
{
    char *x = ics_export_items(st, idx, n, 0);
    char *r = normalize(x);
    free(x);
    return r;
}

/* the store's items grouped by UID: order[] holds item indices with each group contiguous,
 * start[k]..start[k+1] the k-th group, uids[i] the group UID of item i */
typedef struct {
    char **uids;
    int *order, *start, ngroups;
} groups_t;

static const groups_t *cmp_ctx;
static int cmp_by_uid(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    int c = strcmp(cmp_ctx->uids[x], cmp_ctx->uids[y]);
    return c ? c : (x > y) - (x < y);
}

static bool groups_build(store_t *st, groups_t *g)
{
    int n = st->nitems;
    g->uids = calloc((size_t)n + 1, sizeof *g->uids);
    g->order = malloc(((size_t)n + 1) * sizeof *g->order);
    g->start = malloc(((size_t)n + 2) * sizeof *g->start);
    g->ngroups = 0;
    if (!g->uids || !g->order || !g->start) return false;
    for (int i = 0; i < n; i++) {
        char u[512];
        item_group_uid(&st->items[i], u, sizeof u);
        g->uids[i] = xstrdup(u);
        g->order[i] = i;
    }
    cmp_ctx = g;
    if (n > 1) qsort(g->order, (size_t)n, sizeof *g->order, cmp_by_uid);
    for (int i = 0; i < n; i++)
        if (i == 0 || strcmp(g->uids[g->order[i]], g->uids[g->order[i - 1]]) != 0) g->start[g->ngroups++] = i;
    g->start[g->ngroups] = n;
    return true;
}

static void groups_free(store_t *st, groups_t *g)
{
    if (g->uids) for (int i = 0; i < st->nitems; i++) free(g->uids[i]);
    free(g->uids); free(g->order); free(g->start);
}

/* ---------- the file table ---------- */

static vfile_t *vf_by_uid(vdir_t *vd, const char *uid)
{
    for (int i = 0; i < vd->nf; i++) if (vd->f[i].uid[0] && !strcmp(vd->f[i].uid, uid)) return &vd->f[i];
    return NULL;
}

static vfile_t *vf_by_name(vdir_t *vd, const char *coll, const char *name)
{
    for (int i = 0; i < vd->nf; i++) if (!strcmp(vd->f[i].coll, coll) && !strcmp(vd->f[i].name, name)) return &vd->f[i];
    return NULL;
}

static vfile_t *vf_add(vdir_t *vd, const char *coll, const char *name)
{
    if (vd->nf == vd->cap) {
        int nc = vd->cap ? vd->cap * 2 : 64;
        vfile_t *p = realloc(vd->f, (size_t)nc * sizeof *p);
        if (!p) return NULL;
        vd->f = p; vd->cap = nc;
    }
    vfile_t *f = &vd->f[vd->nf++];
    memset(f, 0, sizeof *f);
    f->uid = xstrdup("");
    f->coll = xstrdup(coll);
    f->name = xstrdup(name);
    return f;
}

static void vf_drop(vdir_t *vd, vfile_t *f)
{
    free(f->uid); free(f->coll); free(f->name); free(f->known);
    int i = (int)(f - vd->f);
    memmove(&vd->f[i], &vd->f[i + 1], (size_t)(vd->nf - i - 1) * sizeof *f);
    vd->nf--;
}

/* delete every item travelling under uid */
static void group_remove(store_t *st, const char *uid)
{
    char g[512];
    for (int i = st->nitems - 1; i >= 0; i--) {
        item_group_uid(&st->items[i], g, sizeof g);
        if (!strcmp(g, uid)) store_delete_item(st, i);
    }
}

/* the UID of the first component, read cheaply, to refuse a second file with the same UID */
static void first_uid(const char *text, char *out, size_t n)
{
    out[0] = 0;
    const char *u = strstr(text, "\nUID:");
    if (!u) return;
    u += 5;
    size_t k = 0;
    while (u[k] && u[k] != '\r' && u[k] != '\n' && k + 1 < n) { out[k] = u[k]; k++; }
    out[k] = 0;
}

/* the message for the status line: the pieces joined, each cut to 100 bytes (a long path
 * keeps its start), the whole to the buffer; a list ending in NULL */
static void notice(store_t *st, ...)
{
    if (st->notice[0]) return;   /* the first one is the one to read */
    size_t len = 0, cap = sizeof st->notice;
    va_list ap;
    va_start(ap, st);
    for (const char *s; (s = va_arg(ap, const char *)) != NULL;) {
        size_t k = strlen(s);
        if (k > 100) k = 100;
        if (k > cap - 1 - len) k = cap - 1 - len;
        memcpy(st->notice + len, s, k);
        len += k;
    }
    va_end(ap);
    st->notice[len] = 0;
}

/* read one file into the store and the table (f: its existing entry, reused) */
static void load_file(store_t *st, vdir_t *vd, const char *coll, const char *name, vfile_t *f)
{
    char path[2048];
    path_in(st, coll, name, path, sizeof path);
    fsig_t sig = sig_of(path);
    char *text = slurp(path);
    if (!f) f = vf_add(vd, coll, name);
    if (!f) { free(text); return; }
    free(f->known); f->known = NULL;
    free(f->uid); f->uid = xstrdup("");
    f->sig = sig;
    f->seen = true;
    if (!text) return;

    char u[512];
    first_uid(text, u, sizeof u);
    if (!strcmp(u, META_UID)) {
        char *m = ics_journal_text(text);
        free(text);
        if (!m) return;
        store_clear_meta(st);
        store_parse(st, m);
        free(m);
        free(vd->meta_known);
        vd->meta_known = store_serialize_meta(st);
        free(vd->jcoll); free(vd->jname);
        vd->jcoll = xstrdup(coll);
        vd->jname = xstrdup(name);
        return;
    }
    if (u[0]) {
        vfile_t *other = vf_by_uid(vd, u);
        if (other && other != f) {
            notice(st, name, " holds a UID already read from ", other->name, "; ignored", (char *)NULL);
            free(text);
            return;
        }
    }
    int before = st->nitems;
    import_report_t rep;
    ics_import_ex(st, text, &rep, ICS_EXACT);
    free(text);
    /* the group's UID: of the first item the file added that is not a moved occurrence */
    char g[512] = "";
    for (int i = before; i < st->nitems; i++) {
        char s[8];
        if (!item_extra_get(&st->items[i], "series", s, sizeof s)) { item_uid(&st->items[i], g, sizeof g); break; }
    }
    if (!g[0] && st->nitems > before) item_group_uid(&st->items[before], g, sizeof g);
    if (!g[0]) return;   /* nothing soon models (a journal, a free/busy block): left alone */
    free(f->uid);
    f->uid = xstrdup(g);
    int n = st->nitems - before;
    int *idx = malloc(((size_t)n + 1) * sizeof *idx);
    if (!idx) return;
    for (int i = 0; i < n; i++) idx[i] = before + i;
    f->known = known_of(st, idx, n);
    free(idx);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* sorted names in dir: subdirectories (want_dirs) or *.ics files; none starting with '.' */
static int list_dir(const char *dir, bool want_dirs, char ***out)
{
    *out = NULL;
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0, cap = 0;
    char **v = NULL;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char p[2048];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat sb;
        if (stat(p, &sb) != 0) continue;
        if (want_dirs ? !S_ISDIR(sb.st_mode) : !S_ISREG(sb.st_mode)) continue;
        size_t L = strlen(e->d_name);
        if (!want_dirs && (L < 5 || strcmp(e->d_name + L - 4, ".ics") != 0)) continue;
        if (n == cap) { cap = cap ? cap * 2 : 32; char **q = realloc(v, (size_t)cap * sizeof *q); if (!q) break; v = q; }
        v[n++] = xstrdup(e->d_name);
    }
    closedir(d);
    if (n > 1) qsort(v, (size_t)n, sizeof *v, cmp_str);
    *out = v;
    return n;
}

static void free_list(char **v, int n)
{
    for (int i = 0; i < n; i++) free(v[i]);
    free(v);
}

/* ---------- soon.meta ---------- */

static void meta_path(const store_t *st, char *out, size_t n) { snprintf(out, n, "%s/soon.meta", st->path); }

static void load_meta(store_t *st, vdir_t *vd)
{
    char p[2048];
    meta_path(st, p, sizeof p);
    vd->meta_sig = sig_of(p);
    char *text = slurp(p);
    if (text) { store_parse(st, text); free(text); }
    free(vd->meta_known);
    vd->meta_known = store_serialize_meta(st);
}

/* ---------- backend ---------- */

const char *vdir_default_collection(const store_t *st)
{
    static char name[256];
    char **v;
    int n = list_dir(st->path, true, &v);
    snprintf(name, sizeof name, "%s", n ? v[0] : "agenda");
    free_list(v, n);
    return name;
}

static int be_load(store_t *st)
{
    vdir_t *vd = VD(st);
    load_meta(st, vd);
    char **colls;
    int nc = list_dir(st->path, true, &colls);
    /* places and the timeline first: reading an event needs the zone of its day */
    for (int c = 0; c < nc; c++) {
        char p[2048];
        path_in(st, colls[c], META_NAME, p, sizeof p);
        if (sig_of(p).exists) load_file(st, vd, colls[c], META_NAME, NULL);
    }
    for (int c = 0; c < nc; c++) {
        char dir[2048], **files;
        path_in(st, colls[c], NULL, dir, sizeof dir);
        int nfi = list_dir(dir, false, &files);
        for (int i = 0; i < nfi; i++) if (!vf_by_name(vd, colls[c], files[i])) load_file(st, vd, colls[c], files[i], NULL);
        free_list(files, nfi);
    }
    free_list(colls, nc);
    st->dirty = false;
    return 0;
}

/* a new item gets a full random UID, so items made on different machines never collide */
static void new_uid(char *out, size_t n)
{
    unsigned char r[16];
    bool ok = false;
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) { ok = read(fd, r, sizeof r) == (ssize_t)sizeof r; close(fd); }
    if (!ok) {
        unsigned long long x = (unsigned long long)time(NULL) ^ ((unsigned long long)getpid() << 32) ^ (unsigned long long)clock();
        for (int i = 0; i < 16; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; r[i] = (unsigned char)x; }
    }
    r[6] = (unsigned char)((r[6] & 0x0f) | 0x40);   /* version 4 */
    r[8] = (unsigned char)((r[8] & 0x3f) | 0x80);   /* variant */
    snprintf(out, n, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
}

/* a file name for a UID: its safe characters, ".ics", unique in the collection */
static void name_for(store_t *st, vdir_t *vd, const char *coll, const char *uid, char *out, size_t n)
{
    char base[200];
    size_t k = 0;
    for (const char *p = uid; *p && k + 1 < sizeof base; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '@';
        base[k++] = ok ? c : '_';
    }
    base[k] = 0;
    if (!k || base[0] == '.') { base[0] = 'x'; if (!k) base[1] = 0; }
    for (int i = 0;; i++) {
        if (i) snprintf(out, n, "%s-%d.ics", base, i); else snprintf(out, n, "%s.ics", base);
        char p[2048];
        path_in(st, coll, out, p, sizeof p);
        if (!vf_by_name(vd, coll, out) && !sig_of(p).exists) return;
    }
}

/* keep what we meant to write, then take the file as it is now */
static void conflict(store_t *st, vfile_t *f, const char *ours)
{
    char dir[2048], p[2600];
    snprintf(dir, sizeof dir, "%s.conflicts", st->path);
    mkdir_p(dir);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    char ts[32];
    strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", &tm);
    snprintf(p, sizeof p, "%s/%s-%s", dir, ts, f->name);
    write_atomic(p, ours);
    notice(st, f->name, " changed on disk meanwhile: kept that, yours is in ", p, (char *)NULL);
}

static int be_save(store_t *st)
{
    vdir_t *vd = VD(st);
    int rc = 0, saved_errno = 0;
    mkdir_p(st->path);

    /* new items get a UID of their own; moved occurrences travel under their series' */
    for (int i = 0; i < st->nitems; i++) {
        item_t *it = &st->items[i];
        char u[512], s[8];
        if (item_extra_get(it, "series", s, sizeof s) || item_extra_get(it, "uid", u, sizeof u)) continue;
        item_uid(it, u, sizeof u);
        if (vf_by_uid(vd, u)) continue;
        char fresh[64], line[80];
        new_uid(fresh, sizeof fresh);
        snprintf(line, sizeof line, "  uid: %s", fresh);
        str_append_line(&it->extra, line);
    }

    for (int i = 0; i < vd->nf; i++) vd->f[i].seen = vd->f[i].uid[0] == 0;   /* foreign files are never deleted */
    char **reload = NULL;
    int nreload = 0;
    const char *defcoll = NULL;
    char defbuf[256];

    groups_t gr;
    if (!groups_build(st, &gr)) { groups_free(st, &gr); errno = ENOMEM; return -1; }
    long long now = (long long)time(NULL);
    for (int k = 0; k < gr.ngroups; k++) {
        const int *idx = gr.order + gr.start[k];
        int n = gr.start[k + 1] - gr.start[k];
        const char *g = gr.uids[idx[0]];
        char *text = ics_export_items(st, idx, n, now);
        char *norm = normalize(text);
        vfile_t *f = vf_by_uid(vd, g);
        char path[2048];
        if (!f) {
            if (!defcoll) { snprintf(defbuf, sizeof defbuf, "%s", vdir_default_collection(st)); defcoll = defbuf; }
            char dir[2048], name[256];
            path_in(st, defcoll, NULL, dir, sizeof dir);
            mkdir_p(dir);
            name_for(st, vd, defcoll, g, name, sizeof name);
            path_in(st, defcoll, name, path, sizeof path);
            if (write_atomic(path, text) != 0) { rc = -1; saved_errno = errno; free(text); free(norm); continue; }
            f = vf_add(vd, defcoll, name);
            if (f) { free(f->uid); f->uid = xstrdup(g); f->known = norm; norm = NULL; f->sig = sig_of(path); f->seen = true; }
            free(text); free(norm);
            continue;
        }
        f->seen = true;
        if (f->known && !strcmp(norm, f->known)) { free(text); free(norm); continue; }
        path_in(st, f->coll, f->name, path, sizeof path);
        if (!sig_eq(sig_of(path), f->sig)) {
            conflict(st, f, text);
            reload = realloc(reload, (size_t)(nreload + 1) * sizeof *reload);
            if (reload) reload[nreload++] = xstrdup(f->uid);
            free(text); free(norm);
            continue;
        }
        if (write_atomic(path, text) != 0) { rc = -1; saved_errno = errno; free(text); free(norm); continue; }
        free(f->known);
        f->known = norm;
        f->sig = sig_of(path);
        free(text);
    }
    groups_free(st, &gr);

    /* files whose items are gone: deleted, unless someone changed them since we read them */
    for (int i = vd->nf - 1; i >= 0; i--) {
        vfile_t *f = &vd->f[i];
        if (f->seen) continue;
        char path[2048];
        path_in(st, f->coll, f->name, path, sizeof path);
        fsig_t cur = sig_of(path);
        if (!cur.exists) { vf_drop(vd, f); continue; }
        if (sig_eq(cur, f->sig)) { if (unlink(path) == 0 || errno == ENOENT) vf_drop(vd, f); else { rc = -1; saved_errno = errno; } continue; }
        notice(st, f->name, " changed on disk after you deleted it here: kept it", (char *)NULL);
        reload = realloc(reload, (size_t)(nreload + 1) * sizeof *reload);
        if (reload) reload[nreload++] = xstrdup(f->uid);
    }
    for (int i = 0; i < nreload; i++) {
        vfile_t *f = vf_by_uid(vd, reload[i]);
        if (f) {
            char coll[256], name[256];
            snprintf(coll, sizeof coll, "%s", f->coll);
            snprintf(name, sizeof name, "%s", f->name);
            group_remove(st, reload[i]);
            load_file(st, vd, coll, name, f);
        }
        free(reload[i]);
    }
    free(reload);

    char *meta = store_serialize_meta(st);
    if (!vd->meta_known || strcmp(meta, vd->meta_known) != 0) {
        char coll[256], name[256], path[2048];
        if (vd->jcoll) { snprintf(coll, sizeof coll, "%s", vd->jcoll); snprintf(name, sizeof name, "%s", vd->jname); }
        else {
            snprintf(coll, sizeof coll, "%s", defcoll ? defcoll : vdir_default_collection(st));
            name_for(st, vd, coll, META_UID, name, sizeof name);
        }
        char dir[2048];
        path_in(st, coll, NULL, dir, sizeof dir);
        mkdir_p(dir);
        path_in(st, coll, name, path, sizeof path);
        vfile_t *f = vf_by_name(vd, coll, name);
        char *text = ics_journal(META_UID, "soon: places and location timeline", meta, (long long)time(NULL));
        if (f && !sig_eq(sig_of(path), f->sig)) {
            conflict(st, f, text);              /* another machine moved you meanwhile: theirs */
            load_file(st, vd, coll, name, f);
            free(meta);
        } else if (write_atomic(path, text) != 0) { rc = -1; saved_errno = errno; free(meta); }
        else {
            if (!f) f = vf_add(vd, coll, name);
            if (f) { f->sig = sig_of(path); f->seen = true; }
            free(vd->meta_known); vd->meta_known = meta;
            if (!vd->jcoll) { vd->jcoll = xstrdup(coll); vd->jname = xstrdup(name); }
            char old[2048];
            meta_path(st, old, sizeof old);
            if (unlink(old) == 0) vd->meta_sig = sig_of(old);   /* soon.meta now lives in the calendar */
        }
        free(text);
    } else free(meta);

    if (rc == 0) st->dirty = false;
    else errno = saved_errno;
    return rc;
}

static int be_refresh(store_t *st)
{
    vdir_t *vd = VD(st);
    int changes = 0;
    for (int i = 0; i < vd->nf; i++) vd->f[i].seen = false;

    char **colls;
    int nc = list_dir(st->path, true, &colls);
    for (int c = 0; c < nc; c++) {
        char dir[2048], **files;
        path_in(st, colls[c], NULL, dir, sizeof dir);
        int nfi = list_dir(dir, false, &files);
        for (int i = 0; i < nfi; i++) {
            vfile_t *f = vf_by_name(vd, colls[c], files[i]);
            char path[2048];
            path_in(st, colls[c], files[i], path, sizeof path);
            if (!f) { load_file(st, vd, colls[c], files[i], NULL); changes++; continue; }
            f->seen = true;
            if (sig_eq(sig_of(path), f->sig)) continue;
            if (f->uid[0]) group_remove(st, f->uid);
            load_file(st, vd, colls[c], files[i], f);
            changes++;
        }
        free_list(files, nfi);
    }
    free_list(colls, nc);
    for (int i = vd->nf - 1; i >= 0; i--) {
        if (vd->f[i].seen) continue;
        if (vd->jcoll && !strcmp(vd->f[i].coll, vd->jcoll) && !strcmp(vd->f[i].name, vd->jname)) {
            free(vd->jcoll); free(vd->jname); vd->jcoll = vd->jname = NULL;
        }
        if (vd->f[i].uid[0]) group_remove(st, vd->f[i].uid);
        vf_drop(vd, &vd->f[i]);
        changes++;
    }

    char p[2048];
    meta_path(st, p, sizeof p);
    if (!vd->jcoll && !sig_eq(sig_of(p), vd->meta_sig)) {
        store_clear_meta(st);
        load_meta(st, vd);
        changes++;
    }
    if (changes) st->dirty = false;   /* what is in memory is what is on disk */
    return changes;
}

static void be_release(store_t *st)
{
    vdir_t *vd = VD(st);
    if (!vd) return;
    for (int i = 0; i < vd->nf; i++) { free(vd->f[i].uid); free(vd->f[i].coll); free(vd->f[i].name); free(vd->f[i].known); }
    free(vd->f);
    free(vd->meta_known);
    free(vd->jcoll); free(vd->jname);
    free(vd);
    st->be_state = NULL;
}

static const store_backend_t vdir_backend = { be_load, be_save, be_refresh, be_release };

void vdir_attach(store_t *st)
{
    size_t n = strlen(st->path);
    while (n > 1 && st->path[n - 1] == '/') st->path[--n] = 0;
    st->be_state = calloc(1, sizeof(vdir_t));
    st->be = st->be_state ? &vdir_backend : NULL;
}
