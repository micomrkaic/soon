# soon — keyboard-driven agenda and todo TUI

[![ci](https://github.com/micomrkaic/soon/actions/workflows/ci.yml/badge.svg)](https://github.com/micomrkaic/soon/actions/workflows/ci.yml)

Everything in here will be done soon.

C17, no dependencies beyond libc and libm.
Linux and macOS terminals now; the core is written so the same code can be
compiled to wasm later (the store parses/serializes text, the screen is a
cell grid, time zones go through one shim).

## Build and run

    make            # builds build/soon
    make test       # runs the unit tests
    make install    # ~/.local/bin/soon, the man page, README/FORMAT/LICENSE
    soon            # opens the 3-month view at today

`make install` goes under `~/.local` by default — `bin/soon`,
`share/man/man1/soon.1`, `share/doc/soon/` — so it needs no root and
`man soon` works wherever `man` derives its search path from `PATH`
(man-db on Linux does; on macOS add `~/.local/share/man` to `MANPATH` if
`man soon` comes up empty). `make PREFIX=/usr/local install` for a system
install, `make uninstall` (same `PREFIX`) removes everything it put there.

Nothing else is needed at run time: the city table, the config template
and the help are compiled in, and `soon manual` opens the man page whether
you run `./build/soon` from a checkout or an installed copy — it looks
next to the executable first, then under the install prefix.

First run: an agenda file is created at `~/.local/share/soon/agenda.soon`
(override with `-f FILE` or `$SOON_FILE`), and a home location is guessed
from the machine's time zone so the sun panel works immediately. Change it
with `H` inside the app, or edit the file — it is plain UTF-8 text, see
FORMAT.md.

    soon sep 14          # open at a date; any go-to expression works
    soon -s 30           # 30-minute slots
    soon -a              # ASCII glyphs only
    soon | head          # not a terminal: prints what is coming up instead
    soon -p -d 14        # same, forced, two weeks ahead

## Screen

    row 0    soon  Thu 27 Aug 2026  14:58:46 EDT  ·  20:58 CEST in Kranj          [3 months]  9 items
    row 1    Tue 15 Sep 2026  W38 · @ Kranj  tz Europe/Ljubljana (UTC+2) · ☼ 06:40-19:14 · civil 06:10-19:45
    body     calendar grid (year / 3 months / month) or the slot grid (week / day)
    ...      agenda panel for the cursor day (calendar views), sized from the terminal
    status   messages, prompts
    menu     two rows of key shortcuts, nano-style (M hides them, -m starts without)

Row 0 carries a live clock (home zone, with seconds) and, when the cursor
day is somewhere in another zone, the time there. Row 1 follows the cursor:
the day's location (marked `@` when it differs from home), its time zone
as `tz <IANA name> (UTC offset)`, sunrise-sunset, civil twilight and day
length, dropping segments from the right on narrow terminals. `s` opens the
full panel with nautical and astronomical twilight.

The agenda panel lists the cursor day's items, then "open todos" from other
days, then what is coming up. A todo has a scheduled day (where it sits in
the calendar) and optionally a due date (its deadline). It is **overdue**
when it is not done and its due date has passed — or its scheduled day, if
it has no due date; an occurrence of a repeating todo is judged by its own
day. It is **due soon** when its due date is today or within `due_soon`
days (3 by default). Overdue todos keep appearing under "open todos" until
they are marked done, dated by their deadline so the "overdue 2 d" note
reads against the right day, and nothing listed there is repeated under
"soon". Overdue uses the `overdue` colour (bright magenta bold) and due
soon the `duesoon` colour (bright yellow italic) everywhere a todo is
drawn: agenda panel, month cells, week and day views, the todos sheet,
search hits, and the pending-todo dot on a past day. The note beside them
says by how much, so weight and text carry it without colour. If your
terminal has no italics (`screen`, some `tmux` setups), set
`color duesoon: bright-yellow underline`.

Tags organise all of this. Every event, todo, and contact takes a
space-separated `tags:` line; the Tags field in the forms shows a pane of
every tag known — the `tags:` list from the config plus every tag already
in use — where up/down pick and the right arrow adds or removes the
highlighted one (typing works too, and new words simply become new tags).
`#` narrows the whole program to one tag: calendar views, agenda panel,
month-cell dots and counts, and the todos/events sheets all show only
matching items until the filter is cleared, and the title bar shows the
active tag. `A` opens the upcoming view: open todos in deadline order,
then every occurrence for the year ahead, as one scrollable list — with a
filter active this is the long-term view of one area of life ("all
medical items"), and `Enter` jumps to any row, `e` edits it, `x` marks it
done. Search (`/`) stays global and ignores the filter.

`E` opens the selected item as its text block (the same lines as in the
agenda file) in `$VISUAL`/`$EDITOR`; this is where notes are written, since
`note:` lines can be as many and as long as you like. The `id:` line keeps
it the same item; deleting everything cancels. `u` undoes the last change
and `U` redoes it — every saved change in the session is on a 32-deep
ring, including bulk captures and raw edits.

Freeform capture is the fast way in. `o` opens a one-line prompt that
stays open between items; `O` hands a buffer to `$VISUAL`/`$EDITOR`, one
item per line, with the grammar as comments at the top (lines it cannot
read come back once for fixing); and `soon quick` does the same from the
shell:

    soon quick Dentist cleaning thu 14:30 +45m @Clinic '#medical'
    soon quick shopping-list.txt        # one item per line
    echo 'Call Simon #family' | soon quick -

Bare words become the title; everything else is recognized in any order:
a time (`14:30`, `9:30-9:45`) makes the line an event, otherwise it is a
todo; a date is anything the `g` command understands (`thu`, `tomorrow`,
`5.11.`, `sep 14`, `next fri`, `eom`), always looking ahead: a date given
without its year that has passed is the next one, so `fri` on a Saturday is
next Friday and `sep 14` in October is next year's (`2026-09-14`,
`last fri` and `yesterday` stay as written); `due:DATE` sets a todo
deadline, and takes a date of several words (`due:dec 10`, `due:10 dec
2027`), as does `until`;
`#tag`, `@place` (or `@"Duluth GA"`), `&who`, `!1`-`!5` priority, `+45m`
duration, `*` for an all-day event, and a trailing `every ...` repeat
(`every mon wed`, `every weekdays`, `every 2 weeks until 20.12`,
`every monthly`). A span — `sep 14-16`, `14.9.-20.9.`, `mon-wed` — makes a
multi-day all-day event. Quoted words always stay in the title; a bare word
that reads as a date is one (`fri`), so quote titles like `"Fish fri"`.
Lone integers are never dates — `Chapter 14 notes` stays one todo.

In forms, `Enter` confirms the field and moves to the next; on the last
field it saves. `Ctrl-Enter` saves from anywhere on terminals that can
send it (xterm, VTE/GNOME Terminal, kitty, foot, WezTerm — `soon` asks
via modifyOtherKeys and the kitty keyboard protocol; Terminal.app cannot),
and `Ctrl-S` saves everywhere. Up/down move between fields wherever a
field does not need the vertical arrows itself (the date calendar, time
and duration strips, and pick lists do). `.` is a synonym for `t` (today)
on the date calendar.

## Keys

    h j k l / arrows   move by day; by time slot in week and day views
    . t                today
    [ ]  { }  ( )      previous / next week, month, year (any view; M-{ M-} also work)
    + Enter            zoom in:  year > 3 months > month > week > day
    - Backspace        zoom out
    n p  PgDn PgUp     previous / next period of the current view
    g                  go to a date:  14.9.  sep 14  +3w  fri  next mon  w38  eom
    Tab                into the day's items: j/k or arrows walk them, the panel
                       shows every attribute of the item under the cursor,
                       Enter opens it for editing, h/l keep walking day by day,
                       Esc leaves
    a  T               new event / new todo (form, see below)
    e x m d            edit / done / move (calendar picker) / delete the selection
    s                  sun and twilight panel for the day's location
    L  H               location for a range of days / home location
    z                  cycle slot size 5 10 15 30 60
    v  V               sheets (see below), forward / backward
    C                  contacts sheet
    A                  upcoming: open todos, then a year of occurrences, as a list
    o                  quick add: type items one line at a time
    E                  edit the selected item as text in $EDITOR (notes live here)
    u  U               undo / redo the last change (32 levels, this session)
    O                  bulk add: capture many lines in $VISUAL / $EDITOR
    #                  filter every view down to one tag (press again + Ctrl-U to clear)
    /                  search items and contacts; Enter jumps to the hit
    w  q  Q            save / save and quit / quit without saving
    R                  sync now (the config's sync: command, see SYNC.md)
    M                  show / hide the key menu
    ?                  help

### Forms: dates and times are picked, not typed

Every form has a pane next to the fields showing the control for the
focused field:

    Date fields     a month calendar; arrows/hjkl move by day and week,
                    n/p by month, N/P by year, t today, - clears an optional
                    date (due, until). An empty due date starts from the
                    scheduled date, an empty until from the event date.
    Time            a strip of slots; up/down by slot, left/right by hour,
                    n = now. Typing 1430 still works.
    Duration        presets 15m 30m 45m 1h 1h30 2h 3h 4h 6h 8h 1d; up/down
                    steps through them, left/right by hour, or type 1h30.
    Place           a list to pick from with up/down: your own places first
                    (everything you have ever used, in bold), then the
                    built-in city table (~100 cities incl. Ljubljana, Kranj,
                    Bled, Koper, Alexandria VA, Duluth GA, Washington DC).
                    Typing narrows the list. A place not in it is entered as
                    `Name | lat lon | Europe/Zone` and becomes one of yours.
    Priority        left/right, or 0-5.

Tab/Shift-Tab move between fields, Enter saves, Esc cancels. On terminals
narrower than 76 columns the pane moves below the fields; below that it is
dropped and the field values are still adjustable with the same keys.

`a` and `T` pre-fill the cursor day and the next slot after now (or the
time cursor in week/day views). `e` reopens the same form on the selection.

### Sheets

`v` opens the spreadsheet views and cycles through them (`V` backwards,
Esc returns to the calendar). The first three are the working sheets:

- **days** — columns are consecutive days, rows are time slots (`z` cycles
  5/10/15/30/60 min), with an all-day row on top. Every cell is a target:
  Enter on an empty cell creates an event at that day and time, Enter on an
  occupied cell edits it (a chooser appears when several overlap), `T`
  adds a todo to the day, `d` deletes, `x` toggles a todo done. `[`/`]`
  and PgUp/PgDn scroll by a week, `{`/`}` by a month, `.` today.
- **locations by date** — one row per calendar day, endless both ways:
  date, place, zone, offset, sunrise, sunset, day length, item count.
  Enter picks a place for that day from the list; `f` fills the row's
  place down to a date chosen on the calendar; `L` opens the range form;
  `d` sets the day back to home. A change of place is underlined.
- **todos** — one row per todo: done, title, scheduled, due, priority,
  who, tags; overdue and due-soon rows use their colours. Enter edits the cell with the matching control (calendar,
  list...), `e` opens the row's form, `a` adds, `d` deletes, `x` toggles.

Behind them: **events**, **places** (name, coordinates, zone, uses;
renaming updates everything that refers to the place, a place in use
cannot be deleted) and **contacts**, which `C` opens directly from anywhere.

### Recurrence

The Repeat field in the event and todo forms offers none, daily, weekdays,
weekly, every 2 weeks, monthly, monthly on the same weekday, yearly, and
"custom...", which takes the full grammar: `daily|weekly [mon tue ...]|
monthly [15 | 2nd wed | last fri]|yearly`, with `every N`, and `until DATE`
or `count N`. "Repeat until" is the end of the series. Occurrences appear
everywhere a day is shown; a 31st-of-month rule skips short months, as
RFC 5545 does. Deleting, editing (`e`) or moving (`m`) a repeating item
asks whether to change only the occurrence under the cursor or the whole
series. Deleting one occurrence adds a `skip:` line; editing or moving one
makes it an item of its own that stands in for that day (`series:` and
`recurrence-id:` in FORMAT.md), in its own form without the Repeat fields,
so you can move this week's meeting to 15:00 and leave the rest alone.
Calendars that sync with soon see it as a changed occurrence
(`RECURRENCE-ID`), and deleting the series deletes it too. A repeating todo has one
done state per occurrence: `x` marks the shown day, and earlier
occurrences count as done too; the details panel shows the rule and the
next date. ICS export writes RRULE/EXDATE and import reads FREQ, INTERVAL,
BYDAY, BYMONTHDAY, UNTIL and COUNT (anything fancier is kept as text with
a warning); org uses `+1w`-style repeaters where they can express the rule
and a `:REPEAT:` property always.

### Alarms

Every event and todo form has an Alarm field: `15m before`, `at start`,
`1d before` for a timed event, `on the day 09:00` for an all-day event or
a todo, or your own (`45m`, `07:15`). Quick add takes `alarm:15m` and
`alarm:9:00`. The details panel shows it, and repeating items ring for
every occurrence.

Alarms reach you three ways:

- **On the phone.** With sync (SYNC.md), an alarm is a normal calendar
  alarm, so the iPhone notifies by itself. Alarms set on the phone come
  back into the field.
- **On the desktop.** `soon remind` shows the alarms that came due since
  its last run as notifications and is meant to run every minute:
  `contrib/systemd/` has a user timer for Linux (copy both files to
  `~/.config/systemd/user/`, then
  `systemctl --user enable --now soon-remind.timer`), and
  `contrib/launchd/` a LaunchAgent for macOS. A run after the machine was
  asleep catches up on the last six hours, marked "(late)". `notify:` in
  the config changes the command.
- **In the app.** While soon is open, a due alarm appears on the status
  line with the terminal bell.

### Configuration

`~/.config/soon/config` (or `-C FILE`, `$SOON_CONFIG`); `soon config`
prints a commented file with the defaults to start from:

    slot: 15               week and day views: 5 10 15 30 60
    sheet_slot: 30         the days sheet
    work_start: 08:00      views open here; hours outside are dimmed
    work_end: 18:00
    first_weekday: monday  monday | sunday | saturday (week numbers stay ISO)
    due_soon: 3            days ahead within which a due date is "due soon"
    tags: medical car      predefined tags for the Tags pane and the # filter
    sync: vdirsyncer sync  calendar directory only: the command that syncs it
    sync_every: 5          minutes between syncs while open (0: changes and R only)
    notify: CMD            how soon remind shows an alarm ($SOON_TITLE, $SOON_BODY;
                           default notify-send, or a notification on macOS; off)
    menu: on
    unicode: auto          auto | on | off
    palette: default       default | mono (no colour: weight, underline,
                           italic, inverse)
    color event: bright-white on blue bold
    color todo: 11         roles: cursor today busy busier event eventsel allday
                           todo overdue duesoon tododone sel box panel err now
                           field focus rule titlebar; colours by name,
                           bright-name, or 0-15; bold dim underline inverse
                           italic

Lines that fail to parse are reported at startup and ignored.

### Search

`/` asks for text and lists every event, todo and contact containing it,
case-insensitively including č/š/ž and other Latin accents, items by date
first. Enter jumps to the item on its day with it selected (or to the
contact in the contacts sheet), `e` opens it for editing, `x` marks a todo
done, `/` searches again, Esc returns.

### Contacts

A second file, `contacts.soon` next to the agenda (or `-c FILE`,
`$SOON_CONTACTS`), holds name, phone, email, place, tags and a note per
person. Events and todos have a Who field that picks from it, so "call
Simon" carries his number: the details panel shows phone and email of the
linked contact. The contacts sheet (`C`) shows and edits them: `a` adds a
person through a form, Enter edits the cell under the cursor, `e` opens
the row's form, `d` deletes; `soon import vcf`
reads a vCard file from a phone or mail client and `soon export vcf`
writes one. Nothing on a card is lost: soon uses the name, first phone and
email, tags, place and note, and keeps every other line (further numbers,
addresses, birthdays, photos, labels) to write back unchanged.

After `soon migrate` the contacts are a directory too,
`~/.local/share/soon/contacts/`, one `.vcf` per person, which vdirsyncer
syncs with a CardDAV server and so with the iPhone's Contacts app (SYNC.md,
section 5). As with the calendar, soon writes only the cards you change and
never overwrites one that changed on disk since it read it.

### Import and export

    soon export org [FILE]     org-mode: TODO/DONE headlines with SCHEDULED,
                               DEADLINE and CLOSED, events as active timestamps,
                               :ID: :LOCATION: :WHO: properties, notes as body
    soon export ics [FILE]     iCalendar: VEVENT (local time with TZID and a
                               VTIMEZONE, DATE for all-day)
                               and VTODO, UID, categories, description
    soon export vcf [FILE]     vCard 3.0
    soon import org|ics|vcf FILE

FILE defaults to stdout for export; `-` is stdin for import. Imports merge:
an item with a known id (org `:ID:`, ics `UID`) is updated, otherwise an
item with the same kind, title and day is updated, otherwise it is added;
nothing is ever deleted. Foreign UIDs are kept so a re-import updates
rather than duplicates, and so are properties soon does not use (alarms,
`X-APPLE-*` and the like), which go back out unchanged. An occurrence
moved or retitled in another calendar (`RECURRENCE-ID`) becomes its own
item that replaces that day of the series. Recurrence rules beyond the
`repeat:` grammar are kept on the item (`rrule:`) and exported unchanged,
but not expanded yet, with a warning.

### One agenda on every machine and the phone

`soon migrate` turns `agenda.soon` into a calendar directory,
`~/.local/share/soon/calendars/`, with one iCalendar file per item and
places and the location timeline in a journal entry. soon opens it from
then on, and everything in the app works the same. The layout is the one
vdirsyncer syncs with a CalDAV server (Radicale, Nextcloud, Fastmail...),
which the phone's own calendar and reminders apps use, so every machine
keeps a full copy and works offline. soon writes only the files of items
that changed, picks up changes on disk within a second, and never
overwrites a file that changed since it read it: the other version wins
and yours is kept in `calendars.conflicts/`.

With `sync: vdirsyncer sync` in the config, soon syncs by itself: at
start, a few seconds after each change, every `sync_every` minutes, on
`R`, after `soon quick`, and once more on quit. The title bar shows
`syncing` and `sync failed`. `soon sync` runs it in the foreground, and
`soon export soon` gives the whole agenda back as one readable file.

**SYNC.md** walks through the whole setup: Radicale on an always-on Linux
machine, Tailscale, vdirsyncer on each computer, and the iPhone.

### Locations

Every day has a location: home by default, or whatever `L` assigned. `L`
opens a form with Place, From (the cursor day) and Until (also the cursor
day, so a single day trip is one Enter). Set Until with the calendar for a
trip; clear it with `-` for a permanent move. When the range ends, the
location that was in effect after it is restored automatically. `H` sets
home. On first run home is guessed from the machine's time zone.

## Layout

    core/       pure logic, no I/O, no globals
      civil.*     calendar arithmetic (day numbers, ISO weeks, month math)
      datejump.*  the go-to-date expression parser
      sun.*       sunrise/sunset/twilight (NOAA equations)
      utf8.*      UTF-8 codec and display width
      model.*     items, places, location timeline; store text <-> memory
      cities.*    built-in gazetteer for place completion
      contacts.*  address book store and vCard codec
      org.c ics.c org-mode and iCalendar codecs (codecs.h)
      text.*      string utilities shared by the codecs
      config.*    the config file
      vdir.*      the store as a calendar directory (one .ics per item)
      cdir.*      contacts as a directory of vCards (one .vcf per person)
      fsutil.*    files for both: change signatures, atomic writes, listings
      remind.*    which alarms go off when
      tz.h        time zone interface, implemented per platform
    ui/
      grid.*      cell grid with line-diffed VT rendering
      app.*       views, navigation, editing, overlays
    platform/
      tz_posix.c  tz.h via system zoneinfo
      term_posix.c raw mode, window size, key decoding
    tools/
      suncheck.c  CLI: suncheck DATE LAT LON ZONE
      drive.py    drives the app in a pty and prints screens (needs pyte)
    test/         one binary per core module

## Development

    make test               all unit tests (calendar arithmetic, date parser, sun,
                            time zones, UTF-8, store, codecs, config)
    tools/drive.py          drives the app in a pseudo-terminal and prints the
                            screens (needs `pip install pyte`), used for UI checks
    make check-ui           drives the sanitizer build through test/ui fixtures
                            (forms, tags, filter, capture, E, undo, sheets) and
                            checks the screens; `make check` runs both suites
    make man                view the man page from the checkout (doc/soon.1)
    make dist               source tarball

The code has been fuzzed with random keys and resizes under AddressSanitizer
and UndefinedBehaviorSanitizer; a build for that is
`cc -std=c17 -g -O1 -fsanitize=address,undefined main.c core/*.c ui/*.c platform/*.c -lm`.

## License

GNU General Public License v3.0 or later — see [LICENSE](LICENSE).
Copyright (C) 2026 Mico Mrkaić.

## Status

Working: all five views, agenda panel, forms with calendar picker, navigation,
add/edit/delete of events and todos, location timeline, sun panel, autosave,
resize, Unicode names.

Not yet: comment preservation in the store file, the wasm build.
