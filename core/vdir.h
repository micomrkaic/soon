/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* vdir.h — the store as a calendar directory, the layout vdirsyncer syncs
 * with a CalDAV server:
 *
 *   ROOT/soon.meta             places, home, location timeline (store format)
 *   ROOT/COLLECTION/NAME.ics   one calendar object per file: an item, or a
 *                              series with its moved occurrences (one UID)
 *
 * Every collection (subdirectory not starting with '.') is read; new items
 * go into the first one, or "agenda" when there is none. Saving writes only
 * the objects that changed and deletes those whose items were deleted. A
 * file that changed on disk since it was read is never overwritten: the
 * file wins, and the local version goes to ROOT.conflicts/ with a notice.
 * See FORMAT.md.
 */
#ifndef SOON_VDIR_H
#define SOON_VDIR_H

#include <stdbool.h>
#include "model.h"

/* true if path names an existing directory */
bool vdir_is_dir(const char *path);

/* make st a calendar directory store rooted at st->path (created on first
 * save). Call before store_load; or after loading a single-file store into
 * st and changing st->path, to migrate it: the next store_save writes it all. */
void vdir_attach(store_t *st);

/* the collection new items go to (for messages) */
const char *vdir_default_collection(const store_t *st);

#endif
