// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicload.c -- see vicload.h.
#include "vicload.h"

#include <stdio.h>
#include <string.h>

#include "arcade/arcroms.h"
#include "swzip.h"
#include "vic20.h"

uint8_t *vicload_prg;

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// the extension, lower case, without the dot ("" none)
static void ext_of(const char *name, size_t n, char *ext, size_t max) {
    size_t dot = n;
    for (size_t i = 0; i < n; i++)
        if (name[i] == '.') dot = i;
        else if (name[i] == '/' || name[i] == '\\') dot = n;
    size_t k = 0;
    if (dot < n)
        for (size_t i = dot + 1; i < n && k + 1 < max; i++) ext[k++] = (char)lower(name[i]);
    ext[k] = 0;
}

bool vicload_unpacks(const char *name) {
    char ext[8];
    ext_of(name, strlen(name), ext, sizeof ext);
    return !strcmp(ext, "zip") || !strcmp(ext, "prg");
}

static bool starts_cart(const uint8_t *p, uint32_t n) {
    return n >= 9 && p[4] == 'A' && p[5] == '0' && p[6] == 0xC3 && p[7] == 0xC2 && p[8] == 0xCD;
}

// n bytes (8K, 4K or 2K) into block b at offset at (0 or $1000), the rest of
// the block the same bytes again, or 0 (MAME's software list). A second file
// for the block (.60 and .70) goes over the first's.
static void put_block(int b, const uint8_t *p, uint32_t n, uint32_t at, bool mame_fill) {
    uint8_t *blk = vic20_blk[b];
    if (n > 0x2000 - at) n = 0x2000 - at;
    if (vic20_blk_kind[b] == VIC20_ROM) {
        memcpy(blk + at, p, n);
        return;
    }
    memset(blk, 0, 0x2000);
    memcpy(blk + at, p, n);
    if (!mame_fill && n && (n & (n - 1)) == 0)
        for (uint32_t i = 0; i < 0x2000; i++) blk[i] = blk[at + ((i - at) & (n - 1))];
    vic20_blk_kind[b] = VIC20_ROM;
}

// a cartridge's bytes at CPU address addr ($2000-$7FFF, $A000-$BFFF)
static bool put_at(uint32_t addr, const uint8_t *p, uint32_t n, vicload_t *out) {
    while (n) {
        int b;
        if (addr >= 0x2000 && addr < 0x8000) b = (int)((addr - 0x2000) >> 13);
        else if (addr >= 0xa000 && addr < 0xc000) b = VIC20_BLK5;
        else return false;
        const uint32_t off = addr & 0x1fff, k = n < 0x2000 - off ? n : 0x2000 - off;
        if (vic20_blk_kind[b] != VIC20_ROM) memset(vic20_blk[b], 0, 0x2000);
        memcpy(vic20_blk[b] + off, p, k);
        vic20_blk_kind[b] = VIC20_ROM;
        out->blocks++;
        addr += k;
        p += k;
        n -= k;
    }
    return true;
}

// the expansion port empty
static void vicload_clear(vicload_t *out) {
    memset(out, 0, sizeof *out);
    for (int b = 0; b < VIC20_BLKS; b++) vic20_blk_kind[b] = VIC20_NONE;
    vic20_ram3k = false;
}

// ---- a cartridge in more than one file ------------------------------------------------
// The places a part can go, as a name says them: an extension, or an address
// in a .prg's name ("Moon Patrol-6000.prg")
#define PLACES 6
static const struct {
    char ext[3], tag[5];
    uint16_t addr;
} places[PLACES] = {{"20", "2000", 0x2000}, {"40", "4000", 0x4000}, {"60", "6000", 0x6000},
                    {"70", "7000", 0x7000}, {"a0", "a000", 0xa000}, {"b0", "b000", 0xb000}};
#define PLACE_A0 4

static int place_of(uint32_t addr) {
    for (int i = 0; i < PLACES; i++)
        if (places[i].addr == addr) return i;
    return -1;
}

static void put_place(int i, const uint8_t *p, uint32_t n, bool mame_fill, vicload_t *out) {
    const uint32_t addr = places[i].addr;
    put_block(addr >= 0xa000 ? VIC20_BLK5 : (int)((addr - 0x2000) >> 13), p, n, addr & 0x1fff, mame_fill);
    out->blocks++;
}

// a part's size, at place i: 2, 4 or 8 KB, and only 2 or 4 in a block's second half
static bool part_size(int i, uint32_t n) {
    return n == 0x800 || n == 0x1000 || (n == 0x2000 && !(places[i].addr & 0x1fff));
}

static bool alnum(int c) { return (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z'); }

// The place a part's name gives, -1 for none. The name without it, for the
// other parts' names: its first *pre characters, and those from *suf.
static int name_place(const char *name, size_t *pre, size_t *suf, bool *prg) {
    const size_t n = strlen(name);
    char ext[8];
    ext_of(name, n, ext, sizeof ext);
    const size_t dot = n - strlen(ext) - 1;
    *prg = !strcmp(ext, "prg");
    if (!*prg) {
        for (int i = 0; i < PLACES; i++)
            if (!strcmp(ext, places[i].ext)) {
                *pre = dot;
                *suf = n;
                return i;
            }
        return -1;
    }
    // the last address standing by itself: -6000, _a000, [6000], $A000
    for (size_t at = dot; at-- > 1;) {
        if (at + 4 > dot || alnum(name[at - 1]) || (at + 4 < dot && alnum(name[at + 4]))) continue;
        for (int i = 0; i < PLACES; i++) {
            int k = 0;
            while (k < 4 && lower(name[at + k]) == places[i].tag[k]) k++;
            if (k < 4) continue;
            *pre = at;
            *suf = at + 4;
            return i;
        }
    }
    return -1;
}

static bool same(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (lower(a[i]) != lower(b[i]) || !a[i]) return false;
    return true;
}

// a part's bytes, after the load address a .prg has (and some raw dumps):
// its place, -1 if it isn't one. A .prg's own address counts, not its name's
static int part_bytes(const char *name, const uint8_t **p, uint32_t *n) {
    size_t pre, suf;
    bool prg;
    int i = name_place(name, &pre, &suf, &prg);
    if (i < 0) return -1;
    if (prg) i = *n > 2 ? place_of((*p)[0] | (uint32_t)(*p)[1] << 8) : -1;
    if (i < 0) return -1;
    if (*n > 2 && ((*p)[0] | (uint32_t)(*p)[1] << 8) == places[i].addr && part_size(i, *n - 2)) {
        *p += 2;
        *n -= 2;
        return i;
    }
    return !prg && part_size(i, *n) ? i : -1;
}

bool vicload_is_part(const char *name, const uint8_t *file, uint32_t size) {
    return part_bytes(name, &file, &size) >= 0;
}

int vicload_other(const char *name, const char *cand, int *at) {
    size_t pre, suf, cpre, csuf;
    bool prg, cprg;
    const int i = name_place(name, &pre, &suf, &prg), c = name_place(cand, &cpre, &csuf, &cprg);
    if (i < 0 || c < 0 || i == c || prg != cprg || pre != cpre || !same(name, cand, pre)) return 0;
    *at = c;
    const size_t n = strlen(name + suf), cn = strlen(cand + csuf);
    if (n == cn && same(name + suf, cand + csuf, n)) return 2;
    if (!prg) return 0;
    if (cn == 4) return 1;                          // (4: just ".prg")
    return n == 4 && !(cn == 9 && same("-orig", cand + csuf, 5)) ? 1 : 0;
}

int vicload_missing(const char *name, const uint8_t *file, uint32_t size, char *want, size_t max) {
    size_t pre, suf;
    bool prg;
    const int i = part_bytes(name, &file, &size);
    if (i < 0 || name_place(name, &pre, &suf, &prg) < 0 || !prg) return 0;
    const bool low = places[i].addr < 0xa000;
    if (!low && (i != PLACE_A0 || !starts_cart(file, size))) return 0;
    snprintf(want, max, "%.*s%s%s", (int)pre, name, low ? "a000" : "6000", name + suf);
    return low ? 1 : 2;
}

// Cartridges that carry RAM of their own, by their ROM's CRC-32 (MAME's
// software list: feature slot "3k"): the Super Expander's 3 KB at $0400.
// And the games that read the paddles all the time but are played with a
// stick unless paddles are plugged in (vicpad.h): Omega Race, Star Post.
static void by_crc(const uint8_t *p, uint32_t n, vicload_t *out) {
    const uint32_t crc = arc_crc32(0, p, n);
    if (crc == 0xc576ba40u) vic20_ram3k = true;
    if (crc == 0x59581bf3u || crc == 0x34e894f9u) out->stick_first = true;
}

// The five Scott Adams adventures: 16 KB at $4000 that doesn't start by
// itself, whose names don't always say so
static bool adventure(const uint8_t *p, uint32_t n) {
    static const uint32_t crcs[] = {0x47c59df4, 0x05acb7ab, 0xe385353a, 0x27cfafa3, 0x56ac6dbf};
    if (n != 0x4000) return false;
    const uint32_t crc = arc_crc32(0, p, n);
    for (size_t i = 0; i < sizeof crcs / sizeof crcs[0]; i++)
        if (crc == crcs[i]) return true;
    return false;
}

// 16 KB for block b on, its second half at $A000 if it starts a cartridge
// (or if nothing else could be there), else in the next block
static void put_16k(int b, const uint8_t *p, bool mame_fill, vicload_t *out) {
    put_block(b, p, 0x2000, 0, mame_fill);
    put_block(starts_cart(p + 0x2000, 0x2000) || b == VIC20_BLK3 ? VIC20_BLK5 : b + 1, p + 0x2000, 0x2000, 0, mame_fill);
    out->blocks += 2;
    if (b == VIC20_BLK2 && adventure(p, 0x4000)) strcpy(out->type, "SYS32592\r");
}

bool vicload_parts(const vicload_file_t *f, int nf, bool mame_fill, vicload_t *out) {
    // a .prg could be a program for RAM: a cartridge only if one of them starts it
    size_t pre, suf;
    bool prg, starts = false;
    (void)name_place(f[0].name, &pre, &suf, &prg);
    for (int k = 0; k < nf; k++) {
        const uint8_t *p = f[k].data;
        uint32_t n = f[k].size;
        if (part_bytes(f[k].name, &p, &n) == PLACE_A0 && starts_cart(p, n)) starts = true;
    }
    if (prg && !starts) return false;
    vicload_clear(out);
    // (2 KB at a time: what's taken already)
    uint32_t taken = 0;
    for (int k = 0; k < nf; k++) {
        const uint8_t *p = f[k].data;
        uint32_t n = f[k].size;
        const int i = part_bytes(f[k].name, &p, &n);
        if (i < 0) continue;
        const uint32_t bits = ((1u << (n >> 11)) - 1) << ((places[i].addr - 0x2000) >> 11 & 31);
        if (taken & bits) {
            out->error = "TWO OF THE CARTRIDGE'S FILES";
            out->why[0] = "LOAD AT THE SAME ADDRESS.";
            return true;
        }
        taken |= bits;
        by_crc(p, n, out);
        put_place(i, p, n, mame_fill, out);
    }
    return true;
}

static bool bad_size(vicload_t *out) {
    out->why[0] = "A CARTRIDGE FILE IS 2K, 4K, 8K";
    out->why[1] = "OR 16K. THIS ONE ISN'T.";
    return false;
}

// one file (or a zip's entry) by its extension; false: not one of ours
static bool place(const char *ext, const uint8_t *p, uint32_t n, bool mame_fill, vicload_t *out) {
    // a cartridge file that kept its load address: past it
    const bool cart_ext = !strcmp(ext, "bin") || !strcmp(ext, "rom");
    for (int i = 0; i < PLACES; i++)
        if ((!strcmp(ext, places[i].ext) || (cart_ext && i == PLACE_A0)) && (n & 0x7ff) == 2 &&
            (p[0] | (uint32_t)p[1] << 8) == places[i].addr) {
            p += 2;
            n -= 2;
        }
    if (n <= 0x4000) by_crc(p, n, out);
    const bool small = n == 0x1000 || n == 0x800;
    if (!strcmp(ext, "20") || !strcmp(ext, "40") || !strcmp(ext, "60")) {
        const int b = ext[0] == '2' ? VIC20_BLK1 : ext[0] == '4' ? VIC20_BLK2 : VIC20_BLK3;
        if (n == 0x4000) {
            put_16k(b, p, mame_fill, out);
            return true;
        }
        if (n != 0x2000 && !small) return bad_size(out);
        put_block(b, p, n, 0, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "70")) {
        if (!small) return bad_size(out);
        put_block(VIC20_BLK3, p, n, 0x1000, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "a0") || !strcmp(ext, "bin") || !strcmp(ext, "rom")) {
        if (n == 0x4000 && (ext[0] == 'a' || starts_cart(p + 0x2000, 0x2000))) {
            out->why[0] = "THIS IS A 16K CARTRIDGE. NAME IT";
            out->why[1] = ".20, .40 OR .60, FOR WHERE ITS";
            out->why[2] = "FIRST HALF GOES.";
            return false;
        }
        if (ext[0] != 'a' && !starts_cart(p, n)) return false;
        if (n != 0x2000 && !small) return bad_size(out);
        put_block(VIC20_BLK5, p, n, 0, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "b0")) {
        if (!small && n != 0x2000) return bad_size(out);
        put_block(VIC20_BLK5, p, n, n == 0x2000 ? 0 : 0x1000, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "prg")) {
        if (n < 3) return false;
        const uint32_t load = p[0] | (uint32_t)p[1] << 8, len = n - 2;
        if (load >= 0x8000) {               // a cartridge's ROM
            by_crc(p + 2, len, out);
            if (!put_at(load, p + 2, len, out)) out->error = "IT LOADS WHERE NOTHING CAN GO";
            return true;
        }
        // 16 KB for two blocks that is surely a cartridge: its second half starts one
        if ((load == 0x2000 || load == 0x4000 || load == 0x6000) && len == 0x4000 &&
            (starts_cart(p + 2 + 0x2000, 0x2000) || (load == 0x4000 && adventure(p + 2, len)))) {
            by_crc(p + 2, len, out);
            put_16k((int)((load - 0x2000) >> 13), p + 2, mame_fill, out);
            return true;
        }
        if (load < 0x0400 || len > VICLOAD_PRG_MAX || load + len > 0x8000) {
            out->error = load < 0x0400 ? "IT LOADS WHERE NOTHING CAN GO" : "THE PROGRAM IS TOO BIG";
            return true;
        }
        memmove(vicload_prg, p + 2, len);    // (p may be in vicload_prg: a zip's entry unpacked there)
        out->prg = true;
        out->prg_load = (uint16_t)load;
        out->prg_len = (uint16_t)len;
        if (load < 0x1000) vic20_ram3k = true;
        if (load >= 0x1200)
            for (int b = VIC20_BLK1; b <= VIC20_BLK3; b++)
                if (vic20_blk_kind[b] == VIC20_NONE) vic20_blk_kind[b] = VIC20_RAM;
        if (load >= 0x2000) return true;    // machine code in the expansion's RAM: its SYS isn't known
        strcpy(out->type, "RUN\r");
        return true;
    }
    return false;
}

// entry i's name in the zip's directory (swzip_entry's order)
static bool zip_name(const uint8_t *zip, uint32_t n, int i, char *name, size_t max) {
#define LE16(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8)
#define LE32(p) (LE16(p) | LE16((p) + 2) << 16)
    if (n < 22) return false;
    uint32_t end = n - 22;
    for (;; end--) {
        if (LE32(zip + end) == 0x06054B50) break;
        if (!end || n - end > 0x10000 + 22) return false;
    }
    uint32_t at = LE32(zip + end + 16);
    for (int k = 0;; k++) {
        if (at + 46 > n || LE32(zip + at) != 0x02014B50) return false;
        if (k == i) break;
        at += 46 + LE16(zip + at + 28) + LE16(zip + at + 30) + LE16(zip + at + 32);
    }
    uint32_t len = LE16(zip + at + 28);
    if (at + 46 + len > n) return false;
    if (len >= max) len = (uint32_t)max - 1;
    memcpy(name, zip + at + 46, len);
    name[len] = 0;
    return true;
#undef LE16
#undef LE32
}

static void find_sys(const char *name, vicload_t *out) {
    const char *s = strstr(name, "(SYS ");
    if (!s) return;
    s += 5;
    char t[16] = "SYS";
    size_t k = 3;
    while (*s >= '0' && *s <= '9' && k < 9) t[k++] = *s++;
    if (k == 3 || *s != ')') return;
    t[k++] = '\r';
    t[k] = 0;
    strcpy(out->type, t);
}

// The place of a zip's entry that has a load address and a part's size
// (.prg; .crt as MAME has it), and whether it starts a cartridge; -1 none
static int zip_part(const char *ext, const uint8_t *p, uint32_t n, bool *starts) {
    if ((strcmp(ext, "prg") && strcmp(ext, "crt")) || n < 3) return -1;
    const int i = place_of(p[0] | (uint32_t)p[1] << 8);
    if (i < 0 || !part_size(i, n - 2)) return -1;
    *starts = i == PLACE_A0 && starts_cart(p + 2, n - 2);
    return i;
}

void vicload(const char *name, const uint8_t *file, uint32_t size, uint8_t *scratch, uint32_t scratch_max,
             bool mame_fill, vicload_t *out) {
    vicload_clear(out);
    char ext[8];
    ext_of(name, strlen(name), ext, sizeof ext);
    if (!strcmp(ext, "zip")) {
        bool any = false, cart = false;
        uint8_t parts[PLACES] = {0};
        swzip_entry_t e;
        // the parts of a cartridge as .prg files: one of them starts it
        for (int i = 0; swzip_entry(file, size, i, &e); i++) {
            char en[128], eext[8];
            if (!zip_name(file, size, i, en, sizeof en)) break;
            ext_of(en, strlen(en), eext, sizeof eext);
            bool starts = false;
            if (e.usize > 0x2002 || (strcmp(eext, "prg") && strcmp(eext, "crt")) || !swzip_read(&e, scratch)) continue;
            const int at = zip_part(eext, scratch, e.usize, &starts);
            if (at >= 0) parts[at]++;
            if (starts) cart = true;
        }
        if (cart) {
            int low = 0, most = 0;
            for (int i = 0; i < PLACES; i++) {
                if (i != PLACE_A0) low += parts[i];
                if (parts[i] > most) most = parts[i];
            }
            if (low && most > 1) {
                out->error = "THE ZIP HAS MORE THAN ONE GAME";
                return;
            }
        }
        // the .prg files last: a program stays in vicload_prg, which may be the scratch too
        bool prgs = false;
        for (int i = 0;; i++) {
            char en[128], eext[8];
            if (!swzip_entry(file, size, i, &e) || !zip_name(file, size, i, en, sizeof en)) {
                if (prgs) break;
                prgs = true;
                i = -1;
                continue;
            }
            ext_of(en, strlen(en), eext, sizeof eext);
            if (!eext[0] || e.usize > scratch_max || !strcmp(eext, "prg") != prgs) continue;
            if (!swzip_read(&e, scratch)) {
                out->error = "THE ZIP DIDN'T UNPACK";
                return;
            }
            bool starts;
            const int at = cart ? zip_part(eext, scratch, e.usize, &starts) : -1;
            if (at >= 0) {
                by_crc(scratch + 2, e.usize - 2, out);
                put_place(at, scratch + 2, e.usize - 2, mame_fill, out);
                any = true;
            } else if (place(eext, scratch, e.usize, mame_fill, out)) {
                any = true;
                if (!out->type[0]) find_sys(en, out);
            }
            if (out->error) return;
        }
        if (!any) out->error = "NO VIC-20 FILE IN THE ZIP";
    } else if (!place(ext, file, size, mame_fill, out)) {
        out->error = "NOT A VIC-20 GAME OR PROGRAM";
    }
    if (!out->error && !out->type[0]) find_sys(name, out);
}

void vicload_inject(const vicload_t *v) {
    if (v->prg) {
        for (uint32_t i = 0; i < v->prg_len; i++) vic20_poke((uint16_t)(v->prg_load + i), vicload_prg[i]);
        const uint16_t end = (uint16_t)(v->prg_load + v->prg_len);
        for (uint16_t z = 0x2d; z <= 0x31 && v->prg_load < 0x2000; z += 2) {   // BASIC's VARTAB, ARYTAB, STREND
            vic20_poke(z, (uint8_t)end);
            vic20_poke((uint16_t)(z + 1), (uint8_t)(end >> 8));
        }
    }
    const size_t n = strlen(v->type);
    for (size_t i = 0; i < n && i < 10; i++) vic20_poke((uint16_t)(0x277 + i), (uint8_t)v->type[i]);
    vic20_poke(0xc6, (uint8_t)(n < 10 ? n : 10));
}
