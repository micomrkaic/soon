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

/* term_posix.c — keys.h platform interface on Linux/macOS via termios + VT sequences */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "../ui/keys.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include "../core/utf8.h"

static struct termios orig;
static int raw_on = 0;
static volatile sig_atomic_t winch = 0;

static void on_winch(int sig)
{
    (void)sig;
    winch = 1;
}

void term_write(const char *s, unsigned long n)
{
    while (n > 0) {
        ssize_t k = write(STDOUT_FILENO, s, n);
        if (k < 0) { if (errno == EINTR) continue; return; }
        s += k;
        n -= (unsigned long)k;
    }
}

int term_open(void)
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return -1;
    if (tcgetattr(STDIN_FILENO, &orig) != 0) return -1;
    struct termios t = orig;
    t.c_iflag &= ~(unsigned)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    t.c_oflag &= ~(unsigned)OPOST;
    t.c_cflag |= CS8;
    t.c_lflag &= ~(unsigned)(ECHO | ICANON | IEXTEN | ISIG);
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &t) != 0) return -1;
    raw_on = 1;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_winch;
    sigaction(SIGWINCH, &sa, NULL);
    term_write("\x1b[?1049h\x1b[?25l\x1b[H\x1b[2J", 21);
    /* ask for modified keys (Ctrl-Enter): xterm modifyOtherKeys=1 and the kitty
     * disambiguate flag; terminals that know neither ignore both lines */
    term_write("\x1b[>4;1m\x1b[>1u", 13);
    return 0;
}

void term_close(void)
{
    if (!raw_on) return;
    term_write("\x1b[<u\x1b[>4;0m", 11);
    term_write("\x1b[0m\x1b[?25h\x1b[?1049l", 18);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig);
    raw_on = 0;
}

void term_size(int *w, int *h)
{
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        *w = ws.ws_col;
        *h = ws.ws_row;
    } else {
        *w = 80;
        *h = 24;
    }
}

/* one byte, or KEY_NONE on timeout, KEY_RESIZE, KEY_EOF */
static int read_byte(int timeout_ms)
{
    for (;;) {
        if (winch) { winch = 0; return KEY_RESIZE; }
        struct pollfd p = { STDIN_FILENO, POLLIN, 0 };
        int r = poll(&p, 1, timeout_ms);
        if (r < 0) { if (errno == EINTR) continue; return KEY_EOF; }
        if (r == 0) return KEY_NONE;
        unsigned char c;
        ssize_t k = read(STDIN_FILENO, &c, 1);
        if (k == 1) return c;
        if (k == 0) return KEY_EOF;
        if (errno != EINTR) return KEY_EOF;
    }
}

/* a modified printable or C0 key from a CSI-u (kitty) or CSI 27;mod;code~ (xterm
 * modifyOtherKeys) report; mods is the parameter value minus one: 1 shift, 2 alt, 4 ctrl */
static int modified_key(int cp, int mods)
{
    if (cp == 13) return mods & 4 ? KEY_CTRL_ENTER : KEY_ENTER;
    if (cp == 27 && !mods) return KEY_ESC;
    if (cp == 9) return mods & 1 ? KEY_BTAB : KEY_TAB;
    if (cp == 127) return KEY_BACKSPACE;
    if ((mods & 4) && cp >= 63 && cp < 128) return KEY_CTRL(cp);
    if ((mods & 2) && cp >= 32 && cp < 127) return KEY_ALT(cp);
    if (!(mods & ~1) && cp >= 32) return cp;
    return KEY_NONE;
}

static int csi_key(int final, const int *p)
{
    switch (final) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return KEY_RIGHT;
    case 'D': return KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    case 'Z': return KEY_BTAB;
    case 'P': return KEY_F1;
    case 'Q': return KEY_F2;
    case 'R': return KEY_F3;
    case 'S': return KEY_F4;
    case 'u': return modified_key(p[0], (p[1] ? p[1] : 1) - 1);
    case '~':
        if (p[0] == 27) return modified_key(p[2], (p[1] ? p[1] : 1) - 1);
        switch (p[0]) {
        case 1: case 7: return KEY_HOME;
        case 4: case 8: return KEY_END;
        case 2: return KEY_INS;
        case 3: return KEY_DEL;
        case 5: return KEY_PGUP;
        case 6: return KEY_PGDN;
        case 11: return KEY_F1;
        case 12: return KEY_F2;
        case 13: return KEY_F3;
        case 14: return KEY_F4;
        case 15: return KEY_F5;
        default: return KEY_NONE;
        }
    default: return KEY_NONE;
    }
}

int term_read_key(int timeout_ms)
{
    int b = read_byte(timeout_ms);
    if (b < 0) return b;

    if (b == 27) {
        int c = read_byte(40);
        if (c == KEY_RESIZE) { winch = 1; return KEY_ESC; }
        if (c < 0) return KEY_ESC;
        if (c != '[' && c != 'O') return c >= 32 && c < 127 ? KEY_ALT(c) : KEY_ESC;   /* Meta/Alt + key */
        int p[3] = { 0, 0, 0 }, np = 0, final = 0;
        for (int i = 0; i < 12; i++) {
            int d = read_byte(40);
            if (d < 0) return KEY_ESC;
            if (d >= '0' && d <= '9') { p[np] = p[np] * 10 + (d - '0'); continue; }
            if (d == ';' || d == ':') { if (np < 2) np++; p[np] = 0; continue; }
            final = d;
            break;
        }
        int k = csi_key(final, p);
        return k == KEY_NONE ? KEY_ESC : k;
    }

    if (b == 8) return KEY_BACKSPACE;
    if (b == 10) return KEY_ENTER;
    if (b < 0x80) return b;

    /* UTF-8 sequence */
    int need = (b & 0xE0) == 0xC0 ? 1 : (b & 0xF0) == 0xE0 ? 2 : (b & 0xF8) == 0xF0 ? 3 : 0;
    char buf[5] = { (char)b, 0, 0, 0, 0 };
    for (int i = 0; i < need; i++) {
        int c = read_byte(40);
        if (c < 0 || (c & 0xC0) != 0x80) return UTF8_INVALID;
        buf[i + 1] = (char)c;
    }
    uint32_t cp;
    utf8_decode(buf, &cp);
    return (int)cp;
}

int term_edit_text(char *buf, unsigned long size)
{
    const char *ed = getenv("VISUAL");
    if (!ed || !*ed) ed = getenv("EDITOR");
    if (!ed || !*ed) ed = "vi";
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp";
    char path[512];
    snprintf(path, sizeof path, "%s/soon-edit-XXXXXX", tmp);
    int fd = mkstemp(path);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(path); return -1; }
    fputs(buf, f);
    fclose(f);

    char cmd[640];
    snprintf(cmd, sizeof cmd, "%s '%s'", ed, path);
    int was_raw = raw_on;
    if (was_raw) term_close();
    int rc = system(cmd);
    if (was_raw) term_open();
    if (rc != 0) { unlink(path); return 1; }

    f = fopen(path, "r");
    if (!f) { unlink(path); return 1; }
    size_t n = fread(buf, 1, size - 1, f);
    buf[n] = 0;
    fclose(f);
    unlink(path);
    return 0;
}

/* ---------- background commands ---------- */

int proc_start(const char *cmd, const char *log)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        setsid();                                   /* no controlling terminal: nothing can prompt on ours */
        int in = open("/dev/null", O_RDONLY);
        int out = log ? open(log, O_WRONLY | O_CREAT | O_TRUNC, 0600) : open("/dev/null", O_WRONLY);
        if (out < 0) out = open("/dev/null", O_WRONLY);
        if (in >= 0) dup2(in, 0);
        if (out >= 0) { dup2(out, 1); dup2(out, 2); }
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    return (int)pid;
}

int proc_poll(int handle, int *code)
{
    int status;
    pid_t r = waitpid((pid_t)handle, &status, WNOHANG);
    if (r == 0) return 0;
    if (r < 0) return -1;
    if (code) *code = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
    return 1;
}
