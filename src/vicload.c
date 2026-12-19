// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// vicload.c -- see vicload.h.
#include "vicload.h"

#include <string.h>

#include "arcade/arcroms.h"
#include "swzip.h"
#include "vic20.h"

uint8_t vicload_prg[VICLOAD_SCRATCH];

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

static bool starts_cart(const uint8_t *p, uint32_t n) {
    return n >= 9 && p[4] == 'A' && p[5] == '0' && p[6] == 0xC3 && p[7] == 0xC2 && p[8] == 0xCD;
}

// n bytes (8K, 4K or 2K) into block b at offset at (0 or $1000), the rest of
// the block the same bytes again, or 0 (MAME's software list)
static void put_block(int b, const uint8_t *p, uint32_t n, uint32_t at, bool mame_fill) {
    uint8_t *blk = vic20_blk[b];
    if (n > 0x2000 - at) n = 0x2000 - at;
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

// Cartridges that carry RAM of their own, by their ROM's CRC-32 (MAME's
// software list: feature slot "3k"): the Super Expander's 3 KB at $0400.
// And the games that read the paddles all the time but are played with a
// stick unless paddles are plugged in (vicpad.h): Omega Race, Star Post.
static void by_crc(const uint8_t *p, uint32_t n, vicload_t *out) {
    const uint32_t crc = arc_crc32(0, p, n);
    if (crc == 0xc576ba40u) vic20_ram3k = true;
    if (crc == 0x59581bf3u || crc == 0x34e894f9u) out->stick_first = true;
}

// one file (or a zip's entry) by its extension; false: not one of ours
static bool place(const char *ext, const uint8_t *p, uint32_t n, bool mame_fill, vicload_t *out) {
    if (n <= 0x4000) by_crc(p, n, out);
    const bool small = n == 0x1000 || n == 0x800;
    if (!strcmp(ext, "20") || !strcmp(ext, "40") || !strcmp(ext, "60")) {
        const int b = ext[0] == '2' ? VIC20_BLK1 : ext[0] == '4' ? VIC20_BLK2 : VIC20_BLK3;
        if (n == 0x4000) {
            put_block(b, p, 0x2000, 0, mame_fill);
            put_block(starts_cart(p + 0x2000, 0x2000) || b == VIC20_BLK3 ? VIC20_BLK5 : b + 1, p + 0x2000, 0x2000, 0, mame_fill);
            out->blocks += 2;
            return true;
        }
        if (n != 0x2000 && !small) return false;
        put_block(b, p, n, 0, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "70")) {
        if (!small) return false;
        put_block(VIC20_BLK3, p, n, 0x1000, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "a0") || !strcmp(ext, "bin") || !strcmp(ext, "rom")) {
        if (ext[0] != 'a' && !starts_cart(p, n)) return false;
        if (n != 0x2000 && !small) return false;
        put_block(VIC20_BLK5, p, n, 0, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "b0")) {
        if (!small && n != 0x2000) return false;
        put_block(VIC20_BLK5, p, n, n == 0x2000 ? 0 : 0x1000, mame_fill);
        out->blocks++;
        return true;
    }
    if (!strcmp(ext, "prg")) {
        if (n < 3) return false;
        const uint32_t load = p[0] | (uint32_t)p[1] << 8, len = n - 2;
        if (load >= 0x8000) {               // a cartridge's ROM
            if (!put_at(load, p + 2, len, out)) out->error = "IT LOADS WHERE NOTHING CAN GO";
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

void vicload(const char *name, const uint8_t *file, uint32_t size, uint8_t *scratch, uint32_t scratch_max,
             bool mame_fill, vicload_t *out) {
    memset(out, 0, sizeof *out);
    for (int b = 0; b < VIC20_BLKS; b++) vic20_blk_kind[b] = VIC20_NONE;
    vic20_ram3k = false;
    char ext[8];
    ext_of(name, strlen(name), ext, sizeof ext);
    if (!strcmp(ext, "zip")) {
        bool any = false;
        swzip_entry_t e;
        for (int i = 0; swzip_entry(file, size, i, &e); i++) {
            char en[128], eext[8];
            if (!zip_name(file, size, i, en, sizeof en)) break;
            ext_of(en, strlen(en), eext, sizeof eext);
            if (!eext[0] || e.usize > scratch_max) continue;
            if (!swzip_read(&e, scratch)) {
                out->error = "THE ZIP DIDN'T UNPACK";
                return;
            }
            if (place(eext, scratch, e.usize, mame_fill, out)) {
                any = true;
                if (!out->type[0]) find_sys(en, out);
            }
            if (out->error) return;
        }
        if (!any) out->error = "NO VIC-20 FILE IN THE ZIP";
    } else if (!place(ext, file, size, mame_fill, out)) {
        out->error = "NOT A VIC-20 CARTRIDGE OR PROGRAM";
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
