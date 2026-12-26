/* Finds functions of the running game by masked patterns that are tied to unique texts.
 * Reads only. Keeps addresses and match counts, never the bytes it looked at. GPL-3.0. */
#pragma once
#include <stdint.h>
typedef void (*FcSay)(const char *fmt, ...);
typedef struct {                          /* 0 = not found */
    uint32_t set_pause, loop_site, pause_site, sound_pause, sound_resume, mp_check;            /* code */
    uint32_t game, session, phase, paused, sound_mgr, sound_driver, net, heap;      /* data */
    uint32_t mp_offset;                                                             /* in *(net + 4) */
    uint32_t loop_fn, loop_obj, clock_real, clock_game, stopwatch;                  /* the game's per-frame timing object */
    uint32_t sum[8]; unsigned nsum;                                                 /* its time sums: offsets */
    uint32_t timers[2], ntimers[2], recorder;                                       /* stopwatch lists and their lengths; replay: 1 records, 2 plays */
    uint32_t vcr_name, vcr_memory;                                                  /* replay file name, "record to memory" */
    unsigned failed;                                                                /* checks that did not hold */
} Found;
int  fc_readable(const void *p, uint32_t n);
/* base: where the program lies. Returns 1 if everything the rewind needs was found once and all cross-checks hold. */
int  fc_find(uintptr_t base, Found *f, FcSay say);
/* The call "mov ecx, object; call function" whose function starts nearest before addr. */
int  fc_function_of(uintptr_t base, uint32_t addr, uint32_t *function, uint32_t *object, unsigned *calls);
