// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart contributors
//
// megasave.c -- see megasave.h.
#include "megasave.h"

#include <string.h>

#include "pico/stdlib.h"

#include "megacart.h"

// MSV_TRACE=1 (the Mac's tests): what it does on the standard output, and
// MSV_CUT=N in the environment cuts the power before the card's Nth write
// (MSV_TORN=1: halfway through it).
#if defined(MSV_TRACE) && MSV_TRACE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#define TRACE(...) printf(__VA_ARGS__)
#else
#define TRACE(...) ((void)0)
#endif

#define SEC       512
#define SECS      16                    // the .sav: 8 KB
#define JNL_SECS  (1 + SECS)
#define FRAME_US  16683
#define SETTLE    90                    // frames with no change before a write
#define MAX_AGE   3600                  // or this long since the first change
#define WAIT_MAX  300                   // a write waits this many frames for one with the time
#define BACKOFF   600                   // after a failed write
#define ERRORS    8                     // failed writes before it gives up
#define EXIT_US   2000000               // the way back's writes stop after this (its limit is 3 s)

#define MAGIC     "VICJNL1"
#define PENDING   0x444E4550u           // "PEND"
#define DONE      0x454E4F44u           // "DONE"
typedef struct {
    char magic[8];
    uint32_t status, n;                 // n: the sectors after the header
    uint32_t clus, data_sum;            // the .sav's first cluster; the sectors' sum
    uint8_t idx[SECS];                  // sector j goes in the .sav's sector idx[j]
    uint32_t old_sum[SECS], new_sum[SECS];
    char path[256];
    uint8_t spare[SEC - 24 - SECS - 8 * SECS - 256 - 4];
    uint32_t sum;                       // the bytes before it
} head_t;
_Static_assert(sizeof(head_t) == SEC, "the journal's header is a sector");

// what's kept in room
typedef struct {
    uint8_t stage[SECS][SEC];           // the write under way: its sectors
    head_t h;                           // and its header
    uint8_t buf[SEC], spare[SEC];
} room_t;
_Static_assert(sizeof(room_t) <= MSV_ROOM, "MSV_ROOM");

static room_t *r;
static void (*pump)(void);
static bool on;
static const char *why = "";
static uint32_t jnl[JNL_SECS], sav[SECS];       // their sectors on the card
static uint32_t card_sum[SECS], seen_sum[SECS];
static uint32_t frame, changed_at, dirty_since, backoff, waited, errors, w_est = 3000;
static int next, step, steps;

const char *msv_why(void) { return why; }

static uint32_t sum_of(const void *p, uint32_t n, uint32_t h) {
    for (uint32_t i = 0; i < n; i += 4) {
        uint32_t w;
        memcpy(&w, (const uint8_t *)p + i, 4);
        h = (h ^ w) * 0x9E3779B1u;
        h ^= h >> 15;
    }
    return h;
}
static uint32_t sec_sum(const void *p) { return sum_of(p, SEC, 0x5341564Eu); }

static bool wr(uint32_t lba, const void *p) {
#if defined(MSV_TRACE) && MSV_TRACE
    static int writes;
    if (getenv("MSV_CUT") && ++writes == atoi(getenv("MSV_CUT"))) {
        printf("msv: the power is cut at write %d\n", writes);
        if (getenv("MSV_TORN")) {
            uint8_t t[SEC];
            memset(t, 0xA5, SEC);
            memcpy(t, p, SEC / 2);
            cvsd_write(lba, t);
        }
        fflush(stdout);
        _exit(0);
    }
#endif
    const uint32_t t = time_us_32();
    const bool ok = cvsd_write(lba, p);
    const uint32_t us = time_us_32() - t;
    if (us > w_est) w_est = us;
    return ok;
}

static bool put_head(uint32_t status) {
    r->h.status = status;
    r->h.sum = sum_of(&r->h, SEC - 4, 0x4A4E4C48u);
    return wr(jnl[0], &r->h);
}

// the sectors that differ from the card, staged: false if none do
static bool begin(void) {
    head_t *h = &r->h;
    uint32_t n = 0, data = 0;
    for (int i = 0; i < SECS; i++) {
        const uint8_t *p = mega_nv(i);
        if (!p) continue;
        const uint32_t s = seen_sum[i] = sec_sum(p);
        if (s == card_sum[i]) continue;
        memcpy(r->stage[n], p, SEC);
        data = sum_of(p, SEC, data);
        h->idx[n] = (uint8_t)i;
        h->old_sum[n] = card_sum[i];
        h->new_sum[n++] = s;
    }
    dirty_since = 0;
    if (!n) return false;
    h->n = n;
    h->data_sum = data;
    step = 0;
    steps = 2 * (int)n + 2;
    TRACE("msv %u: writing %u sectors\n", (unsigned)frame, (unsigned)n);
    return true;
}

// one of the write's steps: a sector
static bool go(void) {
    head_t *h = &r->h;
    const int n = (int)h->n, j = step - n - 1;
    bool ok;
    if (step < n) ok = wr(jnl[1 + step], r->stage[step]);
    else if (step == n) ok = put_head(PENDING);
    else if (step <= 2 * n) {
        ok = wr(sav[h->idx[j]], r->stage[j]);
        card_sum[h->idx[j]] = ok ? h->new_sum[j] : ~h->new_sum[j];
    } else ok = put_head(DONE);
    if (!ok) {
        // (a sector it couldn't write is unlike the RAM's, so it goes again)
        step = steps = 0;
        dirty_since = frame;
        backoff = BACKOFF;
        if (++errors >= ERRORS) {
            on = false;
            why = "err";
        }
        return false;
    }
    if (++step == steps) TRACE("msv %u: saved\n", (unsigned)frame);
    return true;
}

void msv_frame(uint32_t t_frame) {
    if (!on) return;
    frame++;
    if (w_est > 1000) w_est -= w_est >> 6;
    if (step < steps) {
        if (time_us_32() - t_frame + w_est > FRAME_US && ++waited < WAIT_MAX) return;
        waited = 0;
        (void)go();
        return;
    }
    if (backoff) {
        backoff--;
        return;
    }
    const uint8_t *p = mega_nv(next);
    if (p) {
        const uint32_t s = sec_sum(p);
        if (s != seen_sum[next]) {
            seen_sum[next] = s;
            changed_at = frame;
            if (!dirty_since) dirty_since = frame;
        }
    }
    next = (next + 1) % SECS;
    if (dirty_since && (frame - changed_at >= SETTLE || frame - dirty_since >= MAX_AGE)) (void)begin();
}

void msv_exit(void) {
    if (!on) return;
    const uint32_t t = time_us_32();
    if (step <= (int)r->h.n) step = steps = 0;  // (not in the .sav yet: all of it, below)
    while (step < steps && time_us_32() - t < EXIT_US && go()) {}
    if (step == steps && on && begin())
        while (step < steps && time_us_32() - t < EXIT_US && go()) {}
}

// ---- the start --------------------------------------------------------------------------
// room for a new file, by FAT32's count of free clusters (fs_create would
// look through the whole FAT of a full card first)
static bool room_for(const fs_t *fs, uint32_t bytes) {
    if (fs->type != FS_FAT32 || !fs->fsinfo_lba || !cvsd_read(fs->fsinfo_lba, r->buf)) return true;
    uint32_t sig, count;
    memcpy(&sig, r->buf + 484, 4);
    memcpy(&count, r->buf + 488, 4);
    return sig != 0x61417272u || count == 0xFFFFFFFFu || count > (bytes >> (9 + fs->spc_shift)) + 2;
}

// the file `name` in dir, found or made n sectors long, and where they are
static int take(fs_t *fs, const char *dir, const uint16_t *name, int len, uint32_t n, uint32_t *lba, fs_file_t *f, bool *made) {
    int e = fs_create(fs, dir, name, len, 0, f, made);  // (0: only if it's there)
    pump();
    if (e == FS_ENOFILE) {
        e = room_for(fs, n * SEC) ? fs_create(fs, dir, name, len, n * SEC, f, made) : FS_EFULL;
        pump();
    }
    if (e != FS_OK) return e;
    if (f->is_dir || f->size != n * SEC || (f->attr & FS_A_RDONLY)) return FS_ENAME;
    if ((e = fs_open(fs, f)) != FS_OK) return e;
    for (uint32_t i = 0; i < n; i++)
        if (!(lba[i] = fs_lba(fs, i))) return FS_EIO;
    return FS_OK;
}

// A write the power cut broke off, put right: the journal's sectors into the
// .sav again, if that is still the file the header names and its sectors are
// in the order the write left them: new ones, one the cut met, then old ones.
// (Changed on a computer since: left alone.) Then the header is marked done.
static bool replay(fs_t *fs, uint32_t clus) {
    head_t *h = &r->h;
    if (!cvsd_read(jnl[0], (uint8_t *)h)) return false;
    if (memcmp(h->magic, MAGIC, 8) || h->sum != sum_of(h, SEC - 4, 0x4A4E4C48u) || h->status != PENDING) return true;
    uint32_t data = 0, *const to = (uint32_t *)(void *)r->buf;  // where each goes on the card
    bool good = h->n && h->n <= SECS && !h->path[sizeof h->path - 1];
    for (uint32_t j = 0; good && j < h->n; j++) {
        if (h->idx[j] >= SECS || !cvsd_read(jnl[1 + j], r->stage[j])) good = false;
        else data = sum_of(r->stage[j], SEC, data);
        pump();
    }
    good = good && data == h->data_sum;
    if (good && h->clus == clus) {
        for (uint32_t j = 0; j < h->n; j++) to[j] = sav[h->idx[j]];
    } else if (good) {                  // another ROM's
        fs_file_t f;
        good = fs_find(fs, h->path, &f) == FS_OK && !f.is_dir && f.first_clus == h->clus && f.size == SECS * SEC &&
               fs_open(fs, &f) == FS_OK;
        for (uint32_t j = 0; good && j < h->n; j++) good = (to[j] = fs_lba(fs, h->idx[j])) != 0;
    }
    bool past = false;                  // the sector the cut met is behind
    for (uint32_t j = 0; good && j < h->n; j++) {
        uint8_t *const b = r->spare;
        if (!cvsd_read(to[j], b)) return false;
        const uint32_t s = sec_sum(b);
        if (!past && s == h->new_sum[j]) continue;
        if (past && s != h->old_sum[j]) good = false;
        past = true;
        pump();
    }
    for (uint32_t j = 0; good && j < h->n; j++) {
        if (!wr(to[j], r->stage[j])) return false;
        pump();
    }
    TRACE("msv: a write that was cut off: %s\n", good ? "put right" : "left alone");
    return put_head(DONE);
}

static int utf16(uint16_t *out, const char *s) {
    int n = 0;
    for (; s[n]; n++) out[n] = (uint8_t)s[n];
    return n;
}

static const char *start(fs_t *fs, const cvl_t *b) {
    // the ROM's folder, and its whole name (UTF-16) with .sav for its extension
    char *const folder = (char *)r->stage[0];
    uint16_t *const name = (uint16_t *)(void *)r->stage[1];     // (FS_LNAME of them: two sectors)
    fs_file_t f;
    bool made;
    const char *const slash = strrchr(b->path, '/');
    if (!slash) return "name";
    const size_t d = (size_t)(slash - b->path);
    memcpy(folder, b->path, d);
    folder[d] = 0;
    if (!d) strcpy(folder, "/");
    int n = b->file_clus ? fs_name16(fs, folder, b->file_clus, name, FS_LNAME - 1) : -1;
    if (n <= 0) n = utf16(name, slash + 1);
    for (int i = n - 1; i > 0; i--)
        if (name[i] == '.') {
            n = i;
            break;
        }
    if (n + 4 >= FS_LNAME || d + 1 + (size_t)n + 4 >= sizeof r->h.path) return "name";
    n += utf16(name + n, ".sav");
    if (d && fs_find(fs, folder, &f) == FS_OK && (f.attr & FS_A_RDONLY)) return "ro";
    pump();
    int e = take(fs, folder, name, n, SECS, sav, &f, &made);
    if (e != FS_OK) return e == FS_EFULL ? "full" : e == FS_ENAME ? "size" : "card";
    const uint32_t clus = f.first_clus;
    if (made)
        for (int i = 0; i < SECS; i++) {
            const uint8_t *p = mega_nv(i);
            memset(r->buf, 0, SEC);
            if (!wr(sav[i], p ? p : r->buf)) return "card";
            pump();
        }
    // the header's path, as fs_find takes one
    static char path[sizeof r->h.path];
    memcpy(path, b->path, d + 1);
    for (int i = 0; i < n; i++) path[d + 1 + (size_t)i] = name[i] < 128 ? (char)name[i] : '?';
    // the journal, and what it holds
    uint16_t jn[12];
    const char *no_journal = NULL;
    e = fs_mkdir(fs, "/", jn, utf16(jn, "VIC-20"), &f, &made);
    pump();
    if (e == FS_OK) e = take(fs, "/VIC-20", jn, utf16(jn, "Saves.jnl"), JNL_SECS, jnl, &f, &made);
    if (e != FS_OK) no_journal = "jnl";
    else if (made) memset(&r->h, 0, sizeof r->h);
    if (!no_journal && !(made ? put_head(DONE) : replay(fs, clus))) no_journal = "jnl";
    // the .sav into the battery RAM
    for (int i = 0; i < SECS; i++) {
        uint8_t *p = mega_nv(i);
        if (!p) continue;
        if (!cvsd_read(sav[i], r->buf)) return "card";
        memcpy(p, r->buf, SEC);
        card_sum[i] = seen_sum[i] = sec_sum(p);
        pump();
    }
    memset(&r->h, 0, sizeof r->h);
    memcpy(r->h.magic, MAGIC, 8);
    r->h.clus = clus;
    memcpy(r->h.path, path, sizeof path);
    return no_journal ? no_journal : "";
}

void msv_start(fs_t *fs, const cvl_t *b, uint8_t *room, void (*pump_fn)(void)) {
    r = (room_t *)(void *)room;
    pump = pump_fn;
    fs_set_writer(fs, cvsd_write);
    why = start(fs, b);
    on = !why[0];
    TRACE("msv: %s%s\n", on ? "saving" : "not saving: ", why);
}
