#!/usr/bin/env python3
# soon — keyboard-driven agenda and todo TUI
# SPDX-License-Identifier: GPL-3.0-or-later
"""UI regression checks: drive the binary through tools/drive.py with the fixtures in
test/ui/, then look for expected text on the screens and for sanitizer complaints.
Run it on the sanitizer build:  make check-ui   (needs: pip install pyte)"""
import datetime, os, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIX = os.path.join(ROOT, "test", "ui")
BIN = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "soon")
try:
    import pyte  # noqa: F401
except ImportError:
    print("uicheck: the pyte module is missing: pip install pyte  (--break-system-packages on Debian/Ubuntu)")
    sys.exit(2)

R = "\x1b[C"          # right arrow
CTRL_S = "\x13"
CTRL_ENTER = "\x1b[13;5u"
CTRL_U = "\x15"
FORBID = ["AddressSanitizer", "runtime error", "Segmentation", "LeakSanitizer"]
# The fixture's one event has to be upcoming on whatever day the checks run, so each
# case gets a copy of the fixture with that event moved to ten days from today.
EVENT_DATE = "2026-11-12"

# name, editor script (or None), keys, expected substrings, forbidden substrings
CASES = [
    ("form: Enter advances, last field saves", None,
     ["T", "Blood work", "ENTER", ".", "ENTER", "ENTER", "2", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "DUMP"],
     ["Blood work"], ["New todo"]),
    ("form: Ctrl-Enter saves from the title", None,
     ["T", "Via kitty", CTRL_ENTER, "DUMP"], ["Via kitty"], ["New todo"]),
    ("form: Ctrl-S saves", None,
     ["T", "Via ctrl s", CTRL_S, "DUMP"], ["Via ctrl s"], ["New todo"]),
    ("form: tags pane picks with the right arrow", None,
     ["T", "Eye exam", "ENTER", ".", "ENTER", "ENTER", "ENTER", "ENTER", "m", "e", "d", R, CTRL_S, "DUMP"],
     ["Eye exam  #medical"], []),
    ("tag filter narrows every view; A lists upcoming", None,
     ["#", "m", "e", "d", "ENTER", "A", "DUMP"], ["#medical  [upcoming]", "Dentist cleaning"], ["Book flights"]),
    ("tag filter clears", None,
     ["#", "m", "e", "d", "ENTER", "#", CTRL_U, "ENTER", "DUMP"], ["filter cleared"], []),
    ("o: quick add, then a bad line stays for fixing", None,
     ["o", "Call Simon #family", "ENTER", "junk every blurgh", "ENTER", "DUMP", "ESC", "DUMP"],
     ["Call Simon", "cannot parse; fix or Esc", "1 item added"], []),
    ("O: bulk capture, bad line reported", "fakeed-add.sh",
     ["O", "SLEEP", "SLEEP", "DUMP"], ["2 items added, 1 line dropped", "Pick up meds"], []),
    ("E: raw edit of the selected item", "fakeed-edit.sh",
     ["TAB", "E", "SLEEP", "SLEEP", "DUMP"], ["Daily stretch EDITED", "updated:"], []),
    ("u/U: undo and redo a delete", None,
     ["TAB", "d", "a", "DUMP", "u", "DUMP", "U", "DUMP"], ["undone", "redone"], []),
    ("e on a repeating item: only this occurrence", None,
     ["TAB", "e", "o", "DUMP", CTRL_U, "Stretch once", CTRL_S, "SLEEP", "DUMP", "u", "SLEEP", "DUMP"],
     ["Edit this occurrence", "Stretch once", "this occurrence changed", "undone"], ["Repeat"]),
    ("m on a repeating item: only this occurrence", None,
     ["TAB", "m", "o", "l", "ENTER", "SLEEP", "DUMP"],
     ["this occurrence changed", "one occurrence of a series, changed"], []),
    ("e on a repeating item: n changes nothing", None,
     ["TAB", "e", "n", "DUMP"],
     ["Daily stretch"], ["Edit todo", "Edit this occurrence"]),
    ("form: the Alarm field, and the details panel", None,
     ["a", "Vet", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "DOWN", "DOWN", "DOWN", "DOWN", "DUMP", CTRL_S, "TAB", "DUMP"],
     ["Alarm", "15m before", "alarm 15m before"], []),
    ("form: the Repeat presets are reachable with the arrows", None,
     ["a", "Yoga", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "ENTER", "DOWN", "DOWN", "DOWN", CTRL_S, "TAB", "DUMP"],
     ["repeats weekly"], []),
    ("search sheet", None,
     ["/", "medical", "ENTER", "DUMP", "ESC"], ["search: medical", "2 hits"], []),
    ("sheets cycle and the contacts shortcut", None,
     ["v", "v", "v", "DUMP", "C", "DUMP", "ESC"], ["sheet: todos", "sheet: contacts"], []),
    ("upcoming: Enter jumps, x toggles", None,
     ["A", "j", "x", "DUMP", "ENTER", "DUMP"], ["[upcoming]"], []),
    ("resize storm and help", None,
     ["?", "DUMP", "ESC", "+", "+", "+", "-", "-", "DUMP"], ["keys"], []),
]

# calendar directory only: {BIN} and {AGENDA} are filled in per run
DIR_CASES = [
    ("dir: an item written by another program shows up", None,
     ["RUN:{BIN} -f {AGENDA} quick Synced from phone tomorrow", "SLEEP", "SLEEP", "SLEEP", "DUMP", "A", "DUMP"],
     ["change loaded from disk", "Synced from phone"], []),
    ("dir: R runs the sync command and loads what it brought", None,
     ["R", "SLEEP", "SLEEP", "SLEEP", "SLEEP", "DUMP", "A", "DUMP"],
     ["Pulled by sync"], ["sync failed"],
     "sync: {BIN} -f {AGENDA} quick Pulled by sync tomorrow\nsync_every: 0\n"),
    ("dir: a failing sync says so, with the log's last line", None,
     ["R", "SLEEP", "SLEEP", "SLEEP", "DUMP"],
     ["sync failed (exit 3): server unreachable", "sync failed"], [],
     "sync: echo server unreachable; exit 3\nsync_every: 0\n"),
    ("dir: a contact written by sync shows up in the contacts sheet", None,
     ["RUN:printf 'BEGIN:VCARD\\r\\nVERSION:3.0\\r\\nFN:Tomaz Prosen\\r\\nTEL;type=CELL:+386 1 999\\r\\nUID:t1@x\\r\\nEND:VCARD\\r\\n' > {AGENDA}/../contacts/contacts/t1.vcf",
      "SLEEP", "SLEEP", "SLEEP", "C", "DUMP"],
     ["Tomaz Prosen", "+386 1 999"], []),
    ("dir: a file deleted by sync disappears", None,
     ["A", "DUMP", "RUN:grep -l 'SUMMARY:Book flights' {AGENDA}/*/*.ics | xargs rm -f", "SLEEP", "SLEEP", "SLEEP", "DUMP", "ESC", "A", "DUMP"],
     ["Book flights", "change loaded from disk"], ["Book flights"]),
]

def run(case, mode):
    name, editor, keys, expect, forbid = case[:5]
    extra = case[5] if len(case) > 5 else ""
    tmp = tempfile.mkdtemp(prefix="soon-ui-")
    agenda = os.path.join(tmp, "agenda.soon")
    with open(os.path.join(FIX, "agenda.soon")) as f:
        fixture = f.read()
    assert EVENT_DATE in fixture, "the fixture no longer has an event on %s" % EVENT_DATE
    with open(agenda, "w") as f:
        f.write(fixture.replace(EVENT_DATE, (datetime.date.today() + datetime.timedelta(days=10)).isoformat()))
    if mode == "dir":           # the same agenda as a calendar directory
        cal = os.path.join(tmp, "calendars")
        subprocess.run([BIN, "-f", agenda, "migrate", cal], check=True, capture_output=True)
        agenda = cal
    fill = lambda t: t.replace("{BIN}", BIN).replace("{AGENDA}", agenda)
    keys = [fill(k) for k in keys]
    config = os.path.join(FIX, "config")
    if extra:                   # this case's own config lines on top of the fixture's
        with open(config) as f: base = f.read()
        config = os.path.join(tmp, "config")
        with open(config, "w") as f: f.write(base + fill(extra))
    env = dict(os.environ)
    env["XDG_STATE_HOME"] = os.path.join(tmp, "state")
    env["VISUAL"] = os.path.join(FIX, editor) if editor else "/bin/false"
    env["EDITOR"] = env["VISUAL"]
    env["TMPDIR"] = tmp
    cmd = [sys.executable, os.path.join(ROOT, "tools", "drive.py"), "110", "34",
           "%s -f %s -C %s" % (BIN, agenda, config)] + keys
    out = subprocess.run(cmd, capture_output=True, text=True, env=env, timeout=60)
    text = out.stdout + out.stderr
    shutil.rmtree(tmp, ignore_errors=True)
    last = text.rsplit("=== screen ===", 1)[-1]          # case forbids apply to the last screen only
    problems = [f for f in FORBID if f in text] + [f for f in forbid if f in last]
    missing = [e for e in expect if e not in text]
    return problems, missing, text

def main():
    if not os.access(BIN, os.X_OK):
        print("uicheck: no binary at %s (make build/soon-asan)" % BIN); return 2
    failed = 0
    runs = [(c, "file") for c in CASES] + [(c, "dir") for c in CASES] + [(c, "dir") for c in DIR_CASES]
    for case, mode in runs:
        problems, missing, text = run(case, mode)
        ok = not problems and not missing
        print("%s  %s%s" % ("ok  " if ok else "FAIL", case[0], "  [dir]" if mode == "dir" and case in CASES else ""))
        if not ok:
            failed += 1
            for m in missing: print("      missing: %r" % m)
            for p in problems: print("      found:   %r" % p)
            if os.environ.get("UICHECK_VERBOSE"): print(text)
    print("uicheck      %3d passed, %d failed" % (len(runs) - failed, failed))
    return 1 if failed else 0

if __name__ == "__main__":
    sys.exit(main())
