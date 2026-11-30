/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* fsutil.h — the file handling the directory stores share (vdir.c for the
 * calendar, cdir.c for contacts): file signatures to notice changes made by
 * others, atomic writes, listings, fresh UIDs. */
#ifndef SOON_FSUTIL_H
#define SOON_FSUTIL_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    bool exists;
    long long ino, size, mtime;   /* mtime in ns: a rewrite by another program changes one of them */
} fsig_t;

fsig_t fs_sig(const char *path);
bool   fs_sig_eq(fsig_t a, fsig_t b);
char  *fs_slurp(const char *path);                       /* whole file, NUL-terminated; NULL on error */
int    fs_write_atomic(const char *path, const char *text);   /* dot-named temp, fsync, rename; 0 / -1 errno */
void   fs_mkdir_p(const char *path);
/* sorted names in dir not starting with '.': subdirectories (dirs), or regular files ending in ext */
int    fs_list(const char *dir, bool dirs, const char *ext, char ***out);
void   fs_free_list(char **v, int n);
void   fs_new_uuid(char *out, size_t n);                  /* random version-4 UUID, lower case */
/* a file name for a UID: its safe characters plus ext, unique in dir (taken() also says no) */
void   fs_name_for(const char *dir, const char *uid, const char *ext, bool (*taken)(void *ctx, const char *name), void *ctx, char *out, size_t n);
bool   fs_is_dir(const char *path);

#endif
