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

/* contacts.c — see contacts.h */
#include "contacts.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "text.h"

void contact_set(char **field, const char *value)
{
    str_set(field, value);
}

void contacts_init(contacts_t *cs, const char *path)
{
    memset(cs, 0, sizeof *cs);
    cs->path = xstrdup(path);
}

static void contact_free(contact_t *c)
{
    free(c->name); free(c->phone); free(c->email); free(c->place); free(c->tags); free(c->note); free(c->extra);
}

void contacts_free(contacts_t *cs)
{
    if (cs->be && cs->be->release) cs->be->release(cs);
    for (int i = 0; i < cs->n; i++) contact_free(&cs->c[i]);
    free(cs->c);
    free(cs->path);
    memset(cs, 0, sizeof *cs);
}

static unsigned long long rng_state;

static void new_id(contacts_t *cs, char out[9])
{
    if (!rng_state) rng_state = (unsigned long long)time(NULL) * 2862933555777941757ULL + 3037000493ULL;
    for (;;) {
        rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
        snprintf(out, 9, "%08llx", rng_state & 0xffffffffULL);
        bool clash = false;
        for (int i = 0; i < cs->n; i++) if (!strcmp(cs->c[i].id, out)) clash = true;
        if (!clash) return;
    }
}

int contacts_add(contacts_t *cs, const contact_t *tmpl)
{
    if (cs->n == cs->cap) {
        int ncap = cs->cap ? cs->cap * 2 : 32;
        contact_t *p = realloc(cs->c, (size_t)ncap * sizeof *p);
        if (!p) return -1;
        cs->c = p;
        cs->cap = ncap;
    }
    contact_t *c = &cs->c[cs->n];
    memset(c, 0, sizeof *c);
    memcpy(c->id, tmpl->id, sizeof c->id);
    c->name = xstrdup(tmpl->name); c->phone = xstrdup(tmpl->phone); c->email = xstrdup(tmpl->email);
    c->place = xstrdup(tmpl->place); c->tags = xstrdup(tmpl->tags); c->note = xstrdup(tmpl->note); c->extra = xstrdup(tmpl->extra);
    if (!c->id[0]) new_id(cs, c->id);
    cs->dirty = true;
    return cs->n++;
}

void contacts_delete(contacts_t *cs, int idx)
{
    if (idx < 0 || idx >= cs->n) return;
    contact_free(&cs->c[idx]);
    memmove(&cs->c[idx], &cs->c[idx + 1], (size_t)(cs->n - idx - 1) * sizeof cs->c[0]);
    cs->n--;
    cs->dirty = true;
}

const contact_t *contacts_find(const contacts_t *cs, const char *name)
{
    if (!name || !*name) return NULL;
    const contact_t *hit = NULL;
    int n = 0;
    for (int i = 0; i < cs->n; i++) {
        if (!cs->c[i].name) continue;
        if (str_ieq(cs->c[i].name, name)) return &cs->c[i];
        if (str_iprefix(name, cs->c[i].name)) { hit = &cs->c[i]; n++; }
    }
    return n == 1 ? hit : NULL;
}

/* ---------- native text format ---------- */

static void apply_field(contact_t *c, const char *key, const char *val, const char *line)
{
    if (!strcmp(key, "id")) snprintf(c->id, sizeof c->id, "%.8s", val);
    else if (!strcmp(key, "phone")) str_set(&c->phone, val);
    else if (!strcmp(key, "email")) str_set(&c->email, val);
    else if (!strcmp(key, "place")) str_set(&c->place, val);
    else if (!strcmp(key, "tags")) str_set(&c->tags, val);
    else if (!strcmp(key, "note")) str_append_line(&c->note, val);
    else str_append_line(&c->extra, line);
}

void contacts_parse(contacts_t *cs, const char *text)
{
    contact_t cur;
    memset(&cur, 0, sizeof cur);
    bool have = false;
    char *copy = xstrdup(text ? text : ""), *next;
    for (char *line = copy; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        size_t L = strlen(line);
        if (L && line[L - 1] == '\r') line[L - 1] = 0;
        if (line[0] == '#') continue;
        if (line[0] == ' ' || line[0] == '\t') {
            if (!have) continue;
            const char *f = skipws(line);
            const char *colon = strchr(f, ':');
            char key[32];
            if (!colon || (size_t)(colon - f) >= sizeof key) { str_append_line(&cur.extra, line); continue; }
            memcpy(key, f, (size_t)(colon - f));
            key[colon - f] = 0;
            const char *val = colon + 1;
            if (*val == ' ') val++;
            apply_field(&cur, key, val, line);
            continue;
        }
        if (have) { contacts_add(cs, &cur); contact_free(&cur); memset(&cur, 0, sizeof cur); have = false; }
        if (line[0] == 'C' && (line[1] == ' ' || line[1] == '\t')) {
            str_set(&cur.name, skipws(line + 1));
            have = true;
        }
    }
    if (have) { contacts_add(cs, &cur); contact_free(&cur); }
    free(copy);
    cs->dirty = false;
}

static int cmp_contact(const void *a, const void *b)
{
    const contact_t *x = a, *y = b;
    return strcmp(x->name ? x->name : "", y->name ? y->name : "");
}

static void put_field(sbuf_t *b, const char *key, const char *val)
{
    if (!val || !*val) return;
    const char *p = val;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        sb_printf(b, "  %s: %.*s\n", key, (int)n, p);
        p += n + (nl ? 1 : 0);
    }
}

char *contacts_serialize(contacts_t *cs)
{
    sbuf_t b = { 0, 0, 0 };
    sb_puts(&b, "# soon contacts — C NAME, then indented fields: phone email place tags note\n\n");
    qsort(cs->c, (size_t)cs->n, sizeof cs->c[0], cmp_contact);
    for (int i = 0; i < cs->n; i++) {
        const contact_t *c = &cs->c[i];
        sb_printf(&b, "C %s\n  id: %s\n", c->name ? c->name : "", c->id);
        put_field(&b, "phone", c->phone);
        put_field(&b, "email", c->email);
        put_field(&b, "place", c->place);
        put_field(&b, "tags", c->tags);
        put_field(&b, "note", c->note);
        if (c->extra) sb_printf(&b, "%s\n", c->extra);
        sb_put(&b, "\n", 1);
    }
    return sb_take(&b);
}

#ifndef SOON_NO_FILE_IO
#include <sys/stat.h>

int contacts_load(contacts_t *cs)
{
    if (cs->be) return cs->be->load(cs);
    FILE *f = fopen(cs->path, "rb");
    if (!f) return errno == ENOENT ? 1 : -1;
    sbuf_t b = { 0, 0, 0 };
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) sb_put(&b, chunk, n);
    int rc = ferror(f) ? -1 : 0;
    fclose(f);
    if (rc == 0) contacts_parse(cs, b.s ? b.s : "");
    free(b.s);
    return rc;
}

int contacts_save(contacts_t *cs)
{
    if (cs->be) return cs->be->save(cs);
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", cs->path);
    for (char *p = buf + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(buf, 0755); *p = '/'; }
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", cs->path);
    char *text = contacts_serialize(cs);
    FILE *f = fopen(tmp, "wb");
    if (!f) { free(text); return -1; }
    size_t len = strlen(text);
    int rc = fwrite(text, 1, len, f) == len ? 0 : -1;
    free(text);
    if (fclose(f) != 0) rc = -1;
    if (rc == 0 && rename(tmp, cs->path) != 0) rc = -1;
    if (rc == 0) cs->dirty = false;
    return rc;
}
#endif

/* ---------- vCard 3.0 ----------
 *
 * Lossless round trip. soon reads the name (FN, and N when there is no FN),
 * the first phone and email, tags (CATEGORIES), the note, the UID and its own
 * X-SOON-PLACE; its place otherwise comes from the city of the first address.
 * Every other line is kept on the contact as a "vcf:" field and written back
 * as it was, in order: further numbers and addresses, birthdays, photos, the
 * labels iOS groups with item1.X-ABLabel, and so on. A few "vcf-...:" fields
 * remember how the lines soon took were written, so they go back the same way:
 *   vcf-tel / vcf-email   the property name with group and parameters
 *   vcf-n                 the N line, kept while the name is unchanged
 *   vcf-fn                the name as read, to tell whether it changed
 *   vcf-adr-city          the city the place came from (no X-SOON-PLACE needed)
 */

static void vcf_escape(sbuf_t *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '\\' || *s == ',' || *s == ';') { sb_put(b, "\\", 1); sb_put(b, s, 1); }
        else if (*s == '\n') sb_put(b, "\\n", 2);
        else if (*s != '\r') sb_put(b, s, 1);
    }
}

/* fold at 75 octets, never inside a UTF-8 sequence */
static void vcf_fold(sbuf_t *out, const char *line)
{
    size_t col = 0;
    for (const char *p = line; *p;) {
        size_t clen = 1;
        unsigned char c = (unsigned char)*p;
        if (c >= 0xF0) clen = 4; else if (c >= 0xE0) clen = 3; else if (c >= 0xC0) clen = 2;
        if (col + clen > 75) { sb_put(out, "\r\n ", 3); col = 1; }
        sb_put(out, p, clen);
        col += clen;
        p += clen;
    }
    sb_put(out, "\r\n", 2);
}

static void vcf_prop(sbuf_t *out, const char *name, const char *val)
{
    if (!val || !*val) return;
    sbuf_t l = { 0, 0, 0 };
    sb_puts(&l, name);
    sb_put(&l, ":", 1);
    vcf_escape(&l, val);
    vcf_fold(out, l.s);
    free(l.s);
}

/* the value of the first "  key: value" field in extra; false if none */
static bool extra_get(const char *extra, const char *key, char *out, size_t n)
{
    if (!extra) return false;
    size_t kl = strlen(key);
    for (const char *p = extra; *p;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len >= kl + 4 && p[0] == ' ' && p[1] == ' ' && !strncmp(p + 2, key, kl) && p[2 + kl] == ':' && p[3 + kl] == ' ') {
            size_t vl = len - kl - 4;
            if (vl >= n) vl = n - 1;
            memcpy(out, p + kl + 4, vl);
            out[vl] = 0;
            return true;
        }
        if (!e) break;
        p = e + 1;
    }
    return false;
}

void contact_uid(const contact_t *c, char *out, size_t n)
{
    if (!extra_get(c->extra, "uid", out, n)) snprintf(out, n, "soon-%s", c->id);
}

static void export_one(sbuf_t *b, const contact_t *c)
{
    sb_puts(b, "BEGIN:VCARD\r\nVERSION:3.0\r\n");
    if (!c->extra || !strstr(c->extra, "  vcf: PRODID:")) sb_puts(b, "PRODID:-//soon//agenda//EN\r\n");   /* the writer's own, if kept */
    vcf_prop(b, "FN", c->name);
    /* N: the original while the name is as read; otherwise "Last;First;;;" */
    char fn0[512];
    bool same = extra_get(c->extra, "vcf-fn", fn0, sizeof fn0) && c->name && !strcmp(fn0, c->name);
    sbuf_t nl = { 0, 0, 0 };
    if (same && c->extra && strstr(c->extra, "  vcf-n: ")) {
        const char *s = strstr(c->extra, "  vcf-n: ") + 9;
        const char *e = strchr(s, '\n');
        sb_put(&nl, s, e ? (size_t)(e - s) : strlen(s));
    } else if (c->name) {
        const char *sp = strrchr(c->name, ' ');
        sb_puts(&nl, "N:");
        if (sp) { vcf_escape(&nl, sp + 1); sb_put(&nl, ";", 1); char first[256]; snprintf(first, sizeof first, "%.*s", (int)(sp - c->name), c->name); vcf_escape(&nl, first); sb_puts(&nl, ";;;"); }
        else { vcf_escape(&nl, c->name); sb_puts(&nl, ";;;;"); }
    }
    if (nl.s) vcf_fold(b, nl.s);
    free(nl.s);
    char pn[256];
    if (c->phone) vcf_prop(b, extra_get(c->extra, "vcf-tel", pn, sizeof pn) ? pn : "TEL;TYPE=CELL", c->phone);
    if (c->email) vcf_prop(b, extra_get(c->extra, "vcf-email", pn, sizeof pn) ? pn : "EMAIL", c->email);
    /* the place: an address of its own when the card has none; else only when it differs from the address's city */
    bool has_adr = false;
    for (const char *p = c->extra; p && (p = strstr(p, "  vcf: ")) != NULL; p += 7) {
        const char *v = p + 7, *dot = strchr(v, '.'), *sep = strpbrk(v, ";:");
        if (dot && sep && dot < sep) v = dot + 1;
        if (str_iprefix("ADR", v) && (v[3] == ';' || v[3] == ':')) { has_adr = true; break; }
    }
    char city[256];
    if (c->place && *c->place) {
        if (!has_adr) {
            sbuf_t a = { 0, 0, 0 };
            sb_puts(&a, "ADR;TYPE=HOME:;;;");
            vcf_escape(&a, c->place);
            sb_puts(&a, ";;;");
            vcf_fold(b, a.s);
            free(a.s);
        } else if (!extra_get(c->extra, "vcf-adr-city", city, sizeof city) || strcmp(city, c->place) != 0)
            vcf_prop(b, "X-SOON-PLACE", c->place);
    }
    if (c->tags && *c->tags) {
        sbuf_t t = { 0, 0, 0 };
        sb_puts(&t, "CATEGORIES:");
        for (const char *p = c->tags; *p; p++) {
            if (*p == ' ') { if (p[1] && p[1] != ' ' && t.n && t.s[t.n - 1] != ':') sb_put(&t, ",", 1); continue; }
            if (*p == ',' || *p == ';' || *p == '\\') sb_put(&t, "\\", 1);
            sb_put(&t, p, 1);
        }
        vcf_fold(b, t.s);
        free(t.s);
    }
    vcf_prop(b, "NOTE", c->note);
    char uid[512];
    contact_uid(c, uid, sizeof uid);
    vcf_prop(b, "UID", uid);
    /* everything else, as it came */
    for (const char *p = c->extra; p && *p;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > 7 && !strncmp(p, "  vcf: ", 7)) {
            char *l = malloc(len - 6);
            if (l) { memcpy(l, p + 7, len - 7); l[len - 7] = 0; vcf_fold(b, l); free(l); }
        }
        if (!e) break;
        p = e + 1;
    }
    sb_puts(b, "END:VCARD\r\n");
}

char *vcf_export(const contacts_t *cs)
{
    sbuf_t b = { 0, 0, 0 };
    for (int i = 0; i < cs->n; i++) export_one(&b, &cs->c[i]);
    return sb_take(&b);
}

char *vcf_export_one(const contact_t *c)
{
    sbuf_t b = { 0, 0, 0 };
    export_one(&b, c);
    return sb_take(&b);
}

static void vcf_unescape(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *o++ = (*s == 'n' || *s == 'N') ? '\n' : *s;
        } else *o++ = *s;
    }
    *o = 0;
}

/* unfold continuation lines into a single string per property */
static char *vcf_unfold(const char *text)
{
    sbuf_t b = { 0, 0, 0 };
    for (const char *p = text; *p; p++) {
        if (*p == '\r') continue;
        if (*p == '\n' && (p[1] == ' ' || p[1] == '\t')) { p++; continue; }
        sb_put(&b, p, 1);
    }
    return sb_take(&b);
}

static void add_field(contact_t *c, const char *key, const char *val)
{
    sbuf_t l = { 0, 0, 0 };
    sb_printf(&l, "  %s: ", key);
    sb_puts(&l, val);
    str_append_line(&c->extra, l.s);
    free(l.s);
}

/* one card, from its unfolded text (lines of any length) */
static void read_card(contact_t *cur, char *body)
{
    bool tel = false, email = false, cats = false, note = false, uid = false, xplace = false, n_seen = false, adr = false, fn = false;
    char *n_line = NULL;
    for (char *line = body; line && *line;) {
        char *e = strchr(line, '\n');
        if (e) *e = 0;
        char *next = e ? e + 1 : NULL;
        if (!*line) { line = next; continue; }
        char *raw = xstrdup(line);
        char *colon = strchr(line, ':');
        if (!colon) { add_field(cur, "vcf", raw); free(raw); line = next; continue; }
        /* name: group "item1." and parameters ";TYPE=CELL" around the property name */
        *colon = 0;
        char *val = colon + 1;
        char *nm = line;
        char *dot = strchr(nm, '.'), *semi = strchr(nm, ';');
        if (dot && (!semi || dot < semi)) nm = dot + 1;
        char prop[64];
        size_t pl = strcspn(nm, ";");
        snprintf(prop, sizeof prop, "%.*s", (int)(pl < sizeof prop - 1 ? pl : sizeof prop - 1), nm);
        bool took = true;
        if (str_ieq(prop, "VERSION") || str_ieq(prop, "BEGIN") || str_ieq(prop, "END")) {}
        else if (str_ieq(prop, "FN") && !fn) { fn = true; vcf_unescape(val); str_set(&cur->name, val); }   /* FN wins over N */
        else if (str_ieq(prop, "N") && !n_seen) {
            n_seen = true;
            n_line = xstrdup(raw);
            if (!fn) {
                /* "Last;First;Middle;Prefix;Suffix" -> "First Last" (FN, when present, wins) */
                char *s2 = strchr(val, ';');
                char name[512];
                if (s2) {
                    *s2 = 0;
                    char *first = s2 + 1, *x = strchr(first, ';');
                    if (x) *x = 0;
                    vcf_unescape(val); vcf_unescape(first);
                    snprintf(name, sizeof name, "%s%s%s", first, *first && *val ? " " : "", val);
                } else { vcf_unescape(val); snprintf(name, sizeof name, "%s", val); }
                rtrim(name);
                if (name[0]) str_set(&cur->name, name);
            }
        }
        else if (str_ieq(prop, "TEL") && !tel) { tel = true; vcf_unescape(val); str_set(&cur->phone, val); add_field(cur, "vcf-tel", line); }
        else if (str_ieq(prop, "EMAIL") && !email) { email = true; vcf_unescape(val); str_set(&cur->email, val); add_field(cur, "vcf-email", line); }
        else if (str_ieq(prop, "CATEGORIES") && !cats) {
            cats = true;
            /* comma-separated, \\, inside a name; soon's tags are words */
            char t[1024]; size_t k = 0;
            for (char *q = val; *q && k + 1 < sizeof t; q++) {
                if (*q == '\\' && q[1]) { q++; t[k++] = *q == ' ' ? '-' : *q; }
                else if (*q == ',') t[k++] = ' ';
                else t[k++] = *q == ' ' ? '-' : *q;
            }
            t[k] = 0;
            str_set(&cur->tags, t);
        }
        else if (str_ieq(prop, "NOTE") && !note) { note = true; vcf_unescape(val); str_set(&cur->note, val); }
        else if (str_ieq(prop, "UID") && !uid) {
            uid = true;
            if (!strncmp(val, "soon-", 5) && strlen(val) == 13) snprintf(cur->id, sizeof cur->id, "%.8s", val + 5);
            else add_field(cur, "uid", val);
        }
        else if (str_ieq(prop, "X-SOON-PLACE") && !xplace) { xplace = true; vcf_unescape(val); str_set(&cur->place, val); }
        else took = false;
        if (!took) {
            add_field(cur, "vcf", raw);
            if (str_ieq(prop, "ADR") && !adr) {
                adr = true;
                /* the city: the 4th component, else the first one with text */
                char v[2048];
                snprintf(v, sizeof v, "%s", val);
                char *parts[8] = { 0 }; int np = 0;
                char *q = v;
                while (np < 8) { parts[np++] = q; char *x = strchr(q, ';'); if (!x) break; *x = 0; q = x + 1; }
                const char *c = np > 3 && parts[3][0] ? parts[3] : NULL;
                for (int i = 0; !c && i < np; i++) if (parts[i][0]) c = parts[i];
                if (c) {
                    char cc[512];
                    snprintf(cc, sizeof cc, "%s", c);
                    vcf_unescape(cc);
                    add_field(cur, "vcf-adr-city", cc);
                    if (!xplace && !cur->place) str_set(&cur->place, cc);
                }
            }
        }
        free(raw);
        line = next;
    }
    if (n_line) { add_field(cur, "vcf-n", n_line); free(n_line); }
    if (cur->name) add_field(cur, "vcf-fn", cur->name);
    /* X-SOON-PLACE seen after the ADR: it wins */
}

int vcf_import_ex(contacts_t *cs, const char *text, int flags)
{
    char *flat = vcf_unfold(text);
    int count = 0;
    for (char *p = flat; p && *p;) {
        char *b = strstr(p, "BEGIN:VCARD");
        if (!b) break;
        char *e = strstr(b, "END:VCARD");
        if (!e) break;
        char *body = strchr(b, '\n');
        *e = 0;
        p = e + 9;
        if (!body) continue;
        contact_t cur;
        memset(&cur, 0, sizeof cur);
        read_card(&cur, body + 1);
        if (cur.name) {
            int idx = -1, byname = -1;
            if (!(flags & VCF_EXACT)) {
                char u1[512], u2[512];
                contact_uid(&cur, u1, sizeof u1);
                bool has_uid = cur.id[0] || (cur.extra && strstr(cur.extra, "  uid: "));
                for (int i = 0; has_uid && i < cs->n && idx < 0; i++) { contact_uid(&cs->c[i], u2, sizeof u2); if (!strcmp(u1, u2)) idx = i; }
                for (int i = 0; idx < 0 && i < cs->n && byname < 0; i++) if (cs->c[i].name && str_ieq(cs->c[i].name, cur.name)) byname = i;
            }
            if (byname >= 0) {
                /* the same name but not the same card: fill in what it has, keep the rest */
                contact_t *c = &cs->c[byname];
                if (cur.phone) str_set(&c->phone, cur.phone);
                if (cur.email) str_set(&c->email, cur.email);
                if (cur.place) str_set(&c->place, cur.place);
                if (cur.tags) str_set(&c->tags, cur.tags);
                if (cur.note) str_set(&c->note, cur.note);
                cs->dirty = true;
            } else if (idx >= 0) {
                /* a newer version of the same card (same UID): it replaces the contact, keeping the id */
                contact_t *c = &cs->c[idx];
                char id[9];
                memcpy(id, c->id, sizeof id);
                contact_free(c);
                *c = cur;
                memset(&cur, 0, sizeof cur);
                if (!c->id[0]) memcpy(c->id, id, sizeof id);
                cs->dirty = true;
            } else {
                /* a soon-<id> taken by another contact here: keep the UID as a field */
                if (cur.id[0]) for (int i = 0; i < cs->n; i++) if (!strcmp(cs->c[i].id, cur.id)) {
                    char u[16]; snprintf(u, sizeof u, "soon-%s", cur.id); add_field(&cur, "uid", u); cur.id[0] = 0; break;
                }
                contacts_add(cs, &cur);
            }
            count++;
        }
        contact_free(&cur);
    }
    free(flat);
    return count;
}

int vcf_import(contacts_t *cs, const char *text)
{
    return vcf_import_ex(cs, text, 0);
}
