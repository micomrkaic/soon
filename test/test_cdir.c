/* soon — keyboard-driven agenda and todo TUI
 * Copyright (C) 2026 Mico Mrkaić
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* test_cdir.c — contacts as a directory of vCards */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "check.h"
#include "../core/cdir.h"

static char root[512], book[600];

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

static void put(const char *path, const char *text)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    fputs(text, f);
    fclose(f);
    rename(tmp, path);
}

static int count(void)
{
    DIR *d = opendir(book);
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) { size_t L = strlen(e->d_name); if (e->d_name[0] != '.' && L > 4 && !strcmp(e->d_name + L - 4, ".vcf")) n++; }
    closedir(d);
    return n;
}

static int find(const char *needle, char *out, size_t n)
{
    DIR *d = opendir(book);
    if (!d) return -1;
    int found = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        char p[1100];
        snprintf(p, sizeof p, "%s/%s", book, e->d_name);
        char *t = slurp(p);
        if (t && strstr(t, needle)) { snprintf(out, n, "%s", p); found++; }
        free(t);
    }
    closedir(d);
    return found;
}

static ino_t ino(const char *p) { struct stat sb; return stat(p, &sb) == 0 ? sb.st_ino : 0; }

static contact_t *named(contacts_t *cs, const char *n)
{
    for (int i = 0; i < cs->n; i++) if (cs->c[i].name && !strcmp(cs->c[i].name, n)) return &cs->c[i];
    return NULL;
}

static void open_dir(contacts_t *cs)
{
    contacts_init(cs, root);
    cdir_attach(cs);
    CHECK_EQ(contacts_load(cs), 0);
}

static const char *iphone =
    "BEGIN:VCARD\r\nVERSION:3.0\r\nPRODID:-//Apple Inc.//iPhone OS 19.1//EN\r\nN:Prosen;Tomaž;;;\r\nFN:Tomaž Prosen\r\n"
    "item1.EMAIL;type=INTERNET;type=pref:tomaz@example.si\r\nitem1.X-ABLabel:_$!<Other>!$_\r\nTEL;type=CELL;type=VOICE;type=pref:+386 1 999\r\n"
    "BDAY;value=date:1975-02-03\r\nUID:9A1B-iphone-card\r\nEND:VCARD\r\n";

int main(void)
{
    snprintf(root, sizeof root, "build/cdirtest.XXXXXX");
    if (!mkdtemp(root)) { perror(root); return 1; }
    strncat(root, "/contacts", sizeof root - strlen(root) - 1);
    snprintf(book, sizeof book, "%s/contacts", root);
    char p[1100], q[1100];

    /* ---- migrate contacts.soon: one card per contact, full UIDs ---- */
    {
        contacts_t cs;
        contacts_init(&cs, "/nonexistent/contacts.soon");
        contacts_parse(&cs, "C Simon Podnar\n  id: cccc0001\n  phone: +386 41 123 456\n  email: simon@example.si\n  place: Ljubljana\n  tags: friend neurology\n\nC Aljoša\n  phone: +386 31 000 000\n");
        contact_set(&cs.path, root);
        cdir_attach(&cs);
        CHECK_EQ(contacts_save(&cs), 0);
        CHECK_EQ(count(), 2);
        CHECK_EQ(find("FN:Simon Podnar\r\n", p, sizeof p), 1);
        char *t = slurp(p);
        CHECK(t && strstr(t, "TEL;TYPE=CELL:+386 41 123 456\r\n") && strstr(t, "ADR;TYPE=HOME:;;;Ljubljana;;;\r\n") && strstr(t, "CATEGORIES:friend,neurology\r\n"));
        CHECK(t && !strstr(t, "UID:soon-"));                       /* a full UUID */
        free(t);
        contacts_free(&cs);
    }

    /* ---- back in; a save without a change writes nothing; one change, one file ---- */
    {
        contacts_t cs;
        open_dir(&cs);
        CHECK_EQ(cs.n, 2);
        contact_t *s = named(&cs, "Simon Podnar");
        CHECK(s && !strcmp(s->phone, "+386 41 123 456") && !strcmp(s->place, "Ljubljana") && !strcmp(s->tags, "friend neurology"));
        find("FN:Simon Podnar\r\n", p, sizeof p);
        find("FN:Aljoša\r\n", q, sizeof q);
        ino_t i1 = ino(p), i2 = ino(q);
        CHECK_EQ(contacts_save(&cs), 0);
        CHECK(ino(p) == i1 && ino(q) == i2);
        contact_set(&named(&cs, "Aljoša")->email, "aljosa@example.si");
        CHECK_EQ(contacts_save(&cs), 0);
        CHECK(ino(p) == i1 && ino(q) != i2);
        /* deleted here: the file goes */
        for (int i = 0; i < cs.n; i++) if (!strcmp(cs.c[i].name, "Aljoša")) { contacts_delete(&cs, i); break; }
        CHECK_EQ(contacts_save(&cs), 0);
        CHECK_EQ(count(), 1);
        contacts_free(&cs);
    }

    /* ---- an iPhone card arrives through sync: read, and left as written ---- */
    {
        contacts_t cs;
        open_dir(&cs);
        snprintf(p, sizeof p, "%s/9A1B-iphone-card.vcf", book);
        put(p, iphone);
        CHECK_EQ(cs.be->refresh(&cs), 1);
        contact_t *t = named(&cs, "Tomaž Prosen");
        CHECK(t && !strcmp(t->phone, "+386 1 999") && !strcmp(t->email, "tomaz@example.si"));
        CHECK_EQ(contacts_save(&cs), 0);
        char *now = slurp(p);
        CHECK(now && !strcmp(now, iphone));
        free(now);
        /* edited here: everything else on the card is still there */
        t = named(&cs, "Tomaž Prosen");
        contact_set(&t->note, "Physicist");
        CHECK_EQ(contacts_save(&cs), 0);
        now = slurp(p);
        CHECK(now && strstr(now, "NOTE:Physicist\r\n") && strstr(now, "BDAY;value=date:1975-02-03\r\n") && strstr(now, "item1.X-ABLabel:_$!<Other>!$_\r\n"));
        CHECK(now && strstr(now, "UID:9A1B-iphone-card\r\n") && strstr(now, "item1.EMAIL;type=INTERNET;type=pref:tomaz@example.si\r\n"));
        free(now);
        /* changed on the phone: reloaded */
        put(p, iphone);
        CHECK_EQ(cs.be->refresh(&cs), 1);
        t = named(&cs, "Tomaž Prosen");
        CHECK(t && !t->note);
        CHECK_EQ(cs.n, 2);
        /* deleted on the phone: gone */
        unlink(p);
        CHECK_EQ(cs.be->refresh(&cs), 1);
        CHECK(named(&cs, "Tomaž Prosen") == NULL && cs.n == 1);
        CHECK_EQ(cs.be->refresh(&cs), 0);
        contacts_free(&cs);
    }

    /* ---- two soon processes: neither loses the other's contact ---- */
    {
        contacts_t a, b;
        open_dir(&a);
        open_dir(&b);
        contact_t c;
        memset(&c, 0, sizeof c);
        c.name = "Call-me Ishmael";
        contacts_add(&a, &c);
        CHECK_EQ(contacts_save(&a), 0);
        contact_set(&named(&b, "Simon Podnar")->phone, "+386 40 1");
        CHECK_EQ(contacts_save(&b), 0);
        CHECK_EQ(count(), 2);
        CHECK_EQ(b.be->refresh(&b), 1);
        CHECK(named(&b, "Call-me Ishmael") != NULL);
        CHECK_EQ(a.be->refresh(&a), 1);
        CHECK(!strcmp(named(&a, "Simon Podnar")->phone, "+386 40 1"));
        contacts_free(&a);
        contacts_free(&b);
    }

    /* ---- conflict: the disk wins, ours is kept aside ---- */
    {
        contacts_t cs;
        open_dir(&cs);
        find("FN:Simon Podnar\r\n", p, sizeof p);
        char *t = slurp(p);
        char *at = t ? strstr(t, "NOTE:") : NULL;
        CHECK(at == NULL);
        char *ed = t ? malloc(strlen(t) + 64) : NULL;
        if (ed) { char *end = strstr(t, "END:VCARD"); sprintf(ed, "%.*sNOTE:from the phone\r\nEND:VCARD\r\n", (int)(end - t), t); put(p, ed); }
        free(t); free(ed);
        contact_set(&named(&cs, "Simon Podnar")->note, "from soon");
        CHECK_EQ(contacts_save(&cs), 0);
        CHECK(strstr(cs.notice, "changed on disk meanwhile") != NULL);
        CHECK(!strcmp(named(&cs, "Simon Podnar")->note, "from the phone"));
        cs.notice[0] = 0;
        /* a second file with a known UID is ignored and never deleted; one with several cards too */
        t = slurp(p);
        snprintf(q, sizeof q, "%s/zz-copy.vcf", book);
        put(q, t ? t : "");
        char two[4096];
        snprintf(two, sizeof two, "%s%s", iphone, "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Second\r\nEND:VCARD\r\n");
        char r[1100];
        snprintf(r, sizeof r, "%s/zz-two.vcf", book);
        put(r, two);
        free(t);
        CHECK_EQ(cs.be->refresh(&cs), 2);
        CHECK_EQ(cs.n, 2);
        CHECK(cs.notice[0] != 0);
        CHECK_EQ(contacts_save(&cs), 0);
        CHECK(access(q, F_OK) == 0 && access(r, F_OK) == 0);
        contacts_free(&cs);
    }

    char cmd[1200];
    *strrchr(root, '/') = 0;
    snprintf(cmd, sizeof cmd, "rm -rf '%.500s'", root);
    if (system(cmd) != 0) fprintf(stderr, "could not remove %s\n", root);
    CHECK_DONE("cdir");
}
