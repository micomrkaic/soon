/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* cdir.h — contacts as a directory of vCards, the layout vdirsyncer syncs
 * with a CardDAV server:
 *
 *   ROOT/ADDRESSBOOK/NAME.vcf   one contact per file
 *
 * Every address book (subdirectory not starting with '.') is read; new
 * contacts go into the first one, or "contacts" when there is none. As in
 * vdir.h: a save writes only the contacts that changed and deletes the files
 * of deleted ones; a file changed on disk since it was read is never
 * overwritten (it wins, the local version goes to ROOT.conflicts/).
 */
#ifndef SOON_CDIR_H
#define SOON_CDIR_H

#include "contacts.h"

void cdir_attach(contacts_t *cs);     /* before contacts_load, or to migrate: the next save writes all */
const char *cdir_default_book(const contacts_t *cs);

#endif
