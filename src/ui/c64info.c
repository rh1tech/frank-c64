/*
 * frank-c64 — what a file on the card would show on a C64 (see c64info.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "c64info.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "ff.h"

c64f_kind_t c64info_kind(const char *name) {
    const char *e = strrchr(name, '.');
    if (!e) return C64F_OTHER;
    if (!strcasecmp(e, ".d64")) return C64F_D64;
    if (!strcasecmp(e, ".g64")) return C64F_G64;
    if (!strcasecmp(e, ".d81")) return C64F_D81;
    if (!strcasecmp(e, ".prg")) return C64F_PRG;
    if (!strcasecmp(e, ".crt")) return C64F_CRT;
    return C64F_OTHER;
}

uint8_t c64info_screen_code(uint8_t c) {
    if (c < 0x20) return (uint8_t)((c + 0x40) | 0x80);   /* a control code: reverse, as in quote mode */
    if (c < 0x40) return c;
    if (c < 0x60) return (uint8_t)(c - 0x40);
    if (c < 0x80) return (uint8_t)(c - 0x20);
    if (c < 0xA0) return (uint8_t)((c - 0x40) | 0x80);
    if (c < 0xC0) return (uint8_t)(c - 0x40);
    if (c < 0xFF) return (uint8_t)(c - 0x80);
    return 0x5E;   /* pi */
}

/* ---- the screen ---- */

static c64info_t *S;
static int row, col;
static bool rvs;

static void newline(void) {
    row++;
    col = 0;
    if (row > S->rows) S->rows = row > C64I_ROWS ? C64I_ROWS : row;
}

static void put_code(uint8_t code) {
    if (row >= C64I_ROWS) return;
    if (col >= C64I_COLS) row++, col = 0;   /* the C64 runs on to the next line */
    if (row >= C64I_ROWS) return;
    S->scr[row][col++] = (uint8_t)(code | (rvs ? 0x80 : 0));
    if (row + 1 > S->rows) S->rows = row + 1;
}

/* PETSCII (a disk's names, a program's strings) */
static void put_petscii(const uint8_t *s, int n) {
    for (int i = 0; i < n; i++) put_code(c64info_screen_code(s[i]));
}

/* ASCII, shown in capitals */
static void put_text(const char *s) {
    for (; *s; s++) {
        const unsigned char c = (unsigned char)toupper((unsigned char)*s);
        put_code(c64info_screen_code(c >= 0x60 ? '?' : c));
    }
}

static void print_line(const char *s) {
    put_text(s);
    newline();
}

/* ---- files ---- */

static bool read_at(FIL *f, uint32_t off, void *buf, unsigned n) {
    UINT got = 0;
    return f_lseek(f, off) == FR_OK && f_read(f, buf, n, &got) == FR_OK && got == n;
}

static uint32_t d64_offset(int t, int s) {
    static const uint8_t spt[] = {21, 19, 18, 17};   /* sectors a track: 1-17, 18-24, 25-30, 31-40 */
    uint32_t sec = 0;
    for (int i = 1; i < t; i++) sec += spt[i <= 17 ? 0 : i <= 24 ? 1 : i <= 30 ? 2 : 3];
    return (sec + (uint32_t)s) * 256u;
}

static const char *const ftypes[] = {"DEL", "SEQ", "PRG", "USR", "REL", "CBM", "DIR", "???"};

/* one directory entry, as LIST prints it: 12   "NAME"            PRG */
static void dir_entry(const uint8_t *e) {
    const int type = e[2];
    if (!(type & 7) && !(type & 0x80)) return;   /* scratched */
    const int blocks = e[30] | e[31] << 8;
    char num[8];
    snprintf(num, sizeof num, "%d", blocks);
    put_text(num);
    for (int k = (int)strlen(num); k < 5; k++) put_code(' ');
    put_code('"');
    int n = 16;
    while (n > 0 && e[5 + n - 1] == 0xA0) n--;
    put_petscii(e + 5, n);
    put_code('"');
    for (int k = n; k < 16; k++) put_code(' ');
    put_code((type & 0x80) ? ' ' : '*');   /* not closed */
    put_text(ftypes[type & 7]);
    if (type & 0x40) put_code('<');   /* locked */
    newline();
}

/* the header: 0 "NAME            " ID 2A, reversed from the first quote */
static void dir_header(const uint8_t *name, const uint8_t *id5) {
    put_text("0 ");
    rvs = true;
    put_code('"');
    put_petscii(name, 16);
    put_code('"');
    put_code(' ');
    put_petscii(id5, 5);
    rvs = false;
    newline();
}

static void disk_title(const uint8_t *name) {
    int n = 16;
    while (n > 0 && (name[n - 1] == 0xA0 || name[n - 1] == ' ')) n--;
    for (int i = 0; i < n; i++) {
        const uint8_t c = name[i];
        S->title[i] = (char)(c >= 0x41 && c <= 0x5A ? c : c >= 0xC1 && c <= 0xDA ? c - 0x80 : c >= 0x20 && c < 0x60 ? c : ' ');
    }
    S->title[n] = 0;
}

static void read_d64(FIL *f, uint32_t size) {
    uint8_t sec[256];
    const int tracks = size >= 196608 ? 40 : 35;
    if (!read_at(f, d64_offset(18, 0), sec, 256)) return;
    uint8_t id5[5];
    memcpy(id5, sec + 0xA2, 5);
    dir_header(sec + 0x90, id5);
    disk_title(sec + 0x90);
    int free_blocks = 0;
    for (int t = 1; t <= 35; t++)
        if (t != 18) free_blocks += sec[4 + (t - 1) * 4];
    int t = 18, s = 1, files = 0, guard = 0;
    while (t && guard++ < 40) {
        if (t > tracks || !read_at(f, d64_offset(t, s), sec, 256)) break;
        for (int i = 0; i < 8; i++) {
            const uint8_t *e = sec + i * 32;
            if (e[2]) files++;
            if (row < C64I_ROWS - 2) dir_entry(e);
        }
        t = sec[0], s = sec[1];
    }
    char line[40];
    if (row >= C64I_ROWS - 2) print_line("...");
    snprintf(line, sizeof line, "%d BLOCKS FREE.", free_blocks);
    print_line(line);
    snprintf(S->what, sizeof S->what, "1541 disk image, %d tracks", tracks);
    snprintf(S->detail, sizeof S->detail, "%d file%s, %d blocks free", files, files == 1 ? "" : "s", free_blocks);
    S->ok = true;
}

static void read_d81(FIL *f) {
    uint8_t sec[256];
    const uint32_t hdr = (39u * 40u) * 256u;   /* track 40, sector 0 */
    if (!read_at(f, hdr, sec, 256)) return;
    uint8_t id5[5];
    memcpy(id5, sec + 0x16, 5);
    dir_header(sec + 0x04, id5);
    disk_title(sec + 0x04);
    int free_blocks = 0;
    uint8_t bam[256];
    for (int b = 1; b <= 2; b++)
        if (read_at(f, hdr + (uint32_t)b * 256u, bam, 256))
            for (int t = 0; t < 40; t++)
                if (!(b == 1 && t == 39)) free_blocks += bam[0x10 + t * 6];
    int t = 40, s = 3, files = 0, guard = 0;
    while (t && guard++ < 80) {
        if (t > 80 || !read_at(f, ((uint32_t)(t - 1) * 40u + (uint32_t)s) * 256u, sec, 256)) break;
        for (int i = 0; i < 8; i++) {
            const uint8_t *e = sec + i * 32;
            if (e[2]) files++;
            if (row < C64I_ROWS - 2) dir_entry(e);
        }
        t = sec[0], s = sec[1];
    }
    char line[40];
    if (row >= C64I_ROWS - 2) print_line("...");
    snprintf(line, sizeof line, "%d BLOCKS FREE.", free_blocks);
    print_line(line);
    snprintf(S->what, sizeof S->what, "1581 disk image, 80 tracks");
    snprintf(S->detail, sizeof S->detail, "%d file%s, %d blocks free", files, files == 1 ? "" : "s", free_blocks);
    S->ok = true;
}

static const char *const tokens[] = {
    "END", "FOR", "NEXT", "DATA", "INPUT#", "INPUT", "DIM", "READ", "LET", "GOTO", "RUN", "IF", "RESTORE",
    "GOSUB", "RETURN", "REM", "STOP", "ON", "WAIT", "LOAD", "SAVE", "VERIFY", "DEF", "POKE", "PRINT#", "PRINT",
    "CONT", "LIST", "CLR", "CMD", "SYS", "OPEN", "CLOSE", "GET", "NEW", "TAB(", "TO", "FN", "SPC(", "THEN",
    "NOT", "STEP", "+", "-", "*", "/", "^", "AND", "OR", ">", "=", "<", "SGN", "INT", "ABS", "USR", "FRE",
    "POS", "SQR", "RND", "LOG", "EXP", "COS", "SIN", "TAN", "ATN", "PEEK", "LEN", "STR$", "VAL", "ASC",
    "CHR$", "LEFT$", "RIGHT$", "MID$", "GO",
};

/* the name in the LOAD line: the file's, in capitals, without its extension */
static void load_name(const char *name, char *out, int n) {
    snprintf(out, (size_t)n, "%s", name);
    char *dot = strrchr(out, '.');
    if (dot) *dot = 0;
    if ((int)strlen(out) > 16) out[16] = 0;
    for (char *p = out; *p; p++) *p = (char)toupper((unsigned char)*p);
}

static void read_prg(FIL *f, uint32_t size, const char *name) {
    static uint8_t buf[2048];
    const unsigned n = size < sizeof buf ? (unsigned)size : (unsigned)sizeof buf;
    if (n < 3 || !read_at(f, 0, buf, n)) return;
    const unsigned addr = buf[0] | buf[1] << 8, end = addr + (unsigned)size - 2;
    char ln[64], nm[24];
    load_name(name, nm, sizeof nm);
    snprintf(ln, sizeof ln, "LOAD\"%s\",8,1", nm);
    print_line(ln);
    print_line("");
    snprintf(ln, sizeof ln, "SEARCHING FOR %s", nm);
    print_line(ln);
    print_line("LOADING");
    print_line("READY.");
    snprintf(S->detail, sizeof S->detail, "$%04X-$%04X, %u bytes", addr, end > 0xFFFF ? 0xFFFF : end, (unsigned)size - 2);
    S->ok = true;
    if (addr != 0x0801) {
        snprintf(S->what, sizeof S->what, "Machine code program");
        return;
    }
    /* a BASIC program: its listing */
    snprintf(S->what, sizeof S->what, "BASIC program");
    print_line("LIST");
    print_line("");
    unsigned p = 2, guard = 0;
    while (p + 4 <= n && row < C64I_ROWS && guard++ < 200) {
        const unsigned link = buf[p] | buf[p + 1] << 8;
        if (!link) break;
        const unsigned line = buf[p + 2] | buf[p + 3] << 8;
        snprintf(ln, sizeof ln, "%u ", line);
        put_text(ln);
        p += 4;
        bool quote = false;
        while (p < n && buf[p]) {
            const uint8_t c = buf[p++];
            if (c == '"') quote = !quote;
            if (!quote && c >= 0x80 && c <= 0xCB) put_text(tokens[c - 0x80]);
            else if (!quote && c == 0xFF) put_code(0x5E);
            else put_code(c64info_screen_code(c));
        }
        p++;
        newline();
        if (link < addr || link - addr + 2 >= n) break;   /* the next line is past what was read */
        p = link - addr + 2;
    }
}

static const char *crt_type(int t) {
    switch (t) {
    case 0: return "Normal cartridge";
    case 1: return "Action Replay";
    case 2: return "KCS Power Cartridge";
    case 3: return "Final Cartridge III";
    case 4: return "Simons' BASIC";
    case 5: return "Ocean cartridge";
    case 7: return "Fun Play cartridge";
    case 8: return "Super Games";
    case 10: return "Epyx Fastload";
    case 11: return "Westermann Learning";
    case 13: return "Final Cartridge I";
    case 15: return "C64 Game System";
    case 17: return "Dinamic cartridge";
    case 18: return "Zaxxon cartridge";
    case 19: return "Magic Desk cartridge";
    case 21: return "Comal-80";
    case 32: return "EasyFlash";
    case 36: return "Retro Replay";
    case 60: return "GMod2";
    default: return NULL;
    }
}

static void read_crt(FIL *f, const char *name) {
    uint8_t h[64];
    if (!read_at(f, 0, h, 64) || memcmp(h, "C64 CARTRIDGE", 13)) {
        print_line("?FILE NOT A CARTRIDGE  ERROR");
        return;
    }
    const int type = h[0x16] << 8 | h[0x17];
    char nm[33];
    memcpy(nm, h + 0x20, 32);
    nm[32] = 0;
    for (int i = 31; i >= 0 && (nm[i] == 0 || nm[i] == ' '); i--) nm[i] = 0;
    for (char *p = nm; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p >= 0x7F) *p = ' ';
    snprintf(S->title, sizeof S->title, "%s", nm);
    const char *t = crt_type(type);
    if (t) snprintf(S->what, sizeof S->what, "%s", t);
    else snprintf(S->what, sizeof S->what, "Cartridge, hardware type %d", type);
    snprintf(S->detail, sizeof S->detail, "EXROM %d, GAME %d: the C64 starts it on reset", h[0x18], h[0x19]);
    char ln[64], fn[24];
    load_name(name, fn, sizeof fn);
    print_line("    **** COMMODORE 64 BASIC V2 ****");
    print_line("");
    print_line(" 64K RAM SYSTEM  38911 BASIC BYTES FREE");
    print_line("");
    snprintf(ln, sizeof ln, "CARTRIDGE: %s", nm[0] ? nm : fn);
    print_line(ln);
    snprintf(ln, sizeof ln, "TYPE %d, EXROM %d, GAME %d", type, h[0x18], h[0x19]);
    print_line(ln);
    print_line("");
    print_line("RESET.");
    S->ok = true;
}

void c64info_read(const char *path, const char *name, c64info_t *out) {
    memset(out, 0, sizeof *out);
    memset(out->scr, ' ', sizeof out->scr);
    S = out;
    row = col = 0;
    rvs = false;
    out->kind = c64info_kind(name);
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) {
        print_line("?FILE NOT FOUND  ERROR");
        return;
    }
    FILINFO fi;
    const uint32_t size = f_stat(path, &fi) == FR_OK ? (uint32_t)fi.fsize : 0;
    switch (out->kind) {
    case C64F_D64: read_d64(&f, size); break;
    case C64F_D81: read_d81(&f); break;
    case C64F_PRG: read_prg(&f, size, name); break;
    case C64F_CRT: read_crt(&f, name); break;
    case C64F_G64: {
        char ln[40], nm[24];
        load_name(name, nm, sizeof nm);
        snprintf(ln, sizeof ln, "LOAD\"*\",8,1");
        print_line(ln);
        print_line("");
        print_line("SEARCHING FOR *");
        print_line("LOADING");
        snprintf(out->what, sizeof out->what, "1541 disk image, GCR");
        snprintf(out->detail, sizeof out->detail, "the disk's tracks as the drive's head reads them");
        out->ok = true;
        break;
    }
    default: break;
    }
    f_close(&f);
}
