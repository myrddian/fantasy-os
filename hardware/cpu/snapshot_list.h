#ifndef CONS32_SNAPSHOT_LIST_H
#define CONS32_SNAPSHOT_LIST_H

#include "cpu_state.h"

enum { SNAPSHOT_LIST_WORDS = 208 };

void snapshot_list_save(const Cpu *cpu, uint64_t *words);
bool snapshot_list_load(Cpu *cpu, const uint64_t *words);

#endif
