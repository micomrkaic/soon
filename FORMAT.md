# soon store format

One UTF-8 text file, no BOM, LF line endings, `~/.local/share/soon/agenda.soon`
by default (`$SOON_FILE` or `-f` overrides). Human-editable; the app rewrites
the whole file on save. Git, Syncthing and rsync handle sync of one machine's
file; for several machines and a phone, see *Calendar directory* at the end.

Lines are one of: a **record header** (starts in column 1), a
**field line** (indented by two spaces), a **comment** (`#` in column 1),
or blank. Fields belong to the most recent header. Unknown fields and
unknown header lines are kept verbatim across a rewrite; comments are
currently dropped (to be fixed).

## Places and the location timeline

    place Home       | 38.8048 -77.0469  | America/New_York
    place Ljubljana  | 46.0569  14.5058  | Europe/Ljubljana
    place Duluth     | 34.0029 -84.1446  | America/New_York

    home Home
    loc 2026-09-14 Ljubljana
    loc 2026-09-28 Home

`place NAME | LAT LON | ZONE` declares a place once. `home` is the default.
`loc DATE NAME` says "from this date onward I am at NAME"; every day inherits
the most recent `loc` at or before it, so a trip is two lines. Coordinates
are decimal degrees, north and east positive. The zone must be an IANA name;
the city table in the app fills all three fields on completion.

## Events

    E 2026-09-15 09:00 1h Coffee with Aljoša
      id: 7f3a9c1e
      at: Ljubljana
      tags: friends paper
      pri: 2
      note: Cankarjeva. Ask about the Veblen draft.

    E 2026-09-15 * Slovenia trip
      until: 2026-09-27

    E 2026-09-16 14:00 1h30 Dept. meeting
      repeat: weekly wed until 2026-12-31
      skip: 2026-10-14 2026-11-25

Header: `E DATE TIME DURATION TITLE` for timed events, `E DATE * TITLE` for
all-day. `TIME` is 24-hour `HH:MM`. `DURATION` is `45m`, `1h`, `1h30`, `2d`.
`TITLE` runs to the end of the line and may contain anything but a newline.

Timed events are in the wall clock of their `at:` place; if `at:` is absent,
in the wall clock of the day's location from the timeline. Either way the
zone is resolved at display time, so moving a trip moves its events with it.

Fields (all optional):

- `id:` eight hex characters, assigned on first save if missing; stable across
  edits so ICS export can carry a UID and imports can update in place
- `at:` place name (declared with `place`) or a one-off `NAME | LAT LON | ZONE`
- `until:` end date for multi-day all-day events
- `tags:` space-separated words
- `pri:` 1 (highest) to 5
- `alarm:` a reminder. A duration (`15m`, `1h30`, `1d`, `0m` at the start)
  is that long before a timed event's start; a time (`09:00`) is that time
  on the day of an all-day event or a todo (its due date if it has one and
  does not repeat, else its scheduled day). It fires for every occurrence.
  In iCalendar it is a VALARM: `TRIGGER:-PT15M`, `TRIGGER:PT9H` from an
  all-day or repeating start date, and for a todo with a date a
  `TRIGGER;VALUE=DATE-TIME` on its day, which is how iOS Reminders writes
  one. On import the first display or sound alarm that fits is read into
  `alarm:` (as a display alarm: a custom sound is not kept); any other is
  kept verbatim as `ics:` lines
- `repeat:` `daily`, `weekly [mon tue ...]`, `monthly [15 | 2nd wed | last fri]`,
  `yearly`, each with optional `every N`, and `until DATE` or `count N`
- `skip:` dates removed from a repeat (a count is not extended by skips)
- `note:` free text; repeat the field for more lines
- `who:` people, free text (Unicode names are the point)
- `url:` one per line

Fields written by calendar import (iCalendar, and later CalDAV sync); the
app keeps them as they are and only the codecs read them:

- `uid:` the UID of an item that came from another calendar, so it goes
  back out under the same UID and a re-import updates it in place
- `rrule:` a recurrence rule the `repeat:` grammar cannot express, exported
  unchanged (the app shows only the first occurrence)
- `ics: LINE` an iCalendar property or sub-component line soon does not
  model (alarms, `X-APPLE-*`, `SEQUENCE`...), one per line, in order;
  exported verbatim so other clients get back what they wrote
- `series: UID` and `recurrence-id: DATE` mark an item that replaces one
  occurrence of a repeating item: the series with that UID, on its
  original DATE. The series carries a `skip:` for that date. Both are
  exported under the series' UID with a `RECURRENCE-ID`, and deleting the
  whole series deletes these too.

        E 2026-10-19 15:00 1h Weekly sync (moved)
          series: 5E1B0C2A-7F3D-4C5B-9A61-2D8E4F7A1B3C
          recurrence-id: 2026-10-19

## Todos

    T 2026-09-20 Renew passport
      due: 2026-10-01
      pri: 1
      tags: admin

    T - Read Thain ch. 5
      done: 2026-08-25 22:10

    T 2026-09-01 Water the plants
      repeat: weekly mon thu
      done: 2026-08-27

Header: `T DATE TITLE` where `DATE` is the scheduled day, or `-` for none.
`due:` is the deadline; the month view shows a countdown from it. `done:`
carries the completion timestamp; a repeating todo's `done:` marks the last
completed occurrence, and the next one is generated from `repeat:`.
`status: cancelled` keeps a todo without completing it.

## Notes on the choices

- Header-then-fields, rather than key=value on one line, keeps titles
  unrestricted and keeps `grep '^E 2026-09'` useful.
- No escaping anywhere: a field is everything after `key: ` to end of line.
- ICS import and export are translations, not the native format, but a
  round trip loses nothing: timed events go out in their zone's wall clock
  with `TZID` and a `VTIMEZONE`; soon-only data travels as `X-SOON-WHO`,
  `X-SOON-PLACE` (coordinates and zone of the `at:` place) and `X-SOON-DONE`
  (the last done occurrence of a repeating todo, which stays open for other
  clients); RRULEs that don't fit the `repeat:` grammar are kept as `rrule:`
  with a warning. Org export writes `SCHEDULED:`/`DEADLINE:` timestamps; org import
  reads those and headline tags.
- Config (slot size, working hours, palette, first weekday, default duration)
  lives in `~/.config/soon/config`, same `key: value` syntax, not in the store.

## Contacts (`contacts.soon`)

    C Simon Podnar
      id: 3f9a1c22
      phone: +386 41 123 456
      email: simon@example.si
      place: Ljubljana
      tags: friend neurology
      note: Dentist referral.

Same rules as the agenda file. Items refer to a contact by name in `who:`;
the name is matched case-insensitively, exact or unique prefix.

A contact read from a vCard keeps what soon does not use, so it can be
written back whole:

- `vcf: LINE` a vCard line as it was (unfolded): further numbers and
  addresses, birthdays, photos, organisations, iOS labels (`item1.X-ABLabel`)
- `vcf-tel:`, `vcf-email:` the property name, group and parameters of the
  line `phone:` and `email:` came from (`item1.EMAIL;type=INTERNET`)
- `vcf-n:` the structured name line, written back while the name is the
  one read (`vcf-fn:`); a renamed contact gets a new `N`
- `vcf-adr-city:` the city of the first address, when `place:` came from
  it; a different `place:` travels as `X-SOON-PLACE`, the address stays
- `uid:` a UID that is not soon's own

## Contacts directory

`soon migrate` also turns `contacts.soon` into
`~/.local/share/soon/contacts/`, which soon then uses instead:

    contacts/
      contacts/                  an address book (any subdirectory not starting with '.')
        6f3a1e2c-....vcf         one vCard 3.0 per contact
    contacts.conflicts/          local versions that lost a conflict

It works like the calendar directory: every address book is read, new
contacts go to the first one (or `contacts`), new contacts get a random
UUID, a save writes only the cards whose export changed, a card changed on
disk since it was read wins over a local change (which goes to
`contacts.conflicts/`), and the app picks up changes once a second. A file
holding several cards, or a UID already read from another file, is left
alone.

## Calendar directory

`soon migrate` turns the agenda file into a directory,
`~/.local/share/soon/calendars/` by default, which soon then opens instead
of `agenda.soon`. It is the layout vdirsyncer's `filesystem` storage uses
(`fileext = ".ics"`), so it can be synced with a CalDAV server:

    calendars/
      agenda/                    a calendar (any subdirectory not starting with '.')
        2a003a28-d7e7-4f31-8835-0dbc7bfda192.ics
        5E1B0C2A-7F3D-4C5B-9A61-2D8E4F7A1B3C.ics
        soon-meta.ics            places, home, loc lines (see below)
    calendars.conflicts/         local versions that lost a conflict (see below)

- Places, home and the location timeline (the place, home and loc lines
  above, nothing else) are the DESCRIPTION of a VJOURNAL with UID
  `soon-meta`, in `soon-meta.ics` in the first calendar. Phones ignore
  journals and CalDAV servers keep them, so the timeline syncs like
  everything else; the server calendar must accept journals. It is read
  before any item, since an event's time depends on its day's zone. A
  directory made before this kept them in `calendars/soon.meta`; that file
  is read when there is no journal yet and removed once the journal is
  written. A journal changed on disk meanwhile wins like any other file.

- Each `.ics` file is one calendar object: one event or todo, or a
  repeating one with the occurrences changed elsewhere (`RECURRENCE-ID`),
  all under one UID. The translation is the ICS codec's, so nothing the
  other side wrote is lost (see `ics:` above).
- Every calendar is read; new items go to the first one by name, or to
  `agenda` when there is none. An item stays in the calendar it came from.
- New items get a random UUID as their UID (`uid:`), so items made on
  different machines never collide. The 8-hex `id:` is then only local:
  it may differ between machines and runs.
- A save exports every item again but writes a file only when the export
  differs from what was last read or written there (DTSTAMP aside); a file
  from another client stays byte for byte as it is until you change its
  item. Writes go to a dot-named temporary file, are fsynced, and renamed
  into place. Deleting an item deletes its file.
- soon remembers each file's inode, size and modification time. If a file
  changed on disk since soon read it, soon does not overwrite it: the file
  wins, the local version is written to `calendars.conflicts/` with a
  timestamp, and the status line says so. A file deleted here but changed
  there is kept.
- The app looks for changes once a second (new, changed and deleted files,
  and `soon.meta`) and loads them; the undo history starts again then,
  since an older snapshot would undo the other side's change.
- A second file with a UID already read is ignored, with a notice, and
  never deleted. Files with no event or todo (journals, free/busy) are
  left alone.
- `soon export soon` writes the whole agenda as one file in the format
  above, for reading, grep and backups.
