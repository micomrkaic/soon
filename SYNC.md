# One agenda everywhere: soon, a CalDAV server and the iPhone

This sets up one agenda shared by every computer that runs soon and by an
iPhone's own Calendar and Reminders apps, and optionally soon's contacts
with the iPhone's Contacts app (section 5):

    iPhone Calendar + Reminders ──┐
                                  │  (Tailscale, HTTPS)
    laptop: soon ⇄ vdirsyncer ────┼──▶ Radicale on the always-on Linux machine
    desktop: soon ⇄ vdirsyncer ───┘

- **Radicale** is a small CalDAV server. It keeps every item as a plain
  `.ics` file, in a folder on the always-on machine.
- **Tailscale** connects your devices privately. The server is never
  exposed to the internet, and `tailscale serve` gives it the valid HTTPS
  certificate iOS requires.
- **vdirsyncer** on each computer syncs the server with soon's calendar
  directory, `~/.local/share/soon/calendars/` (made by `soon migrate`).
- **soon** runs vdirsyncer for you: at start, a few seconds after each
  change, every few minutes, and when you press `R`.

Every device keeps a full copy. When the server is down or unreachable,
everything keeps working, and the devices catch up when it is back.

Replace `you`, `HOST` and `TAILNET` below with your user name, the server's
machine name and your tailnet's name (the end of the address
`tailscale serve` prints).

## 1. The server (the always-on Linux machine)

Debian or Ubuntu shown; Fedora (`dnf install radicale`) and Arch
(`pacman -S radicale`) package it too.

```bash
sudo apt install radicale python3-bcrypt apache2-utils
```

Make a user. `-B` stores the password with bcrypt. You type the password
here and later on the phone; vdirsyncer reads it from a file.

```bash
sudo htpasswd -B -c /etc/radicale/users you
```

Put this in `/etc/radicale/config`, replacing what is there:

```ini
[server]
# only this machine: Tailscale is the way in
hosts = 127.0.0.1:5232

[auth]
type = htpasswd
htpasswd_filename = /etc/radicale/users
htpasswd_encryption = bcrypt

[storage]
filesystem_folder = /var/lib/radicale/collections
```

```bash
sudo systemctl enable --now radicale
```

```bash
curl -s -o /dev/null -w '%{http_code}\n' http://127.0.0.1:5232/
```

The curl check should print `302` (Radicale redirecting to its web page).

### Tailscale

Install Tailscale and sign in. Use the same account later on every
computer and on the phone.

```bash
curl -fsSL https://tailscale.com/install.sh | sh
```

```bash
sudo tailscale up
```

In the Tailscale admin console (login.tailscale.com), under **DNS**, check
that **MagicDNS** is on and enable **HTTPS Certificates**. Then put
Radicale behind HTTPS on the tailnet:

```bash
sudo tailscale serve --bg 5232
```

It prints the address, `https://HOST.TAILNET.ts.net/`. It works only on
your own devices, and the certificate is a real one, so iOS accepts it.

### The calendar

On any computer in the tailnet, open `https://HOST.TAILNET.ts.net/.web/`
and log in. Choose **Create new addressbook or calendar**:

- Title: `soon`
- Type: **calendar, journal and tasks**. All three matter: events, todos,
  and soon's places and location timeline, which travel as a journal
  entry that phones ignore.

Click the new calendar. Its URL ends in a long ID, for example
`/you/3f2a…e91c/`. Copy that ID (the part between the last two slashes):
it is `CALENDAR-ID` below.

### Backups (recommended)

Everything is in `/var/lib/radicale/collections`. Copy that folder
nightly with your usual backup tool. Every synced computer also holds a
full copy.

To keep a history of every change, Radicale can commit to git. Add this
to the `[storage]` section and restart Radicale:

```ini
hook = git add -A && (git diff --cached --quiet || git commit -m "Changes by %(user)s")
```

```bash
sudo -u radicale git -C /var/lib/radicale/collections init
```

```bash
sudo systemctl restart radicale
```

## 2. The first computer (the one whose agenda you keep)

Install Tailscale (same account, as above) and vdirsyncer:

```bash
sudo apt install vdirsyncer
```

On macOS use `brew install vdirsyncer`; elsewhere `pipx install vdirsyncer`.

Turn the agenda into a calendar directory, if you have not already:

```bash
soon migrate
```

Store the Radicale password for vdirsyncer, readable only by you:

```bash
mkdir -p ~/.config/vdirsyncer && install -m 600 /dev/null ~/.config/vdirsyncer/radicale.pass
```

```bash
nano ~/.config/vdirsyncer/radicale.pass
```

`~/.config/vdirsyncer/config`. The `password.fetch` path must be absolute:

```ini
[general]
status_path = "~/.local/share/vdirsyncer/status/"

[pair soon]
a = "soon_local"
b = "soon_server"
# local calendar "agenda" (made by soon migrate) <-> the server calendar
collections = [["soon", "agenda", "CALENDAR-ID"]]
# the same item changed on two devices between syncs: the server's version wins
conflict_resolution = "b wins"

[storage soon_local]
type = "filesystem"
path = "~/.local/share/soon/calendars/"
fileext = ".ics"

[storage soon_server]
type = "caldav"
url = "https://HOST.TAILNET.ts.net/"
username = "you"
password.fetch = ["command", "cat", "/home/you/.config/vdirsyncer/radicale.pass"]
```

First sync: this uploads your agenda.

```bash
vdirsyncer discover soon
```

```bash
vdirsyncer sync
```

Now tell soon to sync by itself. Add to `~/.config/soon/config`:

```
sync: vdirsyncer sync
sync_every: 5
```

## 3. The other computers

**Do not run `soon migrate` here**, even if the machine has an old
`agenda.soon`. Items migrated on two machines get different UIDs and would
show up twice. Start from the server instead.

Install Tailscale and vdirsyncer, and copy `~/.config/vdirsyncer/config`
and `radicale.pass` from the first computer (fix the absolute path if
your home directory differs). Then:

```bash
mkdir -p ~/.local/share/soon/calendars/agenda
```

```bash
vdirsyncer discover soon
```

```bash
vdirsyncer sync
```

Add the same two lines to `~/.config/soon/config`, then run `soon`. It
opens `~/.local/share/soon/calendars` by default.

If that machine's old `agenda.soon` has items the first one lacks, bring
them over once:

```bash
soon -f ~/.local/share/soon/agenda.soon export ics old.ics
```

```bash
soon import ics old.ics
```

## 4. The iPhone

1. Install **Tailscale** from the App Store and sign in with the same
   account. In its settings, turn on **VPN On Demand**, so the phone
   reconnects by itself and syncs in the background.
2. **Settings → Apps → Calendar → Calendar Accounts → Add Account →
   Other → Add CalDAV Account.** On iOS 17 and earlier, use
   **Settings → Calendar → Accounts** instead.
   - Server: `HOST.TAILNET.ts.net`
   - User name and password: the Radicale ones
   - Description: `soon`
3. Open the new account and check that **Calendars** and **Reminders**
   are both on.
4. Make it the default, so things you add on the phone go into soon:
   - **Settings → Apps → Calendar → Default Calendar → soon**
   - **Settings → Apps → Reminders → Default List → soon**

Events appear in Calendar and todos in Reminders. Alarms you set on the
phone are kept when you edit the item in soon. A todo's priority shows as
high/medium/low. Tags are kept but not shown on the iPhone.

## Day to day

- The title bar says `syncing` while a sync runs and `sync failed` when
  the last one failed. The status line then shows the last line of the
  log, `~/.local/state/soon/sync.log`.
- `R` syncs now. `soon sync` does the same from the shell, with the
  output on the terminal.
- `soon quick …` starts a sync in the background after adding.
- When you quit with changes not yet synced, soon starts one last sync
  that finishes after it exits.
- Changes arriving from other devices appear within a second of the sync
  bringing them. The undo history starts again at that point.
- Without soon running (for `soon -p` in a prompt or a status bar), let a
  timer sync. If the vdirsyncer package ships a user timer:

  ```bash
  systemctl --user enable --now vdirsyncer.timer
  ```

## 5. Contacts (optional)

The same server can hold soon's contacts as an address book, which the
iPhone's Contacts app uses as an account of its own. Every number,
address, birthday, photo and label the phone stores is kept: soon edits
only the name, first phone and email, tags, place and note, and writes a
card back only when you change that contact in soon.

**On the server**, in Radicale's web page, create a second collection:
title `soon contacts`, type **addressbook**. Copy its ID like the
calendar's: it is `ADDRESSBOOK-ID` below.

**On the first computer**, turn `contacts.soon` into a directory. This
also works if you migrated the agenda earlier: that part is skipped.

```bash
soon migrate
```

Add a second pair to `~/.config/vdirsyncer/config`:

```ini
[pair soon_contacts]
a = "soon_contacts_local"
b = "soon_contacts_server"
collections = [["contacts", "contacts", "ADDRESSBOOK-ID"]]
conflict_resolution = "b wins"

[storage soon_contacts_local]
type = "filesystem"
path = "~/.local/share/soon/contacts/"
fileext = ".vcf"

[storage soon_contacts_server]
type = "carddav"
url = "https://HOST.TAILNET.ts.net/"
username = "you"
password.fetch = ["command", "cat", "/home/you/.config/vdirsyncer/radicale.pass"]
```

```bash
vdirsyncer discover soon_contacts
```

```bash
vdirsyncer sync
```

`sync: vdirsyncer sync` in soon's config already covers both pairs.

**On the other computers**, add the same pair, make the empty directory,
and pull (again: no `soon migrate` there):

```bash
mkdir -p ~/.local/share/soon/contacts/contacts
```

```bash
vdirsyncer discover soon_contacts && vdirsyncer sync
```

**On the iPhone**: **Settings → Apps → Contacts → Contacts Accounts →
Add Account → Other → Add CardDAV Account** (iOS 17 and earlier:
**Settings → Contacts → Accounts**), with the same server, user name and
password. Then **Settings → Apps → Contacts → Default Account → soon**, so
new contacts go there.

The contacts already on the phone stay in their account (usually iCloud)
until you move them. To bring them over: on iCloud.com, select all in
Contacts and export a vCard, then import it into soon and sync. Each card
comes with everything on it.

```bash
soon import vcf ~/Downloads/vCards.vcf
```

```bash
soon sync
```

Once the soon account shows them all on the phone, you can turn off
iCloud Contacts on the phone, or keep both; iOS usually links a person
who is in both accounts and shows them once, but check a few before you
switch iCloud off.

## When something goes wrong

- **`sync failed`.** Run `soon sync` to see the whole output.
  - "Connection refused" or a timeout: Tailscale is off on this computer,
    or the server is down. Everything still works locally, and the next
    sync catches up.
  - "401": the user name or password is wrong.
- **An upload of `soon-meta.ics` is refused** (unsupported component):
  the server calendar was created without **journal**. Create a new one
  of type *calendar, journal and tasks*, put its ID in the vdirsyncer
  config, and run `vdirsyncer discover soon && vdirsyncer sync`.
- **"changed on disk meanwhile"** in soon: an item you edited had just
  been changed by a sync. The other version won, and yours is in
  `~/.local/share/soon/calendars.conflicts/` (contacts:
  `contacts.conflicts/`). Copy back what you need with `E`.
- **The iPhone shows nothing new.** Open the Tailscale app and check it
  is connected. Pull down in Calendar's calendar list to refresh.
