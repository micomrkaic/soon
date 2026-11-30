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

/* fsutil.c — see fsutil.h */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "fsutil.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "text.h"

#if defined(__APPLE__)
#define MTIME_NS(s) ((long long)(s).st_mtimespec.tv_sec * 1000000000LL + (s).st_mtimespec.tv_nsec)
#else
#define MTIME_NS(s) ((long long)(s).st_mtim.tv_sec * 1000000000LL + (s).st_mtim.tv_nsec)
#endif

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

bool fs_is_dir(const char *path)
{
    struct stat sb;
    return stat(path, &sb) == 0 && S_ISDIR(sb.st_mode);
}

fsig_t fs_sig(const char *path)
{
    fsig_t s = { false, 0, 0, 0 };
    struct stat sb;
    if (stat(path, &sb) == 0) { s.exists = true; s.ino = (long long)sb.st_ino; s.size = (long long)sb.st_size; s.mtime = MTIME_NS(sb); }
    return s;
}

bool fs_sig_eq(fsig_t a, fsig_t b)
{
    return a.exists == b.exists && (!a.exists || (a.ino == b.ino && a.size == b.size && a.mtime == b.mtime));
}

char *fs_slurp(const char *path)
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
int fs_write_atomic(const char *path, const char *text)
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

void fs_mkdir_p(const char *path)
{
    char buf[2048];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(buf, 0755); *p = '/'; }
    mkdir(buf, 0755);
}

/* sorted names in dir: subdirectories (want_dirs) or *.ics files; none starting with '.' */
int fs_list(const char *dir, bool want_dirs, const char *ext, char ***out)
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
        size_t E = strlen(ext);
        if (!want_dirs && (L <= E || strcmp(e->d_name + L - E, ext) != 0)) continue;
        if (n == cap) { cap = cap ? cap * 2 : 32; char **q = realloc(v, (size_t)cap * sizeof *q); if (!q) break; v = q; }
        v[n++] = xstrdup(e->d_name);
    }
    closedir(d);
    if (n > 1) qsort(v, (size_t)n, sizeof *v, cmp_str);
    *out = v;
    return n;
}

void fs_free_list(char **v, int n)
{
    for (int i = 0; i < n; i++) free(v[i]);
    free(v);
}

/* a new item gets a full random UID, so items made on different machines never collide */
void fs_new_uuid(char *out, size_t n)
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


void fs_name_for(const char *dir, const char *uid, const char *ext, bool (*taken)(void *ctx, const char *name), void *ctx, char *out, size_t n)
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
        if (i) snprintf(out, n, "%s-%d%s", base, i, ext); else snprintf(out, n, "%s%s", base, ext);
        char p[2400];
        snprintf(p, sizeof p, "%s/%s", dir, out);
        if (!(taken && taken(ctx, out)) && !fs_sig(p).exists) return;
    }
}
