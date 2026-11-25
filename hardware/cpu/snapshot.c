#include "cpu_state.h"

/* Placeholder until the v1 snapshot format (C32S v3). Save zero-fills and restore rejects. */

void cons32_cpu_save(const void *state, uint64_t *words)
{
    (void)state;
    for (uint32_t i = 0; i < CONS32_CPU_SNAPSHOT_WORDS; i++) {
        words[i] = 0;
    }
}

uint32_t cons32_cpu_restore(void *state, const uint64_t *words)
{
    (void)state;
    (void)words;
    return 0;
}
