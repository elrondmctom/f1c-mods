/* Race Rewind snapshot engine. No game addresses here: see race_rewind.c.
 *
 * One shadow copy holds the state at the newest snapshot. Each older snapshot
 * is an undo record (the chunks that differ from the next newer one).
 * Heap blocks freed while an older snapshot still needs them are held back
 * ("dead") so their address stays valid if that snapshot is restored.
 * Single-threaded by contract except where the caller holds its own lock. */
#pragma once
#include <windows.h>
#include <stdint.h>

#define SN_CHUNK 256u
#define SN_NONE  0xFFFFFFFFu
#define SN_MAX   64u

typedef struct { uint8_t *a; uint32_t n; } SnRange;
typedef void (*SnFreeFn)(void *p);

typedef struct { uint8_t *a; uint32_t n, birth, death; uint8_t *sh; uint32_t next; } SnBlk;
typedef struct { uint8_t *buf; uint32_t len, cap; double clock; uint32_t user[4]; int used; } SnSnap;

typedef struct {
    int armed;
    SnRange stat[16]; uint8_t *stat_sh[16]; unsigned nstat; /* restored statics */
    SnRange pin[8];   unsigned npin;  /* statics scanned for pinned pointers    */
    SnBlk *blk; uint32_t nblk, cap, freelist;
    uint32_t *map; uint32_t mapcap, mapused;               /* addr -> index+1   */
    SnSnap snap[SN_MAX]; uint32_t oldest, next, keep;
    uint64_t undo_bytes, undo_limit, shadow_bytes;
    SnFreeFn real_free; HANDLE heap;
    uint8_t *dirty; uint32_t dirtycap;                     /* per block: 1 = differs */
    uint32_t *held; uint32_t nheld, heldcap;               /* indices of dead blocks */
    int failed;                                            /* out of memory     */
    uint32_t changed_bytes, live_blocks, dead_blocks;
} Snap;

/* Start helper threads for the compare step (once, optional). */
void sn_threads(unsigned helpers);
int  sn_arm(Snap *s, uint32_t keep, uint64_t undo_limit, SnFreeFn real_free);
int  sn_add_block(Snap *s, void *p, uint32_t n);
/* 1 = held back or freed by the engine, 0 = unknown block: caller frees it */
int  sn_free_block(Snap *s, void *p);
int  sn_capture(Snap *s, double clock, const uint32_t user[4]);
int  sn_restore(Snap *s, uint32_t seq);
void sn_disarm(Snap *s);
static inline SnSnap *sn_get(Snap *s, uint32_t q) { return &s->snap[q % SN_MAX]; }
